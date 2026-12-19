#include "Arena.h"
#include "ArenaSandboxMenu.h"
#include "ArenaSandboxCamera.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

bool AArena::OpenSandbox(FString& Error)
{
    Error.Reset();
    if (bSandboxActive || bMutatingMatch || bHasSnapshot ||
        MatchState == EArenaMatchState::Running || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Finished ||
        !bEnableGameMenus || !EnsureMenus())
    {
        Error = TEXT("Sandbox requires an idle production menu");
        return false;
    }
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController())
    {
        Error = TEXT("Sandbox requires a local player");
        return false;
    }

    UClass* MenuClass = SandboxMenuClass ? SandboxMenuClass.Get() : UArenaSandboxMenu::StaticClass();
    auto* Menu = CreateWidget<UArenaSandboxMenu>(PC, MenuClass);
    if (!IsValid(Menu))
    {
        Error = TEXT("Cannot create sandbox menu");
        return false;
    }
    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const auto Frame = ArenaSandboxCamera::Calculate(FIntPoint(1920,1080));
    auto* Camera = GetWorld()->SpawnActor<ACameraActor>(
        ACameraActor::StaticClass(), Frame.Location, Frame.Rotation, Params);
    if (!IsValid(Camera))
    {
        Error = TEXT("Cannot create sandbox camera");
        return false;
    }
    Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Orthographic);
    // Match the real viewport aspect exactly so the projection uses the
    // horizontal OrthoWidth regardless of the player's FOV-axis policy.
    Camera->GetCameraComponent()->SetConstraintAspectRatio(true);
    Camera->GetCameraComponent()->SetAspectRatio(1920.0f/1080.0f);
    Camera->GetCameraComponent()->SetOrthoWidth(static_cast<float>(Frame.OrthoWidth));

    HideMenus();
    PreSandboxViewTarget = PC->GetViewTarget();
    SandboxCamera = Camera;
    SandboxMenu = Menu;
    SandboxViewport = FIntPoint::ZeroValue;
    bSandboxActive = true;
    UpdateSandboxCamera();
    // Cut on entry: mouse-to-world selection is valid immediately after the
    // first rendered camera frame. No camera movement on map resize/edit.
    PC->SetViewTarget(Camera);
    Menu->SetArena(this);
    Menu->ForceVolatile(true); // NativePaint follows projection and drag state.
    Menu->AddToViewport(20);
    ApplyMenuInput();
    Menu->RefreshPreview();
    return true;
}

void AArena::UpdateSandboxCamera()
{
    if (!bSandboxActive || !IsValid(SandboxCamera)) return;
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC) return;
    int32 X = 0, Y = 0;
    PC->GetViewportSize(X, Y);
    if (X <= 0 || Y <= 0) return;
    const FIntPoint Size(X,Y);
    if (Size != SandboxViewport)
    {
        SandboxViewport = Size;
        const auto Frame = ArenaSandboxCamera::Calculate(Size);
        SandboxCamera->SetActorLocationAndRotation(Frame.Location, Frame.Rotation);
        SandboxCamera->GetCameraComponent()->SetAspectRatio(static_cast<float>(X)/Y);
        SandboxCamera->GetCameraComponent()->SetOrthoWidth(static_cast<float>(Frame.OrthoWidth));
    }
    if (PC->GetViewTarget() != SandboxCamera.Get())
        PC->SetViewTarget(SandboxCamera.Get());
}

bool AArena::RefreshMapPreview(const FArenaMapConfig& Map, FString& Error)
{
    if (!bSandboxActive)
    {
        Error = TEXT("No active sandbox preview");
        return false;
    }
    if (!PreviewPresenter.BuildMapPreview(*this, VisualTheme, Map))
    {
        Error = PreviewPresenter.GetLastError();
        return false;
    }
    Error.Reset();
    return true;
}

void AArena::CloseSandboxSession(bool bRestoreCamera)
{
    if (!bSandboxActive) return;
    bSandboxActive = false;
    if (IsValid(SandboxMenu))
    {
        SandboxMenu->SetVisibility(ESlateVisibility::Collapsed);
        SandboxMenu->RemoveFromParent();
    }
    SandboxMenu = nullptr;
    PreviewPresenter.Clear();
    if (bRestoreCamera)
    {
        if (auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
        {
            AActor* Previous = PreSandboxViewTarget.Get();
            PC->SetViewTarget(IsValid(Previous) ? Previous : this);
        }
    }
    PreSandboxViewTarget.Reset();
    if (IsValid(SandboxCamera)) SandboxCamera->Destroy();
    SandboxCamera = nullptr;
    SandboxViewport = FIntPoint::ZeroValue;
}

void AArena::CloseSandbox()
{
    if (!bSandboxActive) return;
    CloseSandboxSession();
    OpenMapLibrary();
}
