#include "CoreScoutTeacher.h"
#include "CoreCombat.h"
#include "CoreKinematics.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)
struct Idle : Controller {
    ActionV2 action(const WorldStateV3&,std::size_t) override { return {}; }
};
DecodedAction decide(ScoutTeacherController& t,const WorldStateV3& s,std::size_t p) {
    DecodedAction a;
    REQUIRE(decodeAction(t.action(s,p),a));
    return a;
}
void detour(ObstacleType type,std::size_t player) {
    ArenaConfig c;
    c.map.robots[player]={{-150,0},RobotType::Scout};
    c.map.robots[1-player]={{150,0},RobotType::Tank};
    c.map.obstacles={{1,type,{0,0},{40,110}}};
    CoreArena arena;
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    ScoutTeacherController teacher(c); Idle idle;
    REQUIRE(!decide(teacher,arena.state(),player).attack);
    bool hit=false;
    for(int i=0;i<240 && !hit;++i) {
        const auto step=player==0 ? stepControllers(arena,teacher,idle) : stepControllers(arena,idle,teacher);
        for(const auto& e:step.events) if(e.kind==EventKind::Attack && e.player==player) {
            REQUIRE(e.resultCode==AttackResult::Hit);
            hit=true;
        }
    }
    REQUIRE(hit);
}
int main() {
    ArenaConfig c;
    c.map.robots[0]={{-390,0},RobotType::Scout};
    c.map.robots[1]={{390,0},RobotType::Tank};
    CoreArena arena; REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    ScoutTeacherController teacher(c); Idle idle;
    auto a=decide(teacher,arena.state(),0);
    REQUIRE(!a.attack && a.movement.x>0);
    bool hit=false;
    for(int i=0;i<180 && !hit;++i) {
        const auto step=stepControllers(arena,teacher,idle);
        for(const auto& e:step.events) if(e.kind==EventKind::Attack && e.player==0) {
            REQUIRE(e.resultCode==AttackResult::Hit);
            hit=true;
        }
    }
    REQUIRE(hit);
    auto s=arena.state();
    REQUIRE(s.robots[0].cooldownTicks>0);
    a=decide(teacher,s,0);
    REQUIRE(!a.attack && a.movement.x<0);
    // End cooldown while behind; then exact equality; then a one-unit lead.
    s.tick+=s.robots[0].cooldownTicks;
    s.robots[0].cooldownTicks=0;
    s.robots[0].hp=60*hpScale; s.robots[1].hp=120*hpScale;
    REQUIRE(!decide(teacher,s,0).attack);
    ++s.tick; s.robots[1].hp=100*hpScale;
    REQUIRE(!decide(teacher,s,0).attack);
    ++s.tick; ++s.robots[0].hp;
    REQUIRE(decide(teacher,s,0).attack);
    // After re-entry a lower ratio alone does not interrupt pursuit.
    ++s.tick; s.robots[0].hp=50*hpScale;
    REQUIRE(decide(teacher,s,0).attack);
    // Reset clears retreat phase, including same seed.
    s.robots[0].cooldownTicks=4; ++s.tick;
    REQUIRE(!decide(teacher,s,0).attack);
    teacher.reset(); s.robots[0].cooldownTicks=0; ++s.tick;
    REQUIRE(decide(teacher,s,0).attack);
    detour(ObstacleType::Fixed,0);
    detour(ObstacleType::Movable,1);
    // Close to a cover edge: all nine opponent movements must be full hits.
    c.map.robots[0]={{-100,0},RobotType::Scout};
    c.map.robots[1]={{100,0},RobotType::Tank};
    c.map.obstacles={{1,ObstacleType::Movable,{0,2},{20,1}}};
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=ScoutTeacherController(c);
    s=arena.state();
    REQUIRE(!decide(teacher,s,0).attack);
    // Fixed wall is valid shelter even within enemy range.
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{20,100}}};
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=ScoutTeacherController(c);
    s=arena.state(); s.robots[0].cooldownTicks=10;
    a=decide(teacher,s,0);
    REQUIRE(!a.attack && a.movement.x==0 && a.movement.y==0);
    REQUIRE(teacher.action(s,2).value==0);
    std::cout<<"scout teacher passed\n";
}
