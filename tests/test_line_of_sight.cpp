#include "CoreCombat.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
using namespace rloop;
#define REQUIRE(x) do { if(!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while(false)

ObstacleStateV1 box(std::uint32_t id,ObstacleType type,double x,double y,double hx,double hy) {
    ObstacleStateV1 o; o.id=id; o.type=type; o.center={x,y}; o.halfExtent={hx,hy}; return o;
}
const Vec2 A{0,0};
const Vec2 B{100,0};

int main() {
    using V=std::vector<ObstacleStateV1>;
    const auto M=ObstacleType::Movable; const auto F=ObstacleType::Fixed;
    auto los=[](const V& o,Vec2 a=A,Vec2 b=B) { return computeLineOfSight(a,b,o); };

    // No obstacle, and obstacles that are not on the segment.
    REQUIRE(!los({}).blockedByFixed && los({}).movableCrossed==0 && los({}).fixedEntry==1.0);
    REQUIRE(damageMultiplier(los({}))==1.0);
    REQUIRE(damageMultiplier(los({box(1,F,50,40,5,5),box(2,M,50,-40,5,5)}))==1.0);

    // One, two and three movable covers: 1, 0.25, 0.0625 (exact in binary).
    V m{box(1,M,20,0,5,5)};
    REQUIRE(los(m).movableCrossed==1 && damageMultiplier(los(m))==0.25);
    m.push_back(box(2,M,50,0,5,5));
    REQUIRE(los(m).movableCrossed==2 && damageMultiplier(los(m))==0.0625);
    m.push_back(box(3,M,80,0,5,5));
    REQUIRE(los(m).movableCrossed==3 && damageMultiplier(los(m))==0.015625);
    REQUIRE(!los(m).blockedByFixed);

    // Fixed cover only: blocked, entry t is the near face (x=45 -> t=0.45), multiplier 0.
    V f{box(1,F,50,0,5,5)};
    REQUIRE(los(f).blockedByFixed && los(f).fixedEntry==0.45 && damageMultiplier(los(f))==0.0);
    // Nearest of two fixed covers wins regardless of list order.
    V ff{box(1,F,80,0,5,5),box(2,F,50,0,5,5)};
    REQUIRE(los(ff).fixedEntry==0.45);

    // Fixed plus movable: multiplier 0, movable still counted.
    V fm{box(1,M,20,0,5,5),box(2,F,60,0,5,5)};
    REQUIRE(los(fm).blockedByFixed && los(fm).movableCrossed==1 && damageMultiplier(los(fm))==0.0);

    // Tangent contact counts as cover: top face of the box lies exactly on the segment.
    V tang{box(1,M,50,5,5,5)};
    REQUIRE(los(tang).movableCrossed==1);
    V tangF{box(1,F,50,-5,5,5)};
    REQUIRE(los(tangF).blockedByFixed);
    // Just clear of the segment.
    REQUIRE(los(V{box(1,F,50,5.000001,5,5)}).blockedByFixed==false);
    // Corner-only touch (segment passes exactly through the corner point).
    REQUIRE(computeLineOfSight({0,0},{10,10},V{box(1,F,15,5,5,5)}).blockedByFixed);

    // Segment parallel to a face: inside the slab vs. outside it.
    REQUIRE(computeLineOfSight({0,3},{100,3},V{box(1,M,50,0,5,5)}).movableCrossed==1);
    REQUIRE(computeLineOfSight({0,6},{100,6},V{box(1,M,50,0,5,5)}).movableCrossed==0);
    REQUIRE(computeLineOfSight({0,0},{0,100},V{box(1,F,3,50,5,5)}).blockedByFixed);
    REQUIRE(!computeLineOfSight({0,0},{0,100},V{box(1,F,8,50,5,5)}).blockedByFixed);

    // Zero-length segment: a point test against each box.
    REQUIRE(computeLineOfSight({50,0},{50,0},V{box(1,M,50,0,5,5)}).movableCrossed==1);
    REQUIRE(computeLineOfSight({50,0},{50,0},V{box(1,F,50,0,5,5)}).fixedEntry==0.0);
    REQUIRE(computeLineOfSight({0,0},{0,0},V{box(1,F,50,0,5,5)}).blockedByFixed==false);

    // Reversed direction sees the same covers; the entry parameter mirrors.
    REQUIRE(computeLineOfSight(B,A,f).fixedEntry==0.45 && computeLineOfSight(A,B,m).movableCrossed==computeLineOfSight(B,A,m).movableCrossed);

    // Consistency with evaluateAttack over a deterministic sweep of geometries.
    RobotTypeConfig cfg; cfg.attackRange=1000; cfg.attackDamage=100*hpScale; cfg.cooldownMs=100; cfg.maxHp=100*hpScale;
    int blocked=0,reduced=0,hit=0;
    for(int fx=-1;fx<=2;++fx) for(int mx=0;mx<=3;++mx) for(int dy=-8;dy<=8;dy+=2) {
        V o;
        if(fx>=0) o.push_back(box(1,F,30+20*fx,dy,4,4));
        for(int k=0;k<mx;++k) o.push_back(box(10+k,M,25+15*k,-dy/2,4,4));
        RobotStateV3 s,t; s.position={0,0}; t.position={100,0}; t.hp=100*hpScale; t.maxHp=t.hp;
        const auto d=evaluateAttack(s,cfg,t,o,true);
        const auto l=computeLineOfSight(s.position,t.position,o);
        const double mul=damageMultiplier(l);
        if(d.code==AttackResult::Blocked) { ++blocked; REQUIRE(mul==0.0); REQUIRE(d.to.x==s.position.x+(t.position.x-s.position.x)*l.fixedEntry); }
        else if(d.code==AttackResult::Reduced) { ++reduced; REQUIRE(l.movableCrossed>=1 && !l.blockedByFixed && mul==std::pow(0.25,l.movableCrossed)); }
        else { REQUIRE(d.code==AttackResult::Hit); ++hit; REQUIRE(mul==1.0 && l.movableCrossed==0 && !l.blockedByFixed); }
    }
    REQUIRE(blocked>0 && reduced>0 && hit>0);
    // evaluateAttack range check precedes LOS: out of range never reports cover results.
    RobotStateV3 s,t; s.position={0,0}; t.position={2000,0}; t.hp=cfg.maxHp;
    REQUIRE(evaluateAttack(s,cfg,t,V{box(1,F,50,0,5,5)},true).code==AttackResult::OutOfRange);
    return 0;
}
