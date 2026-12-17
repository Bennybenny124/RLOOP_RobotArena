#pragma once

#include "CoreTypes.h"

namespace rloop {

// In-memory ReplayV1 contract. File encoding and digest computation are separate
// from these values; neither a default-constructed header nor a resolved config
// is proof that a replay file is valid.
struct ReplayConfigV1 {
    std::uint32_t tickRateHz = 0;
    std::uint64_t maxTicks = 0;
    std::array<RobotTypeConfig, 3> robotTypes{};
    double pushSpeedMultiplier = 0;
    double boxSpeedCap = 0;
    std::uint32_t outOfCombatDelayMs = 0;
    std::array<RobotConfig, 2> robots{}; // actual slot roles and spawns
    std::int32_t randomBoxCount = 0;
};

struct ReplayMapReferenceV1 {
    std::string id;
    std::string sha256; // immutable original Map Definition digest
};

struct ReplayControllerV1 {
    std::string kind;     // original controller, for presentation only
    std::string modelId;  // concrete published AI ID, empty if unavailable
    std::string identity; // optional original policy/checkpoint/run identity
};

struct ReplayResultV1 {
    std::uint64_t ticks = 0;
    MatchResult result = MatchResult::NotStarted;
    std::array<Hp, 2> finalHp{};
    std::array<Hp, 2> maxHp{};
};

struct ReplayHeaderV1 {
    static constexpr std::uint32_t schemaVersion = 1;
    // Independent of the Action/State/Event layout versions: changes to
    // simulation semantics can invalidate old replays without a layout change.
    static constexpr std::uint32_t coreCompatibilityVersion = 1;
    std::uint32_t formatVersion = schemaVersion;
    std::uint32_t coreVersion = coreCompatibilityVersion;
    std::uint32_t actionVersion = ActionV2::schemaVersion;
    std::uint32_t eventVersion = EventV2::schemaVersion;
    std::uint32_t stateVersion = WorldStateV3::schemaVersion;
    ReplayMapReferenceV1 map;
    std::uint64_t seed = 0;
    ReplayConfigV1 config;
    std::array<ReplayControllerV1, 2> controllers{};
    std::string configSha256;
    std::string initialStateSha256;
    ReplayResultV1 result;
};

struct ReplayTickV1 {
    std::uint64_t tick = 0; // post-step tick, starting at one
    ActionsV2 actions{};
    std::vector<EventV2> events;
    std::string stateSha256;
};

inline bool replayVersionsSupported(const ReplayHeaderV1& header) noexcept {
    return header.formatVersion == ReplayHeaderV1::schemaVersion
        && header.coreVersion == ReplayHeaderV1::coreCompatibilityVersion
        && header.actionVersion == ActionV2::schemaVersion
        && header.eventVersion == EventV2::schemaVersion
        && header.stateVersion == WorldStateV3::schemaVersion;
}

// Compare the part of MapConfig that cannot be overridden per episode.
// Order matters: Core uses the authored obstacle order. Actual role, spawn
// and randomBoxCount are explicit episode values, not geometry overrides.
inline bool replaySameAuthoredGeometry(const MapConfig& a, const MapConfig& b) noexcept {
    if (a.width != b.width || a.height != b.height
        || a.obstacles.size() != b.obstacles.size()) return false;
    for (std::size_t i = 0; i < a.obstacles.size(); ++i) {
        const auto& x = a.obstacles[i];
        const auto& y = b.obstacles[i];
        if (x.id != y.id || x.type != y.type
            || x.center.x != y.center.x || x.center.y != y.center.y
            || x.halfExtent.x != y.halfExtent.x || x.halfExtent.y != y.halfExtent.y)
            return false;
    }
    return true;
}

// Capture the actual reset configuration, not the sampler settings. Reject
// changed authored geometry; it requires its own immutable map reference.
// On failure leave out unchanged. Core reset remains the config validator.
inline bool captureReplayConfig(const MapConfig& originalMap,
                                const ArenaConfig& resolved,
                                ReplayConfigV1& out) noexcept {
    if (!replaySameAuthoredGeometry(originalMap, resolved.map)) return false;
    out.tickRateHz = resolved.tickRateHz;
    out.maxTicks = resolved.maxTicks;
    out.robotTypes = resolved.robotTypes;
    out.pushSpeedMultiplier = resolved.pushSpeedMultiplier;
    out.boxSpeedCap = resolved.boxSpeedCap;
    out.outOfCombatDelayMs = resolved.outOfCombatDelayMs;
    out.robots = resolved.map.robots;
    out.randomBoxCount = resolved.map.randomBoxCount;
    return true;
}

// Caller must first resolve and verify the immutable map ID/hash. After this
// reconstruction, verify the full config digest and use CoreArena::reset.
// This helper deliberately performs neither I/O nor simulation.
inline ArenaConfig resolveReplayConfig(const MapConfig& verifiedMap,
                                       const ReplayConfigV1& recorded) {
    ArenaConfig out;
    out.map = verifiedMap;
    out.map.robots = recorded.robots;
    out.map.randomBoxCount = recorded.randomBoxCount;
    out.tickRateHz = recorded.tickRateHz;
    out.maxTicks = recorded.maxTicks;
    out.robotTypes = recorded.robotTypes;
    out.pushSpeedMultiplier = recorded.pushSpeedMultiplier;
    out.boxSpeedCap = recorded.boxSpeedCap;
    out.outOfCombatDelayMs = recorded.outOfCombatDelayMs;
    return out;
}

} // namespace rloop
