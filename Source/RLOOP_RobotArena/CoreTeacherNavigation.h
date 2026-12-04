#pragma once
#include "CoreTypes.h"

namespace rloop {
// Internal shared teacher navigation; callers validate the snapshot and player.
ActionV2 teacherApproach(const WorldStateV3&,std::size_t,const ArenaConfig&,bool strictClear=false);
ActionV2 teacherRetreat(const WorldStateV3&,std::size_t,const ArenaConfig&);
ActionV2 teacherKite(const WorldStateV3&,std::size_t,const ArenaConfig&);
}
