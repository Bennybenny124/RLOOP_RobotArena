#pragma once
#include "ArenaSandboxCamera.h"
namespace ArenaMatchCamera
{
    inline ArenaSandboxCamera::FFrame Calculate(FIntPoint Viewport)
    {
        auto Frame = ArenaSandboxCamera::Calculate(Viewport);
        const double Aspect = static_cast<double>(FMath::Max(1,Viewport.X))/FMath::Max(1,Viewport.Y);
        Frame.OrthoWidth = FMath::Max(ArenaSandboxCamera::FrameWidthCm/0.84,
                                      ArenaSandboxCamera::FrameHeightCm*Aspect/0.72);
        Frame.Location.X = 0.0;
        return Frame;
    }
}
