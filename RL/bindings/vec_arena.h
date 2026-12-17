#pragma once
// Batched headless matches for training. Pure C++17 (no Python, no pybind11), so it can be
// tested and sanitized without the Python module. Uses only the public Core API; every
// observation comes from buildObservation.
#include "CoreArena.h"
#include "CoreReplayFiles.h"
#include "CoreController.h"
#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace rloop {

// Persistent worker threads. run(fn) calls fn(part, parts) once per part and returns when
// all parts are done; part 0 runs on the calling thread. Parts are fixed by index, never
// by scheduling order.
class PartitionPool {
public:
    explicit PartitionPool(std::size_t parts);
    ~PartitionPool();
    PartitionPool(const PartitionPool&) = delete;
    PartitionPool& operator=(const PartitionPool&) = delete;
    std::size_t parts() const noexcept { return parts_; }
    void run(const std::function<void(std::size_t, std::size_t)>& fn);

private:
    void worker(std::size_t part);
    std::size_t parts_;
    std::vector<std::thread> threads_;
    std::mutex mutex_;
    std::condition_variable wake_, done_;
    const std::function<void(std::size_t, std::size_t)>* job_ = nullptr;
    std::uint64_t generation_ = 0;
    std::size_t pending_ = 0;
    bool stop_ = false;
    std::string error_;
};

constexpr std::size_t attackResultCount = 6; // AttackResult::None .. Hit

// Flat output buffers, owned by VecArena and overwritten by every reset/step call.
// Shapes (row-major): probe [N,2,2,25,25] bool, vec [N,2,16] float32, per-env scalars [N],
// per-player stats [N,2] and attack_counts [N,2,6].
struct VecBuffers {
    std::vector<std::uint8_t> probe;
    std::vector<float> vec;
    std::vector<std::uint8_t> done;
    std::vector<std::int32_t> result;   // MatchResult
    std::vector<std::int32_t> status;   // StepStatus of the last core step of the call
    std::vector<std::int64_t> ticks;    // absolute tick of the env after the call
    std::vector<std::int64_t> damageDealt, damageTaken, healed; // micro-HP, this call only
    std::vector<std::int64_t> attackCounts;                     // this call only
};

// Who chooses the actions of one player of an env.
// External: the `step` actions array. Teacher: the rule-based teacher of the player's role,
// asked every tick inside the native loop.
enum class ControllerKind : std::uint8_t { External, Teacher };
using EnvControllers = std::array<ControllerKind, 2>; // player 0, player 1

// The rule-based teacher (Tank, Scout or Ranged) of the role of `player` in `config`.
// Throws std::invalid_argument for a player other than 0 or 1 or an unknown role.
std::unique_ptr<Controller> makeTeacher(const ArenaConfig& config, std::size_t player);

class VecArena {
public:
    VecArena(std::size_t envCount, std::size_t numThreads);
    std::size_t envCount() const noexcept { return envs_.size(); }
    std::size_t numThreads() const noexcept { return pool_.parts(); }
    const VecBuffers& buffers() const noexcept { return *buffers_; }
    // Shared ownership lets zero-copy views outlive the VecArena object safely.
    std::shared_ptr<VecBuffers> sharedBuffers() const noexcept { return buffers_; }

    // Atomic: validates everything and resets every listed env on a scratch arena first;
    // on any error (std::invalid_argument naming the env) no env and no buffer changes.
    // Fills the observation/result/ticks buffers of the reset envs and zeroes their stats.
    // controllers: empty (every player External) or one entry per listed env. Controllers are
    // built from each env's config and replace the previous ones; they stay until the next reset.
    void resetEnvs(const std::vector<std::size_t>& indices, const std::vector<std::uint64_t>& seeds,
                   const std::vector<ArenaConfig>& configs, const std::vector<EnvControllers>& controllers = {});

    // Optional per-episode recording, started after reset and before any step.
    void beginReplay(std::size_t index, const std::string& mapId, const MapConfig& originalMap,
                     const std::array<ReplayControllerV1,2>& metadata);
    // Empty if no completed recording; throws on publication failure.
    std::string saveCompletedReplay(std::size_t index, const std::string& directory,
                                    ReplayFileSource source, const std::string& mapId,
                                    const MapConfig& originalMap);

    // actions: envCount*2 ints (env-major, player 0 then 1). Validates every action (0-17)
    // and that every env was reset before stepping any env (std::invalid_argument /
    // std::logic_error). Holds each action for up to `repeat` ticks, stopping early at a
    // terminal result; stepping an already terminal env changes nothing (status Terminal).
    // A Teacher player ignores its entry (not validated) and chooses a new action from the
    // pre-tick snapshot before every tick, like stepControllers.
    // No auto-reset. Observations are built once, after the last tick.
    void step(const std::int64_t* actions, std::size_t actionCount, int repeat);

private:
    struct Env {
        CoreArena arena;
        ArenaConfig config;
        std::array<std::unique_ptr<Controller>, 2> controllers; // null = External
        std::unique_ptr<ReplayRecorder> recorder; // allocated only for selected episodes
        bool started = false;
    };
    void stepEnv(std::size_t index, const std::int64_t* actions, int repeat);
    void fillObservation(std::size_t index, const WorldStateV3& state);
    std::vector<Env> envs_;
    std::shared_ptr<VecBuffers> buffers_;
    PartitionPool pool_;
};

} // namespace rloop
