#pragma once
#include "CoreMinimal.h"
#include "RobotAbilityConfig.h"

struct FRloopModelRelease
{
    FString Id;
    FString OnnxPath;
    int64 OnnxBytes = 0;
    FString OnnxSha256;
    FString CheckpointSha256;
    int32 Version = 0;
    int32 Repeat = 0;
    TArray<float> ZeroQValues;
};

namespace RloopModelCatalog
{
    // Absolute loose-file model directory. Editor and packaged project use the same layout.
    FString GetModelsDirectory();
    // Sorted highest numeric version first; metadata and file presence checked.
    bool List(ERloopRobotType Own, ERloopRobotType Opponent, TArray<FRloopModelRelease>& Out, FString& Error);
    bool Resolve(ERloopRobotType Own, ERloopRobotType Opponent, const FString& RequestedId,
                 FRloopModelRelease& Out, FString& Error);
}
