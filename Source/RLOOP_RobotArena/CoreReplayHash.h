#pragma once

#include "CoreTypes.h"
#include <string_view>

namespace rloop {

// SHA-256 of raw bytes, as 64 lowercase hexadecimal digits.
std::string replaySha256(std::string_view bytes);

// Domain-separated canonical digests. Empty return means an unencodable
// value (nonfinite double, out-of-range enum or sequence length). These
// functions do not replace semantic Core reset or replay validation.
std::string replayMapSha256(const MapConfig& map);
std::string replayConfigSha256(const ArenaConfig& config);
std::string replayStateSha256(const WorldStateV3& state);
std::string replayEventsSha256(const std::vector<EventV2>& events);

} // namespace rloop
