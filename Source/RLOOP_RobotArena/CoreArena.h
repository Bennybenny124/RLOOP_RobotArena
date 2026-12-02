#pragma once

#include "CoreObservation.h"
#include "CoreRobot.h"

namespace rloop {

// Headless authoritative world. No Unreal types, callbacks or wall-clock time.
class CoreArena {
public:
    ResetStatus reset(std::uint64_t seed, const ArenaConfig& config);
    StepResultV3 step(const ActionsV2& actions);
    WorldStateV3 state() const;
    const std::string& lastError() const noexcept { return lastError_; }
    bool isTerminal() const noexcept;
    // Convenience for buildObservation(state(), config, player, out); false before reset or for an invalid player.
    bool observe(std::size_t player, ObservationV1& out) const { return buildObservation(state(), config_, player, out); }

private:
    ArenaConfig config_{};
    std::string lastError_;
    std::array<CoreRobot, 2> robots_{};
    std::vector<ObstacleStateV1> obstacles_;
    std::uint64_t seed_ = 0;
    std::uint64_t tick_ = 0;
    MatchResult result_ = MatchResult::NotStarted;
};

} // namespace rloop
