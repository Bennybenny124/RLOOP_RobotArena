#pragma once
#include "CoreController.h"
#include "CoreObservation.h"
#include <algorithm>
#include <vector>

namespace rloop {
// An observation-only decision maker (trained model, ONNX inference, test stub).
// It receives nothing but ObservationV1, so it cannot read what the agent cannot see.
class Policy {
public:
    virtual ~Policy() = default;
    virtual ActionV2 act(const ObservationV1& observation) = 0;
};

// Adapter from the Controller interface to a Policy. This is the only way a Policy
// obtains its observation: buildObservation on the snapshot given to action().
// stepControllers passes both players the same pre-step snapshot. If no observation
// can be built (not-started state, invalid player) it returns an invalid action
// (-1) without calling the policy, so CoreArena::step reports InvalidAction.
class PolicyController final : public Controller {
public:
    PolicyController(Policy& policy, const ArenaConfig& config) : policy_(policy), config_(config) {}
    ActionV2 action(const WorldStateV3& state, std::size_t player) override {
        if (!buildObservation(state, config_, player, observation_)) return ActionV2{-1};
        return policy_.act(observation_);
    }

private:
    Policy& policy_;
    ArenaConfig config_; // copy: the controller does not depend on the caller's config lifetime
    ObservationV1 observation_;
};

// Always returns the same action.
class ConstantPolicy final : public Policy {
public:
    explicit ConstantPolicy(ActionV2 action) : action_(action) {}
    ActionV2 act(const ObservationV1&) override { return action_; }

private:
    ActionV2 action_;
};

// Returns script[0], script[1], ... one per call; after the end it repeats the last
// action, and an empty script returns action 0 (stop, no attack).
class ScriptedPolicy final : public Policy {
public:
    explicit ScriptedPolicy(std::vector<ActionV2> script) : script_(std::move(script)) {}
    ActionV2 act(const ObservationV1&) override {
        if (script_.empty()) return ActionV2{0};
        const ActionV2 result = script_[std::min(next_, script_.size() - 1)];
        ++next_;
        return result;
    }

private:
    std::vector<ActionV2> script_;
    std::size_t next_ = 0;
};
} // namespace rloop
