#include "CoreArena.h"
#include "CoreKinematics.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <algorithm>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)
bool near(double a,double b) { return std::abs(a-b)<1e-6; }
ArenaConfig fixture() {
    ArenaConfig c; c.map.randomBoxCount=0; c.map.obstacles.clear(); c.tickRateHz=1; c.maxTicks=20; c.boxSpeedCap=5;
    c.robotTypes[0].moveSpeed=10; c.robotTypes[0].halfExtent=5;
    c.map.robots={{{{-10,0},RobotType::Tank},{{200,200},RobotType::Tank}}};
    return c;
}
ObstacleStateV1 box(unsigned id,double x,double y=0) { return {id,ObstacleType::Movable,{x,y},{5,5}}; }
int main() {
    const auto v=clampPushVelocity({3+4,4+3},5);
    REQUIRE(near(v.x,5/std::sqrt(2.0)) && near(v.y,5/std::sqrt(2.0)));
    CoreArena a; auto c=fixture(); c.map.obstacles={box(1,0),box(2,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    auto s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-5));
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,15));
    s=a.step({}).state;
    REQUIRE(near(s.obstacles[0].center.x,5));
    c.map.obstacles.resize(1); REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state; REQUIRE(near(s.robots[0].position.x,-5));
    c.map.robots[1].spawn={10,0}; REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{14}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,0) && near(s.robots[0].position.x,-10) && near(s.robots[1].position.x,10));
    std::swap(c.map.robots[0],c.map.robots[1]); REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{14},{6}}}).state; REQUIRE(near(s.obstacles[0].center.x,0));
    c=fixture(); c.map.width=40; c.map.height=500; c.map.robots[1].spawn={0,200};
    c.map.obstacles={box(1,0),box(2,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state; REQUIRE(near(s.obstacles[1].center.x,15));
    s=a.step({{{6},{0}}}).state; REQUIRE(near(s.obstacles[1].center.x,15));
    REQUIRE(near(s.robots[0].position.x,-5));
    c=fixture(); c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,5}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state; REQUIRE(near(s.robots[0].position.x,-10));
    // High velocity cannot tunnel through a fixed box.
    c.map.robots[0].spawn={-100,0}; c.robotTypes[0].moveSpeed=500;
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state; REQUIRE(near(s.robots[0].position.x,-10));
    // Corner contact tangent/separation is not a push.
    c=fixture(); c.map.robots[0].spawn={-10,-10}; c.map.obstacles={box(1,0)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state; REQUIRE(near(s.obstacles[0].center.x,0));
    REQUIRE(near(s.robots[0].position.x,0));
    // Two independent pushers: actual (3,4)+(4,3) post-slowdown
    // contribution, clamped by vector norm, not per-axis.
    c=fixture(); c.map.robots[0].spawn={-15,0}; c.map.robots[1].spawn={0,-15};
    c.map.obstacles={{9,ObstacleType::Movable,{0,0},{10,10}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    // Exercise the internal solver directly for the exact non-discrete vectors.
    DecodedActions diagonal{{{{0.6,0.8},false},{{0.8,0.6},false}}};
    auto start=a.state();
    auto boxes=start.obstacles;
    resolveMovement(c,start.robots,boxes,diagonal);
    REQUIRE(near(boxes[0].center.x,5/std::sqrt(2.0)));
    REQUIRE(near(boxes[0].center.y,5/std::sqrt(2.0)));
    auto swapped=c; std::swap(swapped.map.robots[0],swapped.map.robots[1]);
    std::swap(diagonal[0],diagonal[1]);
    REQUIRE(a.reset(1,swapped)==ResetStatus::Ready);
    start=a.state();
    auto reverseBoxes=start.obstacles;
    resolveMovement(swapped,start.robots,reverseBoxes,diagonal);
    REQUIRE(near(reverseBoxes[0].center.x,boxes[0].center.x));
    REQUIRE(near(reverseBoxes[0].center.y,boxes[0].center.y));
    auto r=a.state();
    // Same direction contributions can increase speed, but never the cap.
    c=fixture(); c.boxSpeedCap=7; c.map.robots[0].spawn={-15,-5}; c.map.robots[1].spawn={-15,5};
    c.map.obstacles={{9,ObstacleType::Movable,{0,0},{10,10}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{6}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,7));
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[1].position.x,-10));
    // A previously separate box joins the chain at a swept contact.
    c=fixture(); c.map.obstacles={box(1,0),box(2,12)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,15));
    std::reverse(c.map.obstacles.begin(),c.map.obstacles.end());
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    r=a.step({{{6},{0}}}).state;
    REQUIRE(near(r.obstacles[1].center.x,s.obstacles[0].center.x));
    REQUIRE(near(r.obstacles[0].center.x,s.obstacles[1].center.x));
    // Touching but moving away does not slow the robot or move a box.
    c=fixture(); c.map.obstacles={box(1,0)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{14},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-20) && near(s.obstacles[0].center.x,0));
    // Direct static-wall contact discards the blocked input and restores
    // the surviving direction to full intended speed. Dynamic contacts
    // retain the original (possibly slowed) tangent.
    const double component=10/std::sqrt(2.0);
    const double fullSpeed=10;
    struct WallCase { Vec2 spawn; int action; Vec2 expected; };
    const WallCase wallCases[] = {
        {{645,0},8,{645,-fullSpeed}},    // right wall, W+D (+X,-Y)
        {{645,0},4,{645,fullSpeed}},     // right wall, S+D
        {{-645,0},12,{-645,-fullSpeed}}, // left wall, W+A
        {{-645,0},16,{-645,fullSpeed}},
        {{0,-545},8,{fullSpeed,-545}},
        {{0,-545},12,{-fullSpeed,-545}},
        {{0,545},4,{fullSpeed,545}},
        {{0,545},16,{-fullSpeed,545}}
    };
    for(const auto& wall:wallCases) {
        c=fixture(); c.map.robots[0].spawn=wall.spawn;
        REQUIRE(a.reset(1,c)==ResetStatus::Ready);
        const auto step=a.step({{{wall.action},{0}}});
        REQUIRE(near(step.state.robots[0].position.x,wall.expected.x));
        REQUIRE(near(step.state.robots[0].position.y,wall.expected.y));
        for(const auto& e:step.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    }
    // Contact reached partway through a tick: move diagonally until
    // impact, then at full tangent speed for only the remaining time.
    c=fixture(); c.map.robots[0].spawn={642,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    const double firstY=-3-(1-3/component)*fullSpeed;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,firstY));
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,firstY-fullSpeed));
    // Cardinal movement into the wall stops; moving away is unrestricted.
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,firstY-fullSpeed));
    s=a.step({{{14},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,635) && near(s.robots[0].position.y,firstY-fullSpeed));
    // At a corner, both blocked components are removed; one free
    // component can still move away from the corner.
    c=fixture(); c.map.robots[0].spawn={645,-545};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,-545));
    s=a.step({{{4},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,-545+fullSpeed));
    // Wall-blocked robot intent cannot inject a normal push into a box.
    // Its full tangent is slowed exactly once, like the cardinal input.
    c=fixture(); c.map.robots[0].spawn={645,0};
    c.map.obstacles={box(1,645,-10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,-fullSpeed/2));
    REQUIRE(near(s.obstacles[0].center.x,645) && near(s.obstacles[0].center.y,-10-fullSpeed/2));
    // The same wall input pushes a chain, honors an even lower box cap,
    // and never drags a tangential neighbor. Compare to cardinal W.
    c.boxSpeedCap=3;
    c.map.obstacles={box(1,645,-10),box(2,645,-20),box(3,635,-10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    const auto diagonalWall=a.step({{{8},{0}}});
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    const auto cardinalWall=a.step({{{10},{0}}});
    REQUIRE(near(diagonalWall.state.robots[0].position.x,645));
    REQUIRE(near(diagonalWall.state.robots[0].position.y,-3));
    REQUIRE(near(diagonalWall.state.robots[0].position.y,cardinalWall.state.robots[0].position.y));
    REQUIRE(near(diagonalWall.state.obstacles[0].center.y,-13));
    REQUIRE(near(diagonalWall.state.obstacles[1].center.y,-23));
    REQUIRE(near(diagonalWall.state.obstacles[2].center.y,-10));
    for(std::size_t i=0;i<c.map.obstacles.size();++i) {
        REQUIRE(near(diagonalWall.state.obstacles[i].center.x,cardinalWall.state.obstacles[i].center.x));
        REQUIRE(near(diagonalWall.state.obstacles[i].center.y,cardinalWall.state.obstacles[i].center.y));
    }
    for(const auto& e:diagonalWall.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    // Simultaneous wall and ordinary cardinal push: sum the two slowed
    // drives and clamp the resulting vector, without accelerating robots.
    c=fixture(); c.boxSpeedCap=7;
    c.map.robots[0].spawn={645,0}; c.map.robots[1].spawn={635,0};
    c.map.obstacles={{1,ObstacleType::Movable,{640,-15},{10,10}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{10}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,640) && near(s.obstacles[0].center.y,-22));
    REQUIRE(near(s.robots[0].position.y,-5) && near(s.robots[1].position.y,-5));
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[1].position.x,635));
    // Fixed cover on the remaining tangent still stops the robot.
    c=fixture(); c.map.robots[0].spawn={645,0};
    c.map.obstacles={{1,ObstacleType::Fixed,{645,-10},{5,5}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,0));
    // A robot blocking the tangent cannot be moved passively.
    c=fixture(); c.map.robots[0].spawn={645,0}; c.map.robots[1].spawn={645,-10};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,645) && near(s.robots[0].position.y,0));
    REQUIRE(near(s.robots[1].position.x,645) && near(s.robots[1].position.y,-10));
    // Fixed obstacle faces follow the same full-speed rule as outer walls.
    const WallCase fixedCases[] = {
        {{-10,0},8,{-10,-fullSpeed}},
        {{-10,0},4,{-10,fullSpeed}},
        {{10,0},12,{10,-fullSpeed}},
        {{10,0},16,{10,fullSpeed}},
        {{0,-10},4,{fullSpeed,-10}},
        {{0,-10},16,{-fullSpeed,-10}},
        {{0,10},8,{fullSpeed,10}},
        {{0,10},12,{-fullSpeed,10}}
    };
    for(const auto& face:fixedCases) {
        c=fixture(); c.map.robots[0].spawn=face.spawn;
        c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,5}}};
        REQUIRE(a.reset(1,c)==ResetStatus::Ready);
        const auto step=a.step({{{face.action},{0}}});
        REQUIRE(near(step.state.robots[0].position.x,face.expected.x));
        REQUIRE(near(step.state.robots[0].position.y,face.expected.y));
        REQUIRE(near(step.state.obstacles[0].center.x,0) && near(step.state.obstacles[0].center.y,0));
        for(const auto& e:step.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    }
    // Reach a fixed face midway through a tick, slide for the remainder.
    c=fixture(); c.map.robots[0].spawn={-13,0};
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,50}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[0].position.y,firstY));
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[0].position.y,firstY-fullSpeed));
    s=a.step({{{14},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-20));
    // Leaving the end of a finite face halfway through a tick restores
    // the original diagonal intent for the remaining half tick.
    c=fixture(); c.map.robots[0].spawn={-10,-5};
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,5}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    const auto release=a.step({{{8},{0}}});
    REQUIRE(near(release.state.robots[0].position.x,-10+component/2));
    REQUIRE(near(release.state.robots[0].position.y,-10-component/2));
    for(const auto& e:release.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    // Two perpendicular fixed faces block both axes; ordering is irrelevant.
    c=fixture(); c.map.robots[0].spawn={0,0};
    c.map.obstacles={{1,ObstacleType::Fixed,{10,0},{5,5}},
                     {2,ObstacleType::Fixed,{0,-10},{5,5}}};
    for(int i=0;i<2;++i) {
        REQUIRE(a.reset(1,c)==ResetStatus::Ready);
        const auto corner=a.step({{{8},{0}}});
        REQUIRE(near(corner.state.robots[0].position.x,0) && near(corner.state.robots[0].position.y,0));
        for(const auto& e:corner.events) REQUIRE(e.kind!=EventKind::MovementLimited);
        std::reverse(c.map.obstacles.begin(),c.map.obstacles.end());
    }
    // Along fixed cover, a chain receives the same once-slowed input as
    // cardinal W; cap and tangential side-neighbor rules stay intact.
    c=fixture(); c.boxSpeedCap=3; c.map.robots[0].spawn={-10,0};
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,100}},
                    box(2,-10,-10),box(3,-10,-20),box(4,-20,-10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    const auto diagonalFixed=a.step({{{8},{0}}});
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    const auto cardinalFixed=a.step({{{10},{0}}});
    REQUIRE(near(diagonalFixed.state.robots[0].position.x,-10));
    REQUIRE(near(diagonalFixed.state.robots[0].position.y,-3));
    REQUIRE(near(diagonalFixed.state.robots[0].position.y,cardinalFixed.state.robots[0].position.y));
    REQUIRE(near(diagonalFixed.state.obstacles[1].center.y,-13));
    REQUIRE(near(diagonalFixed.state.obstacles[2].center.y,-23));
    REQUIRE(near(diagonalFixed.state.obstacles[3].center.y,-10));
    for(std::size_t i=0;i<c.map.obstacles.size();++i) {
        REQUIRE(near(diagonalFixed.state.obstacles[i].center.x,cardinalFixed.state.obstacles[i].center.x));
        REQUIRE(near(diagonalFixed.state.obstacles[i].center.y,cardinalFixed.state.obstacles[i].center.y));
    }
    for(const auto& e:diagonalFixed.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    // At a fixed corner, inward on both axes stops; grazing is legal.
    c=fixture(); c.map.robots[0].spawn={-10,-10};
    c.map.obstacles={{1,ObstacleType::Fixed,{0,0},{5,5}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{4},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[0].position.y,-10));
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,0) && near(s.robots[0].position.y,-10));
    // Push into a wall from the side: both robot and box retain the
    // slowed tangent even though the box cannot move along the normal.
    c=fixture(); c.map.robots[0].spawn={635,0};
    c.map.obstacles={box(1,645)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    for(int tick=1;tick<=3;++tick) {
        const auto step=a.step({{{8},{0}}});
        REQUIRE(near(step.state.robots[0].position.x,635));
        REQUIRE(near(step.state.robots[0].position.y,-tick*component/2));
        REQUIRE(near(step.state.obstacles[0].center.x,645));
        REQUIRE(near(step.state.obstacles[0].center.y,-tick*component/2));
        for(const auto& e:step.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    }
    // A chain hits the wall mid-tick: only compression along X is transmitted.
    c=fixture(); c.map.robots[0].spawn={622,0};
    c.map.obstacles={box(1,632),box(2,642)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,625) && near(s.robots[0].position.y,-component/2));
    REQUIRE(near(s.obstacles[0].center.x,635) && near(s.obstacles[1].center.x,645));
    REQUIRE(near(s.obstacles[0].center.y,-component/2) && near(s.obstacles[1].center.y,0));
    // Fixed cover blocks chain compression but does not drag a neighbor tangentially.
    c=fixture(); c.map.robots[0].spawn={-30,0};
    c.map.obstacles={box(1,-20),box(2,-10),{3,ObstacleType::Fixed,{0,0},{5,50}}};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    const auto chain=a.step({{{8},{0}}});
    REQUIRE(near(chain.state.robots[0].position.x,-30));
    REQUIRE(near(chain.state.robots[0].position.y,-component/2));
    REQUIRE(near(chain.state.obstacles[0].center.x,-20) && near(chain.state.obstacles[1].center.x,-10));
    REQUIRE(near(chain.state.obstacles[0].center.y,-component/2) && near(chain.state.obstacles[1].center.y,0));
    REQUIRE(near(chain.state.obstacles[2].center.x,0) && near(chain.state.obstacles[2].center.y,0));
    for(const auto& e:chain.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    std::reverse(c.map.obstacles.begin(),c.map.obstacles.end());
    std::swap(c.map.robots[0],c.map.robots[1]);
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    r=a.step({{{0},{8}}}).state;
    REQUIRE(near(r.robots[1].position.x,chain.state.robots[0].position.x));
    REQUIRE(near(r.robots[1].position.y,chain.state.robots[0].position.y));
    REQUIRE(near(r.obstacles[2].center.y,chain.state.obstacles[0].center.y));
    REQUIRE(near(r.obstacles[1].center.y,chain.state.obstacles[1].center.y));
    // Group at a corner: the constraints on both axes apply to all boxes.
    c=fixture(); c.map.robots[0].spawn={635,-545};
    c.map.obstacles={box(1,645,-545)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,635) && near(s.robots[0].position.y,-545));
    REQUIRE(near(s.obstacles[0].center.x,645) && near(s.obstacles[0].center.y,-545));
    // Release the push: no inertia or extra movement.
    s=a.step({}).state;
    REQUIRE(near(s.obstacles[0].center.x,645) && near(s.obstacles[0].center.y,-545));
    // Robot/robot face contact: diagonal movement preserves the tangent
    // against a stationary opponent, with no passive pushing.
    c=fixture(); c.map.robots[0].spawn={-10,0}; c.map.robots[1].spawn={0,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    auto pairStep=a.step({{{8},{0}}});
    REQUIRE(near(pairStep.state.robots[0].position.x,-10));
    REQUIRE(near(pairStep.state.robots[0].position.y,-component));
    REQUIRE(near(pairStep.state.robots[1].position.x,0) && near(pairStep.state.robots[1].position.y,0));
    for(const auto& e:pairStep.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    // After the contact ends within the next tick, the previously
    // blocked X component resumes for the remaining time.
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10+(2*component-10)));
    REQUIRE(near(s.robots[0].position.y,-2*component));
    REQUIRE(!overlaps(s.robots[0].position,{5,5},s.robots[1].position,{5,5}));
    // Opposing diagonals on the same face slide together without
    // cancelling their independent tangential velocities.
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{12}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[0].position.y,-component));
    REQUIRE(near(s.robots[1].position.x,0) && near(s.robots[1].position.y,-component));
    // Opposite tangents release contact mid-tick; each robot then
    // resumes its own normal component, with identical swapped results.
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    pairStep=a.step({{{8},{16}}});
    REQUIRE(near(pairStep.state.robots[0].position.x,-10+component-5));
    REQUIRE(near(pairStep.state.robots[1].position.x,-component+5));
    REQUIRE(near(pairStep.state.robots[0].position.y,-component));
    REQUIRE(near(pairStep.state.robots[1].position.y,component));
    for(const auto& e:pairStep.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    auto pairSwap=c; std::swap(pairSwap.map.robots[0],pairSwap.map.robots[1]);
    REQUIRE(a.reset(1,pairSwap)==ResetStatus::Ready);
    r=a.step({{{16},{8}}}).state;
    REQUIRE(near(r.robots[1].position.x,pairStep.state.robots[0].position.x));
    REQUIRE(near(r.robots[1].position.y,pairStep.state.robots[0].position.y));
    REQUIRE(near(r.robots[0].position.x,pairStep.state.robots[1].position.x));
    REQUIRE(near(r.robots[0].position.y,pairStep.state.robots[1].position.y));
    // Head-on cardinal collision stops both normal components; release
    // and separation do not require either player to move first.
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{14}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[1].position.x,0));
    s=a.step({{{14},{6}}}).state;
    REQUIRE(near(s.robots[0].position.x,-20) && near(s.robots[1].position.x,10));
    // Faster follower only matches the slower leader along the normal.
    c.map.robots[1].type=RobotType::Scout;
    c.robotTypes[1].halfExtent=5; c.robotTypes[1].moveSpeed=3;
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{6}}}).state;
    REQUIRE(near(s.robots[0].position.x,-7) && near(s.robots[1].position.x,3));
    // A separating leader is never dragged or accelerated by the follower.
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{0},{6}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[1].position.x,3));
    // Same constraint for a horizontal face (Y is normal).
    c=fixture(); c.map.robots[0].spawn={0,-10}; c.map.robots[1].spawn={0,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{4},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,component) && near(s.robots[0].position.y,-10));
    REQUIRE(near(s.robots[1].position.x,0) && near(s.robots[1].position.y,0));
    // Exact corner: both closing components stop, but grazing is allowed.
    c.map.robots[0].spawn={-10,-10};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{4},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[0].position.y,-10));
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,0) && near(s.robots[0].position.y,-10));
    // Contact reached mid-tick: normal displacement stops at contact,
    // while tangential displacement continues.
    c=fixture(); c.map.robots[0].spawn={-13,0}; c.map.robots[1].spawn={0,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{0}}}).state;
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[0].position.y,-component));
    // High-speed opposing motion cannot tunnel through the other robot.
    c.map.robots[0].spawn={-100,0}; c.map.robots[1].spawn={100,0};
    c.robotTypes[0].moveSpeed=500;
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{14}}}).state;
    REQUIRE(near(s.robots[0].position.x,-5) && near(s.robots[1].position.x,5));
    // Against an outer wall, the leader cannot be pushed through it,
    // and the following robot can still slide along the contact.
    c=fixture(); c.map.robots[0].spawn={635,0}; c.map.robots[1].spawn={645,0};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{8},{6}}}).state;
    REQUIRE(near(s.robots[0].position.x,635) && near(s.robots[0].position.y,-component));
    REQUIRE(near(s.robots[1].position.x,645) && near(s.robots[1].position.y,0));
    // Regression: boxes first move together, then one is pushed along
    // their shared face. The other box must stay where it was left.
    c=fixture(); c.map.robots[1].spawn={15,-10};
    c.map.obstacles={box(1,0),box(2,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,15));
    for(int tick=1;tick<=3;++tick) {
        const auto step=a.step({{{0},{2}}});
        REQUIRE(near(step.state.obstacles[0].center.x,5) && near(step.state.obstacles[0].center.y,0));
        REQUIRE(near(step.state.obstacles[1].center.x,15) && near(step.state.obstacles[1].center.y,5*tick));
        for(const auto& e:step.events) REQUIRE(e.kind!=EventKind::MovementLimited);
    }
    // A side neighbor is not carried by a purely tangential push.
    c=fixture(); c.map.obstacles={box(1,0),box(2,0,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,0));
    REQUIRE(near(s.obstacles[1].center.y,10));
    // Moving away from a touching box does not pull it.
    c=fixture(); c.map.robots[0].spawn={10,-10};
    c.map.obstacles={box(1,0),box(2,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{2},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,0) && near(s.obstacles[0].center.y,0));
    REQUIRE(near(s.obstacles[1].center.x,10) && near(s.obstacles[1].center.y,5));
    // Side contact transmits only the normal of the diagonal drive.
    c=fixture(); c.map.obstacles={box(1,0),box(2,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{4},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,component/2) && near(s.obstacles[0].center.y,component/2));
    REQUIRE(near(s.obstacles[1].center.x,component/2+10) && near(s.obstacles[1].center.y,0));
    // A corner grazing along just one axis is not a compression path.
    c=fixture(); c.map.obstacles={box(1,0),box(2,10,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,10) && near(s.obstacles[1].center.y,10));
    // Opposite sources applied at the ends of a touching chain cancel.
    c=fixture(); c.map.robots[1].spawn={30,0};
    c.map.obstacles={box(1,0),box(2,10),box(3,20)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{14}}}).state;
    for(std::size_t i=0;i<3;++i) REQUIRE(near(s.obstacles[i].center.x,10*i));
    REQUIRE(near(s.robots[0].position.x,-10) && near(s.robots[1].position.x,30));
    // A side neighbor can have its own independent push direction.
    c=fixture(); c.map.robots[1].spawn={10,10};
    c.map.obstacles={box(1,0),box(2,0,10)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{14}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,-5));
    // A faster leading box separates rather than being glued to the
    // slower trailing box (both have direct sources).
    c=fixture(); c.boxSpeedCap=10;
    c.map.robots[0].spawn={-10,0}; c.map.robots[1].spawn={10,-10};
    c.map.obstacles={box(1,0),box(2,10)};
    c.map.robots[1].type=RobotType::Scout;
    c.robotTypes[1].halfExtent=5; c.robotTypes[1].moveSpeed=20;
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{4}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5));
    REQUIRE(near(s.obstacles[1].center.x,10+2*component/2) && near(s.obstacles[1].center.y,component));
    // Swapping players and box storage order yields the same positions.
    auto separation=c; std::swap(separation.map.robots[0],separation.map.robots[1]);
    std::reverse(separation.map.obstacles.begin(),separation.map.obstacles.end());
    REQUIRE(a.reset(1,separation)==ResetStatus::Ready);
    r=a.step({{{4},{6}}}).state;
    REQUIRE(near(r.obstacles[1].center.x,s.obstacles[0].center.x) && near(r.obstacles[1].center.y,s.obstacles[0].center.y));
    REQUIRE(near(r.obstacles[0].center.x,s.obstacles[1].center.x) && near(r.obstacles[0].center.y,s.obstacles[1].center.y));
    // One robot reaches the front box through two distinct paths. It
    // contributes once, not twice, even when the configured cap is high.
    c=fixture(); c.boxSpeedCap=20; c.robotTypes[0].halfExtent=10;
    c.map.robots[0].spawn={-15,0};
    c.map.obstacles={box(1,0,-5),box(2,0,5),box(3,10,0)};
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    s=a.step({{{6},{0}}}).state;
    REQUIRE(near(s.obstacles[0].center.x,5) && near(s.obstacles[1].center.x,5));
    REQUIRE(near(s.obstacles[2].center.x,15));
    std::reverse(c.map.obstacles.begin(),c.map.obstacles.end());
    REQUIRE(a.reset(1,c)==ResetStatus::Ready);
    r=a.step({{{6},{0}}}).state;
    REQUIRE(near(r.obstacles[0].center.x,15));
    REQUIRE(near(r.obstacles[1].center.x,5) && near(r.obstacles[2].center.x,5));
    std::cout << "kinematics passed\n";
}
