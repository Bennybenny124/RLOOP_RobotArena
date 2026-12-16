#include "CoreReplayHash.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace rloop {
namespace {

constexpr std::uint32_t replayShaK[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

constexpr std::uint32_t replayRotate(std::uint32_t x, unsigned n) noexcept {
    return (x >> n) | (x << (32 - n));
}

void replayShaBlock(std::array<std::uint32_t, 8>& h, const unsigned char* block) noexcept {
    std::uint32_t w[64]{};
    for (unsigned j = 0; j < 16; ++j) {
        for (unsigned k = 0; k < 4; ++k) w[j] = (w[j] << 8) | block[4*j+k];
    }
    for (unsigned j = 16; j < 64; ++j) {
        const auto x = w[j-15], y = w[j-2];
        const auto s0 = replayRotate(x,7) ^ replayRotate(x,18) ^ (x >> 3);
        const auto s1 = replayRotate(y,17) ^ replayRotate(y,19) ^ (y >> 10);
        w[j] = w[j-16] + s0 + w[j-7] + s1;
    }
    auto a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], z=h[7];
    for (unsigned j = 0; j < 64; ++j) {
        const auto s1 = replayRotate(e,6) ^ replayRotate(e,11) ^ replayRotate(e,25);
        const auto ch = (e & f) ^ (~e & g);
        const auto t1 = z + s1 + ch + replayShaK[j] + w[j];
        const auto s0 = replayRotate(a,2) ^ replayRotate(a,13) ^ replayRotate(a,22);
        const auto maj = (a & b) ^ (a & c) ^ (b & c);
        const auto t2 = s0 + maj;
        z=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d;
    h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=z;
}

// The wire digest contract is independent of JSON spelling, locale, compiler
// struct padding and host byte order. Enum values are explicitly assigned here.
class ReplayCanonicalBytes {
public:
    explicit ReplayCanonicalBytes(const char* domain) : data_(domain) { data_.push_back('\0'); }
    void u32(std::uint32_t n) {
        for (int shift=24; shift>=0; shift-=8) byte(static_cast<unsigned char>(n >> shift));
    }
    void u64(std::uint64_t n) {
        for (int shift=56; shift>=0; shift-=8) byte(static_cast<unsigned char>(n >> shift));
    }
    void i64(std::int64_t n) { u64(static_cast<std::uint64_t>(n)); }
    void i32(std::int32_t n) { u32(static_cast<std::uint32_t>(n)); }
    void real(double n) {
        static_assert(sizeof(double) == sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559
                      && std::numeric_limits<double>::digits == 53, "ReplayV1 requires IEEE-754 binary64");
        if (!std::isfinite(n)) { valid_=false; return; }
        std::uint64_t bits=0;
        std::memcpy(&bits, &n, sizeof(bits));
        u64(bits);
    }
    void count(std::size_t n) {
        if (n > std::numeric_limits<std::uint32_t>::max()) { valid_=false; return; }
        u32(static_cast<std::uint32_t>(n));
    }
    void vec(const Vec2& v) { real(v.x); real(v.y); }
    void role(RobotType t) {
        switch(t) {
        case RobotType::Tank: u32(0); break;
        case RobotType::Scout: u32(1); break;
        case RobotType::Ranged: u32(2); break;
        default: valid_=false;
        }
    }
    void outcome(MatchResult r) {
        switch(r) {
        case MatchResult::NotStarted: u32(0); break;
        case MatchResult::Running: u32(1); break;
        case MatchResult::Player0Win: u32(2); break;
        case MatchResult::Player1Win: u32(3); break;
        case MatchResult::Draw: u32(4); break;
        default: valid_=false;
        }
    }
    void obstacle(const ObstacleStateV1& o) {
        u32(o.id);
        switch(o.type) {
        case ObstacleType::Fixed: u32(0); break;
        case ObstacleType::Movable: u32(1); break;
        default: valid_=false;
        }
        vec(o.center); vec(o.halfExtent);
    }
    void obstacles(const std::vector<ObstacleStateV1>& values) {
        count(values.size());
        for (const auto& o : values) obstacle(o);
    }
    void map(const MapConfig& m) {
        real(m.width); real(m.height);
        for (const auto& r : m.robots) { role(r.type); vec(r.spawn); }
        i32(m.randomBoxCount); obstacles(m.obstacles);
    }
    void robotType(const RobotTypeConfig& r) {
        i64(r.maxHp); i64(r.attackDamage); u32(r.cooldownMs);
        real(r.attackRange); real(r.moveSpeed); i64(r.regenPerSecond); real(r.halfExtent);
    }
    void robotState(const RobotStateV3& r) {
        vec(r.position); vec(r.velocity); role(r.type);
        i64(r.hp); i64(r.maxHp); real(r.halfExtent);
        u64(r.cooldownTicks); u64(r.quietTicks); i64(r.regenRemainder);
    }
    void event(const EventV2& e) {
        switch(e.kind) {
        case EventKind::Moved: u32(0); break;
        case EventKind::MatchEnded: u32(1); break;
        case EventKind::ObstacleMoved: u32(2); break;
        case EventKind::Attack: u32(3); break;
        case EventKind::Healed: u32(4); break;
        case EventKind::MovementLimited: u32(5); break;
        default: valid_=false;
        }
        u32(e.player); vec(e.from); vec(e.to); outcome(e.result);
        switch(e.resultCode) {
        case AttackResult::None: u32(0); break;
        case AttackResult::OnCooldown: u32(1); break;
        case AttackResult::OutOfRange: u32(2); break;
        case AttackResult::Blocked: u32(3); break;
        case AttackResult::Reduced: u32(4); break;
        case AttackResult::Hit: u32(5); break;
        default: valid_=false;
        }
        i64(e.actualDamage); i64(e.healed); u32(e.obstacleId);
    }
    std::string digest() const { return valid_ ? replaySha256(data_) : std::string{}; }
private:
    void byte(unsigned char b) {
        char c;
        std::memcpy(&c, &b, 1);
        data_.push_back(c);
    }
    std::string data_;
    bool valid_ = true;
};

} // namespace

std::string replaySha256(std::string_view bytes) {
    if (bytes.size() > std::numeric_limits<std::uint64_t>::max()/8) return {};
    std::array<std::uint32_t,8> h{{0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                                  0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u}};
    const auto* p = reinterpret_cast<const unsigned char*>(bytes.data());
    const auto n = bytes.size();
    std::size_t offset = 0;
    for (; n-offset>=64; offset+=64) replayShaBlock(h,p+offset);
    unsigned char tail[128]{};
    const auto remaining=n-offset;
    if (remaining) std::memcpy(tail,p+offset,remaining);
    tail[remaining]=0x80;
    const std::size_t padded=remaining<56 ? 64 : 128;
    const auto bits=static_cast<std::uint64_t>(n)*8;
    for (unsigned j=0; j<8; ++j) tail[padded-1-j]=static_cast<unsigned char>(bits>>(8*j));
    replayShaBlock(h,tail);
    if (padded==128) replayShaBlock(h,tail+64);
    constexpr char hex[]="0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (auto word : h) for (int shift=28; shift>=0; shift-=4) result.push_back(hex[(word>>shift)&15u]);
    return result;
}

std::string replayMapSha256(const MapConfig& map) {
    ReplayCanonicalBytes out("rloop.map.v1");
    out.map(map);
    return out.digest();
}

std::string replayConfigSha256(const ArenaConfig& config) {
    ReplayCanonicalBytes out("rloop.config.v1");
    out.map(config.map); out.u32(config.tickRateHz); out.u64(config.maxTicks);
    for (const auto& type : config.robotTypes) out.robotType(type);
    out.real(config.pushSpeedMultiplier); out.real(config.boxSpeedCap);
    out.u32(config.outOfCombatDelayMs);
    return out.digest();
}

std::string replayStateSha256(const WorldStateV3& state) {
    ReplayCanonicalBytes out("rloop.state.v1");
    out.u64(state.seed); out.u64(state.tick); out.u32(state.tickRateHz); out.u64(state.maxTicks);
    out.real(state.width); out.real(state.height);
    for (const auto& r : state.robots) out.robotState(r);
    out.obstacles(state.obstacles); out.outcome(state.result);
    return out.digest();
}

std::string replayEventsSha256(const std::vector<EventV2>& events) {
    ReplayCanonicalBytes out("rloop.events.v1");
    out.count(events.size());
    for (const auto& e : events) out.event(e);
    return out.digest();
}

} // namespace rloop
