#include "CoreObservation.h"
#include "CoreCombat.h"
#include <algorithm>
#include <cmath>

namespace rloop {
namespace {
// Names carry an "obs" prefix: UE unity builds merge anonymous namespaces of different .cpp files.
constexpr std::array<const char*, ObservationV1::vecSize> obsVecNames{{
    "self_hp", "self_cooldown", "self_recovery_wait", "self_vx", "self_vy",
    "opp_hp", "opp_cooldown", "opp_recovery_wait", "opp_vx", "opp_vy",
    "rel_x", "rel_y", "dist_over_own_range", "dist_over_opp_range",
    "los_multiplier", "time_remaining"}};

double obsRatio(double numerator, double denominator) noexcept {
    return denominator > 0.0 ? numerator / denominator : 0.0;
}
double obsSpeedRatio(double component, double speed) noexcept {
    return speed > 0.0 ? component / speed : 0.0;
}
std::uint64_t obsMsToTicks(std::uint64_t ms, std::uint32_t hz) noexcept {
    return (ms * hz + 999) / 1000; // ceil(ms * Hz / 1000)
}
std::uint64_t obsFnv(std::uint64_t h, const char* text) noexcept {
    for (; *text; ++text) { h ^= static_cast<unsigned char>(*text); h *= 1099511628211ull; }
    return h;
}
void obsRobotFields(const RobotStateV3& robot, const RobotTypeConfig& type, const ArenaConfig& config,
                    float* out) noexcept {
    const double cooldownLen = static_cast<double>(obsMsToTicks(type.cooldownMs, config.tickRateHz));
    const double quietLen = static_cast<double>(obsMsToTicks(config.outOfCombatDelayMs, config.tickRateHz));
    out[0] = static_cast<float>(obsRatio(static_cast<double>(robot.hp), static_cast<double>(robot.maxHp)));
    out[1] = static_cast<float>(obsRatio(static_cast<double>(robot.cooldownTicks), cooldownLen));
    out[2] = static_cast<float>(quietLen > 0.0
        ? std::max(0.0, 1.0 - static_cast<double>(robot.quietTicks) / quietLen) : 0.0);
    out[3] = static_cast<float>(obsSpeedRatio(robot.velocity.x, type.moveSpeed));
    out[4] = static_cast<float>(obsSpeedRatio(robot.velocity.y, type.moveSpeed));
}
// Sampling point of column/row index (0..24) for a robot coordinate.
double obsSample(double center, int index) noexcept {
    return center + ObservationV1::probeSpacingCm * static_cast<double>(index - 12);
}
// Inclusive [first,last] sample index range that may touch [lo,hi]; one cell of
// margin on each side, the exact predicate is applied per cell afterwards.
bool obsIndexRange(double center, double lo, double hi, int& first, int& last) noexcept {
    const double a = std::floor((lo - center) / ObservationV1::probeSpacingCm) + 12.0 - 1.0;
    const double b = std::ceil((hi - center) / ObservationV1::probeSpacingCm) + 12.0 + 1.0;
    first = static_cast<int>(std::max(0.0, std::min(24.0, a)));
    last = static_cast<int>(std::max(0.0, std::min(24.0, b)));
    return b >= 0.0 && a <= 24.0;
}
} // namespace

ObservationSpecV1 observationSpec() noexcept {
    ObservationSpecV1 spec;
    spec.schemaVersion = ObservationV1::schemaVersion;
    spec.probeChannels = ObservationV1::probeChannels;
    spec.probeSide = ObservationV1::probeSide;
    spec.probeSpacingCm = ObservationV1::probeSpacingCm;
    spec.vecSize = ObservationV1::vecSize;
    spec.vecNames = obsVecNames;
    std::uint64_t h = 14695981039346656037ull;
    h = obsFnv(h, "RLOOP-ObservationV1;schema=1;probe=2x25x25;spacing=50;vec=16;");
    for (const char* name : obsVecNames) { h = obsFnv(h, name); h = obsFnv(h, ","); }
    spec.fingerprint = h;
    return spec;
}

bool buildObservation(const WorldStateV3& state, const ArenaConfig& config,
                      std::size_t player, ObservationV1& out) noexcept {
    if (state.result == MatchResult::NotStarted || player > 1) return false;
    const RobotStateV3& self = state.robots[player];
    const RobotStateV3& opp = state.robots[1 - player];
    const std::size_t selfType = static_cast<std::size_t>(self.type);
    const std::size_t oppType = static_cast<std::size_t>(opp.type);
    if (selfType >= config.robotTypes.size() || oppType >= config.robotTypes.size()) return false;
    const RobotTypeConfig& selfConfig = config.robotTypes[selfType];
    const RobotTypeConfig& oppConfig = config.robotTypes[oppType];

    out.probe.fill(false);
    constexpr std::size_t side = ObservationV1::probeSide;
    constexpr std::size_t plane = side * side;
    const double halfWidth = state.width * 0.5, halfHeight = state.height * 0.5;
    for (std::size_t row = 0; row < side; ++row) {
        const double y = obsSample(self.position.y, static_cast<int>(row));
        for (std::size_t col = 0; col < side; ++col) {
            const double x = obsSample(self.position.x, static_cast<int>(col));
            if (std::abs(x) > halfWidth || std::abs(y) > halfHeight) out.probe[plane + row * side + col] = true;
        }
    }
    for (const ObstacleStateV1& box : state.obstacles) {
        const double x0 = box.center.x - box.halfExtent.x, x1 = box.center.x + box.halfExtent.x;
        const double y0 = box.center.y - box.halfExtent.y, y1 = box.center.y + box.halfExtent.y;
        int c0 = 0, c1 = 0, r0 = 0, r1 = 0;
        if (!obsIndexRange(self.position.x, x0, x1, c0, c1) || !obsIndexRange(self.position.y, y0, y1, r0, r1)) continue;
        const std::size_t channel = box.type == ObstacleType::Movable ? 0 : 1;
        for (int row = r0; row <= r1; ++row) {
            const double y = obsSample(self.position.y, row);
            if (y < y0 || y > y1) continue;
            for (int col = c0; col <= c1; ++col) {
                const double x = obsSample(self.position.x, col);
                if (x >= x0 && x <= x1) out.probe[channel * plane + static_cast<std::size_t>(row) * side + static_cast<std::size_t>(col)] = true;
            }
        }
    }

    obsRobotFields(self, selfConfig, config, &out.vec[0]);
    obsRobotFields(opp, oppConfig, config, &out.vec[5]);
    const double dx = opp.position.x - self.position.x, dy = opp.position.y - self.position.y;
    const double distance = std::hypot(dx, dy);
    out.vec[10] = static_cast<float>(obsRatio(dx, selfConfig.attackRange));
    out.vec[11] = static_cast<float>(obsRatio(dy, selfConfig.attackRange));
    out.vec[12] = static_cast<float>(obsRatio(distance, selfConfig.attackRange));
    out.vec[13] = static_cast<float>(obsRatio(distance, oppConfig.attackRange));
    out.vec[14] = static_cast<float>(damageMultiplier(computeLineOfSight(self.position, opp.position, state.obstacles)));
    const double maxTicks = static_cast<double>(config.maxTicks);
    out.vec[15] = static_cast<float>(obsRatio(std::max(0.0, maxTicks - static_cast<double>(state.tick)), maxTicks));
    return true;
}
} // namespace rloop
