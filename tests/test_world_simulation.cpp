#include "CoreArena.h"
#include "CoreKinematics.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <utility>

using namespace rloop;

#define REQUIRE(expr) do { if (!(expr)) { std::cerr << __LINE__ << ": " << #expr << '\n'; std::exit(EXIT_FAILURE); } } while (false)

bool equal(Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; }

bool equal(const WorldStateV3& a, const WorldStateV3& b) {
    if (a.seed != b.seed || a.tick != b.tick || a.tickRateHz != b.tickRateHz ||
        a.maxTicks != b.maxTicks || a.width != b.width || a.height != b.height ||
        a.result != b.result || a.obstacles.size() != b.obstacles.size()) return false;
    for (std::size_t i = 0; i < 2; ++i)
        if (!equal(a.robots[i].position, b.robots[i].position) || a.robots[i].hp!=b.robots[i].hp ||
            a.robots[i].maxHp!=b.robots[i].maxHp || a.robots[i].type!=b.robots[i].type ||
            a.robots[i].cooldownTicks!=b.robots[i].cooldownTicks || a.robots[i].quietTicks!=b.robots[i].quietTicks ||
            a.robots[i].halfExtent!=b.robots[i].halfExtent || a.robots[i].regenRemainder!=b.robots[i].regenRemainder) return false;
    for (std::size_t i = 0; i < a.obstacles.size(); ++i) {
        const auto& x = a.obstacles[i]; const auto& y = b.obstacles[i];
        if (x.id != y.id || x.type != y.type || !equal(x.center, y.center) ||
            !equal(x.halfExtent, y.halfExtent)) return false;
    }
    return true;
}

bool equal(const EventV2& a, const EventV2& b) {
    return a.kind == b.kind && a.player == b.player && equal(a.from, b.from) &&
           equal(a.to, b.to) && a.result == b.result && a.resultCode==b.resultCode &&
           a.actualDamage==b.actualDamage && a.healed==b.healed && a.obstacleId==b.obstacleId;
}

int main() {
    // Check all role defaults.
    const auto roles = defaultRobotTypes();
    const std::array<RobotTypeConfig, 3> expectedRoles{{
        {180*hpScale, 25*hpScale, 600, 300, 240, 10*hpScale, 25},
        {150*hpScale, 40*hpScale, 3000, 200, 360, 30*hpScale, 25},
        {120*hpScale, 10*hpScale, 320, 650, 200, 5*hpScale, 25}
    }};
    for (std::size_t i = 0; i < roles.size(); ++i) {
        const auto& a = roles[i];
        const auto& b = expectedRoles[i];
        REQUIRE(a.maxHp == b.maxHp && a.attackDamage == b.attackDamage &&
                a.cooldownMs == b.cooldownMs && a.attackRange == b.attackRange &&
                a.moveSpeed == b.moveSpeed && a.regenPerSecond == b.regenPerSecond &&
                a.halfExtent == b.halfExtent);
    }
    // Verify the shared default layout independently of the open-arena fixture.
    {
        CoreArena defaultArena;
        REQUIRE(defaultArena.reset(0, ArenaConfig{}) == ResetStatus::Ready);
        const auto state = defaultArena.state();
        REQUIRE(state.width == 1300 && state.height == 1100);
        REQUIRE(state.robots[0].type == RobotType::Ranged && equal(state.robots[0].position, {-400, 0}));
        REQUIRE(state.robots[1].type == RobotType::Scout && equal(state.robots[1].position, {400, 0}));
        const std::vector<ObstacleStateV1> expected{
            {1, ObstacleType::Fixed, {0, 400}, {450, 50}},
            {2, ObstacleType::Movable, {0, 200}, {40, 40}},
            {3, ObstacleType::Fixed, {0, -200}, {50, 250}},
            {4, ObstacleType::Movable, {-300, 0}, {40, 40}},
            {5, ObstacleType::Movable, {300, 0}, {40, 40}}
        };
        REQUIRE(state.obstacles.size() == expected.size() + 1);
        REQUIRE(state.obstacles.back().type == ObstacleType::Movable);
        REQUIRE(equal(state.obstacles.back().halfExtent, {40, 40}));
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const auto& a = state.obstacles[i];
            const auto& b = expected[i];
            REQUIRE(a.id == b.id && a.type == b.type && equal(a.center, b.center) && equal(a.halfExtent, b.halfExtent));
        }
    }
    // Random layouts are additive, seeded, collision-free, and transactional.
    {
        ArenaConfig c;
        REQUIRE(c.map.randomBoxCount == 1);
        c.map.randomBoxCount = 8;
        CoreArena arena, replay;
        for (std::uint64_t seed = 0; seed < 20; ++seed) {
            REQUIRE(arena.reset(seed, c) == ResetStatus::Ready);
            REQUIRE(replay.reset(seed, c) == ResetStatus::Ready);
            const auto state = arena.state();
            REQUIRE(equal(state, replay.state()));
            REQUIRE(state.obstacles.size() == c.map.obstacles.size() + 8);
            for (std::size_t i = 0; i < state.obstacles.size(); ++i) {
                const auto& o = state.obstacles[i];
                if (i < c.map.obstacles.size()) {
                    const auto& authored = c.map.obstacles[i];
                    REQUIRE(o.id == authored.id && o.type == authored.type &&
                            equal(o.center, authored.center) && equal(o.halfExtent, authored.halfExtent));
                } else {
                    REQUIRE(o.type == ObstacleType::Movable && equal(o.halfExtent, {40, 40}));
                    REQUIRE(std::abs(o.center.x) + 40 <= state.width / 2);
                    REQUIRE(std::abs(o.center.y) + 40 <= state.height / 2);
                    for (const auto& robot : state.robots)
                        REQUIRE(!overlaps(o.center, o.halfExtent, robot.position,
                                          {robot.halfExtent, robot.halfExtent}));
                }
                for (std::size_t j = 0; j < i; ++j) {
                    REQUIRE(o.id != state.obstacles[j].id);
                    REQUIRE(!overlaps(o.center, o.halfExtent, state.obstacles[j].center,
                                      state.obstacles[j].halfExtent));
                }
            }
        }
        REQUIRE(c.map.obstacles.size() == 5);
        const auto previous = arena.state();
        REQUIRE(replay.reset(100, c) == ResetStatus::Ready);
        REQUIRE(!equal(previous.obstacles.back().center, replay.state().obstacles.back().center));
        auto invalid = c;
        invalid.map.randomBoxCount = 252;
        REQUIRE(arena.reset(1, invalid) == ResetStatus::InvalidConfig && equal(arena.state(), previous));
        invalid.map.randomBoxCount = -1;
        REQUIRE(arena.reset(1, invalid) == ResetStatus::InvalidConfig && equal(arena.state(), previous));
        invalid = c;
        invalid.map.width = 60;
        invalid.map.height = 200;
        invalid.map.obstacles.clear();
        invalid.map.robots[0].spawn = {0, -60};
        invalid.map.robots[1].spawn = {0, 60};
        REQUIRE(arena.reset(1, invalid) == ResetStatus::InvalidConfig && equal(arena.state(), previous));
        c.map.randomBoxCount = 0;
        REQUIRE(arena.reset(1, c) == ResetStatus::Ready && arena.state().obstacles.size() == 5);
    }
    ArenaConfig config;
    config.map.randomBoxCount = 0;
    config.map.obstacles.clear();
    config.map.robots = {{{{-390, 0}, RobotType::Tank}, {{390, 0}, RobotType::Tank}}};
    for (int i = 0; i < 18; ++i) {
        DecodedAction decoded;
        REQUIRE(decodeAction({i}, decoded));
        REQUIRE(decoded.attack == (i % 2 != 0));
        REQUIRE(std::abs(std::hypot(decoded.movement.x, decoded.movement.y) - (i < 2 ? 0 : 1)) < 1e-12);
        REQUIRE(encodeAction(static_cast<int>(std::round(decoded.movement.x)), static_cast<int>(std::round(decoded.movement.y)), decoded.attack).value == i);
    }
    DecodedAction ignored;
    REQUIRE(!decodeAction({18}, ignored) && !decodeAction({-1}, ignored));
    CoreArena a, b, swapped;
    REQUIRE(a.step({}).status == StepStatus::NotInitialized);
    REQUIRE(a.reset(42, config) == ResetStatus::Ready);
    REQUIRE(b.reset(42, config) == ResetStatus::Ready);
    auto reverseConfig = config;
    std::swap(reverseConfig.map.robots[0], reverseConfig.map.robots[1]);
    REQUIRE(swapped.reset(42, reverseConfig) == ResetStatus::Ready);
    const auto initial = a.state();
    auto missing = config; missing.robotTypes[1] = {};
    REQUIRE(a.reset(0, missing) == ResetStatus::InvalidConfig);
    REQUIRE(a.lastError().find("maxHp") != std::string::npos);
    REQUIRE(a.step({{{0},{18}}}).status == StepStatus::InvalidAction);
    REQUIRE(initial.tick == 0 && initial.seed == 42 && initial.result == MatchResult::Running);
    REQUIRE(initial.width == 1300 && initial.height == 1100 && initial.maxTicks == 3600);
    ActionsV2 invalid{{{6},{-1}}};
    REQUIRE(a.step(invalid).status == StepStatus::InvalidAction && equal(a.state(), initial));
    invalid[1] = {18};
    REQUIRE(a.step(invalid).status == StepStatus::InvalidAction && equal(a.state(), initial));
    auto bad = config; bad.tickRateHz = 0;
    REQUIRE(a.reset(99, bad) == ResetStatus::InvalidConfig && equal(a.state(), initial));
    for (std::uint64_t t = 0; t < config.maxTicks; ++t) {
        ActionsV2 actions{};
        if (t < 300) { actions = {{{14},{6}}}; }
        else if (t < 600) { actions = {{{2},{10}}}; }
        auto reverse = actions; std::swap(reverse[0], reverse[1]);
        const auto x = a.step(actions), y = b.step(actions), z = swapped.step(reverse);
        REQUIRE(x.status == StepStatus::Advanced && y.status == x.status && z.status == x.status);
        REQUIRE(equal(x.state, y.state) && x.events.size() == y.events.size());
        for (std::size_t i = 0; i < x.events.size(); ++i) REQUIRE(equal(x.events[i], y.events[i]));
        REQUIRE(x.state.tick == t + 1 && x.state.result == z.state.result);
        REQUIRE(equal(x.state.robots[0].position, z.state.robots[1].position));
        REQUIRE(equal(x.state.robots[1].position, z.state.robots[0].position));
        if (t == 0) {
            REQUIRE(equal(x.state.robots[0].position, {-394, 0}));
            REQUIRE(x.events.size() == 2 && x.events[0].kind == EventKind::Moved);
        }
        if (t == 299) REQUIRE(equal(x.state.robots[0].position, {-625, 0}));
        if (t == 599) REQUIRE(equal(x.state.robots[0].position, {-625, 525}));
        if (t == 600) REQUIRE(x.events.empty());
        if (t + 1 < config.maxTicks) REQUIRE(x.state.result == MatchResult::Running);
        else REQUIRE(x.events.size() == 1 && x.events[0].kind == EventKind::MatchEnded &&
                     x.events[0].result == MatchResult::Draw);
    }
    REQUIRE(a.isTerminal() && a.state().result == MatchResult::Draw);
    const auto terminal = a.state(); const auto after = a.step({});
    REQUIRE(after.status == StepStatus::Terminal && after.events.empty() && equal(after.state, terminal));
    REQUIRE(a.reset(42, config) == ResetStatus::Ready && equal(a.state(), initial));
    config.map.obstacles = {{7, ObstacleType::Fixed, {0, 0}, {50, 60}},
                        {8, ObstacleType::Movable, {200, 100}, {30, 40}}};
    REQUIRE(a.reset(42, config) == ResetStatus::Ready);
    const auto layout = a.state();
    REQUIRE(layout.obstacles.size() == 2 && layout.obstacles[0].id == 7);
    REQUIRE(equal(a.step({}).state.obstacles[1].center, {200, 100}));
    bad = config; bad.map.obstacles[1].id = 7;
    REQUIRE(a.reset(0, bad) == ResetStatus::InvalidConfig);
    bad = config; bad.map.obstacles[1].center = {650, 0};
    REQUIRE(a.reset(0, bad) == ResetStatus::InvalidConfig);
    REQUIRE(a.state().tick == 1);
    // Layouts and role settings are copied per simulation instance.
    ArenaConfig other;
    other.map.randomBoxCount=0;
    other.map.width=900; other.map.height=800;
    other.map.robots[0].spawn={-200,0}; other.map.robots[1].spawn={200,0};
    other.map.robots[0].type=RobotType::Ranged;
    other.map.obstacles={{9,ObstacleType::Movable,{0,0},{20,20}}};
    other.robotTypes[2].maxHp=77*hpScale;
    REQUIRE(b.reset(17,other)==ResetStatus::Ready);
    const auto bStart=b.state();
    REQUIRE(bStart.width==900 && bStart.height==800 && bStart.robots[0].hp==77*hpScale);
    REQUIRE(bStart.robots[0].type==RobotType::Ranged && bStart.obstacles.size()==1);
    other.map.obstacles.clear(); other.map.width=700; other.robotTypes[2].maxHp=50*hpScale;
    REQUIRE(equal(b.state(),bStart));
    REQUIRE(a.state().width==1300 && a.state().obstacles.size()==2);
    b.step({{{6},{0}}});
    REQUIRE(a.state().tick==1 && a.state().obstacles.size()==2);
    REQUIRE(b.reset(17,other)==ResetStatus::Ready && b.state().width==700 && b.state().obstacles.empty());
    REQUIRE(b.state().robots[0].hp==50*hpScale);
    std::cout << "World simulation: 3600-tick replay, symmetry, lifecycle and config checks passed\n";
}
