#include "CoreReplayFiles.h"
#include <atomic>
#include <charconv>
#include <chrono>
#include <fstream>
#include <limits>
#include <string_view>

namespace rloop {
namespace replay_files_detail {
namespace fs=std::filesystem;
const char* role(RobotType r) {
    switch(r) {
    case RobotType::Tank: return "Tank";
    case RobotType::Scout: return "Scout";
    case RobotType::Ranged: return "Ranged";
    }
    return "";
}
std::string lower(std::string s) {
    for(char& c:s) if(c>='A'&&c<='Z') c=static_cast<char>(c-'A'+'a');
    return s;
}
bool fail(std::string& error,const char* reason,const std::error_code& ec={}) {
    error=reason; if(ec) error+=": "+ec.message(); return false;
}
bool nextNumber(const fs::path& directory,const std::string& prefix,
                std::uint64_t& number,std::string& error) {
    std::error_code ec;
    const auto start=lower(prefix);
    const std::string ext=".rloopreplay";
    std::uint64_t max=0;
    fs::directory_iterator it(directory,ec), end;
    for(;!ec&&it!=end;it.increment(ec)) {
        const auto utf8Name=it->path().filename().u8string();
        const auto name=lower(std::string(utf8Name.begin(),utf8Name.end()));
        if(name.size()<=start.size()+ext.size()||name.compare(0,start.size(),start)
            ||name.compare(name.size()-ext.size(),ext.size(),ext)) continue;
        const auto digits=std::string_view(name).substr(start.size(),name.size()-start.size()-ext.size());
        if(digits.front()=='0') continue;
        std::uint64_t value=0;
        const auto r=std::from_chars(digits.data(),digits.data()+digits.size(),value);
        if(r.ec==std::errc{}&&r.ptr==digits.data()+digits.size()&&value>max) max=value;
    }
    if(ec) return fail(error,"Cannot scan replay directory",ec);
    if(max==std::numeric_limits<std::uint64_t>::max()) return fail(error,"Replay numbering exhausted");
    number=max+1; return true;
}
struct TempDir {
    fs::path path;
    ~TempDir() { if(!path.empty()) { std::error_code ec; fs::remove_all(path,ec); } }
};
bool makeTemp(const fs::path& directory,TempDir& temp,std::string& error) {
    static std::atomic<std::uint64_t> serial{0};
    for(int attempt=0;attempt<128;++attempt) {
        const auto time=std::chrono::steady_clock::now().time_since_epoch().count();
        const auto name=".rloop-replay-tmp-"+std::to_string(time)+"-"+std::to_string(serial.fetch_add(1));
        auto candidate=directory/name;
        std::error_code ec;
        if(fs::create_directory(candidate,ec)) { temp.path=std::move(candidate); return true; }
        if(ec&&ec!=std::errc::file_exists) return fail(error,"Cannot create replay staging directory",ec);
    }
    return fail(error,"Cannot allocate replay staging directory");
}
} // namespace replay_files_detail

std::string replayFilenamePrefix(ReplayFileSource source,RobotType a,RobotType b) {
    using namespace replay_files_detail;
    const auto* x=role(a); const auto* y=role(b);
    if(!*x||!*y) return {};
    std::string prefix;
    switch(source) {
    case ReplayFileSource::Game: break;
    case ReplayFileSource::Training: prefix="(RL Training) "; break;
    case ReplayFileSource::Evaluation: prefix="(RL Evaluation) "; break;
    default: return {};
    }
    return prefix+x+" vs "+y+" #";
}

bool saveReplayFile(const std::filesystem::path& directory,ReplayFileSource source,
                    const ReplayV1& replay,const std::string& mapId,const MapConfig& map,
                    std::filesystem::path& published,std::string& error) {
    using namespace replay_files_detail;
    error.clear();
    if(!verifyReplay(replay,mapId,map,error)) return false;
    const auto& robots=replay.header.config.robots;
    const auto prefix=replayFilenamePrefix(source,robots[0].type,robots[1].type);
    if(prefix.empty()||directory.empty()) return fail(error,"Invalid replay destination or source");
    std::error_code ec;
    fs::create_directories(directory,ec);
    if(ec) return fail(error,"Cannot create replay directory",ec);
    TempDir temp;
    if(!makeTemp(directory,temp,error)) return false;
    const auto staged=temp.path/"recording.tmp";
    {
        std::ofstream out(staged,std::ios::binary|std::ios::trunc);
        if(!out) return fail(error,"Cannot open staged replay");
        if(!writeReplay(out,replay,error)) return false;
        out.close();
        if(!out) return fail(error,"Cannot close staged replay");
    }
    for(int attempt=0;attempt<128;++attempt) {
        std::uint64_t n=0;
        if(!nextNumber(directory,prefix,n,error)) return false;
        auto target=directory/(prefix+std::to_string(n)+".rloopreplay");
        // A same-volume hard link atomically publishes an already closed file
        // and fails if the target exists. Unlike rename, it cannot replace a
        // competing writer's recording. Temp cleanup only removes our link.
        fs::create_hard_link(staged,target,ec);
        if(!ec) { published=std::move(target); return true; }
        if(ec!=std::errc::file_exists) return fail(error,"Cannot atomically publish replay",ec);
        ec.clear();
    }
    return fail(error,"Replay filename collision retry limit reached");
}
} // namespace rloop
