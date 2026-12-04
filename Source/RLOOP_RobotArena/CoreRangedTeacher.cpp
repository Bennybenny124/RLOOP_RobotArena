#include "CoreRangedTeacher.h"
#include "CoreTeacherNavigation.h"
#include <cmath>

namespace rloop {
ActionV2 RangedTeacherController::action(const WorldStateV3& state,std::size_t player) {
    if(player>=state.robots.size() || state.result!=MatchResult::Running ||
       state.tickRateHz==0) return {};
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    if(self.type!=RobotType::Ranged || self.hp<=0 || enemy.hp<=0) return {};
    const auto& type=config_.robotTypes[static_cast<std::size_t>(RobotType::Ranged)];
    const double d=std::hypot(self.position.x-enemy.position.x,
                              self.position.y-enemy.position.y);
    if(d>=type.attackRange) return teacherApproach(state,player,config_);
    return teacherKite(state,player,config_);
}
}
