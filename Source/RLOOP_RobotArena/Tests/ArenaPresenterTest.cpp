#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaPresenter.h"
#include "../CoreArena.h"
#include "../ArenaSandboxDraft.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaTileInstancesTest, "RLOOP.Arena.TileInstances",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaTileInstancesTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;

    AArenaVisualActor* Actor = World->SpawnActor<AArenaVisualActor>();
    if (!TestNotNull(TEXT("Tile actor"), Actor))
    {
        World->DestroyWorld(false);
        return false;
    }
    auto* Source = Actor->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("Source mesh"), Source))
    {
        World->DestroyWorld(false);
        return false;
    }
    Actor->SetActorLocation(FVector(100, 200, 0));
    Actor->bAllowQuarterTurn = true;
    Source->SetRelativeLocation(FVector(10, 20, 50));
    Source->SetRelativeRotation(FRotator(0, 15, 0));
    Source->SetRelativeScale3D(FVector(1.0, 0.8, 2.0));
    const FTransform Calibration = Source->GetComponentTransform().GetRelativeTransform(Actor->GetActorTransform());

    const TArray<FTransform> Tiles = {
        FTransform(FRotator::ZeroRotator, FVector(200, 300, 0), FVector::OneVector),
        FTransform(FRotator(0, 90, 0), FVector(300, 300, 0), FVector::OneVector)
    };
    FString Error;
    TestTrue(TEXT("Build batch"), Actor->BuildTileInstances(Tiles, Error));
    TestEqual(TEXT("Two instances, one actor"), Actor->GetTileInstanceCount(), 2);
    auto* Instances = Actor->FindComponentByClass<UInstancedStaticMeshComponent>();
    if (TestNotNull(TEXT("Instance component"), Instances))
    {
        for (int32 Index = 0; Index < Tiles.Num(); ++Index)
        {
            FTransform Actual;
            if (TestTrue(TEXT("Instance transform"), Instances->GetInstanceTransform(Index, Actual, true)))
                TestTrue(TEXT("Authored calibration composed with tile placement"),
                    Actual.Equals(Calibration * Tiles[Index], 0.001));
        }
        TestTrue(TEXT("Same static mesh"), Instances->GetStaticMesh() == Source->GetStaticMesh());
        TestTrue(TEXT("Same material"), Instances->GetMaterial(0) == Source->GetMaterial(0));
        TestFalse(TEXT("No overlap events"), Instances->GetGenerateOverlapEvents());
        TestTrue(TEXT("No collision"), Instances->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    }
    TestFalse(TEXT("Source no longer visible"), Source->IsVisible());
    TestTrue(TEXT("Source calibration retained"), Source->GetRelativeScale3D().Equals(FVector(1.0, 0.8, 2.0)));
    TestFalse(TEXT("Second batch rejected"), Actor->BuildTileInstances(Tiles, Error));
    TestEqual(TEXT("No duplicated batch"), Actor->GetTileInstanceCount(), 2);
    Actor->Destroy();

    auto* Missing = World->SpawnActor<AArenaVisualActor>();
    if (TestNotNull(TEXT("Missing asset test actor"), Missing))
    {
        if (auto* Mesh = Missing->FindComponentByClass<UStaticMeshComponent>())
            Mesh->SetStaticMesh(nullptr);
        TestFalse(TEXT("Missing source rejected"), Missing->BuildTileInstances(Tiles, Error));
        TestEqual(TEXT("No partial batch"), Missing->GetTileInstanceCount(), 0);
        Missing->Destroy();
    }
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSnapshotPresenterTest, "RLOOP.Arena.SnapshotPresenter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSnapshotPresenterTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;
    AActor* Owner = World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("Owner"), Owner))
    {
        World->DestroyWorld(false);
        return false;
    }

    // Generic native classes stand in for BP class defaults. No per-asset
    // native subclasses or binary test assets are needed. Full box mapping
    // with the distinct 80 cm child BP is covered by the manual checklist.
    auto* Defaults = GetMutableDefault<AArenaVisualActor>();
    const bool bOldQuarterTurn = Defaults->bAllowQuarterTurn;
    Defaults->bAllowQuarterTurn = true;
    FArenaVisualTheme Theme;
    Theme.Tank = ARobotVisual::StaticClass();
    Theme.Scout = ARobotVisual::StaticClass();
    Theme.Ranged = ARobotVisual::StaticClass();
    Theme.WallTile = AArenaVisualActor::StaticClass();
    Theme.WallCorner = AArenaVisualActor::StaticClass();
    Theme.FixedCoverTile = AArenaVisualActor::StaticClass();

    // A level-authored floor is not part of the presenter's owned scene.
    TWeakObjectPtr<AActor> LevelFloor = World->SpawnActor<AActor>();
    TestTrue(TEXT("Level floor exists"), LevelFloor.IsValid());

    rloop::ArenaConfig Config;
    Config.map.randomBoxCount = 0; // This fixture has no movable-cover visual class.
    for (auto It = Config.map.obstacles.begin(); It != Config.map.obstacles.end();)
        if (It->type == rloop::ObstacleType::Movable) It = Config.map.obstacles.erase(It);
        else ++It;
    rloop::CoreArena Core;
    FArenaPresenter Presenter;
    if (TestTrue(TEXT("Core reset"), Core.reset(0, Config) == rloop::ResetStatus::Ready))
    {
        const auto Initial = Core.state();
        if (TestTrue(TEXT("Build scene"), Presenter.Build(*Owner, Theme, Initial)))
        {
            TestEqual(TEXT("Six actors (two boundary batches, two fixed covers, two robots)"), Presenter.GetActorCount(), 6);
            auto* Fixed = Presenter.GetObstacleVisual(1);
            if (TestNotNull(TEXT("Fixed cover ID 1"), Fixed))
                TestEqual(TEXT("Nine tiles under one fixed cover actor"), Fixed->GetTileInstanceCount(), 9);
            int32 InstanceCount = 0;
            for (TActorIterator<AArenaVisualActor> It(World); It; ++It)
                if (It->GetOwner() == Owner) InstanceCount += It->GetTileInstanceCount();
            TestEqual(TEXT("66 generated static tile instances (no floor)"), InstanceCount, 66);
            auto* Robot = Presenter.GetRobotVisual(0);
            if (TestNotNull(TEXT("Player 0 actor"), Robot))
            {
                auto Next = Initial;
                ++Next.tick;
                Next.robots[0].position.x += 20;
                // Presentation updates must never overwrite rotation or scale.
                // Deliberately non-default values make this a regression check.
                const FRotator VisualRotation(0, 35, 0);
                const FVector VisualScale(1.1, 0.9, 1.2);
                Robot->SetActorRotation(VisualRotation);
                Robot->SetActorScale3D(VisualScale);
                Presenter.Update(Initial, Next, 0.5);
                TestTrue(TEXT("Halfway"), Robot->GetActorLocation().Equals(
                    FVector(Initial.robots[0].position.x + 10, Initial.robots[0].position.y, 0)));
                Presenter.Update(Initial, Next, 1.0);
                TestTrue(TEXT("Same actor identity"), Presenter.GetRobotVisual(0) == Robot);
                TestTrue(TEXT("Committed location"), Robot->GetActorLocation().Equals(
                    FVector(Next.robots[0].position.x, Next.robots[0].position.y, 0)));
                TestTrue(TEXT("Core state unchanged"), Core.state().robots[0].position.x == Initial.robots[0].position.x);
                Next.result = rloop::MatchResult::Draw;
                Presenter.Update(Initial, Next, 0.0);
                TestTrue(TEXT("Terminal snaps"), Robot->GetActorLocation().Equals(
                    FVector(Next.robots[0].position.x, Next.robots[0].position.y, 0)));
                TestTrue(TEXT("Rotation preserved by updates"), Robot->GetActorRotation().Equals(VisualRotation));
                TestTrue(TEXT("Scale preserved by updates"), Robot->GetActorScale3D().Equals(VisualScale));

                // A very small render delta must never invalidate the scene,
                // even if UE ignores a negligible change in location.
                auto Tiny = Initial;
                ++Tiny.tick;
                Tiny.robots[0].position.x += 1e-8;
                Presenter.Update(Initial, Tiny, 1.0);
                TestTrue(TEXT("Tiny movement keeps scene"), Presenter.IsReady());
                TestEqual(TEXT("All actors retained"), Presenter.GetActorCount(), 6);
            }
            TWeakObjectPtr<ARobotVisual> OldRobot = Presenter.GetRobotVisual(0);
            TestTrue(TEXT("Rebuild"), Presenter.Build(*Owner, Theme, Initial));
            TestFalse(TEXT("Old visual removed"), OldRobot.IsValid());
            TestEqual(TEXT("No duplicate tracked actors"), Presenter.GetActorCount(), 6);
            if (auto* Removed = Presenter.GetRobotVisual(0))
            {
                Removed->Destroy();
                auto* OtherRobot = Presenter.GetRobotVisual(1);
                Presenter.Update(Initial, Initial, 1.0);
                TestTrue(TEXT("Missing visual does not clear scene"), Presenter.IsReady());
                TestTrue(TEXT("Other robot retained"), IsValid(OtherRobot) && Presenter.GetRobotVisual(1) == OtherRobot);
                TestTrue(TEXT("Fixed cover retained"), IsValid(Presenter.GetObstacleVisual(1)));
            }
        }

        auto InvalidTheme = Theme;
        InvalidTheme.WallTile = nullptr;
        TestFalse(TEXT("Missing required class fails"), Presenter.Build(*Owner, InvalidTheme, Initial));
        TestFalse(TEXT("Scene invalid"), Presenter.IsReady());
        TestTrue(TEXT("Useful error"), Presenter.GetLastError().Contains(TEXT("Wall Tile")));
        TestEqual(TEXT("No partial scene"), Presenter.GetActorCount(), 0);
        auto OffGrid = Initial;
        OffGrid.width += 1;
        TestFalse(TEXT("Off-grid visual layout fails"), Presenter.Build(*Owner, Theme, OffGrid));
        TestTrue(TEXT("Core unchanged by failed visual build"), Core.state().width == Initial.width);
        auto TooLarge = Initial;
        TooLarge.width = 20000;
        TooLarge.height = 20000;
        TooLarge.obstacles.clear();
        TestTrue(TEXT("Floor cells do not count toward generated tile budget"), Presenter.Build(*Owner, Theme, TooLarge));
        TooLarge.width = 1000000;
        TooLarge.height = 1000000;
        TestFalse(TEXT("Budget before spawn"), Presenter.Build(*Owner, Theme, TooLarge));
        TestTrue(TEXT("Budget diagnostic"), Presenter.GetLastError().Contains(TEXT("limit")));
        TestTrue(TEXT("Recover scene"), Presenter.Build(*Owner, Theme, Initial));
        Presenter.Clear();
        TestEqual(TEXT("Stop clears scene"), Presenter.GetActorCount(), 0);
        TestFalse(TEXT("Stop clears ready"), Presenter.IsReady());
        TestTrue(TEXT("Level floor survives rebuild and stop"), LevelFloor.IsValid());
    }
    // Preview does not require robot assets or consume a random-box seed.
    FArenaSandboxDraft Draft;
    FString PreviewError;
    TestTrue(TEXT("Add rectangular preview cover"), Draft.AddFixed(FIntPoint(2,1),FIntPoint(4,2),PreviewError));
    FArenaVisualTheme PreviewTheme = Theme;
    PreviewTheme.Tank = nullptr;
    PreviewTheme.Scout = nullptr;
    PreviewTheme.Ranged = nullptr;
    if (TestTrue(TEXT("Geometry preview without robots"), Presenter.BuildMapPreview(*Owner,PreviewTheme,Draft.Get())))
    {
        TestEqual(TEXT("Two boundary batches and one fixed rectangle"),Presenter.GetActorCount(),3);
        TestTrue(TEXT("No robot actors"),Presenter.GetRobotVisual(0)==nullptr && Presenter.GetRobotVisual(1)==nullptr);
        if (auto* Cover = Presenter.GetObstacleVisual(1))
            TestEqual(TEXT("One rectangle has six tile instances"),Cover->GetTileInstanceCount(),6);
        else AddError(TEXT("Missing preview cover"));
        TestEqual(TEXT("No random boxes in preview"),Draft.Get().RandomBoxCount,3);
        auto* OriginalCover=Presenter.GetObstacleVisual(1);
        TestTrue(TEXT("Preview first robot"),Presenter.SetPreviewRobot(*Owner,Theme,0,
            ERloopRobotType::Tank,Draft.Get().Player0.Position));
        TestTrue(TEXT("Preview second robot"),Presenter.SetPreviewRobot(*Owner,Theme,1,
            ERloopRobotType::Scout,Draft.Get().Player1.Position));
        TWeakObjectPtr<ARobotVisual> Old=Presenter.GetRobotVisual(0);
        auto* Other=Presenter.GetRobotVisual(1);
        TestTrue(TEXT("Replace only first slot"),Presenter.SetPreviewRobot(*Owner,Theme,0,
            ERloopRobotType::Ranged,Draft.Get().Player0.Position));
        TestFalse(TEXT("Old slot destroyed"),Old.IsValid());
        TestTrue(TEXT("Other slot retained"),Other==Presenter.GetRobotVisual(1));
        TestTrue(TEXT("Geometry retained"),OriginalCover==Presenter.GetObstacleVisual(1));
        TestEqual(TEXT("No duplicate preview actors"),Presenter.GetActorCount(),5);
        TestTrue(TEXT("Resize blank draft"),Draft.Resize(1500,1300,PreviewError));
        TestTrue(TEXT("Rebuild preview"),Presenter.BuildMapPreview(*Owner,PreviewTheme,Draft.Get()));
        TestEqual(TEXT("Only boundary batches remain"),Presenter.GetActorCount(),2);
    }
    Presenter.Clear();
    TestTrue(TEXT("Level floor survives preview teardown"),LevelFloor.IsValid());
    Defaults->bAllowQuarterTurn = bOldQuarterTurn;
    World->DestroyWorld(false);
    return true;
}
#endif
