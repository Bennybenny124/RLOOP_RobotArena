#include "CoreReplaySession.h"
#include "CoreReplayHash.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <sstream>

using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)

int main() {
    const MapConfig original;
    ArenaConfig config;
    config.map.robots[0]={{-410,15},RobotType::Tank};
    config.map.robots[1]={{410,15},RobotType::Ranged};
    config.map.randomBoxCount=2;
    config.maxTicks=120;
    config.robotTypes[0].cooldownMs=701;
    config.robotTypes[2].attackDamage=9*hpScale;
    const auto seed=std::numeric_limits<std::uint64_t>::max();
    const std::array<ReplayControllerV1,2> controllers{{{"human","","P0"},{"ai","ranged_vs_tank_v3",""}}};
    CoreArena arena; ReplayRecorder recorder; std::string error;
    REQUIRE(arena.reset(seed,config)==ResetStatus::Ready);
    REQUIRE(recorder.begin("default",original,config,controllers,arena.state(),error));
    REQUIRE(recorder.active()&&!recorder.completed());
    ReplayV1 replay;
    REQUIRE(!recorder.takeCompleted(replay));
    while(!arena.isTerminal()) {
        const auto tick=arena.state().tick;
        const ActionsV2 actions{{{tick<50?7:1},{tick<50?15:1}}};
        REQUIRE(recorder.append(actions,arena.step(actions),error));
    }
    REQUIRE(!recorder.active()&&recorder.completed());
    REQUIRE(recorder.takeCompleted(replay)&&!recorder.completed());
    REQUIRE(replay.header.seed==seed&&replay.header.result.ticks==replay.ticks.size());
    REQUIRE(replay.header.result.result==arena.state().result);
    REQUIRE(verifyReplay(replay,"default",original,error));
    std::ostringstream out; REQUIRE(writeReplay(out,replay,error));
    std::istringstream in(out.str()); ReplayV1 decoded;
    REQUIRE(readReplay(in,decoded,error));
    REQUIRE(verifyReplay(decoded,"default",original,error));

    auto alteredMap=original; alteredMap.width+=100;
    REQUIRE(!verifyReplay(decoded,"default",alteredMap,error));
    REQUIRE(!verifyReplay(decoded,"other",original,error));
    auto reject=[&](ReplayV1 bad) { REQUIRE(!verifyReplay(bad,"default",original,error)&&!error.empty()); };
    auto bad=decoded; bad.header.config.robots[0].spawn.x+=1; reject(bad);
    bad=decoded; bad.header.seed-=1; reject(bad);
    bad=decoded; bad.header.initialStateSha256=std::string(64,'0'); reject(bad);
    bad=decoded; bad.ticks[0].actions[0].value=0; reject(bad);
    bad=decoded; bad.ticks[0].events.push_back(EventV2{}); reject(bad);
    bad=decoded; bad.ticks[0].stateSha256=std::string(64,'0'); reject(bad);
    bad=decoded; bad.ticks.pop_back(); reject(bad);
    bad=decoded; bad.ticks.push_back(bad.ticks.back()); reject(bad);
    bad=decoded; bad.header.result.finalHp[0]=bad.header.result.finalHp[0]==0?1:0; reject(bad);
    bad=decoded; bad.header.result.result=bad.header.result.result==MatchResult::Draw?MatchResult::Player0Win:MatchResult::Draw; reject(bad);
    bad=decoded; bad.ticks.pop_back(); --bad.header.result.ticks; reject(bad);

    REQUIRE(arena.reset(seed,config)==ResetStatus::Ready);
    REQUIRE(recorder.begin("default",original,config,controllers,arena.state(),error));
    const ActionsV2 idle{{{0},{0}}};
    const auto first=arena.step(idle);
    REQUIRE(recorder.append(idle,first,error));
    REQUIRE(!recorder.append(idle,first,error)&&!recorder.active()&&!recorder.completed());
    REQUIRE(!recorder.takeCompleted(replay));
    REQUIRE(!recorder.begin("default",original,config,controllers,arena.state(),error));
    REQUIRE(arena.reset(seed,config)==ResetStatus::Ready);
    REQUIRE(recorder.begin("default",original,config,controllers,arena.state(),error));
    recorder.cancel(); REQUIRE(!recorder.takeCompleted(replay));
    REQUIRE(recorder.begin("default",original,config,controllers,arena.state(),error));
    const ActionsV2 invalid{{{18},{0}}};
    REQUIRE(!recorder.append(invalid,arena.step(invalid),error)&&!recorder.active());
    std::cout<<"replay session passed\n";
}
