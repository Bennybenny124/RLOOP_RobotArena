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
    ArenaConfig c; c.map.randomBoxCount=0;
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
    ArenaConfig c; c.map.randomBoxCount=0;
    c.map.obstacles.clear();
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
    s.robots[0].hp=s.robots[0].maxHp/2; s.robots[1].hp=s.robots[1].maxHp*3/5;
    REQUIRE(!decide(teacher,s,0).attack);
    ++s.tick; s.robots[1].hp=s.robots[1].maxHp/2;
    REQUIRE(!decide(teacher,s,0).attack);
    ++s.tick; ++s.robots[0].hp;
    REQUIRE(decide(teacher,s,0).attack);
    // Both full is a special case, but never interrupts cooldown.
    ++s.tick; s.robots[0].cooldownTicks=2;
    s.robots[0].hp=s.robots[0].maxHp; s.robots[1].hp=s.robots[1].maxHp;
    REQUIRE(!decide(teacher,s,0).attack);
    ++s.tick; s.robots[0].cooldownTicks=0;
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
    // Close to a cover edge: a clear current ray is not enough. If the
    // teacher chooses a move-and-fire action, every opponent move must hit.
    c.map.robots[0]={{-100,0},RobotType::Scout};
    c.map.robots[1]={{100,0},RobotType::Tank};
    c.map.obstacles={{1,ObstacleType::Movable,{0,2},{20,1}}};
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=ScoutTeacherController(c);
    s=arena.state();
    const auto chosen=teacher.action(s,0);
    if(chosen.value%2) for(int m=0;m<9;++m) {
        REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
        const auto step=arena.step({chosen,ActionV2{m*2}});
        bool full=false;
        for(const auto& e:step.events) if(e.kind==EventKind::Attack && e.player==0)
            full=e.resultCode==AttackResult::Hit;
        REQUIRE(full);
    }
    // Neither fixed cover nor the old distance buffer is a stopping
    // condition. Remain protected and seek the farthest reachable position.
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{20,100}}};
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=ScoutTeacherController(c);
    s=arena.state(); s.robots[0].cooldownTicks=100;
    const auto initial=s.robots[0].position;
    const double target=c.robotTypes[0].attackRange+50.0;
    auto separation=[](const WorldStateV3& world) {
        return std::hypot(world.robots[0].position.x-world.robots[1].position.x,
                          world.robots[0].position.y-world.robots[1].position.y);
    };
    for(int i=0;i<100 && separation(s)<target;++i) {
        a=decide(teacher,s,0);
        REQUIRE(!a.attack);
        DecodedActions actions{}; actions[0]=a;
        const auto moved=resolveMovement(c,s.robots,s.obstacles,actions);
        s.robots[0].position=moved.positions[0];
        ++s.tick;
        REQUIRE(computeLineOfSight(s.robots[0].position,s.robots[1].position,s.obstacles).blockedByFixed
                || separation(s)>c.robotTypes[0].attackRange);
    }
    REQUIRE(separation(s)>=target);
    REQUIRE(s.robots[0].position.x<initial.x);
    const double atBuffer=separation(s);
    a=decide(teacher,s,0);
    REQUIRE(!a.attack && (a.movement.x!=0 || a.movement.y!=0));
    // Keep recovering even after cooldown if the HP ratio is behind.
    s.robots[0].cooldownTicks=0;
    s.robots[0].hp=30*hpScale; s.robots[1].hp=150*hpScale;
    const double hw=s.width/2-s.robots[0].halfExtent;
    const double hh=s.height/2-s.robots[0].halfExtent;
    const double maximum=std::hypot(hw+std::abs(s.robots[1].position.x),
                                    hh+std::abs(s.robots[1].position.y));
    for(int i=0;i<240 && separation(s)<maximum-1e-5;++i) {
        a=decide(teacher,s,0);
        REQUIRE(!a.attack);
        DecodedActions actions{}; actions[0]=a;
        const auto moved=resolveMovement(c,s.robots,s.obstacles,actions);
        s.robots[0].position=moved.positions[0];
        ++s.tick;
        REQUIRE(computeLineOfSight(s.robots[0].position,s.robots[1].position,s.obstacles).blockedByFixed
                || separation(s)>c.robotTypes[0].attackRange);
        if(a.movement.x==0 && a.movement.y==0) break;
    }
    REQUIRE(separation(s)>atBuffer+100);
    REQUIRE(separation(s)>=maximum-1e-5);
    a=decide(teacher,s,0);
    REQUIRE(!a.attack && a.movement.x==0 && a.movement.y==0);
    // The original recovery termination is unchanged even at the farthest corner.
    ++s.tick; s.robots[0].hp=s.robots[0].maxHp;
    a=decide(teacher,s,0);
    REQUIRE(!a.attack && (a.movement.x!=0 || a.movement.y!=0));
    // In a narrow arena with no attainable buffered distance, move as
    // far from the opponent as protected geometry allows.
    c.map.width=400; c.map.height=300;
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{20,150}}};
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=ScoutTeacherController(c);
    s=arena.state(); s.robots[0].cooldownTicks=10;
    a=decide(teacher,s,0);
    REQUIRE(!a.attack && (a.movement.x!=0 || a.movement.y!=0));
    REQUIRE(teacher.action(s,2).value==0);
    // A Scout already outside the old safety radius in an open arena
    // must still flee, for either player slot. The default shared
    // buffered retreat remains unchanged for other callers.
    c=ArenaConfig{}; c.map.randomBoxCount=0;
    c.map.obstacles.clear();
    for(std::size_t player=0;player<2;++player) {
        c.map.robots[player]={{-300,0},RobotType::Scout};
        c.map.robots[1-player]={{300,0},RobotType::Tank};
        REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
        teacher=ScoutTeacherController(c);
        s=arena.state();
        s.robots[player].cooldownTicks=10;
        REQUIRE(separation(s)>c.robotTypes[0].attackRange+50);
        a=decide(teacher,s,player);
        REQUIRE(!a.attack && a.movement.x<0);
    }
    std::cout<<"scout teacher passed\n";
}
