#include "CoreRangedTeacher.h"
#include "CoreCombat.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)
struct Idle : Controller {
    ActionV2 action(const WorldStateV3&,std::size_t) override { return {}; }
};
DecodedAction decide(RangedTeacherController& t,const WorldStateV3& s,std::size_t p) {
    DecodedAction a;
    REQUIRE(decodeAction(t.action(s,p),a));
    return a;
}
double separation(const WorldStateV3& s) {
    return std::hypot(s.robots[0].position.x-s.robots[1].position.x,
                      s.robots[0].position.y-s.robots[1].position.y);
}
void openArena(std::size_t player) {
    ArenaConfig c;
    c.map.robots[player]={{-390,0},RobotType::Ranged};
    c.map.robots[1-player]={{390,0},RobotType::Tank};
    auto& type=c.robotTypes[static_cast<std::size_t>(RobotType::Ranged)];
    type.attackDamage=hpScale;
    CoreArena arena; REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    RangedTeacherController teacher(c); Idle idle;
    auto s=arena.state();
    auto a=decide(teacher,s,player);
    REQUIRE(a.movement.x>0 && !a.attack);
    // Inclusive attack range but pursuit at the exact boundary.
    s.robots[player].position.x=s.robots[1-player].position.x-type.attackRange;
    a=decide(teacher,s,player);
    REQUIRE(a.movement.x>0 && a.attack);
    // Below range, move away and request fire even during cooldown.
    s.robots[player].position.x=s.robots[1-player].position.x-300;
    s.robots[player].cooldownTicks=20;
    a=decide(teacher,s,player);
    REQUIRE(a.movement.x<0 && a.attack);
    REQUIRE(teacher.action(s,player).value==teacher.action(s,player).value);
    // Follow the real Core until the teacher is in range; it should then
    // remain in range of a still opponent while repeatedly firing.
    bool fired=false, entered=false;
    for(int i=0;i<180;++i) {
        const auto step=player==0 ? stepControllers(arena,teacher,idle) :
                                   stepControllers(arena,idle,teacher);
        REQUIRE(step.status==StepStatus::Advanced);
        if(entered) REQUIRE(separation(step.state)<type.attackRange);
        if(separation(step.state)<type.attackRange) entered=true;
        for(const auto& e:step.events) if(e.kind==EventKind::Attack && e.player==player &&
                                        e.resultCode!=AttackResult::OnCooldown) {
            REQUIRE(e.resultCode==AttackResult::Hit);
            fired=true;
        }
    }
    REQUIRE(fired && entered);
    REQUIRE(separation(arena.state())>type.attackRange-10);
    // Invalid player and wrong archetype.
    REQUIRE(teacher.action(arena.state(),2).value==0);
    REQUIRE(teacher.action(arena.state(),1-player).value==0);
}
void coverDetour(ObstacleType obstacleType) {
    ArenaConfig c;
    c.map.robots[0]={{-150,0},RobotType::Ranged};
    c.map.robots[1]={{150,0},RobotType::Tank};
    c.map.obstacles={{1,obstacleType,{0,0},{40,110}}};
    c.robotTypes[2].attackRange=450;
    c.robotTypes[2].attackDamage=hpScale;
    CoreArena arena; REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    RangedTeacherController teacher(c); Idle idle;
    auto a=decide(teacher,arena.state(),0);
    REQUIRE(a.attack==(obstacleType==ObstacleType::Movable));
    REQUIRE(a.movement.x!=0 || a.movement.y!=0);
    bool clear=false,hit=false;
    for(int i=0;i<360 && !hit;++i) {
        const auto step=stepControllers(arena,teacher,idle);
        REQUIRE(separation(step.state)<c.robotTypes[2].attackRange);
        if(!computeLineOfSight(step.state.robots[0].position,step.state.robots[1].position,
                              step.state.obstacles).blockedByFixed &&
           computeLineOfSight(step.state.robots[0].position,step.state.robots[1].position,
                             step.state.obstacles).movableCrossed==0) clear=true;
        for(const auto& e:step.events) if(e.kind==EventKind::Attack && e.player==0 &&
                                           e.resultCode==AttackResult::Hit) hit=true;
    }
    if(!clear || !hit) {
        const auto s=arena.state();
        std::cerr<<"cover="<<static_cast<int>(obstacleType)<<" clear="<<clear
                 <<" hit="<<hit<<" position=("<<s.robots[0].position.x<<","
                 <<s.robots[0].position.y<<") distance="<<separation(s)<<'\n';
    }
    REQUIRE(clear && hit);
}
int main() {
    openArena(0);
    openArena(1);
    coverDetour(ObstacleType::Fixed);
    coverDetour(ObstacleType::Movable);
    // A spanning box prevents a clear shot at every reachable position:
    // reduced damage still has priority over no shot; retreat and fire.
    ArenaConfig c;
    c.map.width=800; c.map.height=400;
    c.map.robots[0]={{-120,0},RobotType::Ranged};
    c.map.robots[1]={{120,0},RobotType::Tank};
    c.map.obstacles={{1,ObstacleType::Movable,{0,0},{30,200}}};
    c.robotTypes[2].attackRange=450;
    CoreArena arena; REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    RangedTeacherController teacher(c);
    auto a=decide(teacher,arena.state(),0);
    REQUIRE(a.attack && a.movement.x<0);
    // Same geometry with an impenetrable wall: cannot shoot, but retreat.
    c.map.obstacles[0].type=ObstacleType::Fixed;
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=RangedTeacherController(c);
    a=decide(teacher,arena.state(),0);
    REQUIRE(!a.attack && a.movement.x<0);
    // No movement speed: fire if attackable, otherwise stop.
    c.map.obstacles.clear();
    c.robotTypes[2].moveSpeed=0;
    REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    teacher=RangedTeacherController(c);
    a=decide(teacher,arena.state(),0);
    REQUIRE(a.attack && a.movement.x==0 && a.movement.y==0);
    std::cout<<"ranged teacher passed\n";
}
