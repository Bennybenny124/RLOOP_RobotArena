#include "ArenaSandboxMenu.h"
#include "Arena.h"
#include "ArenaSandboxCamera.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "Rendering/DrawElementTypes.h"

namespace
{
UTextBlock* SandboxLabel(UWidgetTree& Tree, UVerticalBox& Panel, const TCHAR* Text)
{
    auto* Label = Tree.ConstructWidget<UTextBlock>();
    Label->SetText(FText::FromString(Text));
    Label->SetAutoWrapText(true);
    Panel.AddChildToVerticalBox(Label)->SetPadding(FMargin(3));
    return Label;
}
UButton* SandboxButton(UWidgetTree& Tree, UVerticalBox& Panel, const TCHAR* Text)
{
    auto* Button = Tree.ConstructWidget<UButton>();
    auto* Label = Tree.ConstructWidget<UTextBlock>();
    Label->SetText(FText::FromString(Text));
    Button->AddChild(Label);
    Panel.AddChildToVerticalBox(Button)->SetPadding(FMargin(3));
    return Button;
}
void SetButtonLabel(UButton* Button, const TCHAR* Text)
{
    if (Button)
        if (auto* Label = Cast<UTextBlock>(Button->GetChildAt(0)))
            Label->SetText(FText::FromString(Text));
}
void Place(UCanvasPanel& Root, UWidget* Child, const FAnchors& Anchors)
{
    auto* Slot = Root.AddChildToCanvas(Child);
    Slot->SetAnchors(Anchors);
    Slot->SetOffsets(FMargin(0));
}
}

TSharedRef<SWidget> UArenaSandboxMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto& Tree = *WidgetTree;
        auto* Root = Tree.ConstructWidget<UCanvasPanel>();
        Tree.RootWidget = Root;

        // A transparent hit surface over the 3D world. It bubbles events to
        // NativeOnMouse*; the opaque tools panel is outside its region.
        auto* HitSurface = Tree.ConstructWidget<UBorder>();
        HitSurface->SetBrushColor(FLinearColor(0,0,0,0));
        HitSurface->SetVisibility(ESlateVisibility::Visible);
        Place(*Root, HitSurface, FAnchors(0,0,static_cast<float>(ArenaSandboxCamera::ToolLeft),1));

        auto* ToolPanel = Tree.ConstructWidget<UBorder>();
        ToolPanel->SetBrushColor(FLinearColor(0.035f,0.045f,0.06f,0.96f));
        ToolPanel->SetPadding(FMargin(8));
        Place(*Root, ToolPanel, FAnchors(static_cast<float>(ArenaSandboxCamera::ToolLeft),0.02f,0.985f,0.98f));
        auto* Scroll = Tree.ConstructWidget<UScrollBox>();
        ToolPanel->AddChild(Scroll);
        auto* Panel = Tree.ConstructWidget<UVerticalBox>();
        Scroll->AddChild(Panel);
        SandboxLabel(Tree,*Panel,TEXT("SANDBOX / NEW MAP"));
        SandboxLabel(Tree,*Panel,TEXT("Map name"));
        MapName = Tree.ConstructWidget<UEditableTextBox>();
        MapName->SetText(FText::FromString(TEXT("Custom Arena")));
        Panel->AddChildToVerticalBox(MapName)->SetPadding(FMargin(3));
        SandboxLabel(Tree,*Panel,TEXT("Width (cm)"));
        Width = Tree.ConstructWidget<UComboBoxString>();
        for (int32 Value=ArenaMapLimits::MinWidth; Value<=ArenaMapLimits::MaxWidth; Value+=100)
            Width->AddOption(FString::FromInt(Value));
        Width->SetSelectedOption(TEXT("1300"));
        Panel->AddChildToVerticalBox(Width)->SetPadding(FMargin(3));
        SandboxLabel(Tree,*Panel,TEXT("Height (cm)"));
        Height = Tree.ConstructWidget<UComboBoxString>();
        for (int32 Value=ArenaMapLimits::MinHeight; Value<=ArenaMapLimits::MaxHeight; Value+=100)
            Height->AddOption(FString::FromInt(Value));
        Height->SetSelectedOption(TEXT("1100"));
        Panel->AddChildToVerticalBox(Height)->SetPadding(FMargin(3));
        ResizeButton = SandboxButton(Tree,*Panel,TEXT("Apply size"));
        ResizeButton->OnClicked.AddUniqueDynamic(this,&UArenaSandboxMenu::HandleResize);

        SandboxLabel(Tree,*Panel,TEXT("Tool"));
        Tool = Tree.ConstructWidget<UComboBoxString>();
        for (const TCHAR* Option : {TEXT("Fixed cover (drag rectangle)"),TEXT("Movable box (click)"),
            TEXT("Spawn P0 (blue)"),TEXT("Spawn P1 (red)"),TEXT("Erase obstacle (click)")})
            Tool->AddOption(Option);
        Tool->SetSelectedIndex(0);
        Panel->AddChildToVerticalBox(Tool)->SetPadding(FMargin(3));
        SandboxLabel(Tree,*Panel,TEXT("Random boxes (not previewed)"));
        RandomCount = Tree.ConstructWidget<UEditableTextBox>();
        RandomCount->SetText(FText::AsNumber(Draft.Get().RandomBoxCount));
        Panel->AddChildToVerticalBox(RandomCount)->SetPadding(FMargin(3));
        auto* Apply = SandboxButton(Tree,*Panel,TEXT("Apply random count"));
        Apply->OnClicked.AddUniqueDynamic(this,&UArenaSandboxMenu::HandleRandomCount);

        Summary = SandboxLabel(Tree,*Panel,TEXT(""));
        Status = SandboxLabel(Tree,*Panel,TEXT("Drag on the grid to place a fixed cover."));
        auto* Save = SandboxButton(Tree,*Panel,TEXT("Save new map"));
        Save->OnClicked.AddUniqueDynamic(this,&UArenaSandboxMenu::HandleSave);
        auto* Cancel = SandboxButton(Tree,*Panel,TEXT("Cancel / Back"));
        Cancel->OnClicked.AddUniqueDynamic(this,&UArenaSandboxMenu::HandleCancel);
    }
    return Super::RebuildWidget();
}

void UArenaSandboxMenu::SetStatus(const FString& Message)
{
    if (Status)
        Status->SetText(FText::FromString(PreviewError.IsEmpty()
            ? Message : Message + TEXT("\nPreview: ") + PreviewError));
}
void UArenaSandboxMenu::UpdateSummary()
{
    const auto& M = Draft.Get();
    if (Summary)
        Summary->SetText(FText::FromString(FString::Printf(TEXT("%.0f x %.0f cm | %d authored | %d random"),
            M.WidthCm, M.HeightCm, M.Obstacles.Num(), M.RandomBoxCount)));
}
void UArenaSandboxMenu::RefreshPreview()
{
    PreviewError.Reset();
    if (!IsValid(Arena)) PreviewError = TEXT("Arena unavailable");
    else Arena->RefreshMapPreview(Draft.Get(), PreviewError);
    UpdateSummary();
    SetStatus(TEXT("Map draft ready. Blue/red markers are spawn positions."));
}
void UArenaSandboxMenu::CancelDrag()
{
    bDragging = bHoverValid = bRectangleValid = false;
}
void UArenaSandboxMenu::ClearResizeConfirmation()
{
    PendingResize = FIntPoint::ZeroValue;
    SetButtonLabel(ResizeButton, TEXT("Apply size"));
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
        SetButtonLabel(ResizeButton,TEXT("Confirm clear + resize"));
        SetStatus(TEXT("Resize clears all obstacles and resets spawn positions. Press Confirm to proceed."));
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
    UpdateSummary();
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
