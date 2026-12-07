#include "CoreArena.h"
#include "CoreKinematics.h"
#include "CoreCombat.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <random>

namespace rloop {
namespace {

bool finiteVec(Vec2 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y);
}

bool withinArena(Vec2 p, double halfWidth, double halfHeight) noexcept {
    return finiteVec(p) && std::abs(p.x) <= halfWidth && std::abs(p.y) <= halfHeight;
}

std::string configError(const ArenaConfig& config) {
    if (!std::isfinite(config.map.width) || config.map.width <= 0.0 ||
        !std::isfinite(config.map.height) || config.map.height <= 0.0 ||
        config.tickRateHz == 0 || config.tickRateHz > 1000 || config.maxTicks == 0) {
        return "arena dimensions/tickRateHz/maxTicks invalid";
    }
    for (std::size_t i = 0; i < config.robotTypes.size(); ++i) {
        const auto& t = config.robotTypes[i];
        const std::string prefix = "robotTypes[" + std::to_string(i) + "].";
        if (t.maxHp <= 0 || t.maxHp > maxHpUnits) return prefix + "maxHp invalid or missing";
        if (t.attackDamage <= 0 || t.attackDamage > maxHpUnits) return prefix + "attackDamage invalid or missing";
        if (t.cooldownMs == 0) return prefix + "cooldownMs invalid or missing";
        if (!std::isfinite(t.attackRange) || t.attackRange <= 0) return prefix + "attackRange invalid or missing";
        if (!std::isfinite(t.moveSpeed) || t.moveSpeed < 0 || t.moveSpeed > 1e7) return prefix + "moveSpeed invalid or missing";
        if (t.regenPerSecond < 0 || t.regenPerSecond > maxHpUnits) return prefix + "regenPerSecond invalid or missing";
        if (!std::isfinite(t.halfExtent) || t.halfExtent <= 0) return prefix + "halfExtent invalid or missing";
    }
    if (config.map.width > 1e7 || config.map.height > 1e7 || config.map.obstacles.size() > 256 ||
        !std::isfinite(config.pushSpeedMultiplier) || config.pushSpeedMultiplier <= 0 || config.pushSpeedMultiplier > 1 ||
        !std::isfinite(config.boxSpeedCap) || config.boxSpeedCap <= 0 || config.boxSpeedCap > 1e7)
        return "arena/pushSpeedMultiplier/boxSpeedCap/obstacle count invalid";
    if (config.map.randomBoxCount < 0 ||
        static_cast<std::size_t>(config.map.randomBoxCount) > 256 - config.map.obstacles.size())
        return "randomBoxCount invalid (at most 256 total obstacles)";
    const double hw = config.map.width / 2.0;
    const double hh = config.map.height / 2.0;
    for (const auto& robot : config.map.robots) {
        const auto index = static_cast<std::size_t>(robot.type);
        if (index >= config.robotTypes.size()) return "robot type invalid";
        const double h = config.robotTypes[index].halfExtent;
        if (h > hw || h > hh || !withinArena(robot.spawn, hw-h, hh-h)) return "robot spawn footprint outside arena";
    }
    for (std::size_t i = 0; i < config.map.obstacles.size(); ++i) {
        const auto& o = config.map.obstacles[i];
        if ((o.type != ObstacleType::Fixed && o.type != ObstacleType::Movable) ||
            !finiteVec(o.halfExtent) || o.halfExtent.x <= 0.0 || o.halfExtent.y <= 0.0 ||
            !withinArena(o.center, hw, hh) ||
            o.halfExtent.x > hw - std::abs(o.center.x) ||
            o.halfExtent.y > hh - std::abs(o.center.y)) {
            return "obstacle bounds/type invalid";
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (config.map.obstacles[j].id == o.id) return "duplicate obstacle ID";
            if (overlaps(o.center,o.halfExtent,config.map.obstacles[j].center,config.map.obstacles[j].halfExtent))
                return "overlapping obstacles";
        }
    }
    const auto& a=config.map.robots[0]; const auto& b=config.map.robots[1];
    const double ah=config.robotTypes[static_cast<std::size_t>(a.type)].halfExtent;
    const double bh=config.robotTypes[static_cast<std::size_t>(b.type)].halfExtent;
    if (overlaps(a.spawn,{ah,ah},b.spawn,{bh,bh})) return "overlapping robot spawns";
    for (const auto& robot:config.map.robots) {
        const double h=config.robotTypes[static_cast<std::size_t>(robot.type)].halfExtent;
        for (const auto& o:config.map.obstacles)
            if (overlaps(robot.spawn,{h,h},o.center,o.halfExtent)) return "robot spawn overlaps obstacle";
    }
    return {};
}

// Sample only after the authored layout and robot spawns have been validated.
bool appendRandomBoxes(std::uint64_t seed, const ArenaConfig& config,
                       std::vector<ObstacleStateV1>& obstacles) {
    if (config.map.randomBoxCount == 0) return true;
    constexpr double half = 40.0;
    constexpr int maxAttemptsPerBox = 4096;
    const double xLimit = config.map.width / 2.0 - half;
    const double yLimit = config.map.height / 2.0 - half;
    if (xLimit < 0 || yLimit < 0) return false;
    std::mt19937_64 rng(seed);
    // Explicit 53-bit conversion avoids implementation-specific distribution algorithms.
    const auto sample = [&](double limit) {
        return (2.0 * (static_cast<double>(rng() >> 11) * 0x1.0p-53) - 1.0) * limit;
    };
    std::uint32_t id = 1;
    for (int i = 0; i < config.map.randomBoxCount; ++i) {
        while (std::any_of(obstacles.begin(), obstacles.end(),
                           [&](const auto& o) { return o.id == id; })) ++id;
        bool placed = false;
        for (int attempt = 0; attempt < maxAttemptsPerBox; ++attempt) {
            const Vec2 center{sample(xLimit), sample(yLimit)};
            const Vec2 extent{half, half};
            if (std::any_of(obstacles.begin(), obstacles.end(), [&](const auto& o) {
                return overlaps(center, extent, o.center, o.halfExtent);
            })) continue;
            if (std::any_of(config.map.robots.begin(), config.map.robots.end(), [&](const auto& robot) {
                const double h = config.robotTypes[static_cast<std::size_t>(robot.type)].halfExtent;
                return overlaps(center, extent, robot.spawn, {h, h});
            })) continue;
            obstacles.push_back({id, ObstacleType::Movable, center, extent});
            placed = true;
            ++id;
            break;
        }
        if (!placed) return false;
    }
    return true;
}

} // namespace

ResetStatus CoreArena::reset(std::uint64_t seed, const ArenaConfig& config) {
    lastError_ = configError(config);
    if (!lastError_.empty()) return ResetStatus::InvalidConfig;
    auto obstacles = config.map.obstacles;
    if (!appendRandomBoxes(seed, config, obstacles)) {
        lastError_ = "randomBoxCount: could not place all random boxes without overlap";
        return ResetStatus::InvalidConfig;
    }
    config_ = config;
    obstacles_ = std::move(obstacles);
    seed_ = seed;
    tick_ = 0;
    result_ = MatchResult::Running;
    for (std::size_t i = 0; i < robots_.size(); ++i) robots_[i].reset(config_.map.robots[i], config_.robotTypes[static_cast<std::size_t>(config_.map.robots[i].type)]);
    return ResetStatus::Ready;
}

WorldStateV3 CoreArena::state() const {
    WorldStateV3 snapshot;
    if (result_ == MatchResult::NotStarted) return snapshot;
    snapshot.seed = seed_;
    snapshot.tick = tick_;
    snapshot.tickRateHz = config_.tickRateHz;
    snapshot.maxTicks = config_.maxTicks;
    snapshot.width = config_.map.width;
    snapshot.height = config_.map.height;
    snapshot.obstacles = obstacles_;
    snapshot.result = result_;
    for (std::size_t i = 0; i < robots_.size(); ++i) snapshot.robots[i] = robots_[i].state();
    return snapshot;
}

bool CoreArena::isTerminal() const noexcept {
    return result_ == MatchResult::Draw || result_ == MatchResult::Player0Win ||
           result_ == MatchResult::Player1Win;
}

StepResultV3 CoreArena::step(const ActionsV2& discrete) {
    if (result_ == MatchResult::NotStarted) return {StepStatus::NotInitialized, state(), {}};
    if (isTerminal()) return {StepStatus::Terminal, state(), {}};
    DecodedActions actions{};
    if (!decodeAction(discrete[0], actions[0]) || !decodeAction(discrete[1], actions[1]))
        return {StepStatus::InvalidAction, state(), {}};

    const std::array<RobotStateV3,2> previous{robots_[0].state(),robots_[1].state()};
    const std::array<Vec2,2> before{previous[0].position,previous[1].position};
    const auto beforeObstacles = obstacles_;
    const auto movement = resolveMovement(config_, previous, obstacles_, actions);
    const auto& next = movement.positions;
    for (std::size_t i = 0; i < robots_.size(); ++i) robots_[i].commitPosition(next[i], config_.tickRateHz);

    std::vector<EventV2> events;
    for (std::size_t i=0;i<robots_.size();++i) {
        if(before[i].x!=next[i].x || before[i].y!=next[i].y)
            events.push_back({EventKind::Moved,static_cast<std::uint32_t>(i),before[i],next[i]});
    }
    for(std::size_t i=0;i<obstacles_.size();++i) {
        const auto a=beforeObstacles[i].center,b=obstacles_[i].center;
        if(a.x!=b.x || a.y!=b.y) {
            EventV2 e; e.kind=EventKind::ObstacleMoved; e.from=a; e.to=b; e.obstacleId=obstacles_[i].id;
            events.push_back(e);
        }
    }
    if(movement.exhausted) { EventV2 e; e.kind=EventKind::MovementLimited; events.push_back(e); }

    // Cooldowns elapse at the tick boundary; take one post-movement snapshot.
    for(auto& robot:robots_) robot.advanceCooldown();
    const std::array<RobotStateV3,2> post{robots_[0].state(),robots_[1].state()};
    std::array<AttackDecision,2> attacks{};
    for(std::size_t i=0;i<2;++i)
        attacks[i]=evaluateAttack(post[i],robots_[i].config(),post[1-i],obstacles_,actions[i].attack);
    // Both attack decisions precede any damage/cooldown/regen mutation.
    for(std::size_t i=0;i<2;++i) {
        const auto& shot=attacks[i];
        if(shot.fired) robots_[i].recordShot(config_.tickRateHz);
        if(shot.code!=AttackResult::None) {
            EventV2 e; e.kind=EventKind::Attack; e.player=static_cast<std::uint32_t>(i);
            e.from=shot.from; e.to=shot.to; e.resultCode=shot.code; e.actualDamage=shot.damage;
            events.push_back(e);
        }
    }
    for(std::size_t i=0;i<2;++i) {
        const Hp healed=robots_[i].applyCombat(attacks[1-i].damage,attacks[i].fired,
                                               config_.tickRateHz,config_.outOfCombatDelayMs);
        if(healed>0) {
            EventV2 e; e.kind=EventKind::Healed; e.player=static_cast<std::uint32_t>(i);
            e.from=next[i]; e.to=next[i]; e.healed=healed; events.push_back(e);
        }
    }
    ++tick_;
    result_=resolveMatch({robots_[0].state(),robots_[1].state()},tick_==config_.maxTicks);
    if(isTerminal()) events.push_back({EventKind::MatchEnded,EventV2::noPlayer,{},{},result_});
    return {StepStatus::Advanced,state(),std::move(events)};
}

} // namespace rloop
