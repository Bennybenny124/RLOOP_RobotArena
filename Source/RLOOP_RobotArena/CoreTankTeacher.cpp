#include "CoreTankTeacher.h"
#include "CoreTeacherNavigation.h"
#include "CoreCombat.h"
#include "CoreKinematics.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace rloop {
namespace {
constexpr double rangeBufferCm = 50.0;
constexpr double diagonal = 0.7071067811865475244;
constexpr int directions[8][2] = {
    {0,1},{1,1},{1,0},{1,-1},{0,-1},{-1,-1},{-1,0},{-1,1}
};
double distance(Vec2 a, Vec2 b) {
    return std::hypot(a.x-b.x,a.y-b.y);
}

// Swept square footprint: inflate each AABB by the robot half extent.
// Contact is permitted, but crossing its interior is not. The Core remains
// responsible for all actual movement/collision and box pushing.
struct Barrier { Vec2 center, half; };
bool crossesInterior(Vec2 a, Vec2 b, const Barrier& box) {
    double lo=0, hi=1;
    auto slab=[&](double start,double end,double center,double half) {
        half=std::max(0.0,half-contactToleranceCm);
        const double delta=end-start;
        if(delta==0) return std::abs(start-center)<half;
        double l=(center-half-start)/delta, h=(center+half-start)/delta;
        if(l>h) std::swap(l,h);
        lo=std::max(lo,l); hi=std::min(hi,h);
        return lo<hi;
    };
    return slab(a.x,b.x,box.center.x,box.half.x) &&
           slab(a.y,b.y,box.center.y,box.half.y);
}
bool traversable(Vec2 a,Vec2 b,const std::vector<Barrier>& barriers) {
    for(const auto& barrier:barriers)
        if(crossesInterior(a,b,barrier)) return false;
    return true;
}

AttackResult shotAt(const RobotStateV3& self, Vec2 position,
                    const RobotTypeConfig& type, const RobotStateV3& enemy,
                    const std::vector<ObstacleStateV1>& obstacles) {
    auto probe=self;
    probe.position=position;
    // The policy asks to fire throughout cooldown; Core gates the actual shot.
    probe.cooldownTicks=0;
    return evaluateAttack(probe,type,enemy,obstacles,true).code;
}
bool attackable(AttackResult result) {
    return result==AttackResult::Hit || result==AttackResult::Reduced;
}

struct Plan {
    int direction=-1;
    int rank=3; // clear in range, reduced in range, otherwise
    double gap=std::numeric_limits<double>::infinity();
    double cost=std::numeric_limits<double>::infinity();
    bool goal=false;
};
bool better(const Plan& a,const Plan& b) {
    if(a.rank!=b.rank) return a.rank<b.rank;
    if(a.gap!=b.gap) return a.gap<b.gap;
    return a.cost<b.cost;
}

struct QueueNode { int id; double cost, priority; };
struct Later {
    bool operator()(const QueueNode& a,const QueueNode& b) const {
        if(a.priority!=b.priority) return a.priority>b.priority;
        if(a.cost!=b.cost) return a.cost>b.cost;
        return a.id>b.id;
    }
};

// Eight-connected A* over a lattice anchored at the current position. Search
// for any firing position with an unobstructed ray and the buffered range,
// rather than for the enemy's occupied cell. The first edge maps exactly to
// one of the eight discrete movement directions; replan on every snapshot.
Plan search(const WorldStateV3& state,const RobotStateV3& self,
            const RobotStateV3& enemy,const RobotTypeConfig& type,
            double desired,double preferredStride,bool allowPush,
            bool retreat=false,
            const std::vector<ObstacleStateV1>* planningCover=nullptr,
            bool maximizeDistance=false,bool kite=false) {
    const double tickDistance=type.moveSpeed/state.tickRateHz;
    const double startDistance=distance(self.position,enemy.position);
    const auto startShot=kite ? shotAt(self,self.position,type,enemy,state.obstacles) : AttackResult::None;
    const auto& shotObstacles=planningCover ? *planningCover : state.obstacles;
    const bool sheltered=retreat &&
        computeLineOfSight(self.position,enemy.position,state.obstacles).blockedByFixed;
    // Only switch to the farthest-destination search once the original
    // retreat safety condition is met. In danger, get to shelter/range
    // first. The existing buffered behavior remains available to Ranged.
    const bool farthest=retreat && maximizeDistance &&
        (sheltered || distance(self.position,enemy.position)>=desired);
    // Once sheltered, aim for the distance buffer instead of accepting the
    // starting cell as a goal. Prefer to remain behind fixed cover until
    // outside the opponent's actual attack range (desired minus the buffer).
    const double enemyRange=desired-rangeBufferCm;
    auto protectedPosition=[&](Vec2 p) {
        return distance(p,enemy.position)>enemyRange ||
            computeLineOfSight(p,enemy.position,state.obstacles).blockedByFixed;
    };
    auto heuristic=[&](Vec2 p) {
        const double d=distance(p,enemy.position);
        if(kite) return startShot==AttackResult::Hit ?
            std::max(0.0,desired-tickDistance-d) : 0.0;
        if(farthest) return 0.0;
        if(retreat) return sheltered ? std::max(0.0,desired-d) : 0.0;
        return std::max(0.0,d-desired);
    };
    // Bound memory even for large custom maps. A lattice edge is at least
    // one tick of travel, so a non-pushing first edge is safe for this tick.
    const double stride=std::max({preferredStride,tickDistance,
                                  state.width/220.0,state.height/220.0});
    const double hw=state.width/2-self.halfExtent;
    const double hh=state.height/2-self.halfExtent;
    const int minX=static_cast<int>(std::ceil((-hw-self.position.x)/stride));
    const int maxX=static_cast<int>(std::floor((hw-self.position.x)/stride));
    const int minY=static_cast<int>(std::ceil((-hh-self.position.y)/stride));
    const int maxY=static_cast<int>(std::floor((hh-self.position.y)/stride));
    if(minX>0 || maxX<0 || minY>0 || maxY<0) return {};
    const int cols=maxX-minX+1, rows=maxY-minY+1;
    auto index=[&](int x,int y) { return (y-minY)*cols+x-minX; };
    auto position=[&](int x,int y) {
        return Vec2{self.position.x+x*stride,self.position.y+y*stride};
    };
    // The maximum distance over the rectangular lattice is attained at
    // a corner. Reaching any equally farthest corner ends the search;
    // otherwise exhaust the reachable protected lattice.
    double farthestBound=0.0;
    if(farthest) for(int x:{minX,maxX}) for(int y:{minY,maxY})
        farthestBound=std::max(farthestBound,distance(position(x,y),enemy.position));
    std::vector<Barrier> barriers;
    barriers.reserve(state.obstacles.size()+1);
    for(const auto& o:state.obstacles) {
        if(allowPush && o.type==ObstacleType::Movable) continue;
        barriers.push_back({o.center,{o.halfExtent.x+self.halfExtent,
                                     o.halfExtent.y+self.halfExtent}});
    }
    const double separation=self.halfExtent+enemy.halfExtent;
    barriers.push_back({enemy.position,{separation,separation}});

    const int start=index(0,0);
    std::vector<double> costs(static_cast<std::size_t>(cols*rows),
                              std::numeric_limits<double>::infinity());
    std::vector<int> first(costs.size(),-1);
    std::priority_queue<QueueNode,std::vector<QueueNode>,Later> open;
    costs[start]=0;
    open.push({start,0,heuristic(self.position)});
    Plan best;
    while(!open.empty()) {
        const auto node=open.top(); open.pop();
        if(node.cost!=costs[node.id]) continue;
        const int x=node.id%cols+minX, y=node.id/cols+minY;
        const Vec2 p=position(x,y);
        const double d=distance(p,enemy.position);
        Plan candidate;
        if(kite) {
            // Rank destinations lexicographically: full hit, reduced hit,
            // then no attack. Within each rank prefer greater separation.
            // When covered, restore a full shot first rather than getting
            // stuck against the outer range circle. A closer goal is only a
            // fallback when no farther destination of the same quality exists.
            if(d<desired) {
                const auto code=shotAt(self,p,type,enemy,state.obstacles);
                const int rank=code==AttackResult::Hit ? 0 :
                               code==AttackResult::Reduced ? 1 : 2;
                const bool goal=rank==0 && (d>=desired-tickDistance ||
                    (startShot!=AttackResult::Hit && d>=startDistance));
                candidate={first[node.id],rank,desired-d,node.cost,goal};
            }
        } else if(farthest) {
            candidate={first[node.id],0,-d,node.cost,d>=farthestBound-contactToleranceCm};
        } else if(retreat) {
            const bool covered=computeLineOfSight(p,enemy.position,state.obstacles).blockedByFixed;
            const bool goal=d>=desired || (!sheltered && covered);
            // If the requested distance is unreachable while sheltered,
            // select the farthest reachable protected position.
            candidate={first[node.id],goal ? 0 : 1,-d,node.cost,goal};
        } else {
            const auto code=d<=type.attackRange ?
                shotAt(self,p,type,enemy,shotObstacles) : AttackResult::OutOfRange;
            const int rank=code==AttackResult::Hit ? 0 : code==AttackResult::Reduced ? 1 : 2;
            candidate={first[node.id],rank,
                rank==2 ? d : std::max(0.0,d-desired),node.cost,rank==0 && d<=desired};
        }
        if(candidate.goal) return candidate;
        if(better(candidate,best)) best=candidate;
        for(int i=0;i<8;++i) {
            const int nx=x+directions[i][0], ny=y+directions[i][1];
            if(nx<minX || nx>maxX || ny<minY || ny>maxY) continue;
            const int next=index(nx,ny);
            const bool diag=directions[i][0]!=0 && directions[i][1]!=0;
            const double cost=node.cost+stride*(diag ? 1.0/diagonal : 1.0);
            if(cost>=costs[next]) continue;
            const Vec2 q=position(nx,ny);
            if(!traversable(p,q,barriers)) continue;
            // Kiting edges stay inside the firing circle for a stationary enemy.
            if(kite && distance(q,enemy.position)>=desired) continue;
            if(sheltered || farthest) {
                if(!protectedPosition(q)) continue;
                // Do not deliberately cross a dangerous gap between
                // two protected lattice nodes when maximizing distance.
                if(farthest && !protectedPosition({(p.x+q.x)/2,(p.y+q.y)/2})) continue;
                // The first lattice edge may span more than one actual tick.
                // Reject a first step that prematurely exposes the Scout.
                if(node.id==start) {
                    const double edge=distance(p,q);
                    const double fraction=std::min(1.0,tickDistance/edge);
                    if(!protectedPosition({p.x+(q.x-p.x)*fraction,
                                           p.y+(q.y-p.y)*fraction})) continue;
                }
            }
            costs[next]=cost;
            first[next]=node.id==start ? i : first[node.id];
            open.push({next,cost,cost+heuristic(q)});
        }
    }
    return best;
}
}

ActionV2 teacherApproach(const WorldStateV3& state,std::size_t player,const ArenaConfig& config_,
                         bool strictClear) {
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    const auto& type=config_.robotTypes[static_cast<std::size_t>(self.type)];
    // Scout must reach a robust firing position, not just a ray tangent
    // to cover. Otherwise it can stop at a nominal Hit indefinitely while
    // its all-opponent-moves firing check correctly refuses to shoot.
    std::vector<ObstacleStateV1> expanded;
    if(strictClear) {
        expanded=state.obstacles;
        const double enemyStep=config_.robotTypes[static_cast<std::size_t>(enemy.type)].moveSpeed/state.tickRateHz;
        for(auto& obstacle:expanded) {
            const double margin=enemyStep+
                (obstacle.type==ObstacleType::Movable ? config_.boxSpeedCap/state.tickRateHz : 0.0);
            obstacle.halfExtent.x+=margin;
            obstacle.halfExtent.y+=margin;
        }
    }
    const auto* planningCover=strictClear ? &expanded : nullptr;
    const auto current=shotAt(self,self.position,type,enemy,
                              strictClear ? expanded : state.obstacles);
    const bool fire=attackable(current);
    const double desired=std::max(0.0,type.attackRange-rangeBufferCm);
    // No retreat when already closer; keep firing. Cover, including movable
    // cover, still triggers repositioning even when a reduced shot is possible.
    if(type.moveSpeed<=0 || (current==AttackResult::Hit &&
                            distance(self.position,enemy.position)<=desired))
        return encodeAction(0,0,fire);

    const double coarse=std::max(10.0,std::min(25.0,self.halfExtent/2));
    Plan plan=search(state,self,enemy,type,desired,coarse,false,false,planningCover);
    if(!plan.goal) {
        const Plan fine=search(state,self,enemy,type,desired,coarse/2,false,false,planningCover);
        if(fine.goal || better(fine,plan)) plan=fine;
    }
    // Prefer a route around boxes. If no clear firing position is reachable,
    // also try a route through movable cover (the Core may push it). Fixed
    // walls and the opposing robot remain impassable. Only accept this
    // fallback if the first action actually makes progress with a still enemy.
    if(plan.rank!=0) {
        const Plan push=search(state,self,enemy,type,desired,coarse,true,false,planningCover);
        if(push.rank==0 && push.direction>=0) {
            DecodedActions actions{};
            decodeAction(encodeAction(directions[push.direction][0],
                                      directions[push.direction][1],false),actions[player]);
            auto obstacles=state.obstacles;
            const auto move=resolveMovement(config_,state.robots,obstacles,actions);
            if(distance(move.positions[player],self.position)>contactToleranceCm)
                plan=push;
        }
    }
    if(plan.direction<0) return encodeAction(0,0,fire);
    const int x=directions[plan.direction][0], y=directions[plan.direction][1];
    // Combat resolves after movement. In addition to already attackable
    // snapshots, request fire if this step opens a shot with a stationary
    // opponent. The opponent's simultaneous action is not known to us.
    bool request=fire;
    if(!request && self.cooldownTicks<=1) {
        DecodedActions actions{};
        decodeAction(encodeAction(x,y,false),actions[player]);
        auto obstacles=state.obstacles;
        const auto move=resolveMovement(config_,state.robots,obstacles,actions);
        auto predictedEnemy=enemy;
        predictedEnemy.position=move.positions[1-player];
        request=attackable(shotAt(self,move.positions[player],type,predictedEnemy,obstacles));
    }
    return encodeAction(x,y,request);
}

ActionV2 teacherRetreat(const WorldStateV3& state,std::size_t player,const ArenaConfig& config,
                        bool maximizeDistance) {
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    const auto& type=config.robotTypes[static_cast<std::size_t>(self.type)];
    if(type.moveSpeed<=0) return {};
    const auto& enemyType=config.robotTypes[static_cast<std::size_t>(enemy.type)];
    const double desired=enemyType.attackRange+rangeBufferCm;
    const double coarse=std::max(10.0,std::min(25.0,self.halfExtent/2));
    const bool farthest=maximizeDistance &&
        (distance(self.position,enemy.position)>=desired ||
         computeLineOfSight(self.position,enemy.position,state.obstacles).blockedByFixed);
    Plan plan=search(state,self,enemy,type,desired,coarse,false,true,nullptr,maximizeDistance);
    // Fine resolution is useful at a coarse local maximum or narrow
    // passage. Avoid doing two exhaustive searches every recovery tick.
    if(!plan.goal && (!farthest || plan.direction<0)) {
        const Plan fine=search(state,self,enemy,type,desired,coarse/2,false,true,nullptr,maximizeDistance);
        if(fine.goal || better(fine,plan)) plan=fine;
    }
    if(!farthest) {
        if(plan.direction<0) return {};
        return encodeAction(directions[plan.direction][0],directions[plan.direction][1],false);
    }

    // A lattice anchored at the current position may stop one stride
    // short of a wall. Use real one-tick movement to finish the escape
    // and reject blocked or immediately unsafe first steps.
    auto predicted=[&](ActionV2 action,Vec2& position) {
        DecodedActions actions{};
        decodeAction(action,actions[player]);
        auto obstacles=state.obstacles;
        const auto move=resolveMovement(config,state.robots,obstacles,actions);
        position=move.positions[player];
        const auto target=move.positions[1-player];
        return distance(position,target)>enemyType.attackRange ||
               computeLineOfSight(position,target,obstacles).blockedByFixed;
    };
    if(plan.direction>=0) {
        const auto action=encodeAction(directions[plan.direction][0],directions[plan.direction][1],false);
        Vec2 position;
        if(predicted(action,position) && distance(position,self.position)>contactToleranceCm)
            return action;
    }
    ActionV2 best{};
    double bestDistance=distance(self.position,enemy.position);
    for(const auto& direction:directions) {
        const auto action=encodeAction(direction[0],direction[1],false);
        Vec2 position;
        if(!predicted(action,position)) continue;
        const double d=distance(position,enemy.position);
        if(d>bestDistance+contactToleranceCm) {
            bestDistance=d;
            best=action;
        }
    }
    return best;
}

ActionV2 teacherKite(const WorldStateV3& state,std::size_t player,const ArenaConfig& config) {
    const auto& self=state.robots[player];
    const auto& enemy=state.robots[1-player];
    const auto& type=config.robotTypes[static_cast<std::size_t>(self.type)];
    const double desired=type.attackRange;
    const double initial=distance(self.position,enemy.position);
    const auto current=shotAt(self,self.position,type,enemy,state.obstacles);
    const bool fire=attackable(current);
    if(type.moveSpeed<=0) return encodeAction(0,0,fire);

    // At the outer edge a lattice may be coarser than one actual tick.
    // Evaluate all real one-tick moves, including sliding/pushing, so
    // the teacher does not stop early or deliberately step out of range.
    auto local=[&]() {
        int bestRank=current==AttackResult::Hit ? 0 :
                     current==AttackResult::Reduced ? 1 : 2;
        double bestDistance=initial;
        ActionV2 best=encodeAction(0,0,fire);
        for(int i=0;i<8;++i) {
            DecodedActions actions{};
            const auto action=encodeAction(directions[i][0],directions[i][1],false);
            decodeAction(action,actions[player]);
            auto obstacles=state.obstacles;
            const auto move=resolveMovement(config,state.robots,obstacles,actions);
            auto target=enemy;
            target.position=move.positions[1-player];
            const double d=distance(move.positions[player],target.position);
            if(d<=initial+contactToleranceCm || d>=desired) continue;
            const auto code=shotAt(self,move.positions[player],type,target,obstacles);
            const int rank=code==AttackResult::Hit ? 0 :
                           code==AttackResult::Reduced ? 1 : 2;
            if(rank<bestRank || (rank==bestRank && d>bestDistance)) {
                bestRank=rank;
                bestDistance=d;
                best=encodeAction(directions[i][0],directions[i][1],fire || attackable(code));
            }
        }
        return best;
    };
    if(current==AttackResult::Hit && initial>=desired-type.moveSpeed/state.tickRateHz)
        return local();

    const double coarse=std::max(10.0,std::min(25.0,self.halfExtent/2));
    Plan plan=search(state,self,enemy,type,desired,coarse,false,false,nullptr,false,true);
    if(!plan.goal) {
        const Plan fine=search(state,self,enemy,type,desired,coarse/2,false,false,nullptr,false,true);
        if(fine.goal || better(fine,plan)) plan=fine;
    }
    if(plan.direction<0) return local();

    const int x=directions[plan.direction][0], y=directions[plan.direction][1];
    DecodedActions actions{};
    decodeAction(encodeAction(x,y,false),actions[player]);
    auto obstacles=state.obstacles;
    const auto move=resolveMovement(config,state.robots,obstacles,actions);
    auto target=enemy;
    target.position=move.positions[1-player];
    if(distance(move.positions[player],target.position)>=desired ||
       distance(move.positions[player],self.position)<=contactToleranceCm)
        return local();
    // Match Tank's fire semantics: request whenever the current shot is
    // Hit/Reduced, or a predicted move opens one; Core gates cooldown.
    return encodeAction(x,y,fire ||
        attackable(shotAt(self,move.positions[player],type,target,obstacles)));
}

ActionV2 TankTeacherController::action(const WorldStateV3& state,std::size_t player) {
    if(player>=state.robots.size() || state.result!=MatchResult::Running ||
       state.tickRateHz==0) return {};
    const auto& self=state.robots[player];
    if(self.type!=RobotType::Tank || self.hp<=0 || state.robots[1-player].hp<=0) return {};
    return teacherApproach(state,player,config_);
}
}
