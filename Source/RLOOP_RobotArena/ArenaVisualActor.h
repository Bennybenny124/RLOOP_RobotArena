#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ArenaVisualActor.generated.h"

class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;

// Visual-only actor. The root is the center of the footprint at ground Z=0.
// Blueprint authors calibrate descendants of VisualRoot, not the actor root.
UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AArenaVisualActor : public AActor
{
    GENERATED_BODY()

public:
    AArenaVisualActor();

    // Authored once in each Blueprint child's Class Defaults. Full XY size,
    // independent of the mesh transform; PlaceVisual validates against Core.
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Visual", meta = (ClampMin = "0.001", Units = "cm"))
    FVector2D NominalFootprintCm = FVector2D(100.0, 100.0);

    // Enable for exterior wall and corner Blueprint children only.
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Visual")
    bool bAllowQuarterTurn = false;

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    FVector2D GetNominalFootprintCm() const { return NominalFootprintCm; }

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    bool MatchesFootprint(FVector2D ExpectedFootprintCm) const;

    // The presenter calls this with the authoritative center and full footprint.
    // Yaw is zero except for wall/corner modules, which accept quarter turns.
    // No actor/mesh scaling to match a requested size.
    bool PlaceVisual(FVector2D CenterCm, FVector2D ExpectedFootprintCm,
                     double YawDegrees, FString& OutError);

    // Static modular assets: one authored static mesh, repeated at unit-scale
    // tile transforms. Called once on a newly spawned visual actor.
    bool BuildTileInstances(const TArray<FTransform>& WorldTiles, FString& OutError);

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    int32 GetTileInstanceCount() const;

protected:
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Arena|Visual")
    TObjectPtr<USceneComponent> VisualRoot;

    // Replace this mesh or clear it and add your own components under VisualRoot.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Arena|Visual")
    TObjectPtr<UStaticMeshComponent> PlaceholderMesh;

private:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Arena|Visual",
              meta = (AllowPrivateAccess = "true"))
    TObjectPtr<USceneComponent> PlacementRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Arena|Visual",
              meta = (AllowPrivateAccess = "true"))
    TObjectPtr<UBoxComponent> FootprintPreview;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category = "Arena|Visual", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<UInstancedStaticMeshComponent> TileInstances;

    void RefreshFootprintPreview();
    void DisableVisualPhysics();
    bool HasMeshAsset() const;
};

// Generic robot parent provides an extension point for shared robot visuals.
// Role-specific appearance and visual behavior belong to Blueprint children.
UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API ARobotVisual : public AArenaVisualActor
{
    GENERATED_BODY()

public:
    ARobotVisual();
};
