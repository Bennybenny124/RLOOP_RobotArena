#pragma once
#include "CoreController.h"

namespace rloop {
// Stateful hit-and-run teacher. Keep the controller alive across ticks.
// A new episode resets the per-slot recovery phase; explicit reset is also available.
class ScoutTeacherController final : public Controller {
public:
    explicit ScoutTeacherController(const ArenaConfig& config) : config_(config) {}
    ActionV2 action(const WorldStateV3& state,std::size_t player) override;
    void reset() noexcept { phases_={}; }
private:
    struct Phase {
        bool recovering=false;
        bool seen=false;
        std::uint64_t seed=0, tick=0;
    };
    ArenaConfig config_;
    std::array<Phase,2> phases_{};
};
}
