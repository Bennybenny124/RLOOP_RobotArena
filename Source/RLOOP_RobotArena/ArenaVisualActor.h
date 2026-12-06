#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ArenaVisualActor.generated.h"

class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;

// Visual-only actor. The root is the center of the footprint at ground Z=0.
// Blueprint authors calibrate descendants of VisualRoot, not the actor root.
UCLASS(Abstract, Blueprintable)
class RLOOP_ROBOTARENA_API AArenaVisualActor : public AActor
{
    GENERATED_BODY()

public:
    AArenaVisualActor();

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    FVector2D GetNominalFootprintCm() const { return NominalFootprintCm; }

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    bool MatchesFootprint(FVector2D ExpectedFootprintCm) const;

    // The presenter calls this with the authoritative center and full footprint.
    // Yaw is zero except for wall/corner modules, which accept quarter turns.
    // No actor/mesh scaling to match a requested size.
    bool PlaceVisual(FVector2D CenterCm, FVector2D ExpectedFootprintCm,
                     double YawDegrees, FString& OutError);

protected:
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;

    // Native asset classes define their fixed footprint and a placeholder mesh.
    void ConfigureAsset(FVector2D FootprintCm, double MeshHeightCm,
                        bool bBelowGround = false, bool bAllowWallYaw = false);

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

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Arena|Visual",
              meta = (AllowPrivateAccess = "true"))
    FVector2D NominalFootprintCm = FVector2D(100.0, 100.0);

    bool bAllowQuarterTurn = false;
    void RefreshFootprintPreview();
    void DisableVisualPhysics();
    bool HasMeshAsset() const;
};

// All three roles share the fixed 50 cm footprint. Role subclasses are
// lightweight native placeholders and may be replaced with child Blueprints.
UCLASS(Abstract, Blueprintable)
class RLOOP_ROBOTARENA_API ARobotVisual : public AArenaVisualActor
{
    GENERATED_BODY()
public:
    ARobotVisual();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API ATankVisual : public ARobotVisual
{
    GENERATED_BODY()
public:
    ATankVisual();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AScoutVisual : public ARobotVisual
{
    GENERATED_BODY()
public:
    AScoutVisual();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API ARangedVisual : public ARobotVisual
{
    GENERATED_BODY()
public:
    ARangedVisual();
};

UCLASS(Abstract, Blueprintable)
class RLOOP_ROBOTARENA_API AObstacleVisual : public AArenaVisualActor
{
    GENERATED_BODY()
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AFixedCoverTileVisual : public AObstacleVisual
{
    GENERATED_BODY()
public:
    AFixedCoverTileVisual();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AMovableCoverVisual : public AObstacleVisual
{
    GENERATED_BODY()
public:
    AMovableCoverVisual();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AFloorTileVisual : public AArenaVisualActor
{
    GENERATED_BODY()
public:
    AFloorTileVisual();
};

// Wall local +Y points out of the arena. Its -Y face is the inner boundary.
// Corner local +X and +Y point outward; the -X/-Y corner meets the playable corner.
UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AWallTileVisual : public AArenaVisualActor
{
    GENERATED_BODY()
public:
    AWallTileVisual();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API AWallCornerVisual : public AArenaVisualActor
{
    GENERATED_BODY()
public:
    AWallCornerVisual();
};
