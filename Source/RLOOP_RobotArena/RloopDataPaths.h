#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"

namespace RloopDataPaths
{
// Use only the two supported Play layouts. Never search arbitrary ancestors or
// switch to a stale packaged catalog just because a shared file is missing.
inline FString ResolveRoot(const FString& ProjectDirectory, bool bSharedPlayData)
{
    FString Local = FPaths::ConvertRelativePathToFull(ProjectDirectory);
    FPaths::NormalizeDirectoryName(Local);
    if (!bSharedPlayData) return Local;

    // ProjectDirectory ends in RLOOP_RobotArena, next to the bootstrap EXE.
    FString Package = FPaths::GetPath(Local);
    if (FPaths::GetCleanFilename(Package).Equals(TEXT("Windows"), ESearchCase::IgnoreCase))
        Package = FPaths::GetPath(Package);
    if (FPaths::GetCleanFilename(Package).Equals(TEXT("Play"), ESearchCase::IgnoreCase))
        return FPaths::GetPath(Package);
    return Local;
}

inline FString Root()
{
    return ResolveRoot(FPaths::ProjectDir(), RLOOP_SHARED_PLAY_DATA != 0);
}
}
