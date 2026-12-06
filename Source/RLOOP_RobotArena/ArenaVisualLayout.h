#pragma once

#include "CoreMinimal.h"
#include "CoreTypes.h"

// Compact descriptions of visual tile regions; no actor spawning, no changes to Core.
// The caller iterates X in [0, Count.X), Y in [0, Count.Y).
struct RLOOP_ROBOTARENA_API FArenaVisualTileRegion
{
    FVector2D MinCm = FVector2D::ZeroVector;
    FIntPoint Count = FIntPoint::ZeroValue;
    double YawDegrees = 0.0;

    FVector2D GetTileCenter(int32 X, int32 Y) const;
};

struct RLOOP_ROBOTARENA_API FArenaVisualTileLayout
{
    FArenaVisualTileRegion Floor;
    // North, East, South, West. Separate corner modules: NE, SE, SW, NW.
    TArray<FArenaVisualTileRegion> Walls;
    TArray<FArenaVisualTileRegion> Corners;
};

namespace ArenaVisualLayout
{
    // Visual asset contract, not a replacement for Core config validation.
    inline constexpr double TileSizeCm = 100.0;
    inline constexpr double RobotSizeCm = 50.0;
    inline constexpr double MovableCoverSizeCm = 80.0;
    inline constexpr double ToleranceCm = 1e-6;

    RLOOP_ROBOTARENA_API bool MatchesFootprint(FVector2D ActualCm, FVector2D ExpectedCm);
    RLOOP_ROBOTARENA_API bool TryBuildArenaLayout(double WidthCm, double HeightCm,
        FArenaVisualTileLayout& Out, FString& OutError);
    RLOOP_ROBOTARENA_API bool TryBuildFixedCoverRegion(double WidthCm, double HeightCm,
        const rloop::ObstacleStateV1& Obstacle, FArenaVisualTileRegion& Out, FString& OutError);
}
