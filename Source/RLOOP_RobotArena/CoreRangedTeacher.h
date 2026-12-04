#pragma once
#include "CoreController.h"

namespace rloop {
// Deterministic, stateless ranged policy; use the same config as CoreArena.
class RangedTeacherController final : public Controller {
public:
    explicit RangedTeacherController(const ArenaConfig& config) : config_(config) {}
    ActionV2 action(const WorldStateV3& state,std::size_t player) override;
private:
    ArenaConfig config_;
};
}
