#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaVisualActor.h"
#include "../ArenaVisualLayout.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaVisualLayoutTest, "RLOOP.Arena.VisualLayout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaVisualLayoutTest::RunTest(const FString&)
{
    FArenaVisualTileLayout Layout;
    FString Error;
    if (!TestTrue(TEXT("Default grid"), ArenaVisualLayout::TryBuildArenaLayout(1300, 1100, Layout, Error))) return false;
    TestEqual(TEXT("Floor columns"), Layout.Floor.Count.X, 13);
    TestEqual(TEXT("Floor rows"), Layout.Floor.Count.Y, 11);
    if (Layout.Floor.Count != FIntPoint(13, 11)) return false;
    TestTrue(TEXT("Floor first center"), Layout.Floor.GetTileCenter(0, 0).Equals(FVector2D(-600, -500)));
    TestTrue(TEXT("Floor last center"), Layout.Floor.GetTileCenter(12, 10).Equals(FVector2D(600, 500)));
    if (!TestEqual(TEXT("Wall sides"), Layout.Walls.Num(), 4) ||
        !TestEqual(TEXT("Corners"), Layout.Corners.Num(), 4)) return false;

    TestTrue(TEXT("North inner face at +550"), Layout.Walls[0].GetTileCenter(0, 0).Equals(FVector2D(-600, 600)));
    TestTrue(TEXT("East inner face at +650"), Layout.Walls[1].GetTileCenter(0, 0).Equals(FVector2D(700, -500)));
    TestTrue(TEXT("South inner face at -550"), Layout.Walls[2].GetTileCenter(0, 0).Equals(FVector2D(-600, -600)));
    TestTrue(TEXT("West inner face at -650"), Layout.Walls[3].GetTileCenter(0, 0).Equals(FVector2D(-700, -500)));
    int32 WallTileCount = 0;
    TSet<FIntPoint> OutsideCells;
    for (const auto& Region : Layout.Walls)
    {
        WallTileCount += Region.Count.X * Region.Count.Y;
        for (int32 X = 0; X < Region.Count.X; ++X)
            for (int32 Y = 0; Y < Region.Count.Y; ++Y)
            {
                const FVector2D Center = Region.GetTileCenter(X, Y);
                TestTrue(TEXT("Wall outside playable XY"),
                    FMath::Abs(Center.X) >= 700.0 || FMath::Abs(Center.Y) >= 600.0);
                const FIntPoint Cell(static_cast<int32>(Center.X / 100.0), static_cast<int32>(Center.Y / 100.0));
                TestFalse(TEXT("No duplicate exterior tile"), OutsideCells.Contains(Cell));
                OutsideCells.Add(Cell);
            }
    }
    TestEqual(TEXT("Straight wall count"), WallTileCount, 48);
    for (const auto& Region : Layout.Corners)
    {
        const FVector2D Center = Region.GetTileCenter(0, 0);
        const FIntPoint Cell(static_cast<int32>(Center.X / 100.0), static_cast<int32>(Center.Y / 100.0));
        TestFalse(TEXT("Corner does not duplicate wall"), OutsideCells.Contains(Cell));
        OutsideCells.Add(Cell);
    }
    TestEqual(TEXT("Exterior ring tile count"), OutsideCells.Num(), 52);
    TestEqual(TEXT("North yaw"), Layout.Walls[0].YawDegrees, 0.0);
    TestEqual(TEXT("East yaw"), Layout.Walls[1].YawDegrees, -90.0);
    TestEqual(TEXT("South yaw"), Layout.Walls[2].YawDegrees, 180.0);
    TestEqual(TEXT("West yaw"), Layout.Walls[3].YawDegrees, 90.0);
    TestTrue(TEXT("NE corner"), Layout.Corners[0].GetTileCenter(0, 0).Equals(FVector2D(700, 600)));
    TestTrue(TEXT("SE corner"), Layout.Corners[1].GetTileCenter(0, 0).Equals(FVector2D(700, -600)));
    TestTrue(TEXT("SW corner"), Layout.Corners[2].GetTileCenter(0, 0).Equals(FVector2D(-700, -600)));
    TestTrue(TEXT("NW corner"), Layout.Corners[3].GetTileCenter(0, 0).Equals(FVector2D(-700, 600)));

    const rloop::MapConfig Map;
    FArenaVisualTileRegion Cover;
    if (!TestTrue(TEXT("900x100 default cover"), ArenaVisualLayout::TryBuildFixedCoverRegion(
        Map.width, Map.height, Map.obstacles[0], Cover, Error))) return false;
    TestEqual(TEXT("Nine tiles"), Cover.Count.X * Cover.Count.Y, 9);
    if (Cover.Count != FIntPoint(9, 1)) return false;
    TestTrue(TEXT("First tile center"), Cover.GetTileCenter(0, 0).Equals(FVector2D(-400, 400)));
    TestTrue(TEXT("Last tile center"), Cover.GetTileCenter(8, 0).Equals(FVector2D(400, 400)));

    for (const auto& Obstacle : Map.obstacles)
        if (Obstacle.type == rloop::ObstacleType::Fixed)
            TestTrue(TEXT("Default fixed cover is on the arena grid"),
                ArenaVisualLayout::TryBuildFixedCoverRegion(Map.width, Map.height, Obstacle, Cover, Error));

    // Even-sized arena starts on a different grid than the default odd-sized one.
    const rloop::ObstacleStateV1 TwoTiles{42, rloop::ObstacleType::Fixed, {-150, 0}, {50, 100}};
    if (!TestTrue(TEXT("100x200 alternate cover"), ArenaVisualLayout::TryBuildFixedCoverRegion(800, 600, TwoTiles, Cover, Error))) return false;
    TestEqual(TEXT("Two tiles"), Cover.Count.X * Cover.Count.Y, 2);
    if (Cover.Count != FIntPoint(1, 2)) return false;
    TestTrue(TEXT("First center"), Cover.GetTileCenter(0, 0).Equals(FVector2D(-150, -50)));
    TestTrue(TEXT("Second center"), Cover.GetTileCenter(0, 1).Equals(FVector2D(-150, 50)));
    TestTrue(TEXT("Alternate arena"), ArenaVisualLayout::TryBuildArenaLayout(800, 600, Layout, Error));
    TestEqual(TEXT("Alternate floor count"), Layout.Floor.Count.X * Layout.Floor.Count.Y, 48);

    auto OffGrid = TwoTiles;
    OffGrid.center.x += 1;
    TestFalse(TEXT("Off-grid cover rejected"), ArenaVisualLayout::TryBuildFixedCoverRegion(800, 600, OffGrid, Cover, Error));
    TestTrue(TEXT("ID diagnostic"), Error.Contains(TEXT("42")));
    TestEqual(TEXT("Failed cover result cleared"), Cover.Count.X, 0);
    TestFalse(TEXT("Non-grid arena rejected"), ArenaVisualLayout::TryBuildArenaLayout(850, 600, Layout, Error));
    TestTrue(TEXT("Failed layout cleared"), Layout.Walls.IsEmpty());
    TestFalse(TEXT("Size mismatch"), ArenaVisualLayout::MatchesFootprint(FVector2D(80, 80), FVector2D(90, 80)));
    TestFalse(TEXT("Zero size"), ArenaVisualLayout::MatchesFootprint(FVector2D::ZeroVector, FVector2D::ZeroVector));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaVisualActorTest, "RLOOP.Arena.VisualActor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaVisualActorTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;

    struct FCase { UClass* Class; double Size; bool bWall; };
    const FCase Cases[] = {
        {ARobotVisual::StaticClass(), 50, false},
        {AArenaVisualActor::StaticClass(), 80, false},
        {AArenaVisualActor::StaticClass(), 100, false},
        {AArenaVisualActor::StaticClass(), 100, false},
        {AArenaVisualActor::StaticClass(), 100, true}
    };

    for (const auto& Entry : Cases)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AArenaVisualActor* Actor = World->SpawnActor<AArenaVisualActor>(
            Entry.Class, FVector::ZeroVector, FRotator::ZeroRotator, Params);
        if (!TestNotNull(TEXT("Visual actor"), Actor)) continue;
        const FVector2D Footprint(Entry.Size, Entry.Size);
        // Simulate per-Blueprint class defaults without requiring binary assets.
        Actor->NominalFootprintCm = Footprint;
        Actor->bAllowQuarterTurn = Entry.bWall;
        TestTrue(TEXT("Nominal footprint"), Actor->MatchesFootprint(Footprint));

        auto* Preview = Actor->FindComponentByClass<UBoxComponent>();
        auto* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>();
        if (!TestNotNull(TEXT("Preview"), Preview) || !TestNotNull(TEXT("Mesh"), Mesh)) continue;
        FString Error;
        TestTrue(TEXT("Apply authored footprint"), Actor->PlaceVisual(FVector2D::ZeroVector, Footprint, 0, Error));
        TestTrue(TEXT("Preview extent"), Preview->GetUnscaledBoxExtent().Equals(FVector(Entry.Size / 2, Entry.Size / 2, 0.5)));
        const FVector PreviewScale = Preview->GetRelativeScale3D();
        Mesh->SetRelativeScale3D(FVector(1.2, 0.4, 3.0));
        Mesh->SetRelativeRotation(FRotator(0, 45, 0));
        Mesh->SetRelativeLocation(FVector(12, 34, 56));

        TestTrue(TEXT("Place at unit scale"), Actor->PlaceVisual(FVector2D(123, -456), Footprint, Entry.bWall ? 90 : 0, Error));
        TestTrue(TEXT("Root world position"), Actor->GetActorLocation().Equals(FVector(123, -456, 0)));
        TestTrue(TEXT("Root unit scale"), Actor->GetActorScale3D().Equals(FVector::OneVector));
        TestTrue(TEXT("Preview unchanged"), Preview->GetRelativeScale3D().Equals(PreviewScale) &&
            Preview->GetUnscaledBoxExtent().Equals(FVector(Entry.Size / 2, Entry.Size / 2, 0.5)));
        TestTrue(TEXT("Calibration retained"), Mesh->GetRelativeScale3D().Equals(FVector(1.2, 0.4, 3.0)) &&
            Mesh->GetRelativeLocation().Equals(FVector(12, 34, 56)));
        TestFalse(TEXT("Actor collision disabled"), Actor->GetActorEnableCollision());
        TestTrue(TEXT("Mesh collision disabled"), Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
        TestFalse(TEXT("Mesh physics disabled"), Mesh->IsSimulatingPhysics());
        TestFalse(TEXT("Size mismatch rejected"), Actor->PlaceVisual(FVector2D(0, 0), FVector2D(1, 1), 0, Error));
        TestTrue(TEXT("Useful mismatch error"), Error.Contains(TEXT("Runtime scaling")));
        TestFalse(TEXT("Unsupported yaw rejected"), Actor->PlaceVisual(FVector2D(0, 0), Footprint, 45, Error));
        if (!Entry.bWall)
            TestFalse(TEXT("Non-wall quarter turn rejected"), Actor->PlaceVisual(FVector2D::ZeroVector, Footprint, 90, Error));
        Actor->NominalFootprintCm = FVector2D::ZeroVector;
        TestFalse(TEXT("Invalid authored footprint rejected"), Actor->PlaceVisual(FVector2D::ZeroVector, Footprint, 0, Error));
        Actor->NominalFootprintCm = Footprint;
        Mesh->SetStaticMesh(nullptr);
        TestFalse(TEXT("Missing mesh rejected"), Actor->PlaceVisual(FVector2D(0, 0), Footprint, 0, Error));
        Actor->Destroy();
    }
    World->DestroyWorld(false);
    return true;
}
#endif
