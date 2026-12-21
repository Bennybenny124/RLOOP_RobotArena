#include "ArenaSandboxMenu.h"
#include "Arena.h"
#include "ArenaSandboxCamera.h"
#include "ArenaMenuLayout.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "Rendering/DrawElementTypes.h"

TSharedRef<SWidget> UArenaSandboxMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildSandbox(*WidgetTree);
        Width = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Width")));
        Height = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Height")));
        Tool = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Tool")));
        MapName = Cast<UEditableTextBox>(WidgetTree->FindWidget(TEXT("MapName")));
        RandomCount = Cast<UEditableTextBox>(WidgetTree->FindWidget(TEXT("RandomCount")));
        Status = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Status")));
        ResizeButtonText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("ResizeButtonText")));
        ResizeButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ResizeButton")));
        ApplyRandomButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ApplyRandomButton")));
        SaveButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("SaveButton")));
        CancelButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("CancelButton")));
    }
    return Super::RebuildWidget();
}

void UArenaSandboxMenu::NativeConstruct()
{
    Super::NativeConstruct();
    // Existing WBPs may still have the old transparent hit area behind the grid.
    // Align its right edge without touching the authored tool panel.
    if (auto* Surface = WidgetTree->FindWidget(TEXT("HitSurface")))
    {
        if (auto* CanvasSlot = Cast<UCanvasPanelSlot>(Surface->Slot))
        {
            FAnchors Anchors = CanvasSlot->GetAnchors();
            Anchors.Maximum.X = ArenaSandboxCamera::ToolLeft;
            CanvasSlot->SetAnchors(Anchors);
        }
    }

    const auto PopulateSize = [](UComboBoxString* Combo, int32 Min, int32 Max, int32 Current)
    {
        Combo->ClearOptions();
        for (int32 Value = Min; Value <= Max; Value += ArenaMapLimits::CellSize)
            Combo->AddOption(FString::FromInt(Value));
        Combo->SetSelectedOption(FString::FromInt(Current));
    };
    PopulateSize(Width.Get(), ArenaMapLimits::MinWidth, ArenaMapLimits::MaxWidth, static_cast<int32>(Draft.Get().WidthCm));
    PopulateSize(Height.Get(), ArenaMapLimits::MinHeight, ArenaMapLimits::MaxHeight, static_cast<int32>(Draft.Get().HeightCm));
    Tool->ClearOptions();
    // Match ETool by index so changing a caption never changes its action.
    for (const FText& Option : {FixedCoverCaption, MovableBoxCaption, SpawnOneCaption, SpawnTwoCaption, EraserCaption})
        Tool->AddOption(Option.ToString());
    Tool->SetSelectedIndex(0);
    RandomCount->SetText(FText::AsNumber(Draft.Get().RandomBoxCount));
    if (!ResizeButtonText) ResizeButtonText = Cast<UTextBlock>(ResizeButton->GetChildAt(0));
    if (ResizeButtonText && PendingResize == FIntPoint::ZeroValue) ResizeCaption = ResizeButtonText->GetText();
    ClearResizeConfirmation();
    ResizeButton->OnClicked.AddUniqueDynamic(this, &UArenaSandboxMenu::HandleResize);
    ApplyRandomButton->OnClicked.AddUniqueDynamic(this, &UArenaSandboxMenu::HandleRandomCount);
    SaveButton->OnClicked.AddUniqueDynamic(this, &UArenaSandboxMenu::HandleSave);
    CancelButton->OnClicked.AddUniqueDynamic(this, &UArenaSandboxMenu::HandleCancel);
}

void UArenaSandboxMenu::SetStatus(const FString& Message)
{
    if (Status)
        Status->SetText(FText::FromString(PreviewError.IsEmpty()
            ? Message : Message + TEXT("\nPreview: ") + PreviewError));
}
void UArenaSandboxMenu::RefreshPreview()
{
    PreviewError.Reset();
    if (!IsValid(Arena)) PreviewError = TEXT("Arena unavailable");
    else Arena->RefreshMapPreview(Draft.Get(), PreviewError);
    SetStatus(TEXT("Map draft ready. Blue/red markers are spawn positions."));
}
void UArenaSandboxMenu::CancelDrag()
{
    bDragging = bHoverValid = bRectangleValid = false;
}
void UArenaSandboxMenu::ClearResizeConfirmation()
{
    PendingResize = FIntPoint::ZeroValue;
    if (ResizeButtonText) ResizeButtonText->SetText(ResizeCaption);
}
bool UArenaSandboxMenu::Pick(const FGeometry& Geometry, const FPointerEvent& Event,
    FVector2D& World, FIntPoint& Cell) const
{
    auto* PC = GetOwningPlayer();
    if (!PC || !IsValid(Arena) || !Arena->IsSandboxActive()) return false;
    const FVector2D Size = Geometry.GetLocalSize();
    if (Size.X <= 0 || Size.Y <= 0) return false;
    const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
    if (Local.X < 0 || Local.Y < 0 || Local.X >= Size.X*ArenaSandboxCamera::ToolLeft || Local.Y >= Size.Y)
        return false;
    int32 X=0,Y=0;
    PC->GetViewportSize(X,Y);
    if (X<=0 || Y<=0) return false;
    FVector Origin, Direction;
    if (!PC->DeprojectScreenPositionToWorld(Local.X/Size.X*X, Local.Y/Size.Y*Y, Origin, Direction) ||
        FMath::IsNearlyZero(Direction.Z)) return false;
    const double Distance = -Origin.Z/Direction.Z;
    // Orthographic deprojection origins can be on either side of the floor
    // depending on near-plane settings. Intersect the complete viewing line.
    const FVector Point = Origin + Direction*Distance;
    World = FVector2D(Point.X,Point.Y);
    return Draft.WorldToCell(World,Cell);
}
void UArenaSandboxMenu::UpdateDrag(FIntPoint Cell)
{
    if (bHoverValid && Cell==DragEnd) return;
    bHoverValid = true;
    DragEnd = Cell;
    FArenaMapConfig Candidate;
    FString Error;
    bRectangleValid = Draft.TryFixedRectangle(DragStart,DragEnd,Candidate,Error);
    SetStatus(bRectangleValid ? FString::Printf(TEXT("Fixed cover: %d x %d cells"),
        FMath::Abs(DragStart.X-DragEnd.X)+1,FMath::Abs(DragStart.Y-DragEnd.Y)+1) : Error);
}
FReply UArenaSandboxMenu::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !Tool)
        return Super::NativeOnMouseButtonDown(Geometry,Event);
    FVector2D World;
    FIntPoint Cell;
    if (!Pick(Geometry,Event,World,Cell))
        return Super::NativeOnMouseButtonDown(Geometry,Event);
    ClearResizeConfirmation();
    FString Error;
    bool bChanged = false;
    switch (static_cast<ETool>(Tool->GetSelectedIndex()))
    {
        case ETool::Fixed:
            CancelDrag();
            bDragging = true;
            DragStart = Cell;
            UpdateDrag(Cell);
            return FReply::Handled().CaptureMouse(TakeWidget());
        case ETool::Movable: bChanged = Draft.AddMovable(Cell,Error); break;
        case ETool::Spawn0: bChanged = Draft.MoveSpawn(0,Cell,Error); break;
        case ETool::Spawn1: bChanged = Draft.MoveSpawn(1,Cell,Error); break;
        case ETool::Erase: bChanged = Draft.Erase(World,Error); break;
        default: return FReply::Handled();
    }
    if (bChanged) RefreshPreview();
    else SetStatus(Error);
    return FReply::Handled();
}
FReply UArenaSandboxMenu::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (!bDragging) return Super::NativeOnMouseMove(Geometry,Event);
    FVector2D World;
    FIntPoint Cell;
    if (Pick(Geometry,Event,World,Cell)) UpdateDrag(Cell);
    else
    {
        bHoverValid = bRectangleValid = false;
        SetStatus(TEXT("Drag inside the arena; release outside to cancel."));
    }
    return FReply::Handled();
}
FReply UArenaSandboxMenu::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (!bDragging || Event.GetEffectingButton()!=EKeys::LeftMouseButton)
        return Super::NativeOnMouseButtonUp(Geometry,Event);
    FVector2D World;
    FIntPoint Cell;
    FString Error;
    const bool bPicked = Pick(Geometry,Event,World,Cell);
    const bool bAdded = bPicked && Draft.AddFixed(DragStart,Cell,Error);
    CancelDrag();
    if (bAdded) RefreshPreview();
    else SetStatus(bPicked ? Error : FString(TEXT("Rectangle cancelled")));
    return FReply::Handled().ReleaseMouseCapture();
}
void UArenaSandboxMenu::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
    CancelDrag();
    Super::NativeOnMouseCaptureLost(Event);
}
void UArenaSandboxMenu::HandleResize()
{
    if (!Width || !Height) return;
    const FIntPoint Requested(FCString::Atoi(*Width->GetSelectedOption()),
                              FCString::Atoi(*Height->GetSelectedOption()));
    const auto& M = Draft.Get();
    if (Requested.X == M.WidthCm && Requested.Y == M.HeightCm)
    {
        ClearResizeConfirmation();
        SetStatus(TEXT("Size unchanged"));
        return;
    }
    // Compare with a freshly resized blank map to detect manually moved
    // spawn markers as well as placed obstacles.
    FArenaSandboxDraft Blank;
    FString Error;
    if (!Blank.Resize(static_cast<int32>(M.WidthCm),static_cast<int32>(M.HeightCm),Error))
    {
        SetStatus(Error);
        return;
    }
    const bool bEdited = !M.Obstacles.IsEmpty() ||
        M.Player0.Position != Blank.Get().Player0.Position || M.Player1.Position != Blank.Get().Player1.Position;
    if (bEdited && PendingResize != Requested)
    {
        PendingResize = Requested;
        if (ResizeButtonText) ResizeButtonText->SetText(ClearResizeCaption);
        SetStatus(FString::Printf(TEXT("Resize clears all obstacles and resets spawn positions. Press %s to proceed."),
            *ClearResizeCaption.ToString()));
        return;
    }
    CancelDrag();
    ClearResizeConfirmation();
    if (Draft.Resize(Requested.X,Requested.Y,Error)) RefreshPreview();
    else SetStatus(Error);
}
bool UArenaSandboxMenu::ApplyRandomCount(FString& Error)
{
    if (!RandomCount) { Error=TEXT("Random count input missing"); return false; }
    const FString Text = RandomCount->GetText().ToString().TrimStartAndEnd();
    if (Text.IsEmpty() || Text.Len()>3)
    {
        Error=TEXT("Random box count must be an integer from 0 to 256");
        return false;
    }
    for (const TCHAR C : Text)
        if (C<TEXT('0') || C>TEXT('9'))
        {
            Error=TEXT("Random box count must be an integer from 0 to 256");
            return false;
        }
    if (!Draft.SetRandomCount(FCString::Atoi(*Text),Error)) return false;
    RandomCount->SetText(FText::FromString(FString::FromInt(Draft.Get().RandomBoxCount)));
    return true;
}
void UArenaSandboxMenu::HandleRandomCount()
{
    ClearResizeConfirmation();
    FString Error;
    if (ApplyRandomCount(Error)) SetStatus(TEXT("Random count updated; boxes spawn only at match start."));
    else SetStatus(Error);
}
void UArenaSandboxMenu::HandleSave()
{
    if (!IsValid(Arena) || !MapName || !Width || !Height) return;
    // Never save a size different from the one currently shown in 3D.
    if (FCString::Atoi(*Width->GetSelectedOption()) != Draft.Get().WidthCm ||
        FCString::Atoi(*Height->GetSelectedOption()) != Draft.Get().HeightCm)
    {
        SetStatus(TEXT("Apply or revert the pending size before saving"));
        return;
    }
    FString Error, Id;
    if (!ApplyRandomCount(Error) || !Draft.Validate(Error) ||
        !Arena->CreateMap(MapName->GetText().ToString(),Draft.Get(),Id,Error))
    {
        SetStatus(Error);
        return;
    }
    Arena->CloseSandbox();
}
void UArenaSandboxMenu::HandleCancel()
{
    if (IsValid(Arena)) Arena->CloseSandbox();
}

int32 UArenaSandboxMenu::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry,
    const FSlateRect& CullingRect, FSlateWindowElementList& Elements, int32 LayerId,
    const FWidgetStyle& Style, bool bParentEnabled) const
{
    const int32 Base = Super::NativePaint(Args,Geometry,CullingRect,Elements,LayerId,Style,bParentEnabled);
    auto* PC = GetOwningPlayer();
    if (!PC || !IsValid(Arena) || !Arena->IsSandboxActive()) return Base;
    int32 X=0,Y=0;
    PC->GetViewportSize(X,Y);
    if (X<=0 || Y<=0) return Base;
    const FVector2D Size = Geometry.GetLocalSize();
    const auto Project = [PC,X,Y,Size](FVector2D World, FVector2D& Local)
    {
        FVector2D Screen;
        if (!PC->ProjectWorldLocationToScreen(FVector(World.X,World.Y,0),Screen,false)) return false;
        Local = FVector2D(Screen.X/X*Size.X,Screen.Y/Y*Size.Y);
        return true;
    };
    const auto Line = [&](FVector2D A, FVector2D B, FLinearColor Color, float Thickness)
    {
        FVector2D P,Q;
        if (!Project(A,P) || !Project(B,Q)) return;
        // Do not paint across the tool area during viewport/camera transition.
        if (P.X<0 || Q.X<0 || P.X>=Size.X*ArenaSandboxCamera::ToolLeft ||
            Q.X>=Size.X*ArenaSandboxCamera::ToolLeft || P.Y<0 || Q.Y<0 ||
            P.Y>Size.Y || Q.Y>Size.Y) return;
        TArray<FVector2f> Points{FVector2f(P),FVector2f(Q)};
        FSlateDrawElement::MakeLines(Elements,Base+1,Geometry.ToPaintGeometry(),MoveTemp(Points),
            ESlateDrawEffect::None,Color,true,Thickness);
    };
    const auto Rect = [&](FVector2D Min,FVector2D Max,FLinearColor Color,float Thickness)
    {
        Line(Min,FVector2D(Max.X,Min.Y),Color,Thickness);
        Line(FVector2D(Max.X,Min.Y),Max,Color,Thickness);
        Line(Max,FVector2D(Min.X,Max.Y),Color,Thickness);
        Line(FVector2D(Min.X,Max.Y),Min,Color,Thickness);
    };
    const auto& M = Draft.Get();
    const double HW=M.WidthCm/2,HH=M.HeightCm/2;
    const FLinearColor Grid(0.65f,0.8f,0.9f,0.23f);
    for (double GX=-HW; GX<=HW; GX+=100) Line(FVector2D(GX,-HH),FVector2D(GX,HH),Grid,1);
    for (double GY=-HH; GY<=HH; GY+=100) Line(FVector2D(-HW,GY),FVector2D(HW,GY),Grid,1);
    // Outline authored footprints and spawn markers, including when a BP
    // mapping is missing. Slate draws in packaged builds, unlike debug lines.
    for (const auto& O : M.Obstacles)
        Rect(O.Center-O.HalfExtent,O.Center+O.HalfExtent,
            O.bMovable ? FLinearColor(1,0.55f,0.15f,0.8f) : FLinearColor(0.8f,0.85f,0.9f,0.7f),1.5f);
    const auto Marker = [&](FVector2D P,FLinearColor Color)
    {
        Rect(P-FVector2D(25,25),P+FVector2D(25,25),Color,3);
        Line(P-FVector2D(25,0),P+FVector2D(25,0),Color,2);
        Line(P-FVector2D(0,25),P+FVector2D(0,25),Color,2);
    };
    Marker(M.Player0.Position,FLinearColor(0.1f,0.55f,1,1));
    Marker(M.Player1.Position,FLinearColor(1,0.18f,0.12f,1));
    if (bDragging && bHoverValid)
    {
        const FVector2D A=Draft.CellCenter(DragStart), B=Draft.CellCenter(DragEnd);
        Rect(FVector2D(FMath::Min(A.X,B.X)-50,FMath::Min(A.Y,B.Y)-50),
             FVector2D(FMath::Max(A.X,B.X)+50,FMath::Max(A.Y,B.Y)+50),
             bRectangleValid ? FLinearColor(0.2f,1,0.55f,1) : FLinearColor(1,0.15f,0.1f,1),3);
    }
    return Base+1;
}
