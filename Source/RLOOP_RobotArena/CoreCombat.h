#pragma once
#include "CoreTypes.h"
namespace rloop {
struct AttackDecision {
    AttackResult code = AttackResult::None;
    bool fired = false;
    Hp damage = 0;
    Vec2 from;
    Vec2 to;
};
AttackDecision evaluateAttack(const RobotStateV3& shooter,const RobotTypeConfig& config,
                              const RobotStateV3& target,const std::vector<ObstacleStateV1>& obstacles,
                              bool requested) noexcept;
// Pure line-of-sight geometry shared by evaluateAttack and Observation v1.
// Closed segment/AABB intersection: tangency counts as cover. Range is not considered.
struct LineOfSight {
    bool blockedByFixed = false;
    double fixedEntry = 1.0;        // nearest fixed-cover entry parameter t in [0,1]; 1 when not blocked
    unsigned movableCrossed = 0;    // each movable cover counts once
};
LineOfSight computeLineOfSight(Vec2 from,Vec2 to,const std::vector<ObstacleStateV1>& obstacles) noexcept;
// 0 if blocked by fixed cover, else 0.25^n for n movable covers. Observation-side
// approximation: actual damage keeps the integer micro-HP division in evaluateAttack.
double damageMultiplier(const LineOfSight& los) noexcept;
MatchResult resolveMatch(const std::array<RobotStateV3,2>& robots,bool timeout) noexcept;
}
