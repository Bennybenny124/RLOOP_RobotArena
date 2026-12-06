#include "ArenaVisualActor.h"
#include "ArenaVisualLayout.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include <cmath>

AArenaVisualActor::AArenaVisualActor()
{
    PrimaryActorTick.bCanEverTick = false;

    PlacementRoot = CreateDefaultSubobject<USceneComponent>(TEXT("PlacementRoot"));
    PlacementRoot->SetMobility(EComponentMobility::Movable);
    SetRootComponent(PlacementRoot);

    FootprintPreview = CreateDefaultSubobject<UBoxComponent>(TEXT("FootprintPreview"));
    FootprintPreview->SetupAttachment(PlacementRoot);
    FootprintPreview->SetMobility(EComponentMobility::Movable);
    FootprintPreview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FootprintPreview->SetGenerateOverlapEvents(false);
    FootprintPreview->SetHiddenInGame(true);
    FootprintPreview->SetVisibility(true);
    FootprintPreview->SetCanEverAffectNavigation(false);

    VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
    VisualRoot->SetupAttachment(PlacementRoot);
    VisualRoot->SetMobility(EComponentMobility::Movable);

    PlaceholderMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderMesh"));
    PlaceholderMesh->SetupAttachment(VisualRoot);
    PlaceholderMesh->SetMobility(EComponentMobility::Movable);
    PlaceholderMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PlaceholderMesh->SetGenerateOverlapEvents(false);
    PlaceholderMesh->SetCanEverAffectNavigation(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (Cube.Succeeded()) PlaceholderMesh->SetStaticMesh(Cube.Object);

    SetActorEnableCollision(false);
    ConfigureAsset(FVector2D(ArenaVisualLayout::TileSizeCm, ArenaVisualLayout::TileSizeCm), 100.0);
}

void AArenaVisualActor::ConfigureAsset(FVector2D FootprintCm, double MeshHeightCm,
                                      bool bBelowGround, bool bAllowWallYaw)
{
    NominalFootprintCm = FootprintCm;
    bAllowQuarterTurn = bAllowWallYaw;

    // Calibration of the native 100 cm engine cube only. This is authored in
    // the class defaults, never recalculated from a live Core footprint.
    PlaceholderMesh->SetRelativeScale3D(FVector(FootprintCm.X / 100.0,
        FootprintCm.Y / 100.0, MeshHeightCm / 100.0));
    PlaceholderMesh->SetRelativeLocation(FVector(0.0, 0.0,
        (bBelowGround ? -0.5 : 0.5) * MeshHeightCm));
    RefreshFootprintPreview();
}

void AArenaVisualActor::RefreshFootprintPreview()
{
    // Independent of VisualRoot, mesh bounds, local mesh transforms and height.
    FootprintPreview->SetRelativeLocation(FVector(0.0, 0.0, 0.5));
    FootprintPreview->SetRelativeRotation(FRotator::ZeroRotator);
    FootprintPreview->SetRelativeScale3D(FVector::OneVector);
    FootprintPreview->SetBoxExtent(FVector(NominalFootprintCm.X / 2.0,
        NominalFootprintCm.Y / 2.0, 0.5), false);
    FootprintPreview->SetHiddenInGame(true);
}

void AArenaVisualActor::DisableVisualPhysics()
{
    SetActorEnableCollision(false);
    TInlineComponentArray<UPrimitiveComponent*> Components;
    GetComponents(Components);
    for (UPrimitiveComponent* Component : Components)
    {
        if (USkeletalMeshComponent* Skeletal = Cast<USkeletalMeshComponent>(Component))
            Skeletal->SetAllBodiesSimulatePhysics(false);
        if (Component->IsSimulatingPhysics()) Component->SetSimulatePhysics(false);
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Component->SetGenerateOverlapEvents(false);
        Component->SetCanEverAffectNavigation(false);
    }
}

bool AArenaVisualActor::HasMeshAsset() const
{
    TInlineComponentArray<UPrimitiveComponent*> Components;
    GetComponents(Components);
    for (const UPrimitiveComponent* Component : Components)
    {
        if (const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Component))
        {
            if (Mesh->GetStaticMesh()) return true;
        }
        else if (const USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Component))
        {
            if (Mesh->GetSkeletalMeshAsset()) return true;
        }
    }
    return false;
}

void AArenaVisualActor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    RefreshFootprintPreview();
    DisableVisualPhysics();
}

void AArenaVisualActor::BeginPlay()
{
    Super::BeginPlay();
    RefreshFootprintPreview();
    DisableVisualPhysics();
    if (!HasMeshAsset())
        UE_LOG(LogTemp, Warning, TEXT("%s: visual actor has no static or skeletal mesh asset."), *GetName());
}

bool AArenaVisualActor::MatchesFootprint(FVector2D ExpectedFootprintCm) const
{
    return ArenaVisualLayout::MatchesFootprint(NominalFootprintCm, ExpectedFootprintCm);
}

bool AArenaVisualActor::PlaceVisual(FVector2D CenterCm, FVector2D ExpectedFootprintCm,
                                    double YawDegrees, FString& OutError)
{
    OutError.Reset();
    if (!MatchesFootprint(ExpectedFootprintCm))
    {
        OutError = FString::Printf(TEXT("%s: expected %.3f x %.3f cm; asset footprint is %.3f x %.3f cm. Runtime scaling is disabled."),
            *GetName(), ExpectedFootprintCm.X, ExpectedFootprintCm.Y, NominalFootprintCm.X, NominalFootprintCm.Y);
        return false;
    }
    if (!std::isfinite(CenterCm.X) || !std::isfinite(CenterCm.Y) || !std::isfinite(YawDegrees) ||
        (!bAllowQuarterTurn && std::abs(YawDegrees) > ArenaVisualLayout::ToleranceCm) ||
        (bAllowQuarterTurn && std::abs(std::remainder(YawDegrees, 90.0)) > ArenaVisualLayout::ToleranceCm))
    {
        OutError = FString::Printf(TEXT("%s: invalid ground-center or placement yaw."), *GetName());
        return false;
    }
    if (!HasMeshAsset())
    {
        OutError = FString::Printf(TEXT("%s: no static or skeletal mesh asset."), *GetName());
        return false;
    }

    DisableVisualPhysics();
    RefreshFootprintPreview();
    const double Yaw = bAllowQuarterTurn ? std::round(std::remainder(YawDegrees, 360.0) / 90.0) * 90.0 : 0.0;
    const FTransform Target(FRotator(0.0, Yaw, 0.0),
        FVector(CenterCm.X, CenterCm.Y, 0.0), FVector::OneVector);
    SetActorTransform(Target, false, nullptr, ETeleportType::TeleportPhysics);
    if (!GetActorTransform().Equals(Target, ArenaVisualLayout::ToleranceCm))
    {
        OutError = FString::Printf(TEXT("%s: could not apply unit-scale visual placement; check root mobility and attachment."), *GetName());
        return false;
    }
    return true;
}

ARobotVisual::ARobotVisual()
{
    ConfigureAsset(FVector2D(ArenaVisualLayout::RobotSizeCm, ArenaVisualLayout::RobotSizeCm), 50.0);
}

ATankVisual::ATankVisual()
{
    ConfigureAsset(GetNominalFootprintCm(), 60.0);
}

AScoutVisual::AScoutVisual()
{
    ConfigureAsset(GetNominalFootprintCm(), 45.0);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if (Cylinder.Succeeded()) PlaceholderMesh->SetStaticMesh(Cylinder.Object);
}

ARangedVisual::ARangedVisual()
{
    ConfigureAsset(GetNominalFootprintCm(), 35.0);
}

AFixedCoverTileVisual::AFixedCoverTileVisual()
{
    ConfigureAsset(FVector2D(ArenaVisualLayout::TileSizeCm, ArenaVisualLayout::TileSizeCm), 100.0);
}

AMovableCoverVisual::AMovableCoverVisual()
{
    ConfigureAsset(FVector2D(ArenaVisualLayout::MovableCoverSizeCm, ArenaVisualLayout::MovableCoverSizeCm), 80.0);
}

AFloorTileVisual::AFloorTileVisual()
{
    ConfigureAsset(FVector2D(ArenaVisualLayout::TileSizeCm, ArenaVisualLayout::TileSizeCm), 10.0, true);
}

AWallTileVisual::AWallTileVisual()
{
    ConfigureAsset(FVector2D(ArenaVisualLayout::TileSizeCm, ArenaVisualLayout::TileSizeCm), 200.0, false, true);
}

AWallCornerVisual::AWallCornerVisual()
{
    ConfigureAsset(FVector2D(ArenaVisualLayout::TileSizeCm, ArenaVisualLayout::TileSizeCm), 200.0, false, true);
}
