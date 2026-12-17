#include "ArenaMenuWidgets.h"
#include "Arena.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "GameFramework/PlayerController.h"
#include <initializer_list>
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ArenaMenuLayout.h"
#include "RloopModelCatalog.h"
#include "Templates/UnrealTemplate.h"

namespace
{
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
        ArenaMenuLayout::BuildMain(*WidgetTree);
        StartGameButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("StartGameButton")));
        ManageReplaysButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ManageReplaysButton")));
        ManageMapsButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ManageMapsButton")));
        ExitGameButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ExitGameButton")));
    }
    return Super::RebuildWidget();
}

void UArenaMainMenu::NativeConstruct()
{
    Super::NativeConstruct();
    if (StartGameButton) StartGameButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleStart);
    if (ExitGameButton) ExitGameButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleExit);
    if (ManageReplaysButton)
    {
        ManageReplaysButton->SetIsEnabled(true);
        ManageReplaysButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleReplays);
        if (auto* Label = Cast<UTextBlock>(ManageReplaysButton->GetChildAt(0)))
            Label->SetText(FText::FromString(TEXT("Manage Replays")));
    }
    if (ManageMapsButton)
    {
        ManageMapsButton->SetIsEnabled(true);
        ManageMapsButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleMaps);
        if (auto* Label = Cast<UTextBlock>(ManageMapsButton->GetChildAt(0)))
            Label->SetText(FText::FromString(TEXT("Manage Maps")));
    }
}

void UArenaMainMenu::NativeDestruct()
{
    if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &UArenaMainMenu::HandleStart);
    if (ExitGameButton) ExitGameButton->OnClicked.RemoveDynamic(this, &UArenaMainMenu::HandleExit);
    if (ManageReplaysButton) ManageReplaysButton->OnClicked.RemoveDynamic(this, &UArenaMainMenu::HandleReplays);
    if (ManageMapsButton) ManageMapsButton->OnClicked.RemoveDynamic(this, &UArenaMainMenu::HandleMaps);
    Super::NativeDestruct();
}

void UArenaMainMenu::HandleStart()
{
    if (IsValid(Arena)) Arena->OpenMatchSetup();
}

void UArenaMainMenu::HandleReplays()
{
    if (IsValid(Arena)) Arena->OpenReplayLibrary();
}

void UArenaMainMenu::HandleMaps()
{
    if (IsValid(Arena)) Arena->OpenMapLibrary();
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
        ArenaMenuLayout::BuildSetup(*WidgetTree);
        ModeComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("ModeComboBox")));
        MapComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("MapComboBox")));
        Player0RoleComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player0RoleComboBox")));
        Player1RoleComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player1RoleComboBox")));
        Player0ComputerComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player0ComputerComboBox")));
        Player1ComputerComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player1ComputerComboBox")));
        Player0ControllerText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Player0ControllerText")));
        Player1ControllerText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Player1ControllerText")));
        ErrorText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("ErrorText")));
        RecordMatchCheckBox = Cast<UCheckBox>(WidgetTree->FindWidget(TEXT("RecordMatchCheckBox")));
        StartMatchButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("StartMatchButton")));
        BackButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("BackButton")));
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
    if (Player0ComputerComboBox) Player0ComputerComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player1ComputerComboBox) Player1ComputerComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (!MapComboBox && WidgetTree && StartMatchButton)
    {
        if (auto* Panel = Cast<UVerticalBox>(StartMatchButton->GetParent()))
        {
            auto* Label = WidgetTree->ConstructWidget<UTextBlock>();
            Label->SetText(FText::FromString(TEXT("Map")));
            Panel->AddChildToVerticalBox(Label)->SetPadding(FMargin(4.0f));
            MapComboBox = WidgetTree->ConstructWidget<UComboBoxString>(
                UComboBoxString::StaticClass(), TEXT("NativeMapComboBox"));
            Panel->AddChildToVerticalBox(MapComboBox)->SetPadding(FMargin(4.0f));
        }
    }
    if (MapComboBox) MapComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (!RecordMatchCheckBox && WidgetTree && StartMatchButton)
    {
        if (auto* Panel = Cast<UVerticalBox>(StartMatchButton->GetParent()))
        {
            RecordMatchCheckBox = WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("NativeRecordMatchCheckBox"));
            auto* Label = WidgetTree->ConstructWidget<UTextBlock>();
            Label->SetText(FText::FromString(TEXT("Record Match")));
            RecordMatchCheckBox->AddChild(Label);
            Panel->AddChildToVerticalBox(RecordMatchCheckBox)->SetPadding(FMargin(4.0f));
        }
    }
    if (RecordMatchCheckBox) RecordMatchCheckBox->SetIsChecked(Selection.bRecordMatch);
    if (StartMatchButton) StartMatchButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleStart);
    if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleBack);
    RefreshMaps();
}

void UArenaMatchSetupMenu::NativeDestruct()
{
    if (ModeComboBox) ModeComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (MapComboBox) MapComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player0RoleComboBox) Player0RoleComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player1RoleComboBox) Player1RoleComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player0ComputerComboBox) Player0ComputerComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player1ComputerComboBox) Player1ComputerComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (StartMatchButton) StartMatchButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleStart);
    if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleBack);
    Super::NativeDestruct();
}

void UArenaMatchSetupMenu::RefreshMaps()
{
    if (bRefreshingSelection) return;
    {
        TGuardValue<bool> Guard(bRefreshingSelection, true);
        MapIds.Reset();
        MapCatalogError.Reset();
        if (!MapComboBox)
            MapCatalogError = TEXT("Map selector missing from setup layout");
        else
        {
            MapComboBox->ClearOptions();
            TArray<FArenaMapEntry> Maps;
            if (!IsValid(Arena))
                MapCatalogError = TEXT("Arena is unavailable");
            else if (Arena->ListMaps(Maps, MapCatalogError))
            {
                for (const auto& Entry : Maps)
                {
                    MapIds.Add(Entry.Id);
                    MapComboBox->AddOption(FString::Printf(TEXT("%s [%s]"), *Entry.Name, *Entry.Id));
                }
                int32 Index = MapIds.IndexOfByKey(Selection.MapId);
                if (Index == INDEX_NONE) Index = MapIds.IndexOfByKey(FString(TEXT("default")));
                if (Index == INDEX_NONE && !MapIds.IsEmpty()) Index = 0;
                if (MapIds.IsValidIndex(Index)) MapComboBox->SetSelectedIndex(Index);
            }
        }
    }
    RefreshSelection();
}

bool UArenaMatchSetupMenu::ReadSelection(FArenaMatchSetup& Out) const
{
    if (!ModeComboBox || !MapComboBox || !Player0RoleComboBox || !Player1RoleComboBox) return false;
    const int32 MapIndex = MapComboBox->GetSelectedIndex();
    if (!MapIds.IsValidIndex(MapIndex)) return false;
    const int32 Mode = ModeComboBox->GetSelectedIndex();
    const int32 Role0 = Player0RoleComboBox->GetSelectedIndex();
    const int32 Role1 = Player1RoleComboBox->GetSelectedIndex();
    if (Mode < 0 || Mode > 2 || Role0 < 0 || Role0 > 2 || Role1 < 0 || Role1 > 2) return false;
    Out.MapId = MapIds[MapIndex];
    Out.Mode = static_cast<ERloopMatchMode>(Mode);
    Out.Player0Role = static_cast<ERloopRobotType>(Role0);
    Out.Player1Role = static_cast<ERloopRobotType>(Role1);
    if (RecordMatchCheckBox) Out.bRecordMatch = RecordMatchCheckBox->IsChecked();
    const auto ReadComputer = [](const UComboBoxString* Combo, ERloopComputerSource& Source, FString& Id)
    {
        if (!Combo)
        {
            Source = ERloopComputerSource::Teacher;
            Id.Reset();
            return;
        }
        const FString Option = Combo->GetSelectedOption();
        if (Option.IsEmpty()) return; // initial construction; preserve default
        Source = Option == TEXT("Teacher") ? ERloopComputerSource::Teacher : ERloopComputerSource::AI;
        Id = Source == ERloopComputerSource::Teacher || Option == TEXT("AI (Latest)") ? FString{} : Option;
    };
    ReadComputer(Player0ComputerComboBox.Get(), Out.Player0Computer, Out.Player0ModelId);
    ReadComputer(Player1ComputerComboBox.Get(), Out.Player1Computer, Out.Player1ModelId);
    return true;
}

void UArenaMatchSetupMenu::SetError(const FString& Message)
{
    if (ErrorText) ErrorText->SetText(FText::FromString(Message));
}

void UArenaMatchSetupMenu::RefreshComputerOptions(int32 PlayerIndex)
{
    UComboBoxString* Combo = PlayerIndex == 0 ? Player0ComputerComboBox.Get() : Player1ComputerComboBox.Get();
    UTextBlock* Label = PlayerIndex == 0 ? Player0ControllerText.Get() : Player1ControllerText.Get();
    const bool bComputer = PlayerIndex == 0 ? Selection.Mode == ERloopMatchMode::CvC : Selection.Mode != ERloopMatchMode::PvP;
    if (Combo) Combo->SetVisibility(bComputer ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    if (!bComputer)
    {
        if (Label) Label->SetText(FText::FromString(TEXT("Human")));
        return;
    }

    ERloopComputerSource& Source = PlayerIndex == 0 ? Selection.Player0Computer : Selection.Player1Computer;
    FString& Id = PlayerIndex == 0 ? Selection.Player0ModelId : Selection.Player1ModelId;
    if (!Combo)
    {
        Source = ERloopComputerSource::Teacher;
        Id.Reset();
        if (Label) Label->SetText(FText::FromString(TEXT("Teacher")));
        return;
    }

    const ERloopRobotType Own = PlayerIndex == 0 ? Selection.Player0Role : Selection.Player1Role;
    const ERloopRobotType Opponent = PlayerIndex == 0 ? Selection.Player1Role : Selection.Player0Role;
    TArray<FRloopModelRelease> Releases;
    FString CatalogError;
    RloopModelCatalog::List(Own, Opponent, Releases, CatalogError);

    Combo->ClearOptions();
    Combo->AddOption(TEXT("Teacher"));
    // Keep AI selectable even if no model exists: validation displays an
    // explicit error rather than silently switching to Teacher.
    Combo->AddOption(TEXT("AI (Latest)"));
    bool bExplicitCompatible = false;
    for (const auto& Release : Releases)
    {
        Combo->AddOption(Release.Id);
        bExplicitCompatible |= Release.Id == Id;
    }
    // A removed/corrupt explicit selection in the same pair must not silently
    // fall back to latest or Teacher. Keep the ID visible; validation rejects it.
    if (Source == ERloopComputerSource::AI && !Id.IsEmpty() && !bExplicitCompatible)
        Combo->AddOption(Id);
    const FString Option = Source == ERloopComputerSource::Teacher ? TEXT("Teacher")
        : Id.IsEmpty() ? FString(TEXT("AI (Latest)")) : Id;
    Combo->SetSelectedOption(Option);

    if (Label)
    {
        FString Description = TEXT("Teacher");
        if (Source == ERloopComputerSource::AI)
            Description = Releases.IsEmpty() ? TEXT("AI - no compatible model")
                : !Id.IsEmpty() && !bExplicitCompatible ? FString(TEXT("AI - missing: ")) + Id
                : FString(TEXT("AI - ")) + (Id.IsEmpty() ? Releases[0].Id : Id);
        Label->SetText(FText::FromString(Description));
    }
}

void UArenaMatchSetupMenu::RefreshSelection()
{
    if (bRefreshingSelection) return;
    TGuardValue<bool> RefreshGuard(bRefreshingSelection, true);
    FString Error;
    const auto OldRole0 = Selection.Player0Role;
    const auto OldRole1 = Selection.Player1Role;
    const bool bRead = ReadSelection(Selection);
    if (!bRead) Error = MapCatalogError.IsEmpty() ? FString(TEXT("Select a map, mode and both roles")) : MapCatalogError;
    if (bRead)
    {
        if (OldRole0 != Selection.Player0Role || OldRole1 != Selection.Player1Role)
        {
            Selection.Player0ModelId.Reset();
            Selection.Player1ModelId.Reset();
        }
        RefreshComputerOptions(0);
        RefreshComputerOptions(1);
    }
    const bool bValid = bRead && Selection.Validate(Error);
    if (StartMatchButton) StartMatchButton->SetIsEnabled(bValid && IsValid(Arena));
    if (bRead && IsValid(Arena) && IsInViewport() && GetVisibility()==ESlateVisibility::Visible)
    {
        FString PreviewError;
        if (!Arena->RefreshSetupPreview(Selection,PreviewError) && !PreviewError.IsEmpty())
        {
            if (!Error.IsEmpty()) Error += TEXT("\n");
            Error += TEXT("Preview: ") + PreviewError;
        }
    }
    SetError(Error);
}

void UArenaMatchSetupMenu::HandleSelectionChanged(FString, ESelectInfo::Type)
{
    RefreshSelection();
}

void UArenaMatchSetupMenu::HandleStart()
{
    if (!IsValid(Arena)) return;
    if (!ReadSelection(Selection))
    {
        SetError(MapCatalogError.IsEmpty() ? FString(TEXT("Select a map, mode and both roles")) : MapCatalogError);
        return;
    }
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

void UArenaMatchResultMenu::SetArena(AArena* InArena)
{
    Arena = InArena;
}

TSharedRef<SWidget> UArenaMatchResultMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildResult(*WidgetTree);
        ResultText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("ResultText")));
        RestartButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("RestartButton")));
        ExitMatchButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ExitMatchButton")));
    }
    return Super::RebuildWidget();
}

void UArenaMatchResultMenu::NativeConstruct()
{
    Super::NativeConstruct();
    if (RestartButton) RestartButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchResultMenu::HandleRestart);
    if (ExitMatchButton) ExitMatchButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchResultMenu::HandleExitMatch);
}

void UArenaMatchResultMenu::NativeDestruct()
{
    if (RestartButton) RestartButton->OnClicked.RemoveDynamic(this, &UArenaMatchResultMenu::HandleRestart);
    if (ExitMatchButton) ExitMatchButton->OnClicked.RemoveDynamic(this, &UArenaMatchResultMenu::HandleExitMatch);
    Super::NativeDestruct();
}

void UArenaMatchResultMenu::RefreshResult()
{
    if (!IsValid(Arena)) return;
    FString Message = TEXT("Match Finished");
    if (Arena->GetMatchState() == EArenaMatchState::Error)
        Message = FString(TEXT("Match Error: ")) + Arena->GetLastError();
    else
    {
        switch (Arena->GetMatchResult())
        {
            case EArenaMatchResult::Player0Win: Message = TEXT("Player 0 Wins"); break;
            case EArenaMatchResult::Player1Win: Message = TEXT("Player 1 Wins"); break;
            case EArenaMatchResult::Draw: Message = TEXT("Draw"); break;
            default: break;
        }
    }
    if (Arena->IsReplayPlayback() && Arena->GetMatchState() == EArenaMatchState::Finished)
        Message += TEXT("\nReplay verified");
    const FString SaveMessage = Arena->GetReplaySaveMessage();
    if (!SaveMessage.IsEmpty()) Message += TEXT("\n") + SaveMessage;
    if (ResultText) ResultText->SetText(FText::FromString(Message));
}

void UArenaMatchResultMenu::HandleRestart()
{
    if (!IsValid(Arena)) return;
    if (Arena->GetMatchState() != EArenaMatchState::Finished &&
        Arena->GetMatchState() != EArenaMatchState::Error) return;
    if (!Arena->RestartMatch()) RefreshResult();
}

void UArenaMatchResultMenu::HandleExitMatch()
{
    if (IsValid(Arena)) Arena->ExitMatchToSetup();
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
    // Do not silently omit map selection in an old custom layout.
    if (!MatchSetupMenu->HasMapSelector() && SetupClass != UArenaMatchSetupMenu::StaticClass())
    {
        UE_LOG(LogTemp, Warning, TEXT("Custom setup lacks MapComboBox; using native setup until the asset is updated"));
        MatchSetupMenu->RemoveFromParent();
        MatchSetupMenu = CreateWidget<UArenaMatchSetupMenu>(PC, UArenaMatchSetupMenu::StaticClass());
        if (!IsValid(MatchSetupMenu))
        {
            MainMenu->RemoveFromParent();
            MainMenu = nullptr;
            return false;
        }
        MatchSetupMenu->SetArena(this);
        MatchSetupMenu->SetVisibility(ESlateVisibility::Collapsed);
        MatchSetupMenu->AddToViewport(10);
    }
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
    CloseSandboxSession();
    ClearSetupPreview();
    if (MainMenu) MainMenu->SetVisibility(ESlateVisibility::Collapsed);
    if (MatchSetupMenu) MatchSetupMenu->SetVisibility(ESlateVisibility::Collapsed);
    if (ReplayMenu) ReplayMenu->SetVisibility(ESlateVisibility::Collapsed);
    if (MapMenu) MapMenu->SetVisibility(ESlateVisibility::Collapsed);
    if (MatchResultMenu)
    {
        MatchResultMenu->SetVisibility(ESlateVisibility::Collapsed);
        MatchResultMenu->RemoveFromParent();
    }
}

void AArena::OpenMainMenu()
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Finished || !EnsureMenus()) return;
    HideMenus();
    ShowMenuBackground();
    MainMenu->SetVisibility(ESlateVisibility::Visible);
    if (!MainMenu->IsInViewport()) MainMenu->AddToViewport(10);
    ApplyMenuInput();
}

void AArena::OpenMatchSetup()
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Finished || !EnsureMenus()) return;
    HideMenus();
    bSetupPreviewActive = true;
    bCameraNeedsReset = true;
    UpdateProductionCamera(0.0f);
    MatchSetupMenu->SetVisibility(ESlateVisibility::Visible);
    if (!MatchSetupMenu->IsInViewport()) MatchSetupMenu->AddToViewport(10);
    MatchSetupMenu->RefreshMaps();
    ApplyMenuInput();
}

void AArena::OpenReplayLibrary()
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Finished || !EnsureMenus()) return;
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController()) return;
    if (!IsValid(ReplayMenu))
    {
        ReplayMenu = CreateWidget<UArenaReplayMenu>(PC, UArenaReplayMenu::StaticClass());
        if (!IsValid(ReplayMenu)) return;
        ReplayMenu->SetArena(this);
    }
    HideMenus();
    ShowMenuBackground();
    ReplayMenu->SetVisibility(ESlateVisibility::Visible);
    if (!ReplayMenu->IsInViewport()) ReplayMenu->AddToViewport(10);
    ReplayMenu->Refresh();
    ApplyMenuInput();
}

void AArena::OpenMapLibrary()
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        MatchState == EArenaMatchState::Finished || !EnsureMenus()) return;
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController()) return;
    if (!IsValid(MapMenu))
    {
        MapMenu = CreateWidget<UArenaMapMenu>(PC, UArenaMapMenu::StaticClass());
        if (!IsValid(MapMenu)) return;
        MapMenu->SetArena(this);
    }
    HideMenus();
    ShowMenuBackground();
    MapMenu->SetVisibility(ESlateVisibility::Visible);
    if (!MapMenu->IsInViewport()) MapMenu->AddToViewport(10);
    MapMenu->Refresh();
    ApplyMenuInput();
}

void AArena::ExitReplay()
{
    if (bMutatingMatch || !IsReplayPlayback()) return;
    StopMatch();
    CapturedReplay.reset();
    bHasCapturedConfig = false;
    OpenReplayLibrary();
}

void AArena::ExitMatchToSetup()
{
    if (bMutatingMatch || !bEnableGameMenus ||
        (MatchState != EArenaMatchState::Finished && MatchState != EArenaMatchState::Error)) return;
    if (IsReplayPlayback()) { ExitReplay(); return; }
    StopMatch();
    OpenMatchSetup();
}

void AArena::ShowResultMenu()
{
    if (!bEnableGameMenus || (MatchState != EArenaMatchState::Finished &&
        MatchState != EArenaMatchState::Error)) return;
    auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController()) return;

    if (!IsValid(MatchResultMenu))
    {
        UClass* ResultClass = MatchResultMenuClass ? MatchResultMenuClass.Get() : UArenaMatchResultMenu::StaticClass();
        MatchResultMenu = CreateWidget<UArenaMatchResultMenu>(PC, ResultClass);
        if (!IsValid(MatchResultMenu) && ResultClass != UArenaMatchResultMenu::StaticClass())
        {
            UE_LOG(LogTemp, Warning, TEXT("Configured result menu creation failed; using native fallback"));
            MatchResultMenu = CreateWidget<UArenaMatchResultMenu>(PC, UArenaMatchResultMenu::StaticClass());
        }
        if (!IsValid(MatchResultMenu))
        {
            UE_LOG(LogTemp, Warning, TEXT("Arena could not create result menu"));
            return;
        }
        MatchResultMenu->SetArena(this);
    }

    // Attach only when actually needed, after HUD callbacks. Re-add if a BP
    // removed it; do not rely on a widget inserted and collapsed at BeginPlay.
    const bool bWasInViewport = MatchResultMenu->IsInViewport();
    MatchResultMenu->SetVisibility(ESlateVisibility::Visible);
    if (!bWasInViewport) MatchResultMenu->AddToViewport(100);
    MatchResultMenu->RefreshResult();
    PC->SetInputMode(FInputModeGameAndUI{});
    PC->bShowMouseCursor = true;
    if (!bWasInViewport)
        UE_LOG(LogTemp, Display, TEXT("Arena result menu: state=%s result=%s class=%s inViewport=%d"),
            *UEnum::GetValueAsString(MatchState), *UEnum::GetValueAsString(GetMatchResult()),
            *GetNameSafe(MatchResultMenu->GetClass()), MatchResultMenu->IsInViewport() ? 1 : 0);
}

void AArena::SyncMenuForMatchState()
{
    if (!bEnableGameMenus) return;
    if (MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Running)
    {
        HideMenus();
        ApplyGameplayInput();
    }
    else if (MatchState == EArenaMatchState::Finished || MatchState == EArenaMatchState::Error)
    {
        // A failed setup remains editable; terminal/runtime errors use the result menu.
        if (MatchState == EArenaMatchState::Error && MatchSetupMenu &&
            MatchSetupMenu->IsInViewport() &&
            MatchSetupMenu->GetVisibility() == ESlateVisibility::Visible)
        {
            ApplyMenuInput();
            return;
        }
        HideMenus();
        ShowResultMenu();
    }
    else if (MatchState == EArenaMatchState::Paused && IsProductionMatch())
    {
        HideMenus();
        if (auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
        {
            PC->SetInputMode(FInputModeGameAndUI{});
            PC->bShowMouseCursor = true;
        }
    }
    else if (MatchState == EArenaMatchState::Stopped)
    {
        HideMenus();
    }
    SyncMatchControls();
}


namespace
{
const TCHAR* ReplayRole(rloop::RobotType Role)
{
    switch (Role)
    {
        case rloop::RobotType::Tank: return TEXT("Tank");
        case rloop::RobotType::Scout: return TEXT("Scout");
        case rloop::RobotType::Ranged: return TEXT("Ranged");
    }
    return TEXT("Unknown");
}
FString ReplayPlayer(const rloop::ReplayHeaderV1& H, int32 Player)
{
    const auto& C = H.controllers[Player];
    FString Label = UTF8_TO_TCHAR(C.kind.c_str());
    if (!C.modelId.empty()) Label += FString(TEXT(" / ")) + UTF8_TO_TCHAR(C.modelId.c_str());
    else if (!C.identity.empty()) Label += FString(TEXT(" / ")) + UTF8_TO_TCHAR(C.identity.c_str());
    return FString::Printf(TEXT("%s (%s)"), ReplayRole(H.config.robots[Player].type), *Label);
}
FString ReplaySummary(const rloop::ReplayHeaderV1& H)
{
    const TCHAR* Result = H.result.result == rloop::MatchResult::Draw ? TEXT("Draw") :
        H.result.result == rloop::MatchResult::Player0Win ? TEXT("P0 wins") : TEXT("P1 wins");
    const double Seconds = static_cast<double>(H.result.ticks) / H.config.tickRateHz;
    return FString::Printf(TEXT("%s | %s\n%s | %.2f s | HP %.2f/%.2f vs %.2f/%.2f\nMap: %s"),
        *ReplayPlayer(H, 0), *ReplayPlayer(H, 1), Result, Seconds,
        static_cast<double>(H.result.finalHp[0]) / rloop::hpScale,
        static_cast<double>(H.result.maxHp[0]) / rloop::hpScale,
        static_cast<double>(H.result.finalHp[1]) / rloop::hpScale,
        static_cast<double>(H.result.maxHp[1]) / rloop::hpScale,
        UTF8_TO_TCHAR(H.map.id.c_str()));
}
UTextBlock* ReplayLabel(UWidgetTree& Tree, const FString& Text)
{
    auto* Label = Tree.ConstructWidget<UTextBlock>();
    Label->SetText(FText::FromString(Text));
    Label->SetAutoWrapText(true);
    return Label;
}
UButton* ReplayButton(UWidgetTree& Tree, UVerticalBox& Panel, const TCHAR* Text)
{
    auto* Button = Tree.ConstructWidget<UButton>();
    Button->AddChild(ReplayLabel(Tree, Text));
    Panel.AddChildToVerticalBox(Button)->SetPadding(FMargin(3));
    return Button;
}

// Identical geometry thumbnail for map and replay rows. Canvas children use
// fixed map geometry only: no authored movable boxes, random boxes or spawns.
UWidget* MapThumbnail(UWidgetTree& Tree, const FArenaMapConfig& Map)
{
    constexpr double W = 132.0, H = 100.0;
    auto* Size = Tree.ConstructWidget<USizeBox>();
    Size->SetWidthOverride(W);
    Size->SetHeightOverride(H);
    auto* Canvas = Tree.ConstructWidget<UCanvasPanel>();
    Size->AddChild(Canvas);
    const double Scale = FMath::Min((W - 6.0) / (Map.WidthCm + 200.0),
                                    (H - 6.0) / (Map.HeightCm + 200.0));
    const double X = (W - Map.WidthCm * Scale) / 2.0;
    const double Y = (H - Map.HeightCm * Scale) / 2.0;
    const double MW = Map.WidthCm * Scale, MH = Map.HeightCm * Scale;
    const double T = 100.0 * Scale;
    const auto Rect = [&Tree, Canvas](double Left, double Top, double Width, double Height, FLinearColor Color)
    {
        auto* Border = Tree.ConstructWidget<UBorder>();
        Border->SetPadding(FMargin(0.0f));
        Border->SetBrushColor(Color);
        Border->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* Slot = Canvas->AddChildToCanvas(Border);
        Slot->SetPosition(FVector2D(Left, Top));
        Slot->SetSize(FVector2D(Width, Height));
    };
    const FLinearColor Wall(0.45f, 0.49f, 0.54f, 1.0f);
    const FLinearColor Cover(0.72f, 0.75f, 0.78f, 1.0f);
    Rect(X, Y, MW, MH, FLinearColor(0.055f, 0.075f, 0.09f, 1.0f));
    Rect(X-T, Y-T, MW+2*T, T, Wall);
    Rect(X-T, Y+MH, MW+2*T, T, Wall);
    Rect(X-T, Y, T, MH, Wall);
    Rect(X+MW, Y, T, MH, Wall);
    for (const auto& O : Map.Obstacles)
    {
        if (O.bMovable) continue;
        const double Left = X + (O.Center.X - O.HalfExtent.X + Map.WidthCm/2.0) * Scale;
        const double Top = Y + (Map.HeightCm/2.0 - O.Center.Y - O.HalfExtent.Y) * Scale;
        Rect(Left, Top, 2.0 * O.HalfExtent.X * Scale, 2.0 * O.HalfExtent.Y * Scale, Cover);
    }
    return Size;
}

UWidget* MapRowContent(UWidgetTree& Tree, const FArenaMapConfig* Map, const FString& Text)
{
    auto* Row = Tree.ConstructWidget<UHorizontalBox>();
    if (Map)
    {
        auto* Slot = Row->AddChildToHorizontalBox(MapThumbnail(Tree, *Map));
        Slot->SetPadding(FMargin(0, 0, 10, 0));
        Slot->SetVerticalAlignment(VAlign_Center);
    }
    auto* Slot = Row->AddChildToHorizontalBox(ReplayLabel(Tree, Text));
    Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    Slot->SetVerticalAlignment(VAlign_Center);
    return Row;
}

FString MapSummary(const FArenaMapEntry& Entry)
{
    return FString::Printf(TEXT("%s [%s]\n%.0f x %.0f cm | Random boxes: %d\nID: %s"),
        *Entry.Name, Entry.bBuiltIn ? TEXT("Built-in") : TEXT("Custom"),
        Entry.Config.WidthCm, Entry.Config.HeightCm, Entry.Config.RandomBoxCount, *Entry.Id);
}
}

void UArenaReplayEntryButton::Configure(UArenaReplayMenu* InMenu, const FString& InFilename)
{
    Menu = InMenu;
    Filename = InFilename;
    OnClicked.AddUniqueDynamic(this, &UArenaReplayEntryButton::HandleSelect);
}
void UArenaReplayEntryButton::HandleSelect()
{
    if (IsValid(Menu)) Menu->Select(Filename);
}

TSharedRef<SWidget> UArenaReplayMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto* Root = WidgetTree->ConstructWidget<UOverlay>();
        WidgetTree->RootWidget = Root;
        auto* Size = WidgetTree->ConstructWidget<USizeBox>();
        Size->SetWidthOverride(760.0f);
        auto* OverlaySlot = Root->AddChildToOverlay(Size);
        OverlaySlot->SetHorizontalAlignment(HAlign_Center);
        OverlaySlot->SetVerticalAlignment(VAlign_Center);
        auto* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
        Size->AddChild(Panel);
        Panel->AddChildToVerticalBox(ReplayLabel(*WidgetTree, TEXT("REPLAY LIBRARY")));
        auto* ListSize = WidgetTree->ConstructWidget<USizeBox>();
        ListSize->SetHeightOverride(340.0f);
        Panel->AddChildToVerticalBox(ListSize);
        Entries = WidgetTree->ConstructWidget<UScrollBox>();
        ListSize->AddChild(Entries);
        Details = ReplayLabel(*WidgetTree, TEXT("Select a replay"));
        Panel->AddChildToVerticalBox(Details);
        Status = ReplayLabel(*WidgetTree, TEXT(""));
        Panel->AddChildToVerticalBox(Status);
        WatchButton = ReplayButton(*WidgetTree, *Panel, TEXT("Watch"));
        DeleteButton = ReplayButton(*WidgetTree, *Panel, TEXT("Delete"));
        ConfirmDeleteButton = ReplayButton(*WidgetTree, *Panel, TEXT("Confirm deletion"));
        auto* RefreshButton = ReplayButton(*WidgetTree, *Panel, TEXT("Refresh"));
        auto* BackButton = ReplayButton(*WidgetTree, *Panel, TEXT("Back"));
        WatchButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleWatch);
        DeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleDelete);
        ConfirmDeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleConfirmDelete);
        RefreshButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleRefresh);
        BackButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleBack);
    }
    return Super::RebuildWidget();
}

void UArenaReplayMenu::Refresh()
{
    if (!IsValid(Arena) || !Entries) return;
    SelectedFilename.Reset();
    FString ScanError;
    Arena->ListReplays(Catalog, &ScanError);
    Entries->ClearChildren();
    for (const auto& Entry : Catalog)
    {
        auto* Button = WidgetTree->ConstructWidget<UArenaReplayEntryButton>();
        FString Text = FPaths::GetBaseFilename(Entry.Filename);
        if (Entry.bHeaderValid) Text += TEXT("\n") + ReplaySummary(Entry.Header);
        if (!Entry.bWatchable) Text += TEXT("\nUnavailable: ") + Entry.Error;
        if (!Entry.MapName.IsEmpty()) Text += TEXT("\n") + Entry.MapName;
        Button->AddChild(MapRowContent(*WidgetTree, Entry.ThumbnailMap.IsSet() ? &Entry.ThumbnailMap.GetValue() : nullptr, Text));
        Button->Configure(this, Entry.Filename);
        Entries->AddChild(Button);
    }
    FString Summary = FString::Printf(TEXT("%d replay(s) | %s"), Catalog.Num(), *ArenaReplayRepository::Directory());
    if (!ScanError.IsEmpty()) Summary += TEXT("\n") + ScanError;
    Status->SetText(FText::FromString(Summary));
    UpdateSelection();
}

void UArenaReplayMenu::Select(const FString& Filename)
{
    SelectedFilename = Filename;
    UpdateSelection();
}
void UArenaReplayMenu::UpdateSelection()
{
    const auto* Entry = Catalog.FindByPredicate([this](const FArenaReplayEntry& E) { return E.Filename.Equals(SelectedFilename, ESearchCase::CaseSensitive); });
    const bool bSelected = Entry != nullptr;
    WatchButton->SetVisibility(bSelected ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    WatchButton->SetIsEnabled(Entry && Entry->bWatchable);
    DeleteButton->SetVisibility(bSelected ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    ConfirmDeleteButton->SetVisibility(ESlateVisibility::Collapsed);
    Details->SetText(FText::FromString(Entry ? FPaths::GetBaseFilename(Entry->Filename) : TEXT("Select a replay")));
}
void UArenaReplayMenu::HandleWatch()
{
    if (!IsValid(Arena) || SelectedFilename.IsEmpty()) return;
    if (!Arena->StartReplay(SelectedFilename))
    {
        Status->SetText(FText::FromString(Arena->GetLastError()));
        WatchButton->SetIsEnabled(false);
    }
}
void UArenaReplayMenu::HandleDelete()
{
    if (SelectedFilename.IsEmpty()) return;
    ConfirmDeleteButton->SetVisibility(ESlateVisibility::Visible);
    Status->SetText(FText::FromString(FString(TEXT("Delete this replay permanently? ")) + SelectedFilename));
}
void UArenaReplayMenu::HandleConfirmDelete()
{
    if (!IsValid(Arena) || SelectedFilename.IsEmpty()) return;
    FString Error;
    if (Arena->DeleteReplay(SelectedFilename, Error)) Refresh();
    else Status->SetText(FText::FromString(Error));
}
void UArenaReplayMenu::HandleBack()
{
    if (IsValid(Arena)) Arena->OpenMainMenu();
}
void UArenaReplayMenu::HandleRefresh()
{
    Refresh();
}


void UArenaMapEntryButton::Configure(UArenaMapMenu* InMenu, const FString& InId)
{
    Menu = InMenu;
    Id = InId;
    OnClicked.AddUniqueDynamic(this, &UArenaMapEntryButton::HandleSelect);
}

void UArenaMapEntryButton::HandleSelect()
{
    if (IsValid(Menu)) Menu->Select(Id);
}

TSharedRef<SWidget> UArenaMapMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto* Root = WidgetTree->ConstructWidget<UOverlay>();
        WidgetTree->RootWidget = Root;
        auto* Size = WidgetTree->ConstructWidget<USizeBox>();
        Size->SetWidthOverride(760.0f);
        auto* OverlaySlot = Root->AddChildToOverlay(Size);
        OverlaySlot->SetHorizontalAlignment(HAlign_Center);
        OverlaySlot->SetVerticalAlignment(VAlign_Center);
        auto* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
        Size->AddChild(Panel);
        Panel->AddChildToVerticalBox(ReplayLabel(*WidgetTree, TEXT("MAP LIBRARY")));
        auto* ListSize = WidgetTree->ConstructWidget<USizeBox>();
        ListSize->SetHeightOverride(340.0f);
        Panel->AddChildToVerticalBox(ListSize);
        Entries = WidgetTree->ConstructWidget<UScrollBox>();
        ListSize->AddChild(Entries);
        Details = ReplayLabel(*WidgetTree, TEXT("Select a map"));
        Panel->AddChildToVerticalBox(Details);
        Status = ReplayLabel(*WidgetTree, TEXT(""));
        Panel->AddChildToVerticalBox(Status);
        DeleteButton = ReplayButton(*WidgetTree, *Panel, TEXT("Delete"));
        ConfirmDeleteButton = ReplayButton(*WidgetTree, *Panel, TEXT("Confirm deletion"));
        auto* RefreshButton = ReplayButton(*WidgetTree, *Panel, TEXT("Refresh"));
        auto* BackButton = ReplayButton(*WidgetTree, *Panel, TEXT("Back"));
        DeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleDelete);
        ConfirmDeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleConfirmDelete);
        RefreshButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleRefresh);
        BackButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleBack);
    }
    return Super::RebuildWidget();
}

void UArenaMapMenu::Refresh()
{
    if (!IsValid(Arena) || !Entries) return;
    SelectedId.Reset();
    Catalog.Reset();
    Entries->ClearChildren();
    FString Error;
    const bool bLoaded = Arena->ListMaps(Catalog, Error);
    if (bLoaded)
    {
        for (const auto& Entry : Catalog)
        {
            auto* Button = WidgetTree->ConstructWidget<UArenaMapEntryButton>();
            Button->AddChild(MapRowContent(*WidgetTree, &Entry.Config, MapSummary(Entry)));
            Button->Configure(this, Entry.Id);
            Entries->AddChild(Button);
        }
        auto* NewMap = WidgetTree->ConstructWidget<UButton>();
        NewMap->AddChild(ReplayLabel(*WidgetTree, TEXT("+ New Map")));
        NewMap->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleNewMap);
        Entries->AddChild(NewMap);
        Status->SetText(FText::FromString(FString::Printf(TEXT("%d map(s) | %s"),
            Catalog.Num(), *Arena->GetMapCatalogPath())));
    }
    else Status->SetText(FText::FromString(Error));
    UpdateSelection();
}

void UArenaMapMenu::Select(const FString& Id)
{
    SelectedId = Id;
    UpdateSelection();
}

void UArenaMapMenu::UpdateSelection()
{
    const auto* Entry = Catalog.FindByPredicate([this](const FArenaMapEntry& E) {
        return E.Id.Equals(SelectedId, ESearchCase::CaseSensitive);
    });
    const bool bSelected = Entry != nullptr;
    DeleteButton->SetVisibility(bSelected ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    ConfirmDeleteButton->SetVisibility(ESlateVisibility::Collapsed);
    FString Reason;
    const bool bCanDelete = Entry && IsValid(Arena) && Arena->CanDeleteMap(Entry->Id, Reason);
    DeleteButton->SetIsEnabled(bCanDelete);
    FString Description = Entry ? MapSummary(*Entry) : FString(TEXT("Select a map"));
    if (Entry && !bCanDelete) Description += TEXT("\n") + Reason;
    Details->SetText(FText::FromString(Description));
}

void UArenaMapMenu::HandleDelete()
{
    if (!IsValid(Arena) || SelectedId.IsEmpty()) return;
    FString Error;
    if (!Arena->CanDeleteMap(SelectedId, Error))
    {
        UpdateSelection();
        Status->SetText(FText::FromString(Error));
        return;
    }
    ConfirmDeleteButton->SetVisibility(ESlateVisibility::Visible);
    Status->SetText(FText::FromString(FString(TEXT("Delete this map permanently? ")) + SelectedId));
}

void UArenaMapMenu::HandleConfirmDelete()
{
    if (!IsValid(Arena) || SelectedId.IsEmpty()) return;
    FString Error;
    if (Arena->DeleteMap(SelectedId, Error)) Refresh();
    else
    {
        UpdateSelection();
        Status->SetText(FText::FromString(Error));
    }
}

void UArenaMapMenu::HandleBack()
{
    if (IsValid(Arena)) Arena->OpenMainMenu();
}

void UArenaMapMenu::HandleRefresh()
{
    Refresh();
}

void UArenaMapMenu::HandleNewMap()
{
    if (!IsValid(Arena)) return;
    FString Error;
    if (!Arena->OpenSandbox(Error) && Status)
        Status->SetText(FText::FromString(Error));
}

TSharedRef<SWidget> UArenaMatchControls::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        auto* Root=WidgetTree->ConstructWidget<UCanvasPanel>();
        Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        WidgetTree->RootWidget=Root;
        const auto Place=[Root](UWidget* W,FAnchors Anchors)
        {
            auto* Slot=Root->AddChildToCanvas(W);
            Slot->SetAnchors(Anchors);
            Slot->SetOffsets(FMargin(0));
        };
        Countdown=WidgetTree->ConstructWidget<UTextBlock>();
        Countdown->SetJustification(ETextJustify::Center);
        auto Font=Countdown->GetFont();
        Font.Size=32;
        Countdown->SetFont(Font);
        Countdown->SetVisibility(ESlateVisibility::HitTestInvisible);
        Place(Countdown,FAnchors(0.42f,0.005f,0.58f,0.12f));
        Hint=WidgetTree->ConstructWidget<UTextBlock>();
        Hint->SetJustification(ETextJustify::Center);
        Hint->SetAutoWrapText(true);
        Hint->SetVisibility(ESlateVisibility::HitTestInvisible);
        Place(Hint,FAnchors(0.08f,0.88f,0.92f,0.99f));
    }
    return Super::RebuildWidget();
}
void UArenaMatchControls::Refresh(bool bShowCountdown)
{
    if (!IsValid(Arena) || !Countdown || !Hint) return;
    const auto State=Arena->GetMatchState();
    const bool bCount=State==EArenaMatchState::Countdown && bShowCountdown;
    Countdown->SetVisibility(bCount?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    if (bCount) Countdown->SetText(FText::AsNumber(FMath::Max(1,FMath::CeilToInt(Arena->GetCountdownRemainingSeconds()))));
    Hint->SetText(FText::FromString(TEXT("P: pause")));
}
TSharedRef<SWidget> UArenaPauseMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildPause(*WidgetTree);
        ContinueButton=Cast<UButton>(WidgetTree->FindWidget(TEXT("ContinueButton")));
        QuitButton=Cast<UButton>(WidgetTree->FindWidget(TEXT("QuitButton")));
    }
    return Super::RebuildWidget();
}
void UArenaPauseMenu::NativeConstruct()
{
    Super::NativeConstruct();
    if (ContinueButton) ContinueButton->OnClicked.AddUniqueDynamic(this,&UArenaPauseMenu::HandleContinue);
    if (QuitButton) QuitButton->OnClicked.AddUniqueDynamic(this,&UArenaPauseMenu::HandleQuit);
}
void UArenaPauseMenu::NativeDestruct()
{
    if (ContinueButton) ContinueButton->OnClicked.RemoveDynamic(this,&UArenaPauseMenu::HandleContinue);
    if (QuitButton) QuitButton->OnClicked.RemoveDynamic(this,&UArenaPauseMenu::HandleQuit);
    Super::NativeDestruct();
}
void UArenaPauseMenu::HandleContinue() { if (IsValid(Arena)) Arena->ResumeMatch(); }
void UArenaPauseMenu::HandleQuit() { if (IsValid(Arena)) Arena->ExitPausedMatch(); }
void AArena::SyncMatchControls()
{
    const bool bPaused=bEnableGameMenus && IsProductionMatch() && MatchState==EArenaMatchState::Paused;
    if (!bPaused)
    {
        if (PauseMenu) PauseMenu->RemoveFromParent();
        PauseMenu=nullptr;
    }
    else
    {
        auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
        if (PC && PC->IsLocalController())
        {
            if (!IsValid(PauseMenu))
            {
                UClass* Class=PauseMenuClass ? PauseMenuClass.Get() : UArenaPauseMenu::StaticClass();
                PauseMenu=CreateWidget<UArenaPauseMenu>(PC,Class);
                if (!IsValid(PauseMenu) && Class!=UArenaPauseMenu::StaticClass())
                    PauseMenu=CreateWidget<UArenaPauseMenu>(PC,UArenaPauseMenu::StaticClass());
                if (IsValid(PauseMenu))
                {
                    PauseMenu->SetArena(this);
                    PauseMenu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
                }
            }
            if (IsValid(PauseMenu) && !PauseMenu->IsInViewport()) PauseMenu->AddToViewport(90);
        }
    }
    const bool bVisible=bEnableGameMenus && IsProductionMatch() &&
        (MatchState==EArenaMatchState::Countdown || MatchState==EArenaMatchState::Running);
    if (!bVisible)
    {
        if (MatchControls) MatchControls->RemoveFromParent();
        MatchControls=nullptr;
        return;
    }
    auto* PC=GetWorld()?GetWorld()->GetFirstPlayerController():nullptr;
    if (!PC || !PC->IsLocalController()) return;
    if (!IsValid(MatchControls))
    {
        MatchControls=CreateWidget<UArenaMatchControls>(PC,UArenaMatchControls::StaticClass());
        if (!IsValid(MatchControls)) return;
        MatchControls->SetArena(this);
        MatchControls->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }
    if (!MatchControls->IsInViewport()) MatchControls->AddToViewport(40);
    MatchControls->Refresh(bShowNativeCountdown);
}
