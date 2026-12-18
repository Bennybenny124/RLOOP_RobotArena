#pragma once
#include "CoreMinimal.h"

namespace ArenaMatchCamera
{
    // Uniform dolly about world origin, preserving angle and FOV. No viewport
    // or UI safe-area dependency. Response 0 = fixed, 1 = proportional.
    inline FTransform Calculate(const FTransform& Reference, double WidthCm, double HeightCm, double Response)
    {
        const double Ratio = FMath::Max(WidthCm/1300.0,HeightCm/1100.0);
        const double Scale = FMath::Max(0.1,1.0+(Ratio-1.0)*FMath::Max(0.0,Response));
        return FTransform(Reference.GetRotation(),Reference.GetLocation()*Scale,FVector::OneVector);
    }
}
