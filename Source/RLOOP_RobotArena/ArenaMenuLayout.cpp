#include "ArenaMenuLayout.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"

namespace ArenaMenuLayout
{
// Shared starter layout: runtime instances and editor asset source trees.
UVerticalBox* MakeFallbackPanel(UWidgetTree& Tree)
{
    auto* Root = Tree.ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("MenuRoot"));
    Tree.RootWidget = Root;
    auto* Size = Tree.ConstructWidget<USizeBox>();
    Size->SetWidthOverride(320.0f);
    auto* Slot = Root->AddChildToOverlay(Size);
    Slot->SetHorizontalAlignment(HAlign_Center);
    Slot->SetVerticalAlignment(VAlign_Center);
    auto* Panel = Tree.ConstructWidget<UVerticalBox>();
    Size->AddChild(Panel);
    return Panel;
}

template<class T>
T* AddControl(UWidgetTree& Tree, UVerticalBox& Panel, FName Name)
{
    T* Control = Tree.ConstructWidget<T>(T::StaticClass(), Name);
    Panel.AddChildToVerticalBox(Control)->SetPadding(FMargin(4.0f));
#if WITH_EDITORONLY_DATA
    Control->bIsVariable = true;
#endif
    return Control;
}

UTextBlock* AddText(UWidgetTree& Tree, UVerticalBox& Panel, FName Name, const TCHAR* Text)
{
    auto* Label = AddControl<UTextBlock>(Tree, Panel, Name);
    Label->SetText(FText::FromString(Text));
    return Label;
}

UButton* AddButton(UWidgetTree& Tree, UVerticalBox& Panel, FName Name, const TCHAR* Text)
{
    auto* Button = AddControl<UButton>(Tree, Panel, Name);
    auto* Label = Tree.ConstructWidget<UTextBlock>();
    Label->SetText(FText::FromString(Text));
    Button->AddChild(Label);
    return Button;
}

void BuildMain(UWidgetTree& Tree)
{
    auto& Panel = *MakeFallbackPanel(Tree);
    AddText(Tree, Panel, TEXT("TitleText"), TEXT("RLOOP ROBOT ARENA"));
    AddButton(Tree, Panel, TEXT("StartGameButton"), TEXT("Start Game"));
    AddButton(Tree, Panel, TEXT("ManageReplaysButton"), TEXT("Manage Replays"));
    AddButton(Tree, Panel, TEXT("ManageMapsButton"), TEXT("Manage Maps"));
    AddButton(Tree, Panel, TEXT("ExitGameButton"), TEXT("Exit Game"));
}

void BuildSetup(UWidgetTree& Tree)
{
    // Default layout only; custom WBP layouts can freely position controls.
    auto* Root = Tree.ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("MenuRoot"));
    Tree.RootWidget = Root;
    Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    auto* Border = Tree.ConstructWidget<UBorder>();
    Border->SetBrushColor(FLinearColor(0.035f,0.045f,0.06f,0.96f));
    Border->SetPadding(FMargin(8));
    auto* Slot = Root->AddChildToCanvas(Border);
    Slot->SetAnchors(FAnchors(0.70f,0.02f,0.985f,0.98f));
    Slot->SetOffsets(FMargin(0));
    auto* Scroll = Tree.ConstructWidget<UScrollBox>();
    Border->AddChild(Scroll);
    auto* Column = Tree.ConstructWidget<UVerticalBox>();
    Scroll->AddChild(Column);
    auto& Panel = *Column;
    AddText(Tree, Panel, TEXT("TitleText"), TEXT("Start Game"));
    AddText(Tree, Panel, TEXT("MapLabel"), TEXT("Map"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("MapComboBox"));
    AddText(Tree, Panel, TEXT("ModeLabel"), TEXT("Mode"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("ModeComboBox"));
    AddText(Tree, Panel, TEXT("Player0Label"), TEXT("Player 0"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("Player0RoleComboBox"));
    AddText(Tree, Panel, TEXT("Player0ControllerText"), TEXT("Human"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("Player0ComputerComboBox"));
    AddText(Tree, Panel, TEXT("Player1Label"), TEXT("Player 1"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("Player1RoleComboBox"));
    AddText(Tree, Panel, TEXT("Player1ControllerText"), TEXT("Human"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("Player1ComputerComboBox"));
    auto* Record = AddControl<UCheckBox>(Tree, Panel, TEXT("RecordMatchCheckBox"));
    auto* RecordLabel = Tree.ConstructWidget<UTextBlock>();
    RecordLabel->SetText(FText::FromString(TEXT("Record Match")));
    Record->AddChild(RecordLabel);
    Record->SetIsChecked(true);
    AddText(Tree, Panel, TEXT("ErrorText"), TEXT(""))->SetAutoWrapText(true);
    AddButton(Tree, Panel, TEXT("StartMatchButton"), TEXT("Start"));
    AddButton(Tree, Panel, TEXT("BackButton"), TEXT("Back"));
}

void BuildResult(UWidgetTree& Tree)
{
    auto& Panel = *MakeFallbackPanel(Tree);
    AddText(Tree, Panel, TEXT("ResultText"), TEXT("Match Finished"))->SetAutoWrapText(true);
    AddButton(Tree, Panel, TEXT("RestartButton"), TEXT("Restart"));
    AddButton(Tree, Panel, TEXT("ExitMatchButton"), TEXT("Exit Match"));
}

void BuildPause(UWidgetTree& Tree)
{
    auto* Root=Tree.ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(),TEXT("PauseRoot"));
    Tree.RootWidget=Root;
    Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    auto* Row=Tree.ConstructWidget<UHorizontalBox>();
    Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    auto* Slot=Root->AddChildToCanvas(Row);
    Slot->SetAnchors(FAnchors(0.5f,1.0f));
    Slot->SetAlignment(FVector2D(0.5,1.0));
    Slot->SetOffsets(FMargin(0,-24,0,0));
    Slot->SetAutoSize(true);
    const auto Add=[&](FName Name,const TCHAR* Caption)
    {
        auto* Button=Tree.ConstructWidget<UButton>(UButton::StaticClass(),Name);
#if WITH_EDITORONLY_DATA
        Button->bIsVariable=true;
#endif
        auto* Label=Tree.ConstructWidget<UTextBlock>();
        Label->SetText(FText::FromString(Caption));
        Button->AddChild(Label);
        Row->AddChildToHorizontalBox(Button)->SetPadding(FMargin(8,4));
    };
    Add(TEXT("ContinueButton"),TEXT("Continue"));
    Add(TEXT("QuitButton"),TEXT("Quit"));
}
}
