#include "CoreArena.h"
#include "CoreCombat.h"
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)

bool near(double a, double b, double tol = 1e-6) { return std::abs(a - b) <= tol; }
ObstacleStateV1 box(std::uint32_t id, ObstacleType type, double x, double y, double hx, double hy) {
    ObstacleStateV1 o; o.id = id; o.type = type; o.center = {x, y}; o.halfExtent = {hx, hy}; return o;
}
RobotStateV3 robot(RobotType type, double x, double y) {
    const auto cfg = defaultRobotTypes()[static_cast<std::size_t>(type)];
    RobotStateV3 r; r.position = {x, y}; r.type = type; r.hp = cfg.maxHp; r.maxHp = cfg.maxHp; r.halfExtent = cfg.halfExtent; return r;
}
WorldStateV3 baseState(RobotStateV3 a, RobotStateV3 b) {
    WorldStateV3 s; s.tick = 0; s.tickRateHz = 60; s.maxTicks = 3600; s.width = 1300; s.height = 1100;
    s.robots = {a, b}; s.result = MatchResult::Running; return s;
}
ObservationV1 observe(const WorldStateV3& s, std::size_t player) {
    ObservationV1 o; REQUIRE(buildObservation(s, ArenaConfig{}, player, o)); return o;
}

// Independent oracle for the vector (plain double math, no shared helpers).
std::array<double, 16> expectedVec(const WorldStateV3& s, const ArenaConfig& c, std::size_t p) {
    const RobotStateV3& a = s.robots[p]; const RobotStateV3& b = s.robots[1 - p];
    const RobotTypeConfig& ac = c.robotTypes[static_cast<std::size_t>(a.type)];
    const RobotTypeConfig& bc = c.robotTypes[static_cast<std::size_t>(b.type)];
    const double quietLen = std::ceil(c.outOfCombatDelayMs * c.tickRateHz / 1000.0);
    auto cd = [&](const RobotStateV3& r, const RobotTypeConfig& t) { return r.cooldownTicks / std::ceil(t.cooldownMs * c.tickRateHz / 1000.0); };
    auto rw = [&](const RobotStateV3& r) { return std::max(0.0, 1.0 - r.quietTicks / quietLen); };
    const double dx = b.position.x - a.position.x, dy = b.position.y - a.position.y, d = std::sqrt(dx * dx + dy * dy);
    return {double(a.hp) / a.maxHp, cd(a, ac), rw(a), a.velocity.x / ac.moveSpeed, a.velocity.y / ac.moveSpeed,
            double(b.hp) / b.maxHp, cd(b, bc), rw(b), b.velocity.x / bc.moveSpeed, b.velocity.y / bc.moveSpeed,
            dx / ac.attackRange, dy / ac.attackRange, d / ac.attackRange, d / bc.attackRange, 1.0,
            double(c.maxTicks - s.tick) / c.maxTicks};
}
// Independent oracle for the probe.
std::vector<bool> expectedProbe(const WorldStateV3& s, std::size_t p) {
    std::vector<bool> out(1250, false);
    const Vec2 c = s.robots[p].position;
    for (int j = -12; j <= 12; ++j) for (int i = -12; i <= 12; ++i) {
        const double x = c.x + 50.0 * i, y = c.y + 50.0 * j;
        const std::size_t cell = static_cast<std::size_t>((j + 12) * 25 + (i + 12));
        if (std::abs(x) > s.width / 2 || std::abs(y) > s.height / 2) out[625 + cell] = true;
        for (const auto& o : s.obstacles)
            if (x >= o.center.x - o.halfExtent.x && x <= o.center.x + o.halfExtent.x &&
                y >= o.center.y - o.halfExtent.y && y <= o.center.y + o.halfExtent.y)
                out[(o.type == ObstacleType::Movable ? 0 : 625) + cell] = true;
    }
    return out;
}
bool probeMatches(const ObservationV1& o, const std::vector<bool>& e) {
    for (std::size_t k = 0; k < 1250; ++k) if (o.probe[k] != e[k]) return false;
    return true;
}
bool sameObs(const ObservationV1& a, const ObservationV1& b) { return a.probe == b.probe && a.vec == b.vec; }

int main() {
    const ArenaConfig config;
    const RobotType types[3] = {RobotType::Tank, RobotType::Scout, RobotType::Ranged};

    // Spec: version, field names, stable fingerprint.
    const auto spec = observationSpec();
    REQUIRE(spec.schemaVersion == 1 && spec.probeChannels == 2 && spec.probeSide == 25 && spec.probeSpacingCm == 50.0 && spec.vecSize == 16);
    REQUIRE(std::string(spec.vecNames[0]) == "self_hp" && std::string(spec.vecNames[15]) == "time_remaining");
    REQUIRE(spec.fingerprint == observationSpec().fingerprint && spec.fingerprint == 0x99fe5f23592883b4ull);

    // Invalid inputs leave the output untouched.
    {
        ObservationV1 o; o.probe.fill(true); o.vec.fill(7.0f);
        WorldStateV3 s = baseState(robot(RobotType::Tank, 0, 0), robot(RobotType::Scout, 100, 0));
        REQUIRE(!buildObservation(s, config, 2, o));
        s.result = MatchResult::NotStarted;
        REQUIRE(!buildObservation(s, config, 0, o));
        REQUIRE(o.vec[0] == 7.0f && o.probe[0] && o.probe[1249]);
        CoreArena unreset; REQUIRE(!unreset.observe(0, o) && o.vec[5] == 7.0f);
    }

    // Literal values (Tank self, Scout opponent).
    {
        RobotStateV3 a = robot(RobotType::Tank, 0, 0), b = robot(RobotType::Scout, 150, 0);
        a.hp = 90 * hpScale; a.cooldownTicks = 18; a.quietTicks = 90; a.velocity = {120, -60};
        b.hp = 37500000; b.cooldownTicks = 90; b.quietTicks = 180; b.velocity = {-180, 0};
        WorldStateV3 s = baseState(a, b); s.tick = 900;
        const auto v = observe(s, 0).vec;
        const float want[16] = {0.5f, 0.5f, 0.5f, 0.5f, -0.25f, 0.25f, 0.5f, 0.0f, -0.5f, 0.0f,
                                0.5f, 0.0f, 0.5f, 0.75f, 1.0f, 0.75f};
        for (int k = 0; k < 16; ++k) REQUIRE(near(v[k], want[k]));
    }

    // Every field, all role pairs, both players, against the independent oracle; mirrored swap.
    for (RobotType ta : types) for (RobotType tb : types) for (std::size_t p = 0; p < 2; ++p) {
        RobotStateV3 a = robot(ta, -100.5, 20.25), b = robot(tb, 150.75, -80.0);
        a.hp = a.maxHp * 3 / 5; b.hp = b.maxHp / 3;
        a.cooldownTicks = 7; b.cooldownTicks = 11; a.quietTicks = 50; b.quietTicks = 400;
        a.velocity = {config.robotTypes[static_cast<std::size_t>(ta)].moveSpeed * 0.6, -25.0};
        b.velocity = {-12.0, config.robotTypes[static_cast<std::size_t>(tb)].moveSpeed * 0.9};
        WorldStateV3 s = baseState(a, b); s.tick = 1000;
        const auto got = observe(s, p).vec; const auto want = expectedVec(s, config, p);
        for (int k = 0; k < 16; ++k) REQUIRE(near(got[k], want[k], 1e-6));
        WorldStateV3 swapped = s; std::swap(swapped.robots[0], swapped.robots[1]);
        REQUIRE(sameObs(observe(s, p), observe(swapped, 1 - p)));
    }

    // los_multiplier agrees with evaluateAttack for the same geometry, for both players.
    {
        struct Case { std::vector<ObstacleStateV1> obstacles; double multiplier; AttackResult code; };
        const Case cases[] = {
            {{}, 1.0, AttackResult::Hit},
            {{box(1, ObstacleType::Movable, 100, 0, 10, 10)}, 0.25, AttackResult::Reduced},
            {{box(1, ObstacleType::Movable, 80, 0, 10, 10), box(2, ObstacleType::Movable, 120, 0, 10, 10)}, 0.0625, AttackResult::Reduced},
            {{box(1, ObstacleType::Fixed, 100, 0, 10, 10)}, 0.0, AttackResult::Blocked},
            {{box(1, ObstacleType::Movable, 60, 0, 10, 10), box(2, ObstacleType::Fixed, 140, 0, 10, 10)}, 0.0, AttackResult::Blocked},
            {{box(1, ObstacleType::Fixed, 100, 30, 10, 10)}, 1.0, AttackResult::Hit}};
        for (const Case& c : cases) {
            WorldStateV3 s = baseState(robot(RobotType::Tank, 0, 0), robot(RobotType::Scout, 200, 0)); s.obstacles = c.obstacles;
            const auto d = evaluateAttack(s.robots[0], config.robotTypes[0], s.robots[1], s.obstacles, true);
            REQUIRE(d.code == c.code);
            for (std::size_t p = 0; p < 2; ++p) REQUIRE(observe(s, p).vec[14] == static_cast<float>(c.multiplier));
        }
    }

    // Probe: alignment, boundary inclusion, channels, arena edge, against the oracle on varied layouts.
    {
        WorldStateV3 s = baseState(robot(RobotType::Tank, 13.5, -7.25), robot(RobotType::Scout, 300, 300));
        s.obstacles = {box(1, ObstacleType::Movable, 188.5, -7.25, 25, 25),  // x edges at samples i=3 and i=4
                       box(2, ObstacleType::Fixed, 13.5, 167.75, 25, 25)};   // y edges at samples j=3 and j=4
        const auto o = observe(s, 0);
        auto at = [&](int ch, int j, int i) { return o.probe[static_cast<std::size_t>(ch * 625 + (j + 12) * 25 + (i + 12))]; };
        REQUIRE(at(0, 0, 3) && at(0, 0, 4) && !at(0, 0, 2) && !at(0, 0, 5));  // boundary samples count, neighbours do not
        REQUIRE(!at(1, 0, 3) && !at(0, 3, 0) && at(1, 3, 0) && at(1, 4, 0) && !at(1, 2, 0) && !at(1, 5, 0));
        REQUIRE(!at(0, 0, 0) && !at(1, 0, 0));  // robots are not drawn
        WorldStateV3 edge = baseState(robot(RobotType::Tank, 550, 0), robot(RobotType::Scout, 0, 0));
        const auto e = observe(edge, 0);
        REQUIRE(!e.probe[625 + 12 * 25 + 14] && e.probe[625 + 12 * 25 + 15]);  // x=650 inside, x=700 outside
        REQUIRE(!e.probe[12 * 25 + 15]);  // outside cells are fixed channel only

        std::uint64_t seed = 12345;
        auto rnd = [&](int n) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return static_cast<int>((seed >> 33) % static_cast<std::uint64_t>(n)); };
        const Vec2 spots[3] = {{13.5, -7.25}, {-640.3, 520.1}, {0, 0}};
        for (int trial = 0; trial < 60; ++trial) {
            WorldStateV3 w = baseState(robot(RobotType::Ranged, spots[trial % 3].x + rnd(3) * 25, spots[trial % 3].y), robot(RobotType::Tank, 500, 400));
            for (int k = 0; k < 20; ++k)
                w.obstacles.push_back(box(static_cast<std::uint32_t>(k + 1), k % 2 ? ObstacleType::Fixed : ObstacleType::Movable,
                                          rnd(1300) - 650 + rnd(2) * 0.5, rnd(1100) - 550, 25.0 * (1 + rnd(4)), 25.0 * (1 + rnd(4))));
            for (std::size_t p = 0; p < 2; ++p) REQUIRE(probeMatches(observe(w, p), expectedProbe(w, p)));
        }
    }

    // Purity, determinism and terminal state through CoreArena (obstacles move between ticks).
    {
        ArenaConfig c; c.map.randomBoxCount=0; c.map.robots = {{{{-300, 0}, RobotType::Tank}, {{-100, 100}, RobotType::Scout}}};  // player 1 stays put while the box is pushed past
        c.map.obstacles = {box(1, ObstacleType::Movable, -225, 0, 50, 50), box(2, ObstacleType::Fixed, 0, -300, 80, 50)};
        c.maxTicks = 40;
        CoreArena arena; REQUIRE(arena.reset(1, c) == ResetStatus::Ready);
        std::vector<bool> previous; bool changed = false;
        while (!arena.isTerminal()) {
            const WorldStateV3 before = arena.state();
            ObservationV1 a, b;
            for (std::size_t p = 0; p < 2; ++p) {
                REQUIRE(arena.observe(p, a) && buildObservation(before, c, p, b) && sameObs(a, b));
                REQUIRE(probeMatches(a, expectedProbe(before, p)));
            }
            const WorldStateV3 after = arena.state();
            REQUIRE(before.tick == after.tick && before.obstacles.size() == after.obstacles.size());
            REQUIRE(before.obstacles[0].center.x == after.obstacles[0].center.x && before.robots[0].position.x == after.robots[0].position.x);
            std::vector<bool> now(a.probe.begin(), a.probe.end());
            if (!previous.empty() && now != previous) changed = true;
            previous = now;
            arena.step({{{6}, {0}}});  // action = move_id*2 + attack; 6 = east
        }
        REQUIRE(changed);  // the pushed box moved, and the probe reflected it
        ObservationV1 last; REQUIRE(arena.observe(0, last) && arena.observe(1, last));
        REQUIRE(last.vec[15] == 0.0f && std::isfinite(last.vec[0]));
    }

    // Velocity fields: free, blocked by wall, sliding, pushing a box; both player indices.
    for (std::size_t p = 0; p < 2; ++p) {
        struct Case { double x, y; int action; bool pushBox; double vx, vy; bool fixedWall=false; };
        const Case cases[] = {{-300, 0, 6, false, 1.0, 0.0}, {-625, 0, 14, false, 0.0, 0.0},
                              {-625, 0, 16, false, 0.0, 1.0}, {-300, 0, 6, true, 0.5, 0.0},
                              {-300, 0, 4, false, 0.0, 1.0, true}};  // free, blocked, outer/fixed sliding, pushing
        for (const Case& k : cases) {
            ArenaConfig c; c.map.randomBoxCount=0; c.map.obstacles.clear(); c.map.robots[p] = {{k.x, k.y}, RobotType::Tank}; c.map.robots[1 - p] = {{400, 400}, RobotType::Scout};
            if (k.pushBox) c.map.obstacles = {box(1, ObstacleType::Movable, k.x + 75, k.y, 50, 50)};
            if (k.fixedWall) c.map.obstacles = {box(1, ObstacleType::Fixed, k.x + 75, k.y, 50, 50)};
            CoreArena arena; REQUIRE(arena.reset(1, c) == ResetStatus::Ready);
            ActionsV2 act{}; act[p].value = k.action;
            REQUIRE(arena.step(act).status == StepStatus::Advanced);
            ObservationV1 o, other; REQUIRE(arena.observe(p, o) && arena.observe(1 - p, other));
            REQUIRE(near(o.vec[3], k.vx, 1e-5) && near(o.vec[4], k.vy, 1e-5));
            REQUIRE(near(other.vec[8], k.vx, 1e-5) && near(other.vec[9], k.vy, 1e-5));
        }
    }

    // Finite values and documented ranges over scripted games of all role pairs.
    for (RobotType ta : types) for (RobotType tb : types) {
        ArenaConfig c; c.map.randomBoxCount=0; c.map.robots = {{{{-390, 0}, ta}, {{390, 0}, tb}}};
        c.map.obstacles = {box(1, ObstacleType::Fixed, -150, 180, 80, 50), box(2, ObstacleType::Movable, 150, -180, 60, 60)};
        CoreArena arena; REQUIRE(arena.reset(7, c) == ResetStatus::Ready);
        std::uint64_t seed = 99;
        const double diag = std::hypot(c.map.width, c.map.height);
        for (int t = 0; t < 400 && !arena.isTerminal(); ++t) {
            seed = seed * 6364136223846793005ull + 1442695040888963407ull;
            arena.step({{{static_cast<int>((seed >> 33) % 18)}, {static_cast<int>((seed >> 41) % 18)}}});
            for (std::size_t p = 0; p < 2; ++p) {
                ObservationV1 o; REQUIRE(arena.observe(p, o));
                for (float f : o.vec) REQUIRE(std::isfinite(f));
                for (int k : {0, 1, 2, 5, 6, 7, 14, 15}) REQUIRE(o.vec[k] >= 0.0f && o.vec[k] <= 1.0f);
                for (int k : {3, 4, 8, 9}) REQUIRE(std::abs(o.vec[k]) <= 1.0f + 1e-5f);
                const auto& self = c.robotTypes[static_cast<std::size_t>(p == 0 ? ta : tb)];
                const auto& opp = c.robotTypes[static_cast<std::size_t>(p == 0 ? tb : ta)];
                REQUIRE(o.vec[12] <= diag / self.attackRange && o.vec[13] <= diag / opp.attackRange);
            }
        }
    }
    std::cout << "observation passed\n";
    return 0;
}
