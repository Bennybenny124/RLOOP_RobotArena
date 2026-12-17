#pragma once

#include "CoreReplayCodec.h"
#include "CoreArena.h"

namespace rloop {

// Prepare a replay using the caller's immutable map resolution. Neither
// helper creates controllers nor changes the active arena.
bool prepareReplay(const ReplayHeaderV1& header, const std::string& mapId,
                   const MapConfig& map, ArenaConfig& out, std::string& error);
bool verifyReplayInitial(const ReplayHeaderV1& header, const WorldStateV3& state,
                         std::string& error);
bool verifyReplayStep(const ReplayHeaderV1& header, const ReplayTickV1& tick,
                      const StepResultV3& step, std::string& error);
// Headless convenience for full verification. UE may instead use the
// preparation and per-step helpers with its existing CoreArena.
bool verifyReplay(const ReplayV1& replay, const std::string& mapId,
                  const MapConfig& map, std::string& error);

class ReplayRecorder {
public:
    // Capture the actual reset snapshot; caller supplies the original map
    // reference and the exact resolved configuration. Starting again discards
    // any previous incomplete or untaken recording.
    bool begin(const std::string& mapId, const MapConfig& originalMap,
               const ArenaConfig& config, const std::array<ReplayControllerV1,2>& controllers,
               const WorldStateV3& initial, std::string& error);
    // Only invoke for actually committed steps, with the submitted action pair.
    // Any rejected append invalidates the entire recording. A terminal append
    // completes it; a completed recording must be taken before reuse.
    bool append(const ActionsV2& actions, const StepResultV3& step, std::string& error);
    bool active() const noexcept { return active_; }
    bool completed() const noexcept { return completed_; }
    bool takeCompleted(ReplayV1& out);
    void cancel();

private:
    ReplayV1 replay_;
    bool active_=false;
    bool completed_=false;
};

} // namespace rloop
