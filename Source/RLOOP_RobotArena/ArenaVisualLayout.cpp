#include "ArenaVisualLayout.h"
#include <cmath>

namespace
{
bool GridCount(double LengthCm, int32& Out)
{
    using namespace ArenaVisualLayout;
    // Match the existing Core arena dimension ceiling; counts are compact.
    if (!std::isfinite(LengthCm) || LengthCm <= 0.0 || LengthCm > 1e7) return false;
    const double Count = std::round(LengthCm / TileSizeCm);
    if (Count < 1.0 || std::abs(LengthCm - Count * TileSizeCm) > ToleranceCm) return false;
    Out = static_cast<int32>(Count);
    return true;
}

bool GridIndex(double OffsetCm, int32 Count, int32& Out)
{
    using namespace ArenaVisualLayout;
    if (!std::isfinite(OffsetCm) || OffsetCm < -ToleranceCm ||
        OffsetCm > Count * TileSizeCm + ToleranceCm) return false;
    const double Index = std::round(OffsetCm / TileSizeCm);
    if (std::abs(OffsetCm - Index * TileSizeCm) > ToleranceCm) return false;
    Out = static_cast<int32>(Index);
    return true;
}

bool GetGrid(double WidthCm, double HeightCm, FIntPoint& Count, FString& OutError)
{
    if (!GridCount(WidthCm, Count.X) || !GridCount(HeightCm, Count.Y))
    {
        OutError = TEXT("Visual arena width and height must be positive multiples of 100 cm within the Core dimension limit.");
        return false;
    }
    return true;
}
}

FVector2D FArenaVisualTileRegion::GetTileCenter(int32 X, int32 Y) const
{
    check(X >= 0 && X < Count.X && Y >= 0 && Y < Count.Y);
    return MinCm + FVector2D((X + 0.5) * ArenaVisualLayout::TileSizeCm,
                             (Y + 0.5) * ArenaVisualLayout::TileSizeCm);
}

bool ArenaVisualLayout::MatchesFootprint(FVector2D ActualCm, FVector2D ExpectedCm)
{
    return std::isfinite(ActualCm.X) && std::isfinite(ActualCm.Y) &&
           std::isfinite(ExpectedCm.X) && std::isfinite(ExpectedCm.Y) &&
           ActualCm.X > 0.0 && ActualCm.Y > 0.0 &&
           ExpectedCm.X > 0.0 && ExpectedCm.Y > 0.0 &&
           std::abs(ActualCm.X - ExpectedCm.X) <= ToleranceCm &&
           std::abs(ActualCm.Y - ExpectedCm.Y) <= ToleranceCm;
}

bool ArenaVisualLayout::TryBuildArenaLayout(double WidthCm, double HeightCm,
    FArenaVisualTileLayout& Out, FString& OutError)
{
    Out = {};
    OutError.Reset();
    FIntPoint Count;
    if (!GetGrid(WidthCm, HeightCm, Count, OutError)) return false;

    const double X0 = -WidthCm / 2.0, X1 = WidthCm / 2.0;
    const double Y0 = -HeightCm / 2.0, Y1 = HeightCm / 2.0;
    const double S = TileSizeCm;
    Out.Floor = {{X0, Y0}, Count, 0.0};
    Out.Walls = {
        {{X0, Y1}, {Count.X, 1}, 0.0},
        {{X1, Y0}, {1, Count.Y}, -90.0},
        {{X0, Y0 - S}, {Count.X, 1}, 180.0},
        {{X0 - S, Y0}, {1, Count.Y}, 90.0}
    };
    Out.Corners = {
        {{X1, Y1}, {1, 1}, 0.0},
        {{X1, Y0 - S}, {1, 1}, -90.0},
        {{X0 - S, Y0 - S}, {1, 1}, 180.0},
        {{X0 - S, Y1}, {1, 1}, 90.0}
    };
    return true;
}

bool ArenaVisualLayout::TryBuildFixedCoverRegion(double WidthCm, double HeightCm,
    const rloop::ObstacleStateV1& Obstacle, FArenaVisualTileRegion& Out, FString& OutError)
{
    Out = {};
    OutError.Reset();
    FIntPoint Count;
    if (!GetGrid(WidthCm, HeightCm, Count, OutError)) return false;

    if (Obstacle.type != rloop::ObstacleType::Fixed ||
        !std::isfinite(Obstacle.halfExtent.x) || !std::isfinite(Obstacle.halfExtent.y) ||
        Obstacle.halfExtent.x <= 0.0 || Obstacle.halfExtent.y <= 0.0)
    {
        OutError = FString::Printf(TEXT("Obstacle %u is not a valid fixed-cover rectangle."), Obstacle.id);
        return false;
    }

    const double OriginX = -WidthCm / 2.0, OriginY = -HeightCm / 2.0;
    const double MinX = Obstacle.center.x - Obstacle.halfExtent.x;
    const double MinY = Obstacle.center.y - Obstacle.halfExtent.y;
    const double MaxX = Obstacle.center.x + Obstacle.halfExtent.x;
    const double MaxY = Obstacle.center.y + Obstacle.halfExtent.y;
    int32 X0, Y0, X1, Y1;
    if (!GridIndex(MinX - OriginX, Count.X, X0) ||
        !GridIndex(MinY - OriginY, Count.Y, Y0) ||
        !GridIndex(MaxX - OriginX, Count.X, X1) ||
        !GridIndex(MaxY - OriginY, Count.Y, Y1) || X1 <= X0 || Y1 <= Y0)
    {
        OutError = FString::Printf(TEXT("Fixed obstacle %u must have all four edges on the 100 cm arena grid."), Obstacle.id);
        return false;
    }

    // Min is the grid cell edge; negligible numerical noise is accepted only
    // for visual placement. The input AABB is never changed.
    Out = {{OriginX + X0 * TileSizeCm, OriginY + Y0 * TileSizeCm}, {X1 - X0, Y1 - Y0}, 0.0};
    return true;
}
