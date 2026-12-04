#include "CoreScoutTeacher.h"
#include "CoreTeacherNavigation.h"
#include "CoreCombat.h"
#include "CoreKinematics.h"

namespace rloop {
namespace {
// The opponent's simultaneous action is unknown. Check every legal movement
// with the actual Core solver (attack intent has no effect on movement).
// Only request a shot if every post-movement outcome is a full hit.
bool guaranteedHit(const WorldStateV3& state,std::size_t player,
                   const ArenaConfig& config,ActionV2 movement) {
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    const auto& type=config.robotTypes[static_cast<std::size_t>(self.type)];
    auto ready=self;
    ready.cooldownTicks=0;
    if(evaluateAttack(ready,type,enemy,state.obstacles,true).code!=AttackResult::Hit)
        return false;
    DecodedActions actions{};
    decodeAction(movement,actions[player]);
    for(int move=0;move<9;++move) {
        decodeAction(ActionV2{move*2},actions[1-player]);
        auto obstacles=state.obstacles;
        const auto predicted=resolveMovement(config,state.robots,obstacles,actions);
        ready.position=predicted.positions[player];
        auto target=enemy;
        target.position=predicted.positions[1-player];
        if(evaluateAttack(ready,type,target,obstacles,true).code!=AttackResult::Hit)
            return false;
    }
    return true;
}
}

ActionV2 ScoutTeacherController::action(const WorldStateV3& state,std::size_t player) {
    if(player>=state.robots.size() || state.result!=MatchResult::Running ||
       state.tickRateHz==0) return {};
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    if(self.type!=RobotType::Scout || self.hp<=0 || enemy.hp<=0) return {};
    auto& phase=phases_[player];
    if(!phase.seen || state.seed!=phase.seed || state.tick<phase.tick || state.tick==0)
        phase={};
    phase.seen=true;
    phase.seed=state.seed;
    phase.tick=state.tick;
    // A positive cooldown confirms an actual shot; no speculative transition
    // on a mere attack request. Stay disengaged for the entire cooldown.
    if(self.cooldownTicks>0) phase.recovering=true;
    if(phase.recovering) {
        const bool ahead=self.hp*enemy.maxHp>enemy.hp*self.maxHp;
        const bool bothFull=self.hp==self.maxHp && enemy.hp==enemy.maxHp;
        if(self.cooldownTicks>0 || (!ahead && !bothFull))
            return teacherRetreat(state,player,config_,true);
        phase.recovering=false;
    }
    auto approach=teacherApproach(state,player,config_,true);
    approach.value &= ~1; // never inherit Tank's reduced/queued attacks
    if(guaranteedHit(state,player,config_,approach))
        return ActionV2{approach.value+1};
    // An approach move can spoil a safe shot; stop and shoot if that is safe.
    if(approach.value!=0 && guaranteedHit(state,player,config_,{}))
        return ActionV2{1};
    return approach;
}
}
