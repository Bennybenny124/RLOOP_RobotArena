#include "CoreRangedTeacher.h"
#include "CoreTeacherNavigation.h"
#include "CoreCombat.h"
#include "CoreKinematics.h"
#include <cmath>

namespace rloop {
namespace {
// Escape movement has absolute priority. Fire is independent of movement:
// preserve the Ranged fire rule without steering toward a firing position.
ActionV2 emergencyRetreat(const WorldStateV3& state,std::size_t player,
                          const ArenaConfig& config) {
    auto action=teacherRetreat(state,player,config);
    auto shooter=state.robots[player];
    auto target=state.robots[1-player];
    const auto& type=config.robotTypes[static_cast<std::size_t>(shooter.type)];
    shooter.cooldownTicks=0; // Core gates the actual shot.
    auto canFire=[&](const std::vector<ObstacleStateV1>& obstacles) {
        const auto code=evaluateAttack(shooter,type,target,obstacles,true).code;
        return code==AttackResult::Hit || code==AttackResult::Reduced;
    };
    if(canFire(state.obstacles)) return ActionV2{action.value | 1};

    // As with normal pursuit/kiting, also request a shot if our chosen
    // movement opens one against a stationary opponent.
    DecodedActions actions{};
    decodeAction(action,actions[player]);
    auto obstacles=state.obstacles;
    const auto move=resolveMovement(config,state.robots,obstacles,actions);
    shooter.position=move.positions[player];
    target.position=move.positions[1-player];
    if(canFire(obstacles)) action.value |= 1;
    return action;
}
}

ActionV2 RangedTeacherController::action(const WorldStateV3& state,std::size_t player) {
    if(player>=state.robots.size() || state.result!=MatchResult::Running ||
       state.tickRateHz==0) return {};
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    if(self.type!=RobotType::Ranged || self.hp<=0 || enemy.hp<=0) return {};
    const auto& type=config_.robotTypes[static_cast<std::size_t>(RobotType::Ranged)];
    const double d=std::hypot(self.position.x-enemy.position.x,
                              self.position.y-enemy.position.y);
    const auto& enemyType=config_.robotTypes[static_cast<std::size_t>(enemy.type)];
    // Danger takes precedence even if we are also outside our own range.
    if(d<enemyType.attackRange) return emergencyRetreat(state,player,config_);
    if(d>=type.attackRange) return teacherApproach(state,player,config_);
    return teacherKite(state,player,config_);
}
}
