#include "CoreArena.h"
#include "CoreKinematics.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <utility>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)
bool near(double a,double b) { return std::abs(a-b)<1e-6; }
bool nearV(Vec2 v,double x,double y) { return near(v.x,x) && near(v.y,y); }
bool same(Vec2 a,Vec2 b) { return a.x==b.x && a.y==b.y; }
bool zero(Vec2 v) { return v.x==0 && v.y==0; }

// Small-number fixture shared with test_kinematics: 1 Hz, speed 10, half extent 5,
// so velocity equals displacement per tick.
ArenaConfig fixture() {
    ArenaConfig c; c.map.randomBoxCount=0; c.map.obstacles.clear(); c.tickRateHz=1; c.maxTicks=20; c.boxSpeedCap=5;
    c.robotTypes[0].moveSpeed=10; c.robotTypes[0].halfExtent=5;
    c.map.robots={{{{-10,0},RobotType::Tank},{{200,200},RobotType::Tank}}};
    return c;
}
ObstacleStateV1 box(unsigned id,double x,double y=0) { return {id,ObstacleType::Movable,{x,y},{5,5}}; }

// Expected realized velocity, computed from two snapshots the same way Core does.
Vec2 realized(const WorldStateV3& before,const WorldStateV3& after,std::size_t i) {
    const double hz=static_cast<double>(after.tickRateHz);
    return {(after.robots[i].position.x-before.robots[i].position.x)*hz,
            (after.robots[i].position.y-before.robots[i].position.y)*hz};
}

int main() {
    ArenaConfig fixedDefault; fixedDefault.map.randomBoxCount=0;
    // Schema versions: state and step result are v3; actions and events are unchanged.
    REQUIRE(WorldStateV3::schemaVersion==3 && StepResultV3::schemaVersion==3);
    REQUIRE(EventV2::schemaVersion==2 && ActionV2::schemaVersion==2);

    CoreArena a;
    // Before reset the snapshot is the default one, with zero velocity.
    REQUIRE(zero(a.state().robots[0].velocity) && zero(a.state().robots[1].velocity));
    {
        const auto r=a.step({});
        REQUIRE(r.status==StepStatus::NotInitialized);
        REQUIRE(zero(r.state.robots[0].velocity) && zero(r.state.robots[1].velocity));
    }

    // Zero after reset; free cardinal and diagonal moves at the default 60 Hz.
    ArenaConfig d; d.map.randomBoxCount=0;
    d.map.obstacles.clear();
    d.map.robots={{{{-390,0},RobotType::Tank},{{390,0},RobotType::Scout}}};
    REQUIRE(a.reset(1,d)==ResetStatus::Ready);
    REQUIRE(zero(a.state().robots[0].velocity) && zero(a.state().robots[1].velocity));
    const double tank=d.robotTypes[0].moveSpeed, scout=d.robotTypes[1].moveSpeed;
    const double tankDiag=tank/std::sqrt(2.0), scoutDiag=scout/std::sqrt(2.0);
    struct Dir { int move; double x,y; };
    const Dir dirs[]={{1,0,1},{3,1,0},{5,0,-1},{7,-1,0}};
    const double r2=1/std::sqrt(2.0);
    const Dir diags[]={{2,r2,r2},{4,r2,-r2},{6,-r2,-r2},{8,-r2,r2}};
    for(const auto& dir:dirs) {
        REQUIRE(a.reset(1,d)==ResetStatus::Ready);
        const auto s=a.step({{{dir.move*2},{dir.move*2}}}).state;
        REQUIRE(nearV(s.robots[0].velocity,tank*dir.x,tank*dir.y));
        REQUIRE(nearV(s.robots[1].velocity,scout*dir.x,scout*dir.y));
    }
    for(const auto& dir:diags) {
        REQUIRE(a.reset(1,d)==ResetStatus::Ready);
        const auto s=a.step({{{dir.move*2},{dir.move*2}}}).state;
        REQUIRE(nearV(s.robots[0].velocity,tankDiag*(dir.x>0?1:-1),tankDiag*(dir.y>0?1:-1)));
        REQUIRE(nearV(s.robots[1].velocity,scoutDiag*(dir.x>0?1:-1),scoutDiag*(dir.y>0?1:-1)));
    }
    // Ranged speed, attack bit does not matter, and the step result equals state().
    d.map.robots[1].type=RobotType::Ranged;
    REQUIRE(a.reset(1,d)==ResetStatus::Ready);
    {
        const auto r=a.step({{{0},{15}}}); // P1 west+attack
        REQUIRE(nearV(r.state.robots[1].velocity,-d.robotTypes[2].moveSpeed,0));
        REQUIRE(zero(r.state.robots[0].velocity));
        REQUIRE(same(r.state.robots[1].velocity,a.state().robots[1].velocity));
    }
    // Velocity comes from the last tick only: stopping returns it to zero, no filtering.
    REQUIRE(a.reset(1,fixedDefault)==ResetStatus::Ready);
    a.step({{{6},{14}}});
    REQUIRE(!zero(a.state().robots[0].velocity));
    REQUIRE(zero(a.step({}).state.robots[0].velocity));
    // reset clears a nonzero velocity from the previous match.
    a.step({{{6},{14}}});
    REQUIRE(!zero(a.state().robots[0].velocity));
    REQUIRE(a.reset(2,fixedDefault)==ResetStatus::Ready);
    REQUIRE(zero(a.state().robots[0].velocity) && zero(a.state().robots[1].velocity));

    const double comp=10/std::sqrt(2.0);
    // Direct outer-wall sliding restores full tangent speed (right wall, W+D).
    auto c=fixture(); c.map.robots[0].spawn={645,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    auto s=a.step({{{8},{0}}}).state;
    REQUIRE(nearV(s.robots[0].velocity,0,-10));
    // Sliding along fixed cover also restores full tangent speed.
    c=fixture(); c.map.robots[0].spawn={-10,0}; c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,5}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(nearV(s.robots[0].velocity,0,-10));
    // Blocked head-on by fixed cover or by the wall -> zero.
    c=fixture(); c.map.robots[0].spawn={-10,0}; c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,5}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(zero(s.robots[0].velocity));
    c=fixture(); c.map.robots[0].spawn={645,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(zero(s.robots[0].velocity));
    // Pushing a box reports the post-slowdown vector (10 * 0.5), not the commanded one.
    c=fixture(); c.map.obstacles={box(1,0)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(nearV(s.robots[0].velocity,5,0) && near(s.obstacles[0].center.x,5));
    // Diagonal push keeps the slowed vector too.
    c=fixture(); c.map.obstacles={box(1,0)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{4},{0}}}).state;
    REQUIRE(nearV(s.robots[0].velocity,comp/2,comp/2));
    // Head-on robot contact -> both zero.
    c=fixture(); c.map.robots[0].spawn={-10,0}; c.map.robots[1].spawn={0,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{14}}}).state;
    REQUIRE(zero(s.robots[0].velocity) && zero(s.robots[1].velocity));
    // Mirror scenario produces swapped values.
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{12}}}).state;
    auto mirrored=c; std::swap(mirrored.map.robots[0],mirrored.map.robots[1]);
    CoreArena b; REQUIRE(b.reset(1,mirrored)==ResetStatus::Ready);
    const auto m=b.step({{{12},{8}}}).state;
    REQUIRE(same(m.robots[0].velocity,s.robots[1].velocity));
    REQUIRE(same(m.robots[1].velocity,s.robots[0].velocity));

    // Rejected steps leave the snapshot, including velocity, unchanged.
    REQUIRE(a.reset(1,fixedDefault)==ResetStatus::Ready);
    const auto moved=a.step({{{6},{14}}}).state;
    REQUIRE(!zero(moved.robots[0].velocity));
    auto bad=a.step({{{6},{18}}});
    REQUIRE(bad.status==StepStatus::InvalidAction);
    REQUIRE(same(bad.state.robots[0].velocity,moved.robots[0].velocity));
    REQUIRE(same(a.state().robots[1].velocity,moved.robots[1].velocity));
    c=fixture(); c.maxTicks=2;
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    a.step({{{6},{0}}}); const auto last=a.step({{{6},{0}}});
    REQUIRE(last.state.result!=MatchResult::Running && !zero(last.state.robots[0].velocity));
    const auto terminal=a.step({{{14},{0}}});
    REQUIRE(terminal.status==StepStatus::Terminal);
    REQUIRE(same(terminal.state.robots[0].velocity,last.state.robots[0].velocity));
    // A rejected reset does not touch the current velocity either.
    REQUIRE(a.reset(1,fixedDefault)==ResetStatus::Ready);
    a.step({{{6},{14}}});
    const auto beforeBad=a.state();
    auto badConfig=ArenaConfig{}; badConfig.tickRateHz=0;
    REQUIRE(a.reset(1,badConfig)==ResetStatus::InvalidConfig);
    REQUIRE(same(a.state().robots[0].velocity,beforeBad.robots[0].velocity));

    // MovementLimited: the conservative fallback fires when the contact solver runs out of
    // its event budget. This three-box scene was found by searching crowded random scenes
    // (about 1 step in 8000 hit it) and minimized; it is stable under ~1e-9 relative
    // perturbation, so it does not depend on last-bit rounding. A limited step still reports
    // the displacement that was realized before the freeze, so velocity must NOT be zero.
    {
        ArenaConfig c; c.map.randomBoxCount=0; c.tickRateHz=2; c.maxTicks=100;
        c.map.width=70; c.map.height=120; c.boxSpeedCap=160; c.pushSpeedMultiplier=0.45;
        c.robotTypes[0].halfExtent=5; c.robotTypes[0].moveSpeed=110; // Tank
        c.robotTypes[1].halfExtent=5; c.robotTypes[1].moveSpeed=580; // Scout
        c.map.robots={{{{20,30},RobotType::Tank},{{28.5,-10},RobotType::Scout}}};
        c.map.obstacles={{16,ObstacleType::Movable,{5,20},{10,10}},
                         {17,ObstacleType::Movable,{5,40},{10,5}},
                         {21,ObstacleType::Movable,{5,5},{10,5}}};
        CoreArena m1,m2;
        REQUIRE(m1.reset(1,c)==ResetStatus::Ready && m2.reset(1,c)==ResetStatus::Ready);
        const auto before=m1.state();
        const auto r=m1.step({{{13},{16}}}); // P0 south-west + attack, P1 north-west
        REQUIRE(r.status==StepStatus::Advanced);
        int limitedEvents=0;
        for(const auto& e:r.events) if(e.kind==EventKind::MovementLimited) ++limitedEvents;
        REQUIRE(limitedEvents==1);
        bool anyMoved=false;
        for(std::size_t i=0;i<2;++i) {
            REQUIRE(same(r.state.robots[i].velocity,realized(before,r.state,i)));
            anyMoved=anyMoved || !zero(r.state.robots[i].velocity);
        }
        REQUIRE(anyMoved); // partial advance before the freeze: "limited => zero velocity" would be wrong
        // The freeze never leaves anything interpenetrating.
        for(std::size_t i=0;i<2;++i) {
            const Vec2 h{r.state.robots[i].halfExtent,r.state.robots[i].halfExtent};
            for(const auto& o:r.state.obstacles) REQUIRE(!overlaps(r.state.robots[i].position,h,o.center,o.halfExtent));
        }
        for(std::size_t i=0;i<r.state.obstacles.size();++i)
            for(std::size_t j=i+1;j<r.state.obstacles.size();++j)
                REQUIRE(!overlaps(r.state.obstacles[i].center,r.state.obstacles[i].halfExtent,
                                  r.state.obstacles[j].center,r.state.obstacles[j].halfExtent));
        // Deterministic, and state() agrees with the step result.
        const auto r2=m2.step({{{13},{16}}});
        for(std::size_t i=0;i<2;++i) {
            REQUIRE(same(r.state.robots[i].velocity,r2.state.robots[i].velocity));
            REQUIRE(same(m1.state().robots[i].velocity,r.state.robots[i].velocity));
        }
    }

    // Realized-displacement invariant over a long congested scripted run: every step,
    // velocity equals (position change) * tickRateHz exactly.
    ArenaConfig busy; busy.maxTicks=900;
    busy.map.width=500; busy.map.height=400;
    busy.map.robots={{{{-150,0},RobotType::Tank},{{150,0},RobotType::Scout}}};
    busy.map.obstacles={{1,ObstacleType::Fixed,{0,0},{25,25}},
        {2,ObstacleType::Movable,{-60,60},{25,25}},{3,ObstacleType::Movable,{-110,60},{25,25}},
        {4,ObstacleType::Movable,{70,-50},{25,25}},{5,ObstacleType::Fixed,{100,100},{30,20}}};
    CoreArena x,y; REQUIRE(x.reset(7,busy)==ResetStatus::Ready && y.reset(7,busy)==ResetStatus::Ready);
    std::uint32_t lcg=12345;
    for(int t=0;t<900;++t) {
        lcg=lcg*1664525u+1013904223u;
        const int a0=static_cast<int>((lcg>>8)%18), a1=static_cast<int>((lcg>>16)%18);
        const auto before=x.state();
        const auto rx=x.step({{{a0},{a1}}}); const auto ry=y.step({{{a0},{a1}}});
        REQUIRE(rx.status==StepStatus::Advanced);
        for(std::size_t i=0;i<2;++i) {
            REQUIRE(same(rx.state.robots[i].velocity,realized(before,rx.state,i)));
            REQUIRE(same(rx.state.robots[i].velocity,ry.state.robots[i].velocity)); // determinism
        }
        if(rx.state.result!=MatchResult::Running) break;
    }
    std::cout << "velocity passed\n";
}
