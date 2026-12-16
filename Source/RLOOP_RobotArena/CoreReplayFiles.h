#pragma once
#include "CoreReplaySession.h"
#include <filesystem>

namespace rloop {

enum class ReplayFileSource { Game, Training, Evaluation };

// ASCII, ordered slot roles, positive numeric suffix; empty on invalid input.
std::string replayFilenamePrefix(ReplayFileSource source, RobotType a, RobotType b);

// Verify the recording against its immutable map, then publish a complete
// file without replacing an existing path. A filesystem without atomic
// hard-link support fails closed. Directory is created when necessary.
// On failure, published is unchanged.
bool saveReplayFile(const std::filesystem::path& directory, ReplayFileSource source,
                    const ReplayV1& replay, const std::string& mapId,
                    const MapConfig& map, std::filesystem::path& published,
                    std::string& error);
} // namespace rloop
