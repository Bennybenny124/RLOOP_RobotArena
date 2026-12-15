#include "ArenaMenuWidgets.h"
#include "Arena.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include <initializer_list>
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Kismet/KismetSystemLibrary.h"

namespace
{
// A minimal native layout only when a UMG child has supplied no widget tree.
UVerticalBox* MakeFallbackPanel(UWidgetTree& Tree)
{
    auto* Root = Tree.ConstructWidget<UOverlay>();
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

void Populate(UComboBoxString& Combo, std::initializer_list<const TCHAR*> Options, int32 Selected)
{
    Combo.ClearOptions();
    for (const TCHAR* Option : Options) Combo.AddOption(Option);
    Combo.SetSelectedIndex(Selected);
}
}

void UArenaMainMenu::SetArena(AArena* InArena)
{
    Arena = InArena;
}

TSharedRef<SWidget> UArenaMainMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto& Tree = *WidgetTree;
        auto& Panel = *MakeFallbackPanel(Tree);
        AddText(Tree, Panel, TEXT("TitleText"), TEXT("RLOOP ROBOT ARENA"));
        StartGameButton = AddButton(Tree, Panel, TEXT("StartGameButton"), TEXT("Start Game"));
        ManageReplaysButton = AddButton(Tree, Panel, TEXT("ManageReplaysButton"), TEXT("Manage Replays (Coming Soon)"));
        ManageMapsButton = AddButton(Tree, Panel, TEXT("ManageMapsButton"), TEXT("Manage Maps (Coming Soon)"));
        ExitGameButton = AddButton(Tree, Panel, TEXT("ExitGameButton"), TEXT("Exit Game"));
    }
    return Super::RebuildWidget();
}

void UArenaMainMenu::NativeConstruct()
{
    Super::NativeConstruct();
    if (StartGameButton) StartGameButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleStart);
    if (ExitGameButton) ExitGameButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleExit);
    if (ManageReplaysButton) ManageReplaysButton->SetIsEnabled(false);
    if (ManageMapsButton) ManageMapsButton->SetIsEnabled(false);
}

void UArenaMainMenu::NativeDestruct()
{
    if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &UArenaMainMenu::HandleStart);
    if (ExitGameButton) ExitGameButton->OnClicked.RemoveDynamic(this, &UArenaMainMenu::HandleExit);
    Super::NativeDestruct();
}

void UArenaMainMenu::HandleStart()
{
    if (IsValid(Arena)) Arena->OpenMatchSetup();
}

void UArenaMainMenu::HandleExit()
{
    UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

void UArenaMatchSetupMenu::SetArena(AArena* InArena)
{
    Arena = InArena;
}

TSharedRef<SWidget> UArenaMatchSetupMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto& Tree = *WidgetTree;
        auto& Panel = *MakeFallbackPanel(Tree);
        AddText(Tree, Panel, TEXT("TitleText"), TEXT("Start Game"));
        AddText(Tree, Panel, TEXT("ModeLabel"), TEXT("Mode"));
        ModeComboBox = AddControl<UComboBoxString>(Tree, Panel, TEXT("ModeComboBox"));
        AddText(Tree, Panel, TEXT("Player0Label"), TEXT("Player 0"));
        Player0RoleComboBox = AddControl<UComboBoxString>(Tree, Panel, TEXT("Player0RoleComboBox"));
        Player0ControllerText = AddText(Tree, Panel, TEXT("Player0ControllerText"), TEXT(""));
        AddText(Tree, Panel, TEXT("Player1Label"), TEXT("Player 1"));
        Player1RoleComboBox = AddControl<UComboBoxString>(Tree, Panel, TEXT("Player1RoleComboBox"));
        Player1ControllerText = AddText(Tree, Panel, TEXT("Player1ControllerText"), TEXT(""));
        ErrorText = AddText(Tree, Panel, TEXT("ErrorText"), TEXT(""));
        ErrorText->SetAutoWrapText(true);
        StartMatchButton = AddButton(Tree, Panel, TEXT("StartMatchButton"), TEXT("Start"));
        BackButton = AddButton(Tree, Panel, TEXT("BackButton"), TEXT("Back"));
    }
    return Super::RebuildWidget();
}

void UArenaMatchSetupMenu::NativeConstruct()
{
    Super::NativeConstruct();
    if (ModeComboBox && Player0RoleComboBox && Player1RoleComboBox)
    {
        Populate(*ModeComboBox, {TEXT("PvP"), TEXT("PvC"), TEXT("CvC")}, static_cast<int32>(Selection.Mode));
        Populate(*Player0RoleComboBox, {TEXT("Tank"), TEXT("Scout"), TEXT("Ranged")}, static_cast<int32>(Selection.Player0Role));
        Populate(*Player1RoleComboBox, {TEXT("Tank"), TEXT("Scout"), TEXT("Ranged")}, static_cast<int32>(Selection.Player1Role));
        ModeComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
        Player0RoleComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
        Player1RoleComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    }
    if (StartMatchButton) StartMatchButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleStart);
    if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleBack);
    RefreshSelection();
}

void UArenaMatchSetupMenu::NativeDestruct()
{
    if (ModeComboBox) ModeComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player0RoleComboBox) Player0RoleComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player1RoleComboBox) Player1RoleComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (StartMatchButton) StartMatchButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleStart);
    if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleBack);
    Super::NativeDestruct();
}

bool UArenaMatchSetupMenu::ReadSelection(FArenaMatchSetup& Out) const
{
    if (!ModeComboBox || !Player0RoleComboBox || !Player1RoleComboBox) return false;
    const int32 Mode = ModeComboBox->GetSelectedIndex();
    const int32 Role0 = Player0RoleComboBox->GetSelectedIndex();
    const int32 Role1 = Player1RoleComboBox->GetSelectedIndex();
    if (Mode < 0 || Mode > 2 || Role0 < 0 || Role0 > 2 || Role1 < 0 || Role1 > 2) return false;
    Out.Mode = static_cast<ERloopMatchMode>(Mode);
    Out.Player0Role = static_cast<ERloopRobotType>(Role0);
    Out.Player1Role = static_cast<ERloopRobotType>(Role1);
    return true;
}

void UArenaMatchSetupMenu::SetError(const FString& Message)
{
    if (ErrorText) ErrorText->SetText(FText::FromString(Message));
}

void UArenaMatchSetupMenu::RefreshSelection()
{
    FString Error;
    const bool bRead = ReadSelection(Selection);
    if (!bRead) Error = TEXT("Select a mode and both roles");
    const bool bValid = bRead && Selection.Validate(Error);
    if (StartMatchButton) StartMatchButton->SetIsEnabled(bValid && IsValid(Arena));
    SetError(Error);
    if (Player0ControllerText)
        Player0ControllerText->SetText(FText::FromString(Selection.Mode == ERloopMatchMode::CvC ? TEXT("Teacher") : TEXT("Human")));
    if (Player1ControllerText)
        Player1ControllerText->SetText(FText::FromString(Selection.Mode == ERloopMatchMode::PvP ? TEXT("Human") : TEXT("Teacher")));
}

void UArenaMatchSetupMenu::HandleSelectionChanged(FString, ESelectInfo::Type)
{
    RefreshSelection();
}

void UArenaMatchSetupMenu::HandleStart()
{
    if (!IsValid(Arena)) return;
    if (!ReadSelection(Selection)) return;
    FString Error;
    if (!Selection.Validate(Error)) { SetError(Error); return; }
    if (!Arena->StartConfiguredMatch(Selection))
    {
        const FString StartError = Arena->GetLastError();
        SetError(StartError.IsEmpty() ? FString(TEXT("Unable to start match")) : StartError);
    }
}

void UArenaMatchSetupMenu::HandleBack()
{
    if (IsValid(Arena)) Arena->OpenMainMenu();
}

bool AArena::EnsureMenus()
{
    if (!bEnableGameMenus) return false;
    if (bMenusInitialized) return IsValid(MainMenu) && IsValid(MatchSetupMenu);
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController()) return false;
    UClass* MainClass = MainMenuClass ? MainMenuClass.Get() : UArenaMainMenu::StaticClass();
    UClass* SetupClass = MatchSetupMenuClass ? MatchSetupMenuClass.Get() : UArenaMatchSetupMenu::StaticClass();
    MainMenu = CreateWidget<UArenaMainMenu>(PC, MainClass);
    MatchSetupMenu = CreateWidget<UArenaMatchSetupMenu>(PC, SetupClass);
    if (!MainMenu || !MatchSetupMenu)
    {
        UE_LOG(LogTemp, Error, TEXT("Unable to construct arena menus"));
        MainMenu = nullptr;
        MatchSetupMenu = nullptr;
        return false;
    }
    MainMenu->SetArena(this);
    MatchSetupMenu->SetArena(this);
    MainMenu->SetVisibility(ESlateVisibility::Collapsed);
    MatchSetupMenu->SetVisibility(ESlateVisibility::Collapsed);
    MainMenu->AddToViewport(10);
    MatchSetupMenu->AddToViewport(10);
    bMenusInitialized = true;
    return true;
}

void AArena::ApplyMenuInput()
{
    if (auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
    {
        PC->SetInputMode(FInputModeUIOnly{});
        PC->bShowMouseCursor = true;
    }
}

void AArena::ApplyGameplayInput()
{
    if (auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
    {
        PC->SetInputMode(FInputModeGameOnly{});
        PC->bShowMouseCursor = false;
    }
}

void AArena::HideMenus()
{
    if (MainMenu) MainMenu->SetVisibility(ESlateVisibility::Collapsed);
    if (MatchSetupMenu) MatchSetupMenu->SetVisibility(ESlateVisibility::Collapsed);
}

void AArena::OpenMainMenu()
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Finished || !EnsureMenus()) return;
    HideMenus();
    MainMenu->SetVisibility(ESlateVisibility::Visible);
    ApplyMenuInput();
}

void AArena::OpenMatchSetup()
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Finished || !EnsureMenus()) return;
    HideMenus();
    MatchSetupMenu->SetVisibility(ESlateVisibility::Visible);
    ApplyMenuInput();
}

void AArena::ExitMatchToSetup()
{
    if (bMutatingMatch || !bEnableGameMenus ||
        (MatchState != EArenaMatchState::Finished && MatchState != EArenaMatchState::Error)) return;
    StopMatch();
    OpenMatchSetup();
}

void AArena::SyncMenuForMatchState()
{
    if (!bEnableGameMenus || !bMenusInitialized) return;
    if (MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Running)
    {
        HideMenus();
        ApplyGameplayInput();
    }
    else if (MatchState == EArenaMatchState::Finished || MatchState == EArenaMatchState::Error)
    {
        // A Blueprint result HUD owns the buttons. Keep game input for R.
        // Start errors leave the setup menu available for correction.
        if (MatchSetupMenu && MatchSetupMenu->GetVisibility() == ESlateVisibility::Visible)
            ApplyMenuInput();
        else if (auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
        {
            PC->SetInputMode(FInputModeGameAndUI{});
            PC->bShowMouseCursor = true;
        }
    }
}
