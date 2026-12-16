#include "CoreReplaySession.h"
#include "CoreReplayHash.h"
#include <utility>

namespace rloop {
namespace replay_session_detail {
bool fail(std::string& error, const char* message) { error=message; return false; }
bool terminal(MatchResult r) {
    return r==MatchResult::Player0Win||r==MatchResult::Player1Win||r==MatchResult::Draw;
}
bool sameState(const WorldStateV3& state,const std::string& expected) {
    const auto actual=replayStateSha256(state);
    return !actual.empty()&&actual==expected;
}
bool resultMatches(const ReplayResultV1& result,const WorldStateV3& s) {
    if(result.ticks!=s.tick||result.result!=s.result) return false;
    for(std::size_t i=0;i<2;++i) {
        if(result.finalHp[i]!=s.robots[i].hp||result.maxHp[i]!=s.robots[i].maxHp) return false;
    }
    return true;
}
ReplayResultV1 resultFrom(const WorldStateV3& s) {
    return {s.tick,s.result,{{s.robots[0].hp,s.robots[1].hp}},
            {{s.robots[0].maxHp,s.robots[1].maxHp}}};
}
} // namespace replay_session_detail

bool prepareReplay(const ReplayHeaderV1& h,const std::string& mapId,const MapConfig& map,
                   ArenaConfig& out,std::string& error) {
    using namespace replay_session_detail;
    if(!validateReplayHeader(h,error)) return false;
    if(h.map.id!=mapId) return fail(error,"Replay map ID mismatch");
    const auto mapDigest=replayMapSha256(map);
    if(mapDigest.empty()||mapDigest!=h.map.sha256) return fail(error,"Replay map digest mismatch");
    auto cfg=resolveReplayConfig(map,h.config);
    const auto digest=replayConfigSha256(cfg);
    if(digest.empty()||digest!=h.configSha256) return fail(error,"Replay config digest mismatch");
    out=std::move(cfg); return true;
}

bool verifyReplayInitial(const ReplayHeaderV1& h,const WorldStateV3& s,std::string& error) {
    using namespace replay_session_detail;
    error.clear();
    if(s.tick!=0||s.seed!=h.seed||s.result!=MatchResult::Running||!sameState(s,h.initialStateSha256))
        return fail(error,"Replay tick-zero state mismatch");
    return true;
}

bool verifyReplayStep(const ReplayHeaderV1& h,const ReplayTickV1& t,const StepResultV3& step,
                      std::string& error) {
    using namespace replay_session_detail;
    error.clear();
    if(!validateReplayTick(t,step.state.tick,error)) return false;
    if(step.status!=StepStatus::Advanced||step.state.seed!=h.seed||t.tick>h.result.ticks)
        return fail(error,"Replay step status, seed or tick mismatch");
    const auto expectedEvents=replayEventsSha256(t.events);
    if(expectedEvents.empty()||expectedEvents!=replayEventsSha256(step.events))
        return fail(error,"Replay events mismatch");
    if(!sameState(step.state,t.stateSha256)) return fail(error,"Replay state digest mismatch");
    if(t.tick<h.result.ticks) {
        if(step.state.result!=MatchResult::Running) return fail(error,"Replay ended before last recorded tick");
    } else if(!terminal(step.state.result)||!resultMatches(h.result,step.state)) {
        return fail(error,"Replay terminal result mismatch");
    }
    return true;
}

bool verifyReplay(const ReplayV1& replay,const std::string& mapId,const MapConfig& map,std::string& error) {
    using namespace replay_session_detail;
    ArenaConfig config;
    if(!prepareReplay(replay.header,mapId,map,config,error)) return false;
    if(replay.ticks.size()!=replay.header.result.ticks) return fail(error,"Replay tick count mismatch");
    CoreArena arena;
    if(arena.reset(replay.header.seed,config)!=ResetStatus::Ready) {
        error="Replay reset failed: "+arena.lastError(); return false;
    }
    if(!verifyReplayInitial(replay.header,arena.state(),error)) return false;
    for(std::size_t i=0;i<replay.ticks.size();++i) {
        const auto& t=replay.ticks[i];
        if(!validateReplayTick(t,i+1,error)||!verifyReplayStep(replay.header,t,arena.step(t.actions),error)) {
            error="Tick "+std::to_string(i+1)+": "+error; return false;
        }
    }
    return true;
}

void ReplayRecorder::cancel() {
    replay_=ReplayV1{};
    active_=false; completed_=false;
}

bool ReplayRecorder::begin(const std::string& mapId,const MapConfig& originalMap,
                           const ArenaConfig& config,const std::array<ReplayControllerV1,2>& controllers,
                           const WorldStateV3& initial,std::string& error) {
    using namespace replay_session_detail;
    cancel(); error.clear();
    ReplayHeaderV1 header;
    if(!captureReplayConfig(originalMap,config,header.config))
        return fail(error,"Replay recording map geometry does not match reference");
    header.map={mapId,replayMapSha256(originalMap)};
    header.seed=initial.seed;
    header.controllers=controllers;
    header.configSha256=replayConfigSha256(config);
    header.initialStateSha256=replayStateSha256(initial);
    // Validate metadata before recording. Use a temporary terminal summary
    // only to exercise the shared header validator; it is never published.
    header.result={1,MatchResult::Draw,{{initial.robots[0].hp,initial.robots[1].hp}},
                   {{initial.robots[0].maxHp,initial.robots[1].maxHp}}};
    if(!validateReplayHeader(header,error)) return false;
    // Validate the exact reset state once, only for enabled recordings.
    CoreArena expected;
    if(expected.reset(header.seed,config)!=ResetStatus::Ready) {
        error="Replay recording reset failed: "+expected.lastError(); return false;
    }
    if(!verifyReplayInitial(header,initial,error)||!sameState(expected.state(),header.initialStateSha256))
        return fail(error,"Replay recording initial state does not match configuration");
    header.result={};
    replay_.header=std::move(header);
    active_=true; return true;
}

bool ReplayRecorder::append(const ActionsV2& actions,const StepResultV3& step,std::string& error) {
    using namespace replay_session_detail;
    error.clear();
    if(!active_) {
        // Duplicate or extra appends must not publish a supposedly valid match.
        cancel(); return fail(error,"Replay recorder is not active");
    }
    ReplayTickV1 t;
    t.tick=step.state.tick; t.actions=actions;
    if(step.status!=StepStatus::Advanced||step.state.seed!=replay_.header.seed
        ||step.state.tick>replay_.header.config.maxTicks
        ||step.events.size()>replayMaxEventsPerTick
        ||(step.state.result!=MatchResult::Running&&!terminal(step.state.result))) {
        cancel(); return fail(error,"Replay recording received an invalid committed step");
    }
    t.events=step.events; t.stateSha256=replayStateSha256(step.state);
    if(!validateReplayTick(t,replay_.ticks.size()+1,error)) { cancel(); return false; }
    replay_.ticks.push_back(std::move(t));
    if(terminal(step.state.result)) {
        replay_.header.result=resultFrom(step.state);
        if(!validateReplayHeader(replay_.header,error)) { cancel(); return false; }
        active_=false; completed_=true;
    }
    return true;
}

bool ReplayRecorder::takeCompleted(ReplayV1& out) {
    if(!completed_) return false;
    out=std::move(replay_);
    cancel(); return true;
}
} // namespace rloop
