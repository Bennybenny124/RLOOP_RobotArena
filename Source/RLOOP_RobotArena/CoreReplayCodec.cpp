#include "CoreReplayCodec.h"
#include <charconv>
#include <cmath>
#include <iomanip>
#include <istream>
#include <limits>
#include <locale>
#include <ostream>
#include <sstream>
#include <string_view>
#include <utility>

namespace rloop {
namespace replay_codec_detail {

// Small bounded JSON reader for the replay schema. No exceptions, platform
// JSON types or implicit defaults. Numeric tokens are retained verbatim.
struct Json {
    enum Kind { Object, Array, String, Number } kind = Object;
    std::string text;
    std::vector<std::string> keys;
    std::vector<Json> values;
};
bool utf8(std::string_view s) {
    for (std::size_t i=0; i<s.size();) {
        const auto a=static_cast<unsigned char>(s[i++]);
        if (a<0x80) continue;
        unsigned n=0, cp=0, min=0;
        if (a>=0xc2 && a<=0xdf) { n=1; cp=a&31; min=0x80; }
        else if (a>=0xe0 && a<=0xef) { n=2; cp=a&15; min=0x800; }
        else if (a>=0xf0 && a<=0xf4) { n=3; cp=a&7; min=0x10000; }
        else return false;
        if (n>s.size()-i) return false;
        while (n--) {
            const auto b=static_cast<unsigned char>(s[i++]);
            if ((b&0xc0)!=0x80) return false;
            cp=(cp<<6)|(b&63);
        }
        if (cp<min || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) return false;
    }
    return true;
}
void appendUtf8(std::string& s, unsigned cp) {
    if (cp<0x80) s.push_back(static_cast<char>(cp));
    else if (cp<0x800) {
        s.push_back(static_cast<char>(0xc0|(cp>>6)));
        s.push_back(static_cast<char>(0x80|(cp&63)));
    } else if (cp<0x10000) {
        s.push_back(static_cast<char>(0xe0|(cp>>12)));
        s.push_back(static_cast<char>(0x80|((cp>>6)&63)));
        s.push_back(static_cast<char>(0x80|(cp&63)));
    } else {
        s.push_back(static_cast<char>(0xf0|(cp>>18)));
        s.push_back(static_cast<char>(0x80|((cp>>12)&63)));
        s.push_back(static_cast<char>(0x80|((cp>>6)&63)));
        s.push_back(static_cast<char>(0x80|(cp&63)));
    }
}
class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}
    bool parse(Json& j) { if (!utf8(s_) || !value(j,0)) return false; ws(); return pos_==s_.size(); }
private:
    std::string_view s_;
    std::size_t pos_=0;
    char peek() const { return pos_<s_.size()?s_[pos_]:'\0'; }
    void ws() { while (peek()==' '||peek()=='\t'||peek()=='\r') ++pos_; }
    bool take(char c) { if (pos_==s_.size()||peek()!=c) return false; ++pos_; return true; }
    static bool digit(char c) { return c>='0'&&c<='9'; }
    bool hex4(unsigned& n) {
        n=0;
        for (int i=0;i<4;++i) {
            if (pos_==s_.size()) return false;
            const char c=s_[pos_++];
            unsigned v;
            if(c>='0'&&c<='9') v=c-'0';
            else if(c>='a'&&c<='f') v=c-'a'+10;
            else if(c>='A'&&c<='F') v=c-'A'+10;
            else return false;
            n=(n<<4)|v;
        }
        return true;
    }
    bool string(std::string& out) {
        if (!take('"')) return false;
        while(pos_<s_.size()) {
            const char c=s_[pos_++];
            if(c=='"') return true;
            if(static_cast<unsigned char>(c)<32) return false;
            if(c!='\\') { out.push_back(c); continue; }
            if(pos_==s_.size()) return false;
            switch(s_[pos_++]) {
            case '"': out+='"'; break; case '\\': out+='\\'; break; case '/': out+='/'; break;
            case 'b': out+='\b'; break; case 'f': out+='\f'; break;
            case 'n': out+='\n'; break; case 'r': out+='\r'; break; case 't': out+='\t'; break;
            case 'u': {
                unsigned cp=0;
                if(!hex4(cp)) return false;
                if(cp>=0xd800&&cp<=0xdbff) {
                    unsigned low=0;
                    if(!take('\\')||!take('u')||!hex4(low)||low<0xdc00||low>0xdfff) return false;
                    cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
                } else if(cp>=0xdc00&&cp<=0xdfff) return false;
                appendUtf8(out,cp); break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool number(std::string& out) {
        const auto start=pos_;
        take('-');
        if(!take('0')) {
            if(peek()<'1'||peek()>'9') return false;
            do { ++pos_; } while(digit(peek()));
        }
        if(take('.')) {
            if(!digit(peek())) return false;
            do { ++pos_; } while(digit(peek()));
        }
        if(take('e')||take('E')) {
            if(!take('+')) take('-');
            if(!digit(peek())) return false;
            do { ++pos_; } while(digit(peek()));
        }
        out=std::string(s_.substr(start,pos_-start));
        return out.size()<=128;
    }
    bool value(Json& j,unsigned depth) {
        if(depth>16) return false;
        ws();
        if(peek()=='"') { j.kind=Json::String; return string(j.text); }
        if(peek()=='{'||peek()=='[') {
            const bool object=take('{');
            if(!object) take('[');
            j.kind=object?Json::Object:Json::Array;
            const char end=object?'}':']';
            ws(); if(take(end)) return true;
            do {
                ws();
                if(j.values.size()>=replayMaxEventsPerTick) return false;
                if(object) {
                    std::string key;
                    if(!string(key)||key.size()>128) return false;
                    for(const auto& k:j.keys) if(k==key) return false;
                    j.keys.push_back(std::move(key));
                    ws(); if(!take(':')) return false;
                }
                j.values.emplace_back();
                if(!value(j.values.back(),depth+1)) return false;
                ws(); if(take(end)) return true;
            } while(take(','));
            return false;
        }
        j.kind=Json::Number; return number(j.text);
    }
};
Json str(std::string s) { Json j; j.kind=Json::String; j.text=std::move(s); return j; }
template<class T> Json num(T n) { Json j; j.kind=Json::Number; j.text=std::to_string(n); return j; }
Json real(double n) {
    Json j; j.kind=Json::Number;
    std::ostringstream s; s.imbue(std::locale::classic());
    s<<std::setprecision(std::numeric_limits<double>::max_digits10)<<n;
    j.text=s.str(); return j;
}
template<class T> Json wide(T n) { return str(std::to_string(n)); }
Json arr(std::initializer_list<Json> v={}) { Json j; j.kind=Json::Array; j.values=v; return j; }
Json obj(std::initializer_list<std::pair<const char*,Json>> v) {
    Json j; for(const auto& p:v) { j.keys.emplace_back(p.first); j.values.push_back(p.second); } return j;
}
void quote(std::string& s,std::string_view v) {
    constexpr char hex[]="0123456789abcdef";
    s+='"';
    for(unsigned char c:v) {
        if(c=='"'||c=='\\') { s+='\\'; s+=static_cast<char>(c); }
        else if(c<32) { s+="\\u00"; s+=hex[c>>4]; s+=hex[c&15]; }
        else s+=static_cast<char>(c);
    }
    s+='"';
}
void render(std::string& s,const Json& j) {
    if(j.kind==Json::String) { quote(s,j.text); return; }
    if(j.kind==Json::Number) { s+=j.text; return; }
    const bool object=j.kind==Json::Object;
    s+=object?'{':'[';
    for(std::size_t i=0;i<j.values.size();++i) {
        if(i) s+=',';
        if(object) { quote(s,j.keys[i]); s+=':'; }
        render(s,j.values[i]);
    }
    s+=object?'}':']';
}
// A schema object must contain exactly the specified keys, in any order.
class Fields {
public:
    Fields(const Json& j,std::initializer_list<const char*> names) : j_(j) {
        valid_=j.kind==Json::Object&&j.keys.size()==names.size();
        for(const char* n:names) if(!find(n)) valid_=false;
    }
    explicit operator bool() const { return valid_; }
    const Json& operator[](const char* n) const { const auto* p=find(n); return p?*p:empty_; }
private:
    const Json* find(const char* n) const {
        for(std::size_t i=0;i<j_.keys.size();++i) if(j_.keys[i]==n) return &j_.values[i];
        return nullptr;
    }
    const Json& j_; Json empty_; bool valid_=false;
};
bool array(const Json& j,std::size_t n) { return j.kind==Json::Array&&j.values.size()==n; }
bool text(const Json& j,std::string& out) {
    if(j.kind!=Json::String||j.text.size()>1024||!utf8(j.text)) return false;
    for(unsigned char c:j.text) if(c<32||c==127) return false;
    out=j.text; return true;
}
template<class T> bool integer(const Json& j,T& out,bool asString=false) {
    if(j.kind!=(asString?Json::String:Json::Number)||j.text.empty()) return false;
    const auto& s=j.text;
    const auto first=s[0]=='-'?1u:0u;
    if(first==s.size()||(s[first]=='0'&&s.size()>first+1)) return false;
    if(s=="-0") return false;
    for(std::size_t i=first;i<s.size();++i) if(s[i]<'0'||s[i]>'9') return false;
    auto r=std::from_chars(s.data(),s.data()+s.size(),out);
    return r.ec==std::errc{}&&r.ptr==s.data()+s.size();
}
bool real(const Json& j,double& out) {
    if(j.kind!=Json::Number) return false;
    std::istringstream s(j.text); s.imbue(std::locale::classic());
    s>>std::noskipws>>out;
    return !s.fail()&&s.eof()&&std::isfinite(out);
}
template<class E> bool enumeration(const Json& j,E& out,unsigned max) {
    unsigned n=0; if(!integer(j,n)||n>max) return false;
    out=static_cast<E>(n); return true;
}
Json vec(Vec2 v) { return arr({real(v.x),real(v.y)}); }
bool vec(const Json& j,Vec2& v) { return array(j,2)&&real(j.values[0],v.x)&&real(j.values[1],v.y); }
Json robot(const RobotConfig& r) { return obj({{"role",num(static_cast<unsigned>(r.type))},{"spawn",vec(r.spawn)}}); }
bool robot(const Json& j,RobotConfig& r) {
    Fields f(j,{"role","spawn"});
    return f&&enumeration(f["role"],r.type,2)&&vec(f["spawn"],r.spawn);
}
Json role(const RobotTypeConfig& r) {
    return obj({{"max_hp",wide(r.maxHp)},{"attack_damage",wide(r.attackDamage)},
        {"cooldown_ms",num(r.cooldownMs)},{"attack_range",real(r.attackRange)},
        {"move_speed",real(r.moveSpeed)},{"regen_per_second",wide(r.regenPerSecond)},{"half_extent",real(r.halfExtent)}});
}
bool role(const Json& j,RobotTypeConfig& r) {
    Fields f(j,{"max_hp","attack_damage","cooldown_ms","attack_range","move_speed","regen_per_second","half_extent"});
    return f&&integer(f["max_hp"],r.maxHp,true)&&integer(f["attack_damage"],r.attackDamage,true)
        &&integer(f["cooldown_ms"],r.cooldownMs)&&real(f["attack_range"],r.attackRange)
        &&real(f["move_speed"],r.moveSpeed)&&integer(f["regen_per_second"],r.regenPerSecond,true)
        &&real(f["half_extent"],r.halfExtent);
}
Json config(const ReplayConfigV1& c) {
    return obj({{"tick_rate_hz",num(c.tickRateHz)},{"max_ticks",wide(c.maxTicks)},
        {"robot_types",arr({role(c.robotTypes[0]),role(c.robotTypes[1]),role(c.robotTypes[2])})},
        {"push_speed_multiplier",real(c.pushSpeedMultiplier)},{"box_speed_cap",real(c.boxSpeedCap)},
        {"out_of_combat_delay_ms",num(c.outOfCombatDelayMs)},
        {"robots",arr({robot(c.robots[0]),robot(c.robots[1])})},{"random_box_count",num(c.randomBoxCount)}});
}
bool config(const Json& j,ReplayConfigV1& c) {
    Fields f(j,{"tick_rate_hz","max_ticks","robot_types","push_speed_multiplier","box_speed_cap",
                "out_of_combat_delay_ms","robots","random_box_count"});
    if(!f||!integer(f["tick_rate_hz"],c.tickRateHz)||!integer(f["max_ticks"],c.maxTicks,true)
        ||!array(f["robot_types"],3)||!real(f["push_speed_multiplier"],c.pushSpeedMultiplier)
        ||!real(f["box_speed_cap"],c.boxSpeedCap)||!integer(f["out_of_combat_delay_ms"],c.outOfCombatDelayMs)
        ||!array(f["robots"],2)||!integer(f["random_box_count"],c.randomBoxCount)) return false;
    for(std::size_t i=0;i<3;++i) if(!role(f["robot_types"].values[i],c.robotTypes[i])) return false;
    for(std::size_t i=0;i<2;++i) if(!robot(f["robots"].values[i],c.robots[i])) return false;
    return true;
}
Json controller(const ReplayControllerV1& c) {
    return obj({{"kind",str(c.kind)},{"model_id",str(c.modelId)},{"identity",str(c.identity)}});
}
bool controller(const Json& j,ReplayControllerV1& c) {
    Fields f(j,{"kind","model_id","identity"});
    return f&&text(f["kind"],c.kind)&&text(f["model_id"],c.modelId)&&text(f["identity"],c.identity);
}
Json result(const ReplayResultV1& r) {
    return obj({{"ticks",wide(r.ticks)},{"outcome",num(static_cast<unsigned>(r.result))},
        {"final_hp",arr({wide(r.finalHp[0]),wide(r.finalHp[1])})},{"max_hp",arr({wide(r.maxHp[0]),wide(r.maxHp[1])})}});
}
bool result(const Json& j,ReplayResultV1& r) {
    Fields f(j,{"ticks","outcome","final_hp","max_hp"});
    if(!f||!integer(f["ticks"],r.ticks,true)||!enumeration(f["outcome"],r.result,4)
        ||!array(f["final_hp"],2)||!array(f["max_hp"],2)) return false;
    for(std::size_t i=0;i<2;++i) if(!integer(f["final_hp"].values[i],r.finalHp[i],true)
        ||!integer(f["max_hp"].values[i],r.maxHp[i],true)) return false;
    return true;
}
Json encodeHeader(const ReplayHeaderV1& h) {
    return obj({{"format",str("rloop_replay")},{"format_version",num(h.formatVersion)},{"core_version",num(h.coreVersion)},
        {"action_version",num(h.actionVersion)},{"event_version",num(h.eventVersion)},{"state_version",num(h.stateVersion)},
        {"map",obj({{"id",str(h.map.id)},{"sha256",str(h.map.sha256)}})},{"seed",wide(h.seed)},
        {"config",config(h.config)},{"controllers",arr({controller(h.controllers[0]),controller(h.controllers[1])})},
        {"config_sha256",str(h.configSha256)},{"initial_state_sha256",str(h.initialStateSha256)},{"result",result(h.result)}});
}
bool decodeHeader(const Json& j,ReplayHeaderV1& h) {
    Fields f(j,{"format","format_version","core_version","action_version","event_version","state_version",
                "map","seed","config","controllers","config_sha256","initial_state_sha256","result"});
    Fields m(f["map"],{"id","sha256"});
    std::string format;
    return f&&m&&text(f["format"],format)&&format=="rloop_replay"
        &&integer(f["format_version"],h.formatVersion)&&integer(f["core_version"],h.coreVersion)
        &&integer(f["action_version"],h.actionVersion)&&integer(f["event_version"],h.eventVersion)
        &&integer(f["state_version"],h.stateVersion)&&text(m["id"],h.map.id)&&text(m["sha256"],h.map.sha256)
        &&integer(f["seed"],h.seed,true)&&config(f["config"],h.config)&&array(f["controllers"],2)
        &&controller(f["controllers"].values[0],h.controllers[0])&&controller(f["controllers"].values[1],h.controllers[1])
        &&text(f["config_sha256"],h.configSha256)&&text(f["initial_state_sha256"],h.initialStateSha256)&&result(f["result"],h.result);
}
Json event(const EventV2& e) {
    return obj({{"kind",num(static_cast<unsigned>(e.kind))},{"player",num(e.player)},{"from",vec(e.from)},{"to",vec(e.to)},
        {"result",num(static_cast<unsigned>(e.result))},{"result_code",num(static_cast<unsigned>(e.resultCode))},
        {"actual_damage",wide(e.actualDamage)},{"healed",wide(e.healed)},{"obstacle_id",num(e.obstacleId)}});
}
bool event(const Json& j,EventV2& e) {
    Fields f(j,{"kind","player","from","to","result","result_code","actual_damage","healed","obstacle_id"});
    return f&&enumeration(f["kind"],e.kind,5)&&integer(f["player"],e.player)&&vec(f["from"],e.from)&&vec(f["to"],e.to)
        &&enumeration(f["result"],e.result,4)&&enumeration(f["result_code"],e.resultCode,5)
        &&integer(f["actual_damage"],e.actualDamage,true)&&integer(f["healed"],e.healed,true)&&integer(f["obstacle_id"],e.obstacleId);
}
Json encodeTick(const ReplayTickV1& t) {
    Json events=arr(); for(const auto& e:t.events) events.values.push_back(event(e));
    return obj({{"tick",wide(t.tick)},{"actions",arr({num(t.actions[0].value),num(t.actions[1].value)})},
        {"events",std::move(events)},{"state_sha256",str(t.stateSha256)}});
}
bool decodeTick(const Json& j,ReplayTickV1& t) {
    Fields f(j,{"tick","actions","events","state_sha256"});
    if(!f||!integer(f["tick"],t.tick,true)||!array(f["actions"],2)||!integer(f["actions"].values[0],t.actions[0].value)
        ||!integer(f["actions"].values[1],t.actions[1].value)||!text(f["state_sha256"],t.stateSha256)
        ||f["events"].kind!=Json::Array||f["events"].values.size()>replayMaxEventsPerTick) return false;
    for(const auto& jEvent:f["events"].values) { EventV2 e; if(!event(jEvent,e)) return false; t.events.push_back(e); }
    return true;
}
bool digest(std::string_view s) {
    if(s.size()!=64) return false;
    for(char c:s) if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return false;
    return true;
}
bool finite(Vec2 v) { return std::isfinite(v.x)&&std::isfinite(v.y); }
bool terminal(MatchResult r) { return r==MatchResult::Player0Win||r==MatchResult::Player1Win||r==MatchResult::Draw; }
bool fail(std::string& err,const char* s) { err=s; return false; }
bool line(std::istream& in,std::string& out,std::size_t& bytes,std::string& err) {
    out.clear();
    char c;
    while(in.get(c)) {
        if(++bytes>replayMaxFileBytes) return fail(err,"Replay exceeds file size limit");
        if(c=='\n') return true;
        if(out.size()>=replayMaxLineBytes) return fail(err,"Replay line exceeds size limit");
        out+=c;
    }
    if(in.bad()||!in.eof()) return fail(err,"Replay read error");
    if(out.empty()) return fail(err,"Missing replay line");
    return true;
}
bool headerLine(std::istream& in,ReplayHeaderV1& h,std::size_t& bytes,std::string& err) {
    std::string s; Json j;
    if(!line(in,s,bytes,err)) return false;
    if(!Parser(s).parse(j)||!decodeHeader(j,h)) return fail(err,"Invalid replay header JSON or fields");
    return validateReplayHeader(h,err);
}
bool emit(std::ostream& out,const Json& j,std::size_t& bytes,std::string& err) {
    std::string s; render(s,j);
    if(s.size()>replayMaxLineBytes||s.size()+1>replayMaxFileBytes-bytes) return fail(err,"Replay exceeds size limit");
    bytes+=s.size()+1;
    out.write(s.data(),static_cast<std::streamsize>(s.size())); out.put('\n');
    if(!out) return fail(err,"Replay write error");
    return true;
}
} // namespace replay_codec_detail

bool validateReplayHeader(const ReplayHeaderV1& h,std::string& error) {
    using namespace replay_codec_detail;
    error.clear();
    if(!replayVersionsSupported(h)) return fail(error,"Unsupported replay version");
    std::string scratch;
    if(h.map.id.empty()||!text(str(h.map.id),scratch)||!digest(h.map.sha256)
        ||!digest(h.configSha256)||!digest(h.initialStateSha256)) return fail(error,"Invalid map reference or digest");
    const auto& c=h.config;
    if(c.tickRateHz<1||c.tickRateHz>1000||c.maxTicks==0||c.randomBoxCount<0||c.randomBoxCount>256
        ||!std::isfinite(c.pushSpeedMultiplier)||c.pushSpeedMultiplier<=0||c.pushSpeedMultiplier>1
        ||!std::isfinite(c.boxSpeedCap)||c.boxSpeedCap<=0||c.boxSpeedCap>1e7) return fail(error,"Invalid replay configuration");
    for(const auto& r:c.robotTypes) {
        if(r.maxHp<=0||r.maxHp>maxHpUnits||r.attackDamage<=0||r.attackDamage>maxHpUnits||!r.cooldownMs
            ||!std::isfinite(r.attackRange)||r.attackRange<=0||!std::isfinite(r.moveSpeed)||r.moveSpeed<0||r.moveSpeed>1e7
            ||r.regenPerSecond<0||r.regenPerSecond>maxHpUnits||!std::isfinite(r.halfExtent)||r.halfExtent<=0)
            return fail(error,"Invalid replay robot stats");
    }
    if(!terminal(h.result.result)||!h.result.ticks||h.result.ticks>c.maxTicks||h.result.ticks>replayMaxTicks)
        return fail(error,"Invalid terminal result or tick count");
    for(std::size_t i=0;i<2;++i) {
        const auto type=static_cast<unsigned>(c.robots[i].type);
        const auto& meta=h.controllers[i];
        if(type>=3||!finite(c.robots[i].spawn)||meta.kind.empty()||!text(str(meta.kind),scratch)
            ||!text(str(meta.modelId),scratch)||!text(str(meta.identity),scratch)
            ||h.result.maxHp[i]!=c.robotTypes[type].maxHp||h.result.finalHp[i]<0||h.result.finalHp[i]>h.result.maxHp[i])
            return fail(error,"Invalid replay player metadata or HP");
    }
    return true;
}
bool validateReplayTick(const ReplayTickV1& t,std::uint64_t expected,std::string& error) {
    using namespace replay_codec_detail;
    error.clear();
    if(!expected||expected>replayMaxTicks||t.tick!=expected||!digest(t.stateSha256)
        ||t.events.size()>replayMaxEventsPerTick) return fail(error,"Invalid replay tick, digest or event count");
    for(auto a:t.actions) if(a.value<0||a.value>17) return fail(error,"Invalid replay action");
    for(const auto& e:t.events) {
        if(static_cast<unsigned>(e.kind)>5||e.player>EventV2::noPlayer||!finite(e.from)||!finite(e.to)
            ||static_cast<unsigned>(e.result)>4||static_cast<unsigned>(e.resultCode)>5||e.actualDamage<0||e.healed<0)
            return fail(error,"Invalid replay event");
    }
    return true;
}
bool readReplayHeader(std::istream& in,ReplayHeaderV1& out,std::string& error) {
    std::size_t bytes=0; ReplayHeaderV1 h; error.clear();
    if(!replay_codec_detail::headerLine(in,h,bytes,error)) return false;
    out=std::move(h); return true;
}
bool readReplay(std::istream& in,ReplayV1& out,std::string& error) {
    using namespace replay_codec_detail;
    ReplayV1 r; std::size_t bytes=0; error.clear();
    if(!headerLine(in,r.header,bytes,error)) return false;
    for(std::uint64_t i=1;i<=r.header.result.ticks;++i) {
        std::string s; Json j; ReplayTickV1 t;
        if(!line(in,s,bytes,error)) return false;
        if(!Parser(s).parse(j)||!decodeTick(j,t)) return fail(error,"Invalid replay tick JSON or fields");
        if(!validateReplayTick(t,i,error)) return false;
        r.ticks.push_back(std::move(t));
    }
    if(in.peek()!=std::char_traits<char>::eof()||in.bad()||!in.eof()) return fail(error,"Extra replay data or read error");
    out=std::move(r); return true;
}
bool writeReplay(std::ostream& out,const ReplayV1& r,std::string& error) {
    using namespace replay_codec_detail;
    if(!validateReplayHeader(r.header,error)) return false;
    if(r.ticks.size()!=r.header.result.ticks) return fail(error,"Replay tick count mismatch");
    for(std::size_t i=0;i<r.ticks.size();++i) if(!validateReplayTick(r.ticks[i],i+1,error)) return false;
    std::size_t bytes=0;
    if(!emit(out,encodeHeader(r.header),bytes,error)) return false;
    for(const auto& t:r.ticks) if(!emit(out,encodeTick(t),bytes,error)) return false;
    return true;
}
} // namespace rloop
