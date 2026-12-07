#pragma once
#include <array>
#include <cstdint>

namespace rloop {
// HP is stored as integer millionths of one HP; bounded so ratio products
// fit in int64. Role values below are provisional, editable test fixtures.
using Hp = std::int64_t;
inline constexpr Hp hpScale = 1000000;
inline constexpr Hp maxHpUnits = 1000000000;
enum class RobotType : std::uint8_t { Tank, Scout, Ranged };
struct RobotTypeConfig {
    Hp maxHp = 0;
    Hp attackDamage = 0;
    std::uint32_t cooldownMs = 0;
    double attackRange = 0.0; // cm
    double moveSpeed = -1.0; // cm/s
    Hp regenPerSecond = -1;
    double halfExtent = 0.0; // square collision footprint, cm
};

// Single source for provisional archetype defaults; editor settings may override.
inline constexpr std::array<RobotTypeConfig,3> defaultRobotTypes() noexcept {
    return {{
        {180*hpScale, 25*hpScale, 600, 300, 240, 10*hpScale, 25},
        {150*hpScale, 40*hpScale, 3000, 200, 360, 30*hpScale, 25},
        {120*hpScale, 10*hpScale, 320, 650, 200, 5*hpScale, 25}
    }};
}
} // namespace rloop
