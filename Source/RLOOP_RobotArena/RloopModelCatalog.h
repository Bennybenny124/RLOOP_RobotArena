#pragma once
#include "CoreMinimal.h"
#include "RobotAbilityConfig.h"

struct FRloopModelRelease
{
    FString Id;
    FString AssetPath;
    FString OnnxSha256;
    FString CheckpointSha256;
    int32 Version = 0;
    int32 Repeat = 0;
    TArray<float> ZeroQValues;
};

namespace RloopModelCatalog
{
    // Sorted highest numeric version first; only compatible installed assets.
    bool List(ERloopRobotType Own, ERloopRobotType Opponent, TArray<FRloopModelRelease>& Out, FString& Error);
    bool Resolve(ERloopRobotType Own, ERloopRobotType Opponent, const FString& RequestedId,
                 FRloopModelRelease& Out, FString& Error);
}
