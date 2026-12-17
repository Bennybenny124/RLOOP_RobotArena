#include "Arena.h"
#include "ArenaMatchCamera.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Math/RotationMatrix.h"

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
void AArena::ClearProductionCamera()
{
    if (IsValid(ProductionCamera))
    {
        if (auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
            if (PC->GetViewTarget() == ProductionCamera.Get())
            {
                AActor* Previous = PreviousProductionView.Get();
                PC->SetViewTarget(IsValid(Previous) ? Previous : this);
            }
        ProductionCamera->Destroy();
    }
    ProductionCamera = nullptr;
    PreviousProductionView.Reset();
    ProductionViewport = FIntPoint::ZeroValue;
    bCameraNeedsReset = true;
    bPerspectiveCamera = bCameraOneHeld = bCameraTwoHeld = false;
}
void AArena::UpdateProductionCamera(float DeltaTime)
{
    if (!bEnableGameMenus || bSandboxActive || (!IsProductionMatch() && !bSetupPreviewActive)) return;
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController()) return;
    int32 X=0,Y=0;
    PC->GetViewportSize(X,Y);
    if (X<=0 || Y<=0) return;
    const FIntPoint Size(X,Y);
    const bool bSetup = bSetupPreviewActive && !IsProductionMatch();
    const auto Frame = bSetup ? ArenaSandboxCamera::Calculate(Size) : ArenaMatchCamera::Calculate(Size);
    if (!IsValid(ProductionCamera))
    {
        PreviousProductionView = PC->GetViewTarget();
        FActorSpawnParameters Params;
        Params.Owner = this;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ProductionCamera = GetWorld()->SpawnActor<ACameraActor>(
            ACameraActor::StaticClass(),Frame.Location,Frame.Rotation,Params);
        if (!IsValid(ProductionCamera)) return;
        bCameraNeedsReset = true;
    }
    auto* Camera = ProductionCamera->GetCameraComponent();
    Camera->SetConstraintAspectRatio(true);
    Camera->SetAspectRatio(static_cast<float>(X)/Y);
    const bool bFree = CanNavigateMatchCamera();
    const auto Reset = [&]()
    {
        Camera->SetProjectionMode(ECameraProjectionMode::Orthographic);
        Camera->SetOrthoWidth(static_cast<float>(Frame.OrthoWidth));
        ProductionCamera->SetActorLocationAndRotation(Frame.Location,Frame.Rotation);
        bPerspectiveCamera = false;
    };
    if (bCameraNeedsReset || bSetup || (!bFree && MatchState != EArenaMatchState::Finished &&
        MatchState != EArenaMatchState::Error))
        Reset();
    bCameraNeedsReset = false;
    ProductionViewport = Size;
    if (PC->GetViewTarget() != ProductionCamera.Get()) PC->SetViewTarget(ProductionCamera.Get());

    const bool One = PC->IsInputKeyDown(EKeys::One);
    const bool Two = PC->IsInputKeyDown(EKeys::Two);
    if (bFree)
    {
        if (One && !bCameraOneHeld) Reset();
        if (Two && !bCameraTwoHeld)
        {
            const FRotator Angle(-60,-90,0);
            const double Dist = Frame.OrthoWidth / (2.0*FMath::Tan(FMath::DegreesToRadians(35.0)));
            Camera->SetProjectionMode(ECameraProjectionMode::Perspective);
            Camera->SetFieldOfView(70);
            ProductionCamera->SetActorLocationAndRotation(-Angle.Vector()*Dist,Angle);
            bPerspectiveCamera = true;
        }
        const double Dt = FMath::Clamp(static_cast<double>(DeltaTime),0.0,0.05);
        const auto Axis = [PC](const FKey& Plus,const FKey& Minus) {
            return double(PC->IsInputKeyDown(Plus))-double(PC->IsInputKeyDown(Minus));
        };
        FVector Location = ProductionCamera->GetActorLocation();
        FRotator Rotation = ProductionCamera->GetActorRotation();
        if (bPerspectiveCamera)
        {
            float MouseX=0,MouseY=0;
            if (PC->IsInputKeyDown(EKeys::RightMouseButton)) PC->GetInputMouseDelta(MouseX,MouseY);
            Rotation.Yaw += Axis(EKeys::Right,EKeys::Left)*90.0*Dt + MouseX*0.18;
            Rotation.Pitch = FMath::Clamp(Rotation.Pitch + Axis(EKeys::Up,EKeys::Down)*60.0*Dt-MouseY*0.18,-89.0,15.0);
            const FVector Forward = FRotator(0,Rotation.Yaw,0).Vector();
            const FVector Right = FRotationMatrix(FRotator(0,Rotation.Yaw,0)).GetUnitAxis(EAxis::Y);
            Location += (Forward*Axis(EKeys::W,EKeys::S)+Right*Axis(EKeys::D,EKeys::A)+
                FVector::UpVector*Axis(EKeys::E,EKeys::Q)).GetClampedToMaxSize(1.0)*SpectatorSpeedCm*Dt;
        }
        else
        {
            Location += FVector(Axis(EKeys::D,EKeys::A),Axis(EKeys::S,EKeys::W),0)
                .GetClampedToMaxSize(1.0)*SpectatorSpeedCm*Dt;
            Camera->SetOrthoWidth(static_cast<float>(FMath::Clamp(
                static_cast<double>(Camera->OrthoWidth)*FMath::Exp(Axis(EKeys::Q,EKeys::E)*Dt),500.0,6500.0)));
        }
        Location.X=FMath::Clamp(Location.X,-4500.0,4500.0);
        Location.Y=FMath::Clamp(Location.Y,-4500.0,4500.0);
        Location.Z=FMath::Clamp(Location.Z,100.0,8000.0);
        ProductionCamera->SetActorLocationAndRotation(Location,Rotation);
    }
    bCameraOneHeld=One;
    bCameraTwoHeld=Two;
}
void AArena::ExitPausedMatch()
{
    if (bMutatingMatch || MatchState!=EArenaMatchState::Paused || !IsProductionMatch()) return;
    if (IsReplayPlayback()) { ExitReplay(); return; }
    StopMatch();
    bHasCapturedConfig=false;
    OpenMatchSetup();
}
