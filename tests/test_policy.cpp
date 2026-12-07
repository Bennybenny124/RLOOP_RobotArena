#include "CorePolicy.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <type_traits>
#include <vector>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)

// A policy sees ObservationV1 and nothing else.
static_assert(std::is_same<decltype(&Policy::act), ActionV2 (Policy::*)(const ObservationV1&)>::value,
              "Policy::act must take only the observation");

// Plays a script and records every observation it was given.
struct Recorder final : Policy {
    std::vector<ActionV2> script;
    std::vector<ObservationV1> seen;
    ActionV2 act(const ObservationV1& o) override {
        seen.push_back(o);
        return script.empty() ? ActionV2{0} : script[std::min(seen.size() - 1, script.size() - 1)];
    }
};
bool bitIdentical(const ObservationV1& a, const ObservationV1& b) {
    return a.probe == b.probe && std::memcmp(a.vec.data(), b.vec.data(), sizeof(float) * a.vec.size()) == 0;
}
ObstacleStateV1 box(std::uint32_t id, ObstacleType type, double x, double y, double hx, double hy) {
    ObstacleStateV1 o; o.id = id; o.type = type; o.center = {x, y}; o.halfExtent = {hx, hy}; return o;
}
ArenaConfig matchConfig(std::uint64_t maxTicks) {
    ArenaConfig c; c.map.randomBoxCount=0;
    c.map.robots = {{{{-390, 0}, RobotType::Tank}, {{390, 0}, RobotType::Ranged}}};
    c.map.obstacles = {box(1, ObstacleType::Fixed, -150, 180, 80, 50), box(2, ObstacleType::Movable, 150, -180, 60, 60),
                       box(3, ObstacleType::Movable, 0, 0, 40, 40)};
    c.maxTicks = maxTicks;
    return c;
}
std::vector<ActionV2> randomScript(std::uint64_t seed, std::size_t length) {
    std::vector<ActionV2> script;
    for (std::size_t i = 0; i < length; ++i) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        script.push_back(ActionV2{static_cast<int>((seed >> 33) % 18)});
    }
    return script;
}
std::uint64_t mix(std::uint64_t h, double value) {
    std::uint64_t bits; std::memcpy(&bits, &value, sizeof bits);
    return (h ^ bits) * 1099511628211ull;
}
std::uint64_t hashState(const WorldStateV3& s) {
    std::uint64_t h = 14695981039346656037ull;
    h = mix(h, static_cast<double>(s.tick)); h = mix(h, static_cast<double>(static_cast<int>(s.result)));
    for (const auto& r : s.robots) {
        h = mix(h, r.position.x); h = mix(h, r.position.y); h = mix(h, r.velocity.x); h = mix(h, r.velocity.y);
        h = mix(h, static_cast<double>(r.hp)); h = mix(h, static_cast<double>(r.cooldownTicks)); h = mix(h, static_cast<double>(r.quietTicks));
    }
    for (const auto& o : s.obstacles) { h = mix(h, o.center.x); h = mix(h, o.center.y); }
    return h;
}
struct MatchRecord { std::vector<std::uint64_t> hashes; MatchResult result; std::uint64_t tick; };
MatchRecord playMatch(const ArenaConfig& c) {
    CoreArena arena; REQUIRE(arena.reset(5, c) == ResetStatus::Ready);
    ScriptedPolicy p0(randomScript(11, 400)), p1(randomScript(22, 400));
    PolicyController c0(p0, c), c1(p1, c);
    MatchRecord record;
    while (!arena.isTerminal()) {
        const auto step = stepControllers(arena, c0, c1);
        REQUIRE(step.status == StepStatus::Advanced);
        record.hashes.push_back(hashState(step.state));
    }
    record.result = arena.state().result; record.tick = arena.state().tick;
    return record;
}

int main() {
    // Test policies.
    {
        ConstantPolicy constant(ActionV2{7}); ObservationV1 o;
        REQUIRE(constant.act(o).value == 7 && constant.act(o).value == 7);
        ScriptedPolicy scripted({ActionV2{1}, ActionV2{2}, ActionV2{3}});
        REQUIRE(scripted.act(o).value == 1 && scripted.act(o).value == 2 && scripted.act(o).value == 3);
        REQUIRE(scripted.act(o).value == 3 && scripted.act(o).value == 3);  // holds the last action
        ScriptedPolicy empty({});
        REQUIRE(empty.act(o).value == 0);
    }

    // The observation a policy sees is bit-identical to a direct buildObservation on the same
    // pre-step snapshot, for both players and many ticks; both players share that snapshot.
    {
        const ArenaConfig c = matchConfig(3600);
        CoreArena arena; REQUIRE(arena.reset(1, c) == ResetStatus::Ready);
        Recorder r0, r1; r0.script = randomScript(3, 60); r1.script = randomScript(4, 60);
        PolicyController c0(r0, c), c1(r1, c);
        bool postStepDiffers = false;
        for (int t = 0; t < 60; ++t) {
            const WorldStateV3 pre = arena.state();
            ObservationV1 direct0, direct1;
            REQUIRE(buildObservation(pre, c, 0, direct0) && buildObservation(pre, c, 1, direct1));
            REQUIRE(stepControllers(arena, c0, c1).status == StepStatus::Advanced);
            REQUIRE(r0.seen.size() == static_cast<std::size_t>(t + 1) && r1.seen.size() == static_cast<std::size_t>(t + 1));
            REQUIRE(bitIdentical(r0.seen.back(), direct0) && bitIdentical(r1.seen.back(), direct1));
            ObservationV1 post1;
            REQUIRE(arena.observe(1, post1));
            if (!bitIdentical(post1, direct1)) postStepDiffers = true;  // player 1 did not see the post-step world
        }
        REQUIRE(postStepDiffers);
    }

    // Two scripted PolicyControllers play a full match deterministically.
    {
        const ArenaConfig c = matchConfig(300);
        const MatchRecord a = playMatch(c), b = playMatch(c);
        REQUIRE(a.hashes.size() == 300 && a.tick == 300 && a.result != MatchResult::Running);
        REQUIRE(a.hashes == b.hashes && a.result == b.result && a.tick == b.tick);
    }

    // An out-of-range action from a policy is reported as InvalidAction and leaves the state unchanged.
    for (int bad : {18, -1, 1000}) {
        const ArenaConfig c = matchConfig(3600);
        CoreArena arena; REQUIRE(arena.reset(1, c) == ResetStatus::Ready);
        ConstantPolicy good(ActionV2{6}), invalid(ActionV2{bad});
        PolicyController c0(good, c), c1(invalid, c);
        const std::uint64_t before = hashState(arena.state());
        const auto step = stepControllers(arena, c0, c1);
        REQUIRE(step.status == StepStatus::InvalidAction && step.events.empty());
        REQUIRE(hashState(arena.state()) == before && arena.state().tick == 0);
    }

    // No observation can be built (not started): policy is not called and the action is invalid.
    {
        const ArenaConfig c = matchConfig(10);
        Recorder recorder; PolicyController controller(recorder, c);
        REQUIRE(controller.action(WorldStateV3{}, 0).value == -1 && recorder.seen.empty());
        CoreArena arena; REQUIRE(arena.reset(1, c) == ResetStatus::Ready);
        REQUIRE(controller.action(arena.state(), 2).value == -1 && recorder.seen.empty());
        REQUIRE(controller.action(arena.state(), 1).value == 0 && recorder.seen.size() == 1);
        CoreArena unreset; ConstantPolicy stay(ActionV2{0});
        PolicyController c0(stay, c), c1(stay, c);
        REQUIRE(stepControllers(unreset, c0, c1).status == StepStatus::NotInitialized);
    }
    std::cout << "policy passed\n";
    return 0;
}
