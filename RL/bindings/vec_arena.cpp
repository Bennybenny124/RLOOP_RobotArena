#include "vec_arena.h"
#include "CoreRangedTeacher.h"
#include "CoreScoutTeacher.h"
#include "CoreTankTeacher.h"
#include <algorithm>
#include <cstring>
#include <exception>

namespace rloop {

PartitionPool::PartitionPool(std::size_t parts) : parts_(std::max<std::size_t>(parts, 1)) {
    for (std::size_t part = 1; part < parts_; ++part) threads_.emplace_back([this, part] { worker(part); });
}

PartitionPool::~PartitionPool() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    for (auto& t : threads_) t.join();
}

void PartitionPool::worker(std::size_t part) {
    std::uint64_t seen = 0;
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || generation_ != seen; });
        if (stop_) return;
        seen = generation_;
        const auto* job = job_;
        lock.unlock();
        std::string error;
        try { (*job)(part, parts_); } catch (const std::exception& e) { error = e.what(); } catch (...) { error = "unknown error"; }
        lock.lock();
        if (!error.empty() && error_.empty()) error_ = error;
        if (--pending_ == 0) done_.notify_one();
    }
}

void PartitionPool::run(const std::function<void(std::size_t, std::size_t)>& fn) {
    std::string error;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        job_ = &fn;
        error_.clear();
        pending_ = parts_ - 1;
        ++generation_;
    }
    wake_.notify_all();
    try { fn(0, parts_); } catch (const std::exception& e) { error = e.what(); } catch (...) { error = "unknown error"; }
    {
        std::unique_lock<std::mutex> lock(mutex_);
        done_.wait(lock, [&] { return pending_ == 0; });
        if (error.empty()) error = error_;
        job_ = nullptr;
    }
    if (!error.empty()) throw std::runtime_error(error);
}

std::unique_ptr<Controller> makeTeacher(const ArenaConfig& config, std::size_t player) {
    if (player > 1) throw std::invalid_argument("player must be 0 or 1, got " + std::to_string(player));
    switch (config.map.robots[player].type) {
    case RobotType::Tank: return std::make_unique<TankTeacherController>(config);
    case RobotType::Scout: return std::make_unique<ScoutTeacherController>(config);
    case RobotType::Ranged: return std::make_unique<RangedTeacherController>(config);
    }
    throw std::invalid_argument("player " + std::to_string(player) + " has an unknown robot type");
}

VecArena::VecArena(std::size_t envCount, std::size_t numThreads) : buffers_(std::make_shared<VecBuffers>()), pool_(numThreads) {
    if (envCount == 0) throw std::invalid_argument("n_envs must be at least 1");
    if (numThreads == 0) throw std::invalid_argument("num_threads must be at least 1");
    envs_.resize(envCount);
    constexpr std::size_t probeSize = ObservationV1::probeCells, vecSize = ObservationV1::vecSize;
    buffers_->probe.assign(envCount * 2 * probeSize, 0);
    buffers_->vec.assign(envCount * 2 * vecSize, 0.0f);
    buffers_->done.assign(envCount, 0);
    buffers_->result.assign(envCount, static_cast<std::int32_t>(MatchResult::NotStarted));
    buffers_->status.assign(envCount, static_cast<std::int32_t>(StepStatus::NotInitialized));
    buffers_->ticks.assign(envCount, 0);
    buffers_->damageDealt.assign(envCount * 2, 0);
    buffers_->damageTaken.assign(envCount * 2, 0);
    buffers_->healed.assign(envCount * 2, 0);
    buffers_->attackCounts.assign(envCount * 2 * attackResultCount, 0);
}

void VecArena::fillObservation(std::size_t index, const WorldStateV3& state) {
    constexpr std::size_t probeSize = ObservationV1::probeCells, vecSize = ObservationV1::vecSize;
    static_assert(sizeof(bool) == 1, "probe copy assumes one byte per bool");
    ObservationV1 observation;
    for (std::size_t player = 0; player < 2; ++player) {
        // Cannot fail for a started state with valid player and role indices.
        if (!buildObservation(state, envs_[index].config, player, observation))
            throw std::logic_error("buildObservation failed for a started env");
        std::memcpy(&buffers_->probe[(index * 2 + player) * probeSize], observation.probe.data(), probeSize);
        std::memcpy(&buffers_->vec[(index * 2 + player) * vecSize], observation.vec.data(), vecSize * sizeof(float));
    }
}

void VecArena::resetEnvs(const std::vector<std::size_t>& indices, const std::vector<std::uint64_t>& seeds,
                         const std::vector<ArenaConfig>& configs, const std::vector<EnvControllers>& controllers) {
    if (seeds.size() != indices.size() || configs.size() != indices.size())
        throw std::invalid_argument("indices, seeds and configs must have the same length");
    if (!controllers.empty() && controllers.size() != indices.size())
        throw std::invalid_argument("controllers must be empty or have one entry per index");
    std::vector<bool> seen(envs_.size(), false);
    for (std::size_t k = 0; k < indices.size(); ++k) {
        if (indices[k] >= envs_.size())
            throw std::invalid_argument("env index " + std::to_string(indices[k]) + " is out of range for n_envs=" + std::to_string(envs_.size()));
        if (seen[indices[k]]) throw std::invalid_argument("env index " + std::to_string(indices[k]) + " is listed more than once");
        seen[indices[k]] = true;
    }
    std::vector<CoreArena> scratch(indices.size());
    for (std::size_t k = 0; k < indices.size(); ++k) {
        if (scratch[k].reset(seeds[k], configs[k]) != ResetStatus::Ready)
            throw std::invalid_argument("invalid config for env " + std::to_string(indices[k]) + ": " + scratch[k].lastError());
    }
    std::vector<std::array<std::unique_ptr<Controller>, 2>> slots(indices.size());
    for (std::size_t k = 0; k < controllers.size(); ++k)
        for (std::size_t p = 0; p < 2; ++p)
            if (controllers[k][p] == ControllerKind::Teacher) slots[k][p] = makeTeacher(configs[k], p);
            else if (controllers[k][p] != ControllerKind::External)
                throw std::invalid_argument("unknown controller kind for env " + std::to_string(indices[k]));
    // Nothing below can fail for a valid config, so the batch is applied as a whole.
    for (std::size_t k = 0; k < indices.size(); ++k) {
        const std::size_t index = indices[k];
        Env& env = envs_[index];
        env.recorder.reset(); // reset discards any untaken/incomplete recording
        env.arena = std::move(scratch[k]);
        env.config = configs[k];
        env.controllers = std::move(slots[k]);
        env.started = true;
        const WorldStateV3 state = env.arena.state();
        fillObservation(index, state);
        buffers_->done[index] = 0;
        buffers_->result[index] = static_cast<std::int32_t>(state.result);
        buffers_->status[index] = static_cast<std::int32_t>(StepStatus::Advanced);
        buffers_->ticks[index] = static_cast<std::int64_t>(state.tick);
        for (std::size_t p = 0; p < 2; ++p) {
            buffers_->damageDealt[index * 2 + p] = buffers_->damageTaken[index * 2 + p] = buffers_->healed[index * 2 + p] = 0;
            std::fill_n(&buffers_->attackCounts[(index * 2 + p) * attackResultCount], attackResultCount, 0);
        }
    }
}

void VecArena::beginReplay(std::size_t index,const std::string& mapId,const MapConfig& originalMap,
                           const std::array<ReplayControllerV1,2>& metadata) {
    if(index>=envs_.size()||!envs_[index].started) throw std::invalid_argument("Replay env not reset");
    auto& env=envs_[index];
    if(env.recorder) throw std::logic_error("Replay already configured for env");
    auto recorder=std::make_unique<ReplayRecorder>();
    std::string error;
    if(!recorder->begin(mapId,originalMap,env.config,metadata,env.arena.state(),error))
        throw std::runtime_error("Replay begin: "+error);
    env.recorder=std::move(recorder);
}

std::string VecArena::saveCompletedReplay(std::size_t index,const std::string& directory,
                                          ReplayFileSource source,const std::string& mapId,
                                          const MapConfig& originalMap) {
    if(index>=envs_.size()) throw std::invalid_argument("Replay env index out of range");
    auto& env=envs_[index];
    ReplayV1 replay;
    if(!env.recorder||!env.recorder->takeCompleted(replay)) return {};
    env.recorder.reset();
    std::filesystem::path path;
    std::string error;
    if(!saveReplayFile(std::filesystem::u8path(directory),source,replay,mapId,originalMap,path,error))
        throw std::runtime_error("Replay save: "+error);
    const auto utf8Path=path.u8string();
    return std::string(utf8Path.begin(),utf8Path.end());
}

void VecArena::stepEnv(std::size_t index, const std::int64_t* actions, int repeat) {
    Env& env = envs_[index];
    for (std::size_t p = 0; p < 2; ++p) {
        buffers_->damageDealt[index * 2 + p] = buffers_->damageTaken[index * 2 + p] = buffers_->healed[index * 2 + p] = 0;
        std::fill_n(&buffers_->attackCounts[(index * 2 + p) * attackResultCount], attackResultCount, 0);
    }
    ActionsV2 pair{{{static_cast<int>(actions[index * 2])}, {static_cast<int>(actions[index * 2 + 1])}}};
    const bool native = env.controllers[0] || env.controllers[1];
    StepResultV3 last;
    for (int tick = 0; tick < repeat; ++tick) {
        if (native && !env.arena.isTerminal()) {
            const WorldStateV3 snapshot = env.arena.state(); // the same snapshot for both players
            for (std::size_t p = 0; p < 2; ++p)
                if (env.controllers[p]) pair[p] = env.controllers[p]->action(snapshot, p);
        }
        last = env.arena.step(pair);
        if (last.status != StepStatus::Advanced) {
            if (env.recorder && env.recorder->active()) env.recorder->cancel();
            break; // Terminal on entry (actions were validated)
        }
        if (env.recorder && env.recorder->active()) {
            std::string error;
            if (!env.recorder->append(pair,last,error))
                throw std::runtime_error("Replay append: "+error);
        }
        for (const EventV2& e : last.events) {
            if (e.player > 1) continue;
            if (e.kind == EventKind::Attack) {
                const std::size_t code = static_cast<std::size_t>(e.resultCode);
                if (code < attackResultCount) ++buffers_->attackCounts[(index * 2 + e.player) * attackResultCount + code];
                buffers_->damageDealt[index * 2 + e.player] += e.actualDamage;
                buffers_->damageTaken[index * 2 + (1 - e.player)] += e.actualDamage;
            } else if (e.kind == EventKind::Healed) {
                buffers_->healed[index * 2 + e.player] += e.healed;
            }
        }
        if (last.state.result != MatchResult::Running) break;
    }
    buffers_->status[index] = static_cast<std::int32_t>(last.status);
    buffers_->result[index] = static_cast<std::int32_t>(last.state.result);
    buffers_->done[index] = last.state.result != MatchResult::Running ? 1 : 0;
    buffers_->ticks[index] = static_cast<std::int64_t>(last.state.tick);
    fillObservation(index, last.state);
}

void VecArena::step(const std::int64_t* actions, std::size_t actionCount, int repeat) {
    if (repeat < 1) throw std::invalid_argument("repeat must be at least 1");
    if (actionCount != envs_.size() * 2)
        throw std::invalid_argument("actions must contain " + std::to_string(envs_.size() * 2) + " values (n_envs x 2), got " + std::to_string(actionCount));
    // Validate everything before any env is stepped.
    for (std::size_t i = 0; i < actionCount; ++i)
        if (!envs_[i / 2].controllers[i % 2] && (actions[i] < 0 || actions[i] > 17))
            throw std::invalid_argument("invalid action " + std::to_string(actions[i]) + " for env " + std::to_string(i / 2) +
                                        " player " + std::to_string(i % 2) + " (must be 0-17)");
    for (std::size_t i = 0; i < envs_.size(); ++i)
        if (!envs_[i].started) throw std::logic_error("env " + std::to_string(i) + " has not been reset");
    const std::size_t n = envs_.size();
    pool_.run([&](std::size_t part, std::size_t parts) {
        const std::size_t begin = n * part / parts, end = n * (part + 1) / parts;
        for (std::size_t i = begin; i < end; ++i) stepEnv(i, actions, repeat);
    });
}

} // namespace rloop
