#pragma once
#include "CoreMinimal.h"
#include "ArenaSandboxDraft.h"

// The editor occupies the left 75% of the viewport, with equal side gutters.
// Framing is a function of viewport aspect and the global maximum only,
// never of the current draft or map. Screen right is world +X, up is -Y.
namespace ArenaSandboxCamera
{
    inline constexpr double ToolLeft = 0.75;
    inline constexpr double SafeLeft = 0.035;
    inline constexpr double SafeRight = ToolLeft - SafeLeft;
    inline constexpr double SafeTop = 0.06;
    inline constexpr double SafeBottom = 0.94;
    inline constexpr double HeightCm = 4000.0;
    inline constexpr double FrameWidthCm = ArenaMapLimits::MaxWidth + 200.0;
    inline constexpr double FrameHeightCm = ArenaMapLimits::MaxHeight + 200.0;

    struct FFrame
    {
        double OrthoWidth = 0.0;
        FVector Location = FVector::ZeroVector;
        FRotator Rotation = FRotator(-90.0, -90.0, 0.0);
    };

    inline FFrame Calculate(FIntPoint Viewport)
    {
        const double Aspect = static_cast<double>(FMath::Max(1, Viewport.X)) / FMath::Max(1, Viewport.Y);
        FFrame Frame;
        Frame.OrthoWidth = FMath::Max(FrameWidthCm / (SafeRight-SafeLeft),
            FrameHeightCm * Aspect / (SafeBottom-SafeTop));
        // Shift optical center to the right so arena center appears left.
        Frame.Location = FVector((0.5-(SafeLeft+SafeRight)*0.5)*Frame.OrthoWidth,
                                 0.0, HeightCm);
        return Frame;
    }
}
