#pragma once

#include "CoreReplay.h"
#include <iosfwd>

namespace rloop {

struct ReplayV1 {
    ReplayHeaderV1 header;
    std::vector<ReplayTickV1> ticks;
};

// These limits are part of the portable codec, not the simulation rules.
inline constexpr std::size_t replayMaxLineBytes = 256 * 1024;
inline constexpr std::size_t replayMaxFileBytes = 256 * 1024 * 1024;
inline constexpr std::uint64_t replayMaxTicks = 1000000;
inline constexpr std::size_t replayMaxEventsPerTick = 1024;

// Header-only read consumes exactly the first line. No map resolution or
// simulation is performed. Full read rejects missing/extra tick records.
// Failed reads leave output unchanged. Streams must start at the header.
bool readReplayHeader(std::istream& in, ReplayHeaderV1& out, std::string& error);
bool readReplay(std::istream& in, ReplayV1& out, std::string& error);
// Caller owns the stream and atomic file publication. A failed write may
// leave a partial stream; never publish it. No simulation is performed.
bool writeReplay(std::ostream& out, const ReplayV1& replay, std::string& error);
bool validateReplayHeader(const ReplayHeaderV1& header, std::string& error);
bool validateReplayTick(const ReplayTickV1& tick, std::uint64_t expected, std::string& error);

} // namespace rloop
