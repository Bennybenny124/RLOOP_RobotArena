#include "CoreReplayFiles.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace rloop;
namespace fs=std::filesystem;
#define REQUIRE(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)
int main() {
    ArenaConfig c; c.maxTicks=2;
    CoreArena a; REQUIRE(a.reset(42,c)==ResetStatus::Ready);
    ReplayRecorder recorder; std::string error;
    const std::array<ReplayControllerV1,2> controllers{{{"teacher","",""},{"human","",""}}};
    REQUIRE(recorder.begin("default",c.map,c,controllers,a.state(),error));
    const ActionsV2 idle{{{0},{0}}};
    while(!a.isTerminal()) REQUIRE(recorder.append(idle,a.step(idle),error));
    ReplayV1 r; REQUIRE(recorder.takeCompleted(r));
    const auto dir=fs::temp_directory_path()/("rloop-files-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(fs::create_directory(dir));
    struct Cleanup { fs::path p; ~Cleanup(){ std::error_code ec; fs::remove_all(p,ec); } } cleanup{dir};
    REQUIRE(replayFilenamePrefix(ReplayFileSource::Game,RobotType::Tank,RobotType::Scout)=="Tank vs Scout #");
    fs::path path;
    REQUIRE(saveReplayFile(dir,ReplayFileSource::Game,r,"default",c.map,path,error));
    REQUIRE(path.filename()=="Ranged vs Scout #1.rloopreplay");
    { std::ofstream reserved(dir/"ranged vs scout #7.rloopreplay"); reserved<<"reserved"; }
    REQUIRE(saveReplayFile(dir,ReplayFileSource::Game,r,"default",c.map,path,error));
    REQUIRE(path.filename()=="Ranged vs Scout #8.rloopreplay");
    REQUIRE(saveReplayFile(dir,ReplayFileSource::Training,r,"default",c.map,path,error));
    REQUIRE(path.filename()=="(RL Training) Ranged vs Scout #1.rloopreplay");
    REQUIRE(saveReplayFile(dir,ReplayFileSource::Evaluation,r,"default",c.map,path,error));
    REQUIRE(path.filename()=="(RL Evaluation) Ranged vs Scout #1.rloopreplay");
    std::ifstream in(path,std::ios::binary); ReplayV1 got;
    REQUIRE(readReplay(in,got,error)&&verifyReplay(got,"default",c.map,error));
    in.close();
    auto bad=r; bad.header.seed=43;
    const auto previous=path;
    REQUIRE(!saveReplayFile(dir,ReplayFileSource::Game,bad,"default",c.map,path,error)&&path==previous);
    for(const auto& e:fs::directory_iterator(dir)) REQUIRE(!e.is_directory());
    std::cout<<"replay files passed\n";
}
