#include "Arena.h"
#include "ArenaMatchCamera.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"

bool AArena::HasHumanParticipant() const
{
    return ControllerTypes[0] == ERloopControllerType::Keyboard ||
           ControllerTypes[1] == ERloopControllerType::Keyboard;
}
bool AArena::CanNavigateMatchCamera() const
{
    return IsProductionMatch() &&
        (MatchState == EArenaMatchState::Paused ||
         (!HasHumanParticipant() &&
          (MatchState == EArenaMatchState::Running || MatchState == EArenaMatchState::Countdown)));
}
FTransform AArena::CalculateMatchCameraTransform_Implementation(double WidthCm,double HeightCm) const
{
    return IsValid(MatchCamera) ? ArenaMatchCamera::Calculate(MatchCamera->GetActorTransform(),WidthCm,HeightCm,MatchCameraSizeResponse) : FTransform::Identity;
}
ACameraActor* AArena::GetActiveMenuCamera() const
{
    if (!bMenuBackgroundActive) return nullptr;
    return IsValid(MainMenuCamera) ? MainMenuCamera.Get() : nullptr;
}

void AArena::EnsureFixedPawn()
{
    if (bCameraShuttingDown) return;
    auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
    if (!PC || !PC->IsLocalController() || IsValid(NavigationPawn)) return;
    // Compatibility for old level GameMode overrides: remove the legacy
    // flying sphere instead of merely pointing the camera elsewhere.
    if (auto* Old=Cast<ADefaultPawn>(PC->GetPawn()))
    {
        PC->UnPossess();
        Old->SetActorHiddenInGame(true);
        Old->SetActorEnableCollision(false);
        Old->Destroy();
    }
    if (!PC->GetPawn())
    {
        FActorSpawnParameters Params;
        Params.Owner=this;
        Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (auto* Anchor=GetWorld()->SpawnActor<APawn>(APawn::StaticClass(),
            FVector::ZeroVector,FRotator::ZeroRotator,Params))
            PC->Possess(Anchor);
    }
    FixedPawn=PC->GetPawn();
}

void AArena::ReleaseNavigationPawn()
{
    if (!IsValid(NavigationPawn)) { NavigationPawn=nullptr; return; }
    auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
    if (PC && PC->GetPawn()==NavigationPawn.Get())
    {
        PC->UnPossess();
        if (!bCameraShuttingDown && FixedPawn.IsValid()) PC->Possess(FixedPawn.Get());
    }
    NavigationPawn->SetActorHiddenInGame(true);
    NavigationPawn->SetActorEnableCollision(false);
    NavigationPawn->Destroy();
    NavigationPawn=nullptr;
    if (PC && PC->PlayerCameraManager) PC->PlayerCameraManager->UnlockFOV();
    EnsureFixedPawn();
}

bool AArena::EnterNavigationPawn()
{
    auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
    if (!PC || !PC->IsLocalController()) return false;
    if (IsValid(NavigationPawn))
    {
        if (PC->GetPawn()!=NavigationPawn.Get()) PC->Possess(NavigationPawn.Get());
        if (PC->GetViewTarget()!=NavigationPawn.Get()) PC->SetViewTarget(NavigationPawn.Get());
        return true;
    }
    if (!IsValid(ProductionCamera)) return false;
    EnsureFixedPawn();
    FActorSpawnParameters Params;
    Params.Owner=this;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FTransform View=ProductionCamera->GetActorTransform();
    NavigationPawn=GetWorld()->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(),
        View.GetLocation(),View.Rotator(),Params);
    if (!IsValid(NavigationPawn)) return false;
    // Stock UE movement and input bindings, no replacement navigation.
    // Hide its sphere mesh and remove collision for unobstructed observation.
    NavigationPawn->SetActorHiddenInGame(true);
    NavigationPawn->SetActorEnableCollision(false);
    PC->Possess(NavigationPawn.Get());
    if (PC->GetPawn()!=NavigationPawn.Get())
    {
        ReleaseNavigationPawn();
        return false;
    }
    PC->SetControlRotation(View.Rotator());
    PC->SetViewTarget(NavigationPawn.Get());
    if (PC->PlayerCameraManager) PC->PlayerCameraManager->SetFOV(ProductionCamera->GetCameraComponent()->FieldOfView);
    return true;
}

void AArena::ClearProductionCamera()
{
    ReleaseNavigationPawn();
    if (IsValid(ProductionCamera))
    {
        if (auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr)
            if (PC->GetViewTarget()==ProductionCamera.Get())
                PC->SetViewTarget(FixedPawn.IsValid() ? static_cast<AActor*>(FixedPawn.Get()) : this);
        ProductionCamera->Destroy();
    }
    ProductionCamera=nullptr;
    bCameraNeedsReset=true;
}

void AArena::UpdateProductionCamera(float)
{
    if (!bEnableGameMenus || bSandboxActive) return;
    auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
    if (!PC || !PC->IsLocalController()) return;
    if (bMenuBackgroundActive && !IsProductionMatch())
    {
        EnsureFixedPawn();
        if (auto* Camera=GetActiveMenuCamera())
            if (PC->GetViewTarget()!=Camera) PC->SetViewTarget(Camera);
        return;
    }
    if (!IsProductionMatch() && !bSetupPreviewActive) return;
    if (!IsValid(MatchCamera))
    {
        if (!bWarnedMissingMatchCamera)
        {
            UE_LOG(LogTemp, Warning, TEXT("Assign a level CameraActor to Arena Match Camera"));
            bWarnedMissingMatchCamera=true;
        }
        return;
    }
    bWarnedMissingMatchCamera=false;
    const bool bFree=CanNavigateMatchCamera();
    const double Width=IsProductionMatch()?MatchConfig.map.width:PreviewDimensions.X;
    const double Height=IsProductionMatch()?MatchConfig.map.height:PreviewDimensions.Y;
    if (!IsValid(ProductionCamera))
    {
        FActorSpawnParameters Params;
        Params.Owner=this;
        Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        const auto Frame=CalculateMatchCameraTransform(Width,Height);
        ProductionCamera=GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(),
            Frame.GetLocation(),Frame.Rotator(),Params);
        if (!IsValid(ProductionCamera)) return;
        bCameraNeedsReset=true;
    }
    if (bCameraNeedsReset)
    {
        const auto Frame=CalculateMatchCameraTransform(Width,Height);
        ProductionCamera->SetActorLocationAndRotation(Frame.GetLocation(),Frame.GetRotation());
        auto* Camera=ProductionCamera->GetCameraComponent();
        // Copy authored lens/post-process settings without moving the level reference.
        const auto* Source=MatchCamera->GetCameraComponent();
        Camera->SetProjectionMode(ECameraProjectionMode::Perspective);
        Camera->SetFieldOfView(Source->FieldOfView);
        Camera->SetAspectRatio(Source->AspectRatio);
        Camera->SetConstraintAspectRatio(Source->bConstrainAspectRatio);
        Camera->PostProcessSettings=Source->PostProcessSettings;
        Camera->PostProcessBlendWeight=Source->PostProcessBlendWeight;
        bCameraNeedsReset=false;
    }
    if (bFree && EnterNavigationPawn()) return;
    ReleaseNavigationPawn();
    EnsureFixedPawn();
    if (PC->GetViewTarget()!=ProductionCamera.Get()) PC->SetViewTarget(ProductionCamera.Get());
}

void AArena::ExitPausedMatch()
{
    if (bMutatingMatch || MatchState!=EArenaMatchState::Paused || !IsProductionMatch()) return;
    if (IsReplayPlayback()) { ExitReplay(); return; }
    StopMatch();
    bHasCapturedConfig=false;
    OpenMatchSetup();
}
