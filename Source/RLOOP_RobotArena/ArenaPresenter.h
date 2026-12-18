#pragma once

#include "CoreMinimal.h"
#include "ArenaVisualActor.h"
#include "CoreTypes.h"
#include "ArenaMapConfig.h"
#include "ArenaPresenter.generated.h"

// Hard class references: assign authored BP children on Arena or BP_Arena.
USTRUCT(BlueprintType)
struct FArenaVisualTheme
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Robots")
    TSubclassOf<ARobotVisual> Tank;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Robots")
    TSubclassOf<ARobotVisual> Scout;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Robots")
    TSubclassOf<ARobotVisual> Ranged;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover")
    TSubclassOf<AArenaVisualActor> MovableCover;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cover")
    TSubclassOf<AArenaVisualActor> FixedCoverTile;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Environment")
    TSubclassOf<AArenaVisualActor> WallTile;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Environment")
    TSubclassOf<AArenaVisualActor> WallCorner;
};

// Owned by AArena, game-thread only. A presentation failure never changes Core.
// World owns the spawned actors; weak references allow safe teardown.
class RLOOP_ROBOTARENA_API FArenaPresenter
{
public:
    bool Build(AActor& Owner, const FArenaVisualTheme& Theme, const rloop::WorldStateV3& Snapshot);
    // Geometry-only preview. No authoritative match, seed, random boxes or
    // robot actors. The sandbox supplies colored spawn markers separately.
    bool BuildMapPreview(AActor& Owner, const FArenaVisualTheme& Theme, const FArenaMapConfig& Map);
    // Replace only one preview robot, preserving the map and other slot.
    bool SetPreviewRobot(AActor& Owner, const FArenaVisualTheme& Theme, int32 Slot,
                         ERloopRobotType Role, FVector2D Position);
    // Dynamic visuals receive positions only; rotation/scale are not driven here.
    void Update(const rloop::WorldStateV3& Previous, const rloop::WorldStateV3& Current, double Alpha);
    void Clear();

    bool IsReady() const { return bReady; }
    const FString& GetLastError() const { return LastError; }
    ARobotVisual* GetRobotVisual(int32 Slot) const;
    AArenaVisualActor* GetObstacleVisual(uint32 Id) const;
    int32 GetActorCount() const { return Actors.Num(); }

    // A visual-only safety budget; does not restrict headless Core configs.
    static constexpr int64 MaxTileInstances = 20000;

private:
    TArray<TWeakObjectPtr<AArenaVisualActor>> Actors;
    TWeakObjectPtr<ARobotVisual> Robots[2];
    TMap<uint32, TWeakObjectPtr<AArenaVisualActor>> Obstacles;
    bool bReady = false;
    FString LastError;

    bool BuildInternal(AActor& Owner, const FArenaVisualTheme& Theme,
                       const rloop::WorldStateV3& Layout, bool bIncludeRobots);
    AArenaVisualActor* Spawn(AActor& Owner, TSubclassOf<AArenaVisualActor> Class,
                             FVector2D Center, const FString& Label);
    bool Fail(const FString& Error);
};
