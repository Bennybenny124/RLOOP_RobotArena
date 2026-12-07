#include "CoreTankTeacher.h"
#include "CoreCombat.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr<<__LINE__<<": "<<#x<<'\n'; std::exit(1); } } while(false)

struct Idle : Controller {
    ActionV2 action(const WorldStateV3&,std::size_t) override { return {}; }
};
DecodedAction decide(TankTeacherController& teacher,const WorldStateV3& state,std::size_t player) {
    DecodedAction a;
    REQUIRE(decodeAction(teacher.action(state,player),a));
    return a;
}
double separation(const WorldStateV3& s) {
    return std::hypot(s.robots[0].position.x-s.robots[1].position.x,
                      s.robots[0].position.y-s.robots[1].position.y);
}
bool hasClearShot(const WorldStateV3& s,const ArenaConfig& c,std::size_t player) {
    auto self=s.robots[player];
    self.cooldownTicks=0;
    return evaluateAttack(self,c.robotTypes[0],s.robots[1-player],s.obstacles,true).code
        ==AttackResult::Hit;
}
void detour(ObstacleType obstacleType,std::size_t player) {
    ArenaConfig c; c.map.randomBoxCount=0;
    c.map.robots[0]={{-150,0},RobotType::Tank};
    c.map.robots[1]={{150,0},RobotType::Tank};
    c.map.obstacles={{1,obstacleType,{0,0},{40,110}}};
    // Explicit navigation fixture: preserve the 400 cm buffered target.
    c.robotTypes[0].attackRange=450;
    c.robotTypes[0].moveSpeed=300;
    c.robotTypes[0].attackDamage=hpScale;
    CoreArena arena; REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    TankTeacherController teacher(c); Idle idle;
    auto state=arena.state();
    auto a=decide(teacher,state,player);
    REQUIRE(a.attack==(obstacleType==ObstacleType::Movable));
    REQUIRE(a.movement.x!=0 || a.movement.y!=0);
    bool clear=false, hit=false;
    for(int i=0;i<240 && !arena.isTerminal();++i) {
        const auto step=player==0 ? stepControllers(arena,teacher,idle)
                                  : stepControllers(arena,idle,teacher);
        REQUIRE(step.status==StepStatus::Advanced);
        for(const auto& e:step.events)
            if(e.kind==EventKind::Attack && e.player==player && e.resultCode==AttackResult::Hit)
                hit=true;
        if(hasClearShot(step.state,c,player) && separation(step.state)<=400) clear=true;
        if(clear && hit) break;
    }
    REQUIRE(clear && hit);
    const auto final=arena.state();
    if(hasClearShot(final,c,player) && separation(final)<=400) {
        a=decide(teacher,final,player);
        REQUIRE(a.attack && a.movement.x==0 && a.movement.y==0);
    }
}
int main() {
    ArenaConfig c; c.map.randomBoxCount=0;
    c.map.obstacles.clear();
    c.map.robots={{{{-390,0},RobotType::Tank},{{390,0},RobotType::Tank}}};
    // Explicit navigation fixture: preserve the 400 cm buffered target.
    c.robotTypes[0].attackRange=450;
    c.robotTypes[0].moveSpeed=300;
    c.robotTypes[0].attackDamage=hpScale;
    CoreArena arena; REQUIRE(arena.reset(1,c)==ResetStatus::Ready);
    TankTeacherController teacher(c); Idle idle;
    auto state=arena.state();
    auto a=decide(teacher,state,0);
    REQUIRE(!a.attack && a.movement.x>0);
    REQUIRE(decide(teacher,state,1).movement.x<0);
    bool fired=false;
    for(int i=0;i<180;++i) {
        const auto step=stepControllers(arena,teacher,idle);
        for(const auto& e:step.events)
            if(e.kind==EventKind::Attack && e.player==0 && e.resultCode==AttackResult::Hit)
                fired=true;
    }
    state=arena.state();
    REQUIRE(fired && separation(state)<=400 && separation(state)>390);
    a=decide(teacher,state,0);
    REQUIRE(a.attack && a.movement.x==0 && a.movement.y==0);
    state.robots[0].cooldownTicks=10;
    REQUIRE(decide(teacher,state,0).attack);
    // Enemy moved away: chase again even while still in nominal range.
    state.robots[1].position.x+=35;
    a=decide(teacher,state,0);
    REQUIRE(a.attack && a.movement.x>0);
    // Custom ability range must override fixture values.
    c.robotTypes[0].attackRange=350;
    TankTeacherController shorter(c);
    REQUIRE(!decide(shorter,state,0).attack);
    // Fixed and movable cover, both sides.
    detour(ObstacleType::Fixed,0);
    detour(ObstacleType::Movable,1);
    // An impassable arena-spanning wall: no invalid movement or fire request.
    c.map.robots[0].spawn={-150,0}; c.map.robots[1].spawn={150,0};
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{40,550}}};
    REQUIRE(arena.reset(2,c)==ResetStatus::Ready);
    TankTeacherController trapped(c);
    REQUIRE(!decide(trapped,arena.state(),0).attack);
    REQUIRE(trapped.action(arena.state(),2).value==0);
    std::cout<<"tank teacher passed\n";
}
