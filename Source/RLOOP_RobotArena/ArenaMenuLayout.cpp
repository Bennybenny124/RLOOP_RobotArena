#include "ArenaMenuLayout.h"
#include "ArenaSandboxCamera.h"
#include "Components/EditableTextBox.h"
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
UVerticalBox* MakeFallbackPanel(UWidgetTree& Tree, float Width = 320.0f)
{
    auto* Root = Tree.ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("MenuRoot"));
    Tree.RootWidget = Root;
    auto* Size = Tree.ConstructWidget<USizeBox>();
    Size->SetWidthOverride(Width);
    auto* Slot = Root->AddChildToOverlay(Size);
    Slot->SetHorizontalAlignment(HAlign_Center);
    Slot->SetVerticalAlignment(VAlign_Center);
    auto* Panel = Tree.ConstructWidget<UVerticalBox>();
    Size->AddChild(Panel);
    return Panel;
}

template<class T>
T* NamedWidget(UWidgetTree& Tree, FName Name)
{
    auto* Control = Tree.ConstructWidget<T>(T::StaticClass(), Name);
#if WITH_EDITORONLY_DATA
    Control->bIsVariable = true;
#endif
    return Control;
}

template<class T>
T* AddControl(UWidgetTree& Tree, UVerticalBox& Panel, FName Name)
{
    auto* Control = NamedWidget<T>(Tree, Name);
    Panel.AddChildToVerticalBox(Control)->SetPadding(FMargin(4.0f));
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
    AddText(Tree, Panel, TEXT("TitleText"), TEXT("RLOOP: ROBOT ARENA"));
    AddButton(Tree, Panel, TEXT("StartGameButton"), TEXT("Start Game"));
    AddButton(Tree, Panel, TEXT("ManageReplaysButton"), TEXT("Manage Replays"));
    AddButton(Tree, Panel, TEXT("ManageMapsButton"), TEXT("Manage Maps"));
    AddButton(Tree, Panel, TEXT("ExitGameButton"), TEXT("Exit Game"));
}

// Keep the buttons and value as separate Designer controls so the artist
// can move them independently while preserving the native event bindings.
static void AddStepper(UWidgetTree& Tree, UVerticalBox& Panel, const TCHAR* Prefix,
    const TCHAR* InitialValue)
{
    const auto Name = [Prefix](const TCHAR* Suffix)
    {
        return FName(*(FString(Prefix) + Suffix));
    };
    auto* Row = Tree.ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), Name(TEXT("Stepper")));
    Panel.AddChildToVerticalBox(Row)->SetPadding(FMargin(4.0f));
    const auto Arrow = [&](const TCHAR* Suffix, const TCHAR* Caption)
    {
        auto* Button = NamedWidget<UButton>(Tree, Name(Suffix));
        auto* Label = Tree.ConstructWidget<UTextBlock>();
        Label->SetText(FText::FromString(Caption));
        Button->AddChild(Label);
        Row->AddChildToHorizontalBox(Button);
    };
    Arrow(TEXT("PrevButton"), TEXT("<"));
    auto* Value = NamedWidget<UTextBlock>(Tree, Name(TEXT("ValueText")));
    Value->SetJustification(ETextJustify::Center);
    Value->SetAutoWrapText(true);
    Value->SetText(FText::FromString(InitialValue));
    auto* Slot = Row->AddChildToHorizontalBox(Value);
    Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    Slot->SetVerticalAlignment(VAlign_Center);
    Slot->SetPadding(FMargin(6.0f, 0.0f));
    Arrow(TEXT("NextButton"), TEXT(">"));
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
    AddText(Tree, Panel, TEXT("MapLabel"), TEXT("Map"));
    AddStepper(Tree, Panel, TEXT("Map"), TEXT("Default Arena"));
    AddText(Tree, Panel, TEXT("ModeLabel"), TEXT("Game Mode"));
    AddStepper(Tree, Panel, TEXT("Mode"), TEXT("PvP"));
    AddStepper(Tree, Panel, TEXT("Player0Role"), TEXT("Tank"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("Player0ComputerComboBox"));
    AddStepper(Tree, Panel, TEXT("Player1Role"), TEXT("Ranged"));
    AddControl<UComboBoxString>(Tree, Panel, TEXT("Player1ComputerComboBox"));
    auto* Record = AddControl<UCheckBox>(Tree, Panel, TEXT("RecordMatchCheckBox"));
    auto* RecordLabel = Tree.ConstructWidget<UTextBlock>();
    RecordLabel->SetText(FText::FromString(TEXT("Record Match")));
    Record->AddChild(RecordLabel);
    Record->SetIsChecked(true);
    AddButton(Tree, Panel, TEXT("StartMatchButton"), TEXT("Start"));
    AddButton(Tree, Panel, TEXT("BackButton"), TEXT("Back"));
}

static void BuildLibrary(UWidgetTree& Tree, bool bReplay)
{
    auto& Panel = *MakeFallbackPanel(Tree, 760.0f);
    AddText(Tree, Panel, TEXT("TitleText"), bReplay ? TEXT("REPLAY LIBRARY") : TEXT("MAP LIBRARY"));
    auto* Size = Tree.ConstructWidget<USizeBox>();
    Size->SetHeightOverride(340.0f);
    Panel.AddChildToVerticalBox(Size);
    auto* Scroll = Tree.ConstructWidget<UScrollBox>();
    Size->AddChild(Scroll);
    // Refresh only clears the data rows. Keep the authored New Map button
    // separately in the scroll box so changing its style or position works.
    Scroll->AddChild(NamedWidget<UVerticalBox>(Tree, TEXT("Entries")));
    if (!bReplay)
    {
        auto* NewMap = NamedWidget<UButton>(Tree, TEXT("NewMapButton"));
        auto* Label = Tree.ConstructWidget<UTextBlock>();
        Label->SetText(FText::FromString(TEXT("+ New Map")));
        NewMap->AddChild(Label);
        Scroll->AddChild(NewMap);
        AddText(Tree, Panel, TEXT("Details"), TEXT("Select a map"))->SetAutoWrapText(true);
    }
    AddText(Tree, Panel, TEXT("Status"), TEXT(""))->SetAutoWrapText(true);
    if (bReplay) AddButton(Tree, Panel, TEXT("WatchButton"), TEXT("Watch"));
    AddButton(Tree, Panel, TEXT("DeleteButton"), TEXT("Delete"));
    AddButton(Tree, Panel, TEXT("ConfirmDeleteButton"), TEXT("Confirm deletion"));
    AddButton(Tree, Panel, TEXT("RefreshButton"), TEXT("Refresh"));
    AddButton(Tree, Panel, TEXT("BackButton"), TEXT("Back"));
}

void BuildReplayLibrary(UWidgetTree& Tree) { BuildLibrary(Tree, true); }
void BuildMapLibrary(UWidgetTree& Tree) { BuildLibrary(Tree, false); }

void BuildLibraryEntry(UWidgetTree& Tree)
{
    auto* Button = NamedWidget<UButton>(Tree, TEXT("EntryButton"));
    Tree.RootWidget = Button;
    auto* Row = Tree.ConstructWidget<UHorizontalBox>();
    Button->AddChild(Row);
    auto* Thumbnail = NamedWidget<USizeBox>(Tree, TEXT("Thumbnail"));
    Thumbnail->SetWidthOverride(132.0f);
    Thumbnail->SetHeightOverride(100.0f);
    auto* ImageSlot = Row->AddChildToHorizontalBox(Thumbnail);
    ImageSlot->SetPadding(FMargin(0, 0, 10, 0));
    ImageSlot->SetVerticalAlignment(VAlign_Center);
    auto* Text = NamedWidget<UTextBlock>(Tree, TEXT("EntryText"));
    Text->SetAutoWrapText(true);
    auto* TextSlot = Row->AddChildToHorizontalBox(Text);
    TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    TextSlot->SetVerticalAlignment(VAlign_Center);
}

static void Place(UCanvasPanel& Root, UWidget* Child, const FAnchors& Anchors)
{
    auto* Slot = Root.AddChildToCanvas(Child);
    Slot->SetAnchors(Anchors);
    Slot->SetOffsets(FMargin(0));
}

void BuildSandbox(UWidgetTree& Tree)
{
    auto* Root = Tree.ConstructWidget<UCanvasPanel>();
    Tree.RootWidget = Root;
    const float Left = static_cast<float>(ArenaSandboxCamera::ToolLeft);
    auto* Surface = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("HitSurface"));
    Surface->SetBrushColor(FLinearColor(0, 0, 0, 0));
    Surface->SetVisibility(ESlateVisibility::Visible);
    Place(*Root, Surface, FAnchors(0, 0, Left, 1));

    auto* Tools = Tree.ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ToolPanel"));
    Tools->SetBrushColor(FLinearColor(0.035f, 0.045f, 0.06f, 0.96f));
    Tools->SetPadding(FMargin(8));
    Place(*Root, Tools, FAnchors(Left, 0.02f, 0.985f, 0.98f));
    auto* Scroll = Tree.ConstructWidget<UScrollBox>();
    Tools->AddChild(Scroll);
    auto* Panel = Tree.ConstructWidget<UVerticalBox>();
    Scroll->AddChild(Panel);
    AddText(Tree, *Panel, TEXT("TitleText"), TEXT("SANDBOX / NEW MAP"));
    AddText(Tree, *Panel, TEXT("NameLabel"), TEXT("Map name"));
    AddControl<UEditableTextBox>(Tree, *Panel, TEXT("MapName"))->SetText(FText::FromString(TEXT("Custom Arena")));
    AddText(Tree, *Panel, TEXT("WidthLabel"), TEXT("Width (cm)"));
    AddControl<UComboBoxString>(Tree, *Panel, TEXT("Width"));
    AddText(Tree, *Panel, TEXT("HeightLabel"), TEXT("Height (cm)"));
    AddControl<UComboBoxString>(Tree, *Panel, TEXT("Height"));
    AddButton(Tree, *Panel, TEXT("ResizeButton"), TEXT("Apply size"));
    AddText(Tree, *Panel, TEXT("ToolLabel"), TEXT("Tool"));
    AddControl<UComboBoxString>(Tree, *Panel, TEXT("Tool"));
    AddText(Tree, *Panel, TEXT("RandomLabel"), TEXT("Random boxes (not previewed)"))->SetAutoWrapText(true);
    AddControl<UEditableTextBox>(Tree, *Panel, TEXT("RandomCount"));
    AddButton(Tree, *Panel, TEXT("ApplyRandomButton"), TEXT("Apply random count"));
    AddText(Tree, *Panel, TEXT("Summary"), TEXT(""))->SetAutoWrapText(true);
    AddText(Tree, *Panel, TEXT("Status"), TEXT("Drag on the grid to place a fixed cover."))->SetAutoWrapText(true);
    AddButton(Tree, *Panel, TEXT("SaveButton"), TEXT("Save new map"));
    AddButton(Tree, *Panel, TEXT("CancelButton"), TEXT("Cancel / Back"));
}

void BuildMatchControls(UWidgetTree& Tree)
{
    auto* Root = Tree.ConstructWidget<UCanvasPanel>();
    Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Tree.RootWidget = Root;
    auto* Countdown = NamedWidget<UTextBlock>(Tree, TEXT("Countdown"));
    Countdown->SetJustification(ETextJustify::Center);
    auto Font = Countdown->GetFont();
    Font.Size = 32;
    Countdown->SetFont(Font);
    Countdown->SetText(FText::AsNumber(3));
    Countdown->SetVisibility(ESlateVisibility::HitTestInvisible);
    Place(*Root, Countdown, FAnchors(0.42f, 0.005f, 0.58f, 0.12f));
    auto* Hint = NamedWidget<UTextBlock>(Tree, TEXT("Hint"));
    Hint->SetText(FText::FromString(TEXT("P: pause")));
    Hint->SetJustification(ETextJustify::Center);
    Hint->SetAutoWrapText(true);
    Hint->SetVisibility(ESlateVisibility::HitTestInvisible);
    Place(*Root, Hint, FAnchors(0.08f, 0.88f, 0.92f, 0.99f));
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
        auto* Button = NamedWidget<UButton>(Tree, Name);
        auto* Label=Tree.ConstructWidget<UTextBlock>();
        Label->SetText(FText::FromString(Caption));
        Button->AddChild(Label);
        Row->AddChildToHorizontalBox(Button)->SetPadding(FMargin(8,4));
    };
    Add(TEXT("ContinueButton"),TEXT("Continue"));
    Add(TEXT("QuitButton"),TEXT("Quit"));
}
}
