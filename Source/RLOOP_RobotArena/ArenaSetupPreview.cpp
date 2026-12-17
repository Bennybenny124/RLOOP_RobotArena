#include "Arena.h"

bool AArena::RefreshSetupPreview(const FArenaMatchSetup& Setup, FString& Error)
{
    Error.Reset();
    if (!bSetupPreviewActive || bSandboxActive || bHasSnapshot)
        return true;
    if (!bEnableVisualPresentation) return true;
    FArenaMapEntry Entry;
    if (!MapRepository.Find(Setup.MapId,Entry,Error))
    {
        PreviewPresenter.Clear();
        PreviewMapId.Reset();
        PreviewMapHash.Reset();
        PreviewRoles[0]=PreviewRoles[1]=INDEX_NONE;
        return false;
    }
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
    if (!bSetupPreviewActive) return;
    bSetupPreviewActive=false;
    PreviewPresenter.Clear();
    PreviewMapId.Reset();
    PreviewMapHash.Reset();
    PreviewRoles[0]=PreviewRoles[1]=INDEX_NONE;
    if (!IsProductionMatch()) ClearProductionCamera();
}
