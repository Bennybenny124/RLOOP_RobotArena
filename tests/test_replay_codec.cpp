#include "CoreReplayCodec.h"
#include "CoreReplayHash.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <cmath>
#include <sstream>

using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)
int main() {
    ArenaConfig c;
    ReplayV1 r;
    auto& h=r.header;
    REQUIRE(captureReplayConfig(c.map,c,h.config));
    h.map={"default",replayMapSha256(c.map)};
    h.config.robots[0].spawn.y=-0.0;
    h.seed=std::numeric_limits<std::uint64_t>::max();
    h.controllers={{{"human","","Player 0"},{"teacher","","test \"quoted\" \\ name"}}};
    h.configSha256=replayConfigSha256(resolveReplayConfig(c.map,h.config));
    h.initialStateSha256=replayStateSha256(WorldStateV3{});
    h.result={1,MatchResult::Draw,{{1,1}},{{c.robotTypes[2].maxHp,c.robotTypes[1].maxHp}}};
    ReplayTickV1 t;
    t.tick=1; t.actions={{{0},{17}}}; t.stateSha256=h.initialStateSha256;
    EventV2 e; e.from.x=-0.0; e.to.y=std::numeric_limits<double>::denorm_min(); t.events={e}; r.ticks={t};
    std::string error; std::ostringstream out;
    REQUIRE(writeReplay(out,r,error));
    const auto encoded=out.str();
    std::istringstream in(encoded); ReplayV1 got;
    REQUIRE(readReplay(in,got,error));
    REQUIRE(got.header.seed==h.seed);
    REQUIRE(got.header.controllers[1].identity==h.controllers[1].identity);
    REQUIRE(std::signbit(got.header.config.robots[0].spawn.y));
    REQUIRE(replayConfigSha256(resolveReplayConfig(c.map,got.header.config))==h.configSha256);
    REQUIRE(replayEventsSha256(got.ticks[0].events)==replayEventsSha256(t.events));
    REQUIRE(got.ticks[0].actions[1].value==17);
    std::ostringstream again; REQUIRE(writeReplay(again,got,error)&&again.str()==encoded);
    auto headerEnd=encoded.find('\n'); REQUIRE(headerEnd!=std::string::npos);
    std::istringstream meta(encoded.substr(0,headerEnd+1)+"BROKEN");
    ReplayHeaderV1 listed; REQUIRE(readReplayHeader(meta,listed,error)&&meta.peek()=='B');
    auto reject=[&](std::string s) {
        std::istringstream bad(s); ReplayV1 untouched; untouched.header.seed=99;
        REQUIRE(!readReplay(bad,untouched,error)&&!error.empty()&&untouched.header.seed==99);
    };
    auto replace=[&](const std::string& from,const std::string& to) {
        auto s=encoded; auto p=s.find(from); REQUIRE(p!=std::string::npos);
        s.replace(p,from.size(),to); reject(s);
    };
    reject(encoded.substr(0,headerEnd+1));
    reject(encoded+"{}\n");
    reject(encoded+"\n");
    reject(encoded.substr(0,encoded.size()-2));
    reject(std::string(replayMaxLineBytes+1,'x'));
    replace("\"format_version\":1","\"format_version\":2");
    replace("\"core_version\":1","\"core_version\":9");
    replace("\"seed\":\"18446744073709551615\"","\"seed\":\"18446744073709551616\"");
    replace("\"seed\":\"18446744073709551615\"","\"seed\":18446744073709551615");
    replace("\"actions\":[0,17]","\"actions\":[0,18]");
    replace("\"tick\":\"1\"","\"tick\":\"2\"");
    replace("\"tick_rate_hz\":60","\"tick_rate_hz\":60,\"tick_rate_hz\":60");
    replace("\"tick_rate_hz\":60","\"tick_rate_hz\":60,\"unknown\":0");
    replace("\"tick_rate_hz\":60","\"tick_rate_hz\":060");
    replace("\"tick_rate_hz\":60","\"tick_rate_hz\":60.0");
    replace("\"box_speed_cap\":150","\"box_speed_cap\":1e999");
    replace("\"ticks\":\"1\"","\"ticks\":\"1000001\"");
    auto noLF=encoded.substr(0,encoded.size()-1);
    std::istringstream last(noLF); REQUIRE(readReplay(last,got,error));
    auto invalid=r; invalid.ticks[0].actions[0].value=-1;
    std::ostringstream failed; REQUIRE(!writeReplay(failed,invalid,error)&&failed.str().empty());
    std::cout<<"replay codec passed\n";
}
