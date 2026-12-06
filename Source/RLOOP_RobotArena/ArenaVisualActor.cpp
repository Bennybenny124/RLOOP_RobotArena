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
    // Blueprint children may opt into presentation-only Tick if needed.
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;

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
    // Generic cube is a starting point only; Blueprint authors calibrate it
    // manually. Changing NominalFootprintCm never scales the artwork.
    PlaceholderMesh->SetRelativeLocation(FVector(0.0, 0.0, 50.0));
    RefreshFootprintPreview();
}

void AArenaVisualActor::RefreshFootprintPreview()
{
    // Independent of VisualRoot, mesh bounds, local mesh transforms and height.
    FootprintPreview->SetRelativeLocation(FVector(0.0, 0.0, 0.5));
    FootprintPreview->SetRelativeRotation(FRotator::ZeroRotator);
    FootprintPreview->SetRelativeScale3D(FVector::OneVector);
    const bool bValid = ArenaVisualLayout::MatchesFootprint(NominalFootprintCm, NominalFootprintCm);
    FootprintPreview->SetVisibility(bValid);
    FootprintPreview->SetBoxExtent(bValid
        ? FVector(NominalFootprintCm.X / 2.0, NominalFootprintCm.Y / 2.0, 0.5)
        : FVector::ZeroVector, false);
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
        else if (const USkeletalMeshComponent* SkeletalMesh = Cast<USkeletalMeshComponent>(Component))
        {
            if (SkeletalMesh->GetSkeletalMeshAsset()) return true;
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
    if (!ArenaVisualLayout::MatchesFootprint(NominalFootprintCm, NominalFootprintCm))
        UE_LOG(LogTemp, Warning, TEXT("%s: invalid nominal visual footprint."), *GetName());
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
        (bAllowQuarterTurn && !FMath::IsNearlyEqual(NominalFootprintCm.X, NominalFootprintCm.Y, ArenaVisualLayout::ToleranceCm)) ||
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
    // Generic robot defaults only. Each child BP may author its own footprint
    // and mesh calibration; no runtime dimension mapping.
    NominalFootprintCm = FVector2D(ArenaVisualLayout::RobotSizeCm, ArenaVisualLayout::RobotSizeCm);
    PlaceholderMesh->SetRelativeScale3D(FVector(0.5, 0.5, 0.5));
    PlaceholderMesh->SetRelativeLocation(FVector(0.0, 0.0, 25.0));
}
