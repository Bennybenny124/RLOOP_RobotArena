#include "Arena.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

bool AArena::RefreshSetupPreview(const FArenaMatchSetup& Setup, FString& Error)
{
    Error.Reset();
    if (!bSetupPreviewActive || bSandboxActive || bHasSnapshot)
        return true;
    FArenaMapEntry Entry;
    if (!MapRepository.Find(Setup.MapId,Entry,Error))
    {
        PreviewPresenter.Clear();
        PreviewMapId.Reset();
        PreviewMapHash.Reset();
        PreviewRoles[0]=PreviewRoles[1]=INDEX_NONE;
        return false;
    }
    const FVector2D Dimensions(Entry.Config.WidthCm,Entry.Config.HeightCm);
    if (PreviewDimensions!=Dimensions)
    {
        PreviewDimensions=Dimensions;
        bCameraNeedsReset=true;
        UpdateProductionCamera(0.0f);
    }
    if (!bEnableVisualPresentation) return true;
    if (!PreviewPresenter.IsReady() || PreviewMapId!=Entry.Id || PreviewMapHash!=Entry.ContentHash)
    {
        PreviewRoles[0]=PreviewRoles[1]=INDEX_NONE;
        if (!PreviewPresenter.BuildMapPreview(*this,VisualTheme,Entry.Config))
        {
            Error=PreviewPresenter.GetLastError();
            PreviewMapId.Reset();
            PreviewMapHash.Reset();
            return false;
        }
        PreviewMapId=Entry.Id;
        PreviewMapHash=Entry.ContentHash;
    }
    const ERloopRobotType Roles[]={Setup.Player0Role,Setup.Player1Role};
    const FVector2D Positions[]={Entry.Config.Player0.Position,Entry.Config.Player1.Position};
    bool bOk=true;
    for (int32 Slot=0;Slot<2;++Slot)
    {
        if (PreviewRoles[Slot]==static_cast<int32>(Roles[Slot]) && IsValid(PreviewPresenter.GetRobotVisual(Slot)))
            continue;
        if (!PreviewPresenter.SetPreviewRobot(*this,VisualTheme,Slot,Roles[Slot],Positions[Slot]))
        {
            if (!Error.IsEmpty()) Error+=TEXT("\n");
            Error+=PreviewPresenter.GetLastError();
            bOk=false;
        }
        else PreviewRoles[Slot]=static_cast<int32>(Roles[Slot]);
    }
    return bOk;
}

void AArena::ClearSetupPreview()
{
    if (!bSetupPreviewActive && !bMenuBackgroundActive) return;
    bSetupPreviewActive=false;
    bMenuBackgroundActive=false;
    if (IsValid(MenuFallbackCamera)) MenuFallbackCamera->Destroy();
    MenuFallbackCamera=nullptr;
    PreviewDimensions=FVector2D(1300,1100);
    PreviewPresenter.Clear();
    PreviewMapId.Reset();
    PreviewMapHash.Reset();
    PreviewRoles[0]=PreviewRoles[1]=INDEX_NONE;
    if (!IsProductionMatch()) ClearProductionCamera();
}

void AArena::ShowMenuBackground()
{
    if (bHasSnapshot || bSandboxActive || bMenuBackgroundActive) return;
    bMenuBackgroundActive=true;
    EnsureFixedPawn();
    TArray<FArenaMapEntry> Maps;
    FString Error;
    if (bEnableVisualPresentation)
    {
        if (MapRepository.List(Maps,Error))
        {
            const auto* First=Maps.FindByPredicate([](const FArenaMapEntry& E){return E.bBuiltIn;});
            if (First && !PreviewPresenter.BuildMapPreview(*this,VisualTheme,First->Config))
                Error=PreviewPresenter.GetLastError();
        }
        if (!Error.IsEmpty()) UE_LOG(LogTemp,Warning,TEXT("Menu background: %s"),*Error);
    }
    auto* Camera=MainMenuCamera.Get();
    if (!IsValid(Camera))
    {
        FActorSpawnParameters Params;
        Params.Owner=this;
        Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        MenuFallbackCamera=GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(),
            MenuCameraTransform.GetLocation(),MenuCameraTransform.Rotator(),Params);
        Camera=MenuFallbackCamera.Get();
        if (IsValid(Camera)) Camera->GetCameraComponent()->SetFieldOfView(MenuCameraFOV);
    }
    if (IsValid(Camera))
    {
        Camera->GetCameraComponent()->SetProjectionMode(ECameraProjectionMode::Perspective);
        UpdateProductionCamera(0.0f);
        OnMenuCameraActivated(Camera);
    }
}
