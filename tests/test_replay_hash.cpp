#include "CoreReplayHash.h"
#include "CoreReplay.h"
#include "CoreArena.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace rloop;
#define REQUIRE(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)

int main() {
    REQUIRE(replaySha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    REQUIRE(replaySha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    REQUIRE(replaySha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    REQUIRE(replaySha256(std::string(1000000, 'a')) ==
            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    const MapConfig map;
    const ArenaConfig config;
    const WorldStateV3 state;
    const auto mapHash = replayMapSha256(map);
    const auto configHash = replayConfigSha256(config);
    const auto stateHash = replayStateSha256(state);
    // Independent Python struct.pack big-endian + hashlib fixtures.
    REQUIRE(mapHash == "3950181e8ca2621ea65ca294bb44fb59aedb58471454366148438c37d839c74b");
    REQUIRE(configHash == "99fce4f064e655faf885dc385b6257941450b384671be4e374e16ffc6ab990e5");
    REQUIRE(stateHash == "bbc9290006f6fb5bf309207b722a7ef11d5667a66a6c855dedfffd6fd68e6004");
    REQUIRE(replayEventsSha256({EventV2{}}) == "389097e1a1fad5e18e0033d861848de6ad30b4817f5e158123649d8da578d08c");
    REQUIRE(replayEventsSha256({}) == "8f909eb31866453546f0c78c88ab5fefb69829b2a20d8b1016e9b5a6f02f187e");
#define MAP_CHANGE(change) do { auto m=map; change; REQUIRE(replayMapSha256(m)!=mapHash); } while(false)
    MAP_CHANGE(m.width+=1);
    MAP_CHANGE(m.height+=1);
    MAP_CHANGE(m.robots[0].type=RobotType::Tank);
    MAP_CHANGE(m.robots[1].spawn.y+=1);
    MAP_CHANGE(m.randomBoxCount+=1);
    MAP_CHANGE(m.obstacles[0].id+=100);
    MAP_CHANGE(m.obstacles[0].type=ObstacleType::Movable);
    MAP_CHANGE(m.obstacles[0].center.x+=1);
    MAP_CHANGE(m.obstacles[0].halfExtent.y+=1);
    MAP_CHANGE(m.obstacles.pop_back());
    MAP_CHANGE(std::swap(m.obstacles[0],m.obstacles[1]));
#undef MAP_CHANGE
#define CONFIG_CHANGE(change) do { auto c=config; change; REQUIRE(replayConfigSha256(c)!=configHash); } while(false)
    CONFIG_CHANGE(c.map.robots[0].spawn.x+=1);
    CONFIG_CHANGE(c.map.width+=1);
    CONFIG_CHANGE(c.tickRateHz+=1);
    CONFIG_CHANGE(c.maxTicks+=1);
    CONFIG_CHANGE(c.robotTypes[0].maxHp+=1);
    CONFIG_CHANGE(c.robotTypes[1].attackDamage+=1);
    CONFIG_CHANGE(c.robotTypes[2].cooldownMs+=1);
    CONFIG_CHANGE(c.robotTypes[0].attackRange+=1);
    CONFIG_CHANGE(c.robotTypes[1].moveSpeed+=1);
    CONFIG_CHANGE(c.robotTypes[2].regenPerSecond+=1);
    CONFIG_CHANGE(c.robotTypes[0].halfExtent+=1);
    CONFIG_CHANGE(c.pushSpeedMultiplier+=0.1);
    CONFIG_CHANGE(c.boxSpeedCap+=1);
    CONFIG_CHANGE(c.outOfCombatDelayMs+=1);
#undef CONFIG_CHANGE
#define STATE_CHANGE(change) do { auto s=state; change; REQUIRE(replayStateSha256(s)!=stateHash); } while(false)
    STATE_CHANGE(s.seed=std::numeric_limits<std::uint64_t>::max());
    STATE_CHANGE(s.tick+=1);
    STATE_CHANGE(s.tickRateHz+=1);
    STATE_CHANGE(s.maxTicks+=1);
    STATE_CHANGE(s.width+=1);
    STATE_CHANGE(s.height+=1);
    STATE_CHANGE(s.robots[0].position.x+=1);
    STATE_CHANGE(s.robots[1].velocity.y+=1);
    STATE_CHANGE(s.robots[0].type=RobotType::Ranged);
    STATE_CHANGE(s.robots[0].hp+=1);
    STATE_CHANGE(s.robots[1].maxHp+=1);
    STATE_CHANGE(s.robots[0].halfExtent+=1);
    STATE_CHANGE(s.robots[1].cooldownTicks+=1);
    STATE_CHANGE(s.robots[0].quietTicks+=1);
    STATE_CHANGE(s.robots[1].regenRemainder+=1);
    STATE_CHANGE(s.obstacles=map.obstacles);
    STATE_CHANGE(s.result=MatchResult::Draw);
#undef STATE_CHANGE
    const EventV2 event;
    const auto eventHash=replayEventsSha256({event});
#define EVENT_CHANGE(change) do { auto e=event; change; REQUIRE(replayEventsSha256({e})!=eventHash); } while(false)
    EVENT_CHANGE(e.kind=EventKind::Attack);
    EVENT_CHANGE(e.player=0);
    EVENT_CHANGE(e.from.x+=1);
    EVENT_CHANGE(e.to.y+=1);
    EVENT_CHANGE(e.result=MatchResult::Draw);
    EVENT_CHANGE(e.resultCode=AttackResult::Hit);
    EVENT_CHANGE(e.actualDamage+=1);
    EVENT_CHANGE(e.healed+=1);
    EVENT_CHANGE(e.obstacleId+=1);
#undef EVENT_CHANGE
    auto other=event; other.player=0;
    REQUIRE(replayEventsSha256({event,other})!=replayEventsSha256({other,event}));

    auto bad=map; bad.width=std::numeric_limits<double>::infinity();
    REQUIRE(replayMapSha256(bad).empty());
    bad=map; bad.height=std::numeric_limits<double>::quiet_NaN();
    REQUIRE(replayMapSha256(bad).empty());
    bad=map; bad.robots[0].type=static_cast<RobotType>(255);
    REQUIRE(replayMapSha256(bad).empty());
    auto negZero=map; negZero.robots[0].spawn.y=-0.0;
    REQUIRE(replayMapSha256(negZero)!=mapHash);

    ArenaConfig actual=config;
    actual.map.robots[0]={{-410,15},RobotType::Tank};
    actual.map.robots[1]={{410,15},RobotType::Ranged};
    actual.maxTicks=12;
    ReplayConfigV1 captured;
    REQUIRE(captureReplayConfig(map,actual,captured));
    const auto rebuilt=resolveReplayConfig(map,captured);
    REQUIRE(replayConfigSha256(actual)==replayConfigSha256(rebuilt));
    REQUIRE(replayConfigSha256(actual)!=configHash);
    CoreArena a,b;
    const auto seed=std::numeric_limits<std::uint64_t>::max();
    REQUIRE(a.reset(seed,actual)==ResetStatus::Ready);
    REQUIRE(b.reset(seed,rebuilt)==ResetStatus::Ready);
    REQUIRE(replayStateSha256(a.state())==replayStateSha256(b.state()));
    for (int tick=0; tick<12; ++tick) {
        const ActionsV2 pair{{{(tick%9)*2},{(tick%9)*2+1}}};
        const auto x=a.step(pair), y=b.step(pair);
        REQUIRE(x.status==StepStatus::Advanced && y.status==StepStatus::Advanced);
        REQUIRE(!replayStateSha256(x.state).empty());
        REQUIRE(replayStateSha256(x.state)==replayStateSha256(y.state));
        REQUIRE(!replayEventsSha256(x.events).empty());
        REQUIRE(replayEventsSha256(x.events)==replayEventsSha256(y.events));
    }
    REQUIRE(a.isTerminal() && b.isTerminal());
    std::cout << "replay hash passed\n";
}
