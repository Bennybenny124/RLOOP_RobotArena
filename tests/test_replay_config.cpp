#include "CoreReplay.h"
#include "CoreArena.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace rloop;
#define REQUIRE(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)

int main() {
    const MapConfig original;
    ArenaConfig actual;
    actual.map = original;
    actual.map.robots[0] = {{-410, 15}, RobotType::Tank};
    actual.map.robots[1] = {{410, 15}, RobotType::Ranged};
    actual.map.randomBoxCount = 2;
    actual.tickRateHz = 30;
    actual.maxTicks = 37;
    actual.pushSpeedMultiplier = 0.75;
    actual.boxSpeedCap = 100;
    actual.outOfCombatDelayMs = 1500;
    for (auto& type : actual.robotTypes) {
        type.maxHp -= hpScale;
        type.attackDamage -= hpScale;
        type.cooldownMs += 1;
        type.attackRange += 5;
        type.moveSpeed += 3;
        type.regenPerSecond += hpScale;
        type.halfExtent -= 1;
    }
    ReplayConfigV1 recorded;
    REQUIRE(captureReplayConfig(original, actual, recorded));
    const auto rebuilt = resolveReplayConfig(original, recorded);
    REQUIRE(replaySameAuthoredGeometry(original, rebuilt.map));
    REQUIRE(rebuilt.tickRateHz == actual.tickRateHz && rebuilt.maxTicks == actual.maxTicks);
    REQUIRE(rebuilt.pushSpeedMultiplier == actual.pushSpeedMultiplier);
    REQUIRE(rebuilt.boxSpeedCap == actual.boxSpeedCap && rebuilt.outOfCombatDelayMs == actual.outOfCombatDelayMs);
    REQUIRE(rebuilt.map.randomBoxCount == 2 && original.randomBoxCount == 3);
    for (std::size_t p = 0; p < 2; ++p) {
        REQUIRE(rebuilt.map.robots[p].type == actual.map.robots[p].type);
        REQUIRE(rebuilt.map.robots[p].spawn.x == actual.map.robots[p].spawn.x);
        REQUIRE(rebuilt.map.robots[p].spawn.y == actual.map.robots[p].spawn.y);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& a = actual.robotTypes[i];
        const auto& b = rebuilt.robotTypes[i];
        REQUIRE(a.maxHp == b.maxHp && a.attackDamage == b.attackDamage && a.cooldownMs == b.cooldownMs);
        REQUIRE(a.attackRange == b.attackRange && a.moveSpeed == b.moveSpeed);
        REQUIRE(a.regenPerSecond == b.regenPerSecond && a.halfExtent == b.halfExtent);
    }
    const auto seed = std::numeric_limits<std::uint64_t>::max();
    CoreArena a, b;
    REQUIRE(a.reset(seed, actual) == ResetStatus::Ready);
    REQUIRE(b.reset(seed, rebuilt) == ResetStatus::Ready);
    const auto sa = a.state(), sb = b.state();
    REQUIRE(sa.seed == seed && sb.seed == seed && sa.tick == 0 && sb.tick == 0);
    REQUIRE(sa.obstacles.size() == sb.obstacles.size());
    for (std::size_t i = 0; i < sa.obstacles.size(); ++i) {
        const auto& x = sa.obstacles[i];
        const auto& y = sb.obstacles[i];
        REQUIRE(x.id == y.id && x.type == y.type);
        REQUIRE(x.center.x == y.center.x && x.center.y == y.center.y);
        REQUIRE(x.halfExtent.x == y.halfExtent.x && x.halfExtent.y == y.halfExtent.y);
    }
    for (std::size_t i = 0; i < 2; ++i) {
        REQUIRE(sa.robots[i].position.x == sb.robots[i].position.x);
        REQUIRE(sa.robots[i].position.y == sb.robots[i].position.y);
        REQUIRE(sa.robots[i].hp == sb.robots[i].hp);
    }
    ArenaConfig changed = actual;
    changed.maxTicks = 99;
    changed.map.width += 100;
    REQUIRE(!captureReplayConfig(original, changed, recorded));
    REQUIRE(recorded.maxTicks == actual.maxTicks);
    changed = actual;
    changed.map.obstacles.front().center.x += 1;
    REQUIRE(!captureReplayConfig(original, changed, recorded));
    changed = actual;
    std::swap(changed.map.obstacles[0], changed.map.obstacles[1]);
    REQUIRE(!captureReplayConfig(original, changed, recorded));
    ReplayHeaderV1 header;
    REQUIRE(replayVersionsSupported(header));
    ++header.coreVersion;
    REQUIRE(!replayVersionsSupported(header));
    header = {};
    ++header.actionVersion;
    REQUIRE(!replayVersionsSupported(header));
    header = {};
    ++header.formatVersion;
    REQUIRE(!replayVersionsSupported(header));
    header = {};
    ++header.eventVersion;
    REQUIRE(!replayVersionsSupported(header));
    header = {};
    ++header.stateVersion;
    REQUIRE(!replayVersionsSupported(header));
    std::cout << "replay config passed\n";
}
