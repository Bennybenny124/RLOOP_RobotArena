#pragma once
#include "CoreController.h"

namespace rloop {
// Deterministic, stateless Tank policy. Construct with the same config used
// to reset the arena. Each action is based only on the current snapshot.
class TankTeacherController final : public Controller {
public:
    explicit TankTeacherController(const ArenaConfig& config) : config_(config) {}
    ActionV2 action(const WorldStateV2& state, std::size_t player) override;
private:
    ArenaConfig config_;
};
}
