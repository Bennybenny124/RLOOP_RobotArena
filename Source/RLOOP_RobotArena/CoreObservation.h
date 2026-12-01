#pragma once
#include "CoreTypes.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace rloop {
// Observation v1: the only way to turn a world state into what an agent sees.
// Channel 0 = movable cover, channel 1 = fixed cover / outside the arena.
// probe index = channel*625 + row*25 + col (row = +Y, col = +X, world aligned).
struct ObservationV1 {
    static constexpr std::uint32_t schemaVersion = 1;
    static constexpr std::size_t probeChannels = 2;
    static constexpr std::size_t probeSide = 25;
    static constexpr std::size_t probeCells = probeChannels * probeSide * probeSide;
    static constexpr double probeSpacingCm = 50.0;
    static constexpr std::size_t vecSize = 16;
    std::array<bool, probeCells> probe{};
    std::array<float, vecSize> vec{};
};
static_assert(sizeof(bool) == 1, "probe must be one byte per cell for zero-copy numpy views");

struct ObservationSpecV1 {
    std::uint32_t schemaVersion = 0;
    std::size_t probeChannels = 0;
    std::size_t probeSide = 0;
    double probeSpacingCm = 0.0;
    std::size_t vecSize = 0;
    std::array<const char*, ObservationV1::vecSize> vecNames{};
    std::uint64_t fingerprint = 0; // FNV-1a 64 over a canonical description of the fields above
};
ObservationSpecV1 observationSpec() noexcept;

// Pure function of the snapshot and config. Returns false (and leaves `out`
// untouched) for a not-started state or an invalid player. A terminal state is
// valid: it is the final observation. Zero denominators yield 0.
bool buildObservation(const WorldStateV3& state, const ArenaConfig& config,
                      std::size_t player, ObservationV1& out) noexcept;
} // namespace rloop
