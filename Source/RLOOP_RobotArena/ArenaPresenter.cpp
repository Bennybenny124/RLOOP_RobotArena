#include "ArenaPresenter.h"
#include "ArenaVisualLayout.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include <utility>

namespace
{
FVector2D XY(const rloop::Vec2& P) { return FVector2D(P.x, P.y); }

int64 TileCount(const FArenaVisualTileRegion& Region)
{
    return static_cast<int64>(Region.Count.X) * Region.Count.Y;
}

void AppendTiles(const FArenaVisualTileRegion& Region, TArray<FTransform>& Out)
{
    for (int32 Y = 0; Y < Region.Count.Y; ++Y)
        for (int32 X = 0; X < Region.Count.X; ++X)
        {
            const FVector2D Center = Region.GetTileCenter(X, Y);
            Out.Emplace(FRotator(0.0, Region.YawDegrees, 0.0), FVector(Center.X, Center.Y, 0.0),
                        FVector::OneVector);
        }
}

TSubclassOf<ARobotVisual> RobotClass(const FArenaVisualTheme& Theme, rloop::RobotType Role)
{
    switch (Role)
    {
        case rloop::RobotType::Tank: return Theme.Tank;
        case rloop::RobotType::Scout: return Theme.Scout;
        case rloop::RobotType::Ranged: return Theme.Ranged;
        default: return nullptr;
    }
}

}

void FArenaPresenter::Clear()
{
    bReady = false;
    for (const auto& Actor : Actors)
        if (AArenaVisualActor* Visual = Actor.Get())
        {
            Visual->SetActorHiddenInGame(true);
            Visual->SetActorEnableCollision(false);
            Visual->Destroy();
        }
    Actors.Reset();
    Robots[0].Reset();
    Robots[1].Reset();
    Obstacles.Reset();
    LastError.Reset();
}

bool FArenaPresenter::Fail(const FString& Error)
{
    // The error can refer to LastError, so preserve it before clearing.
    const FString Message = Error;
    Clear();
    LastError = Message;
    return false;
}

AArenaVisualActor* FArenaPresenter::Spawn(AActor& Owner, TSubclassOf<AArenaVisualActor> Class,
                                          FVector2D Center, const FString& Label)
{
    if (!Class || !Owner.GetWorld())
    {
        LastError = FString::Printf(TEXT("Missing visual class or world for %s."), *Label);
        return nullptr;
    }

    FActorSpawnParameters Params;
    Params.Owner = &Owner;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AArenaVisualActor* Actor = Owner.GetWorld()->SpawnActor<AArenaVisualActor>(
        Class.Get(), FVector(Center.X, Center.Y, 0.0), FRotator::ZeroRotator, Params);
    if (!IsValid(Actor))
    {
        LastError = FString::Printf(TEXT("Could not spawn visual for %s (%s)."), *Label, *GetNameSafe(Class.Get()));
        return nullptr;
    }
    Actors.Add(Actor);
    return Actor;
}

bool FArenaPresenter::Build(AActor& Owner, const FArenaVisualTheme& Theme,
                             const rloop::WorldStateV3& Snapshot)
{
    if (Snapshot.result == rloop::MatchResult::NotStarted)
        return Fail(TEXT("No committed match snapshot."));
    return BuildInternal(Owner, Theme, Snapshot, true);
}

bool FArenaPresenter::BuildMapPreview(AActor& Owner, const FArenaVisualTheme& Theme,
                                      const FArenaMapConfig& Map)
{
    FString Error;
    rloop::MapConfig Geometry;
    if (!Map.ToCore(Geometry, Error)) return Fail(Error);
    // A presentation-only geometry carrier, never passed to Core or published
    // as an authoritative snapshot. Authored obstacle order is retained.
    rloop::WorldStateV3 Preview;
    Preview.width = Geometry.width;
    Preview.height = Geometry.height;
    Preview.obstacles = std::move(Geometry.obstacles);
    return BuildInternal(Owner, Theme, Preview, false);
}

bool FArenaPresenter::BuildInternal(AActor& Owner, const FArenaVisualTheme& Theme,
                                     const rloop::WorldStateV3& Snapshot, bool bIncludeRobots)
{
    Clear();
    FArenaVisualTileLayout Layout;
    FString Error;
    if (!ArenaVisualLayout::TryBuildArenaLayout(Snapshot.width, Snapshot.height, Layout, Error))
        return Fail(Error);

    // The level owns its floor; budget only the tiles the presenter spawns.
    int64 Total = 0;
    for (const auto& Region : Layout.Walls) Total += TileCount(Region);
    for (const auto& Region : Layout.Corners) Total += TileCount(Region);

    TMap<uint32, FArenaVisualTileRegion> FixedRegions;
    const FVector2D TileFootprint(ArenaVisualLayout::TileSizeCm, ArenaVisualLayout::TileSizeCm);
    const FVector2D BoxFootprint(ArenaVisualLayout::MovableCoverSizeCm, ArenaVisualLayout::MovableCoverSizeCm);
    const FVector2D RobotFootprint(ArenaVisualLayout::RobotSizeCm, ArenaVisualLayout::RobotSizeCm);
    for (const auto& Obstacle : Snapshot.obstacles)
    {
        if (Obstacle.type == rloop::ObstacleType::Fixed)
        {
            FArenaVisualTileRegion Region;
            if (!ArenaVisualLayout::TryBuildFixedCoverRegion(Snapshot.width, Snapshot.height, Obstacle, Region, Error))
                return Fail(Error);
            Total += TileCount(Region);
            FixedRegions.Add(Obstacle.id, Region);
        }
        else if (Obstacle.type != rloop::ObstacleType::Movable ||
                 !ArenaVisualLayout::MatchesFootprint(XY(Obstacle.halfExtent) * 2.0, BoxFootprint))
            return Fail(FString::Printf(TEXT("Obstacle %u has an unsupported visual footprint/type (movable cover must be 80 x 80 cm)."), Obstacle.id));
    }
    if (Total > MaxTileInstances)
        return Fail(FString::Printf(TEXT("Scene needs %lld tile instances; presentation limit is %lld."),
            static_cast<long long>(Total), static_cast<long long>(MaxTileInstances)));

    if (bIncludeRobots) for (const auto& Robot : Snapshot.robots)
        if (!ArenaVisualLayout::MatchesFootprint(FVector2D(Robot.halfExtent * 2.0, Robot.halfExtent * 2.0), RobotFootprint))
            return Fail(TEXT("Robot visual footprint must be 50 x 50 cm."));

    // Validate mappings before spawning anything. Only roles and covers
    // actually used by this match are required.
    auto CheckClass = [&Error](TSubclassOf<AArenaVisualActor> Class, FVector2D Footprint,
                                const TCHAR* Label, bool bQuarterTurn = false)
    {
        const AArenaVisualActor* Defaults = Class ? Class->GetDefaultObject<AArenaVisualActor>() : nullptr;
        if (!Defaults || Class->HasAnyClassFlags(CLASS_Abstract))
        {
            Error = FString::Printf(TEXT("Missing or abstract visual class for %s."), Label);
            return false;
        }
        if (!Defaults->MatchesFootprint(Footprint) || (bQuarterTurn && !Defaults->bAllowQuarterTurn))
        {
            Error = FString::Printf(TEXT("Invalid nominal footprint or quarter-turn setting for %s (%s)."), Label, *GetNameSafe(Class.Get()));
            return false;
        }
        return true;
    };
    if (!CheckClass(Theme.WallTile, TileFootprint, TEXT("Wall Tile"), true) ||
        !CheckClass(Theme.WallCorner, TileFootprint, TEXT("Wall Corner"), true))
        return Fail(Error);
    if (bIncludeRobots) for (int32 Slot = 0; Slot < 2; ++Slot)
        if (!CheckClass(RobotClass(Theme, Snapshot.robots[Slot].type).Get(), RobotFootprint,
                        Slot == 0 ? TEXT("Player 0 robot") : TEXT("Player 1 robot")))
            return Fail(Error);
    for (const auto& Obstacle : Snapshot.obstacles)
    {
        const bool bFixed = Obstacle.type == rloop::ObstacleType::Fixed;
        if (!CheckClass(bFixed ? Theme.FixedCoverTile : Theme.MovableCover, bFixed ? TileFootprint : BoxFootprint,
                        bFixed ? TEXT("Fixed Cover Tile") : TEXT("Movable Cover")))
            return Fail(Error);
    }

    auto SpawnTiles = [this, &Owner, &Error](TSubclassOf<AArenaVisualActor> Class, FVector2D Center,
                        const FString& Label, const TArray<FTransform>& Tiles) -> AArenaVisualActor*
    {
        AArenaVisualActor* Actor = Spawn(Owner, Class, Center, Label);
        if (!Actor) { Error = LastError; return nullptr; }
        if (!Actor->BuildTileInstances(Tiles, Error))
        {
            Error = Label + TEXT(": ") + Error;
            return nullptr;
        }
        return Actor;
    };

    TArray<FTransform> Tiles;
    for (const auto& Region : Layout.Walls) AppendTiles(Region, Tiles);
    if (!SpawnTiles(Theme.WallTile, FVector2D::ZeroVector, TEXT("Walls"), Tiles)) return Fail(Error);
    Tiles.Reset();
    for (const auto& Region : Layout.Corners) AppendTiles(Region, Tiles);
    if (!SpawnTiles(Theme.WallCorner, FVector2D::ZeroVector, TEXT("Corners"), Tiles)) return Fail(Error);

    for (const auto& Obstacle : Snapshot.obstacles)
    {
        const FString Label = FString::Printf(TEXT("Obstacle %u"), Obstacle.id);
        AArenaVisualActor* Visual = nullptr;
        if (Obstacle.type == rloop::ObstacleType::Fixed)
        {
            Tiles.Reset();
            AppendTiles(FixedRegions.FindChecked(Obstacle.id), Tiles);
            Visual = SpawnTiles(Theme.FixedCoverTile, XY(Obstacle.center), Label, Tiles);
            if (!Visual) return Fail(Error);
        }
        else
        {
            Visual = Spawn(Owner, Theme.MovableCover, XY(Obstacle.center), Label);
            if (!Visual) return Fail(LastError);
            if (!Visual->PlaceVisual(XY(Obstacle.center), BoxFootprint, 0.0, Error))
                return Fail(Label + TEXT(": ") + Error);
        }
        Obstacles.Add(Obstacle.id, Visual);
    }

    if (bIncludeRobots) for (int32 Slot = 0; Slot < 2; ++Slot)
    {
        const auto& Robot = Snapshot.robots[Slot];
        const FString Label = FString::Printf(TEXT("Player %d robot"), Slot);
        auto* Visual = Cast<ARobotVisual>(Spawn(Owner, RobotClass(Theme, Robot.type).Get(), XY(Robot.position), Label));
        if (!Visual) return Fail(LastError);
        if (!Visual->PlaceVisual(XY(Robot.position), RobotFootprint, 0.0, Error))
            return Fail(Label + TEXT(": ") + Error);
        Robots[Slot] = Visual;
    }

    bReady = true;
    return true;
}

bool FArenaPresenter::SetPreviewRobot(AActor& Owner, const FArenaVisualTheme& Theme,
    int32 Slot, ERloopRobotType Role, FVector2D Position)
{
    if (!bReady || Slot<0 || Slot>=2)
    {
        LastError=TEXT("Map preview is not ready");
        return false;
    }
    const auto Class=RobotClass(Theme,static_cast<rloop::RobotType>(Role));
    const FVector2D Footprint(ArenaVisualLayout::RobotSizeCm,ArenaVisualLayout::RobotSizeCm);
    const auto* Defaults=Class ? Class->GetDefaultObject<ARobotVisual>() : nullptr;
    if (!Defaults || Class->HasAnyClassFlags(CLASS_Abstract) || !Defaults->MatchesFootprint(Footprint))
    {
        LastError=FString::Printf(TEXT("Missing or incompatible preview robot for P%d"),Slot);
        return false;
    }
    // Spawn and calibrate before destroying the previous slot. No change to
    // the other slot or to wall/cover ISM batches.
    auto* Visual=Cast<ARobotVisual>(Spawn(Owner,Class.Get(),Position,TEXT("Preview robot")));
    if (!Visual) return false;
    FString Error;
    if (!Visual->PlaceVisual(Position,Footprint,0.0,Error))
    {
        Actors.RemoveAll([Visual](const TWeakObjectPtr<AArenaVisualActor>& A){return A.Get()==Visual;});
        Visual->Destroy();
        LastError=Error;
        return false;
    }
    if (auto* Previous=Robots[Slot].Get())
    {
        Actors.RemoveAll([Previous](const TWeakObjectPtr<AArenaVisualActor>& A){return A.Get()==Previous;});
        Previous->SetActorHiddenInGame(true);
        Previous->SetActorEnableCollision(false);
        Previous->Destroy();
    }
    Robots[Slot]=Visual;
    LastError.Reset();
    return true;
}

ARobotVisual* FArenaPresenter::GetRobotVisual(int32 Slot) const
{
    return Slot >= 0 && Slot < 2 ? Robots[Slot].Get() : nullptr;
}

AArenaVisualActor* FArenaPresenter::GetObstacleVisual(uint32 Id) const
{
    const auto* Found = Obstacles.Find(Id);
    return Found ? Found->Get() : nullptr;
}

void FArenaPresenter::Update(const rloop::WorldStateV3& Previous,
                              const rloop::WorldStateV3& Current, double Alpha)
{
    if (!bReady) return;

    const bool bAdjacent = Previous.tick < Current.tick && Current.tick - Previous.tick == 1 &&
        Previous.result == rloop::MatchResult::Running && Current.result == rloop::MatchResult::Running;
    Alpha = bAdjacent && FMath::IsFinite(Alpha) ? FMath::Clamp(Alpha, 0.0, 1.0) : 1.0;

    for (int32 Slot = 0; Slot < 2; ++Slot)
    {
        const FVector2D Position = Alpha < 1.0
            ? FMath::Lerp(XY(Previous.robots[Slot].position), XY(Current.robots[Slot].position), Alpha)
            : XY(Current.robots[Slot].position);
        if (auto* Visual = GetRobotVisual(Slot))
            Visual->SetActorLocation(FVector(Position.X, Position.Y, 0.0));
    }
    TMap<uint32, FVector2D> PreviousPositions;
    if (Alpha < 1.0)
        for (const auto& Obstacle : Previous.obstacles)
            if (Obstacle.type == rloop::ObstacleType::Movable)
                PreviousPositions.Add(Obstacle.id, XY(Obstacle.center));

    for (const auto& Obstacle : Current.obstacles)
        if (Obstacle.type == rloop::ObstacleType::Movable)
        {
            FVector2D Position = XY(Obstacle.center);
            if (const auto* Prior = PreviousPositions.Find(Obstacle.id))
                Position = FMath::Lerp(*Prior, Position, Alpha);
            if (auto* Visual = GetObstacleVisual(Obstacle.id))
                Visual->SetActorLocation(FVector(Position.X, Position.Y, 0.0));
        }
}
