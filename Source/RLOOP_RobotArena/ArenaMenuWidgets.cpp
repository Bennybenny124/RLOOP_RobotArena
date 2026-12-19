#include "ArenaMenuWidgets.h"
#include "Arena.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "GameFramework/PlayerController.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/SizeBox.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ArenaMenuLayout.h"
#include "RloopModelCatalog.h"
#include "Templates/UnrealTemplate.h"

namespace
{
const TCHAR* const ModeNames[] = {TEXT("PvP"), TEXT("PvC"), TEXT("CvC")};
const TCHAR* const RoleNames[] = {TEXT("Tank"), TEXT("Scout"), TEXT("Ranged")};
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
    // Earlier menu templates shipped these as disabled placeholders.
    if (ManageReplaysButton)
    {
        ManageReplaysButton->SetIsEnabled(true);
        ManageReplaysButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleReplays);
    }
    if (ManageMapsButton)
    {
        ManageMapsButton->SetIsEnabled(true);
        ManageMapsButton->OnClicked.AddUniqueDynamic(this, &UArenaMainMenu::HandleMaps);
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

bool UArenaMatchSetupMenu::HasSteppers() const
{
    return MapPrevButton && MapValueText && MapNextButton &&
        ModePrevButton && ModeValueText && ModeNextButton &&
        Player0RolePrevButton && Player0RoleValueText && Player0RoleNextButton &&
        Player1RolePrevButton && Player1RoleValueText && Player1RoleNextButton;
}

TSharedRef<SWidget> UArenaMatchSetupMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildSetup(*WidgetTree);
        MapPrevButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("MapPrevButton")));
        MapValueText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("MapValueText")));
        MapNextButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("MapNextButton")));
        ModePrevButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ModePrevButton")));
        ModeValueText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("ModeValueText")));
        ModeNextButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ModeNextButton")));
        Player0RolePrevButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("Player0RolePrevButton")));
        Player0RoleValueText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Player0RoleValueText")));
        Player0RoleNextButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("Player0RoleNextButton")));
        Player1RolePrevButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("Player1RolePrevButton")));
        Player1RoleValueText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Player1RoleValueText")));
        Player1RoleNextButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("Player1RoleNextButton")));
        Player0ComputerComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player0ComputerComboBox")));
        Player1ComputerComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player1ComputerComboBox")));
        RecordMatchCheckBox = Cast<UCheckBox>(WidgetTree->FindWidget(TEXT("RecordMatchCheckBox")));
        StartMatchButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("StartMatchButton")));
        BackButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("BackButton")));
    }
    return Super::RebuildWidget();
}

void UArenaMatchSetupMenu::NativeConstruct()
{
    Super::NativeConstruct();
    if (!HasSteppers()) return;
    MapPrevButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleMapPrev);
    MapNextButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleMapNext);
    ModePrevButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleModePrev);
    ModeNextButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleModeNext);
    Player0RolePrevButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandlePlayer0RolePrev);
    Player0RoleNextButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandlePlayer0RoleNext);
    Player1RolePrevButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandlePlayer1RolePrev);
    Player1RoleNextButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandlePlayer1RoleNext);
    if (StartMatchButton) StartMatchButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleStart);
    if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleBack);
    if (Player0ComputerComboBox)
        Player0ComputerComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player1ComputerComboBox)
        Player1ComputerComboBox->OnSelectionChanged.AddUniqueDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (RecordMatchCheckBox) RecordMatchCheckBox->SetIsChecked(Selection.bRecordMatch);
    RefreshMaps();
}

void UArenaMatchSetupMenu::NativeDestruct()
{
    if (MapPrevButton) MapPrevButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleMapPrev);
    if (MapNextButton) MapNextButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleMapNext);
    if (ModePrevButton) ModePrevButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleModePrev);
    if (ModeNextButton) ModeNextButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleModeNext);
    if (Player0RolePrevButton) Player0RolePrevButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandlePlayer0RolePrev);
    if (Player0RoleNextButton) Player0RoleNextButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandlePlayer0RoleNext);
    if (Player1RolePrevButton) Player1RolePrevButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandlePlayer1RolePrev);
    if (Player1RoleNextButton) Player1RoleNextButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandlePlayer1RoleNext);
    if (StartMatchButton) StartMatchButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleStart);
    if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleBack);
    if (Player0ComputerComboBox)
        Player0ComputerComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    if (Player1ComputerComboBox)
        Player1ComputerComboBox->OnSelectionChanged.RemoveDynamic(this, &UArenaMatchSetupMenu::HandleSelectionChanged);
    Super::NativeDestruct();
}

void UArenaMatchSetupMenu::RefreshMaps()
{
    if (bRefreshingSelection || !HasSteppers()) return;
    Maps.Reset();
    FString Error;
    if (IsValid(Arena) && !Arena->ListMaps(Maps, Error))
    {
        Maps.Reset();
        UE_LOG(LogTemp, Warning, TEXT("Match setup catalog: %s"), *Error);
    }
    // Display names need not be unique. Keep the catalog ID across refreshes.
    MapIndex = Maps.IndexOfByPredicate([this](const FArenaMapEntry& Entry) { return Entry.Id == Selection.MapId; });
    if (MapIndex == INDEX_NONE)
        MapIndex = Maps.IndexOfByPredicate([](const FArenaMapEntry& Entry) { return Entry.Id == TEXT("default"); });
    if (MapIndex == INDEX_NONE && !Maps.IsEmpty()) MapIndex = 0;
    RefreshSelection();
}

void UArenaMatchSetupMenu::StepMap(int32 Direction)
{
    if (Maps.Num() < 2) return;
    MapIndex = ArenaMenuLayout::StepIndex(MapIndex, Direction, Maps.Num());
    RefreshSelection();
}

void UArenaMatchSetupMenu::StepMode(int32 Direction)
{
    const int32 Next = ArenaMenuLayout::StepIndex(static_cast<int32>(Selection.Mode), Direction, UE_ARRAY_COUNT(ModeNames));
    Selection.Mode = static_cast<ERloopMatchMode>(Next);
    RefreshSelection();
}

void UArenaMatchSetupMenu::StepRole(int32 PlayerIndex, int32 Direction)
{
    auto& Role = PlayerIndex == 0 ? Selection.Player0Role : Selection.Player1Role;
    const int32 Next = ArenaMenuLayout::StepIndex(static_cast<int32>(Role), Direction, UE_ARRAY_COUNT(RoleNames));
    Role = static_cast<ERloopRobotType>(Next);
    Selection.Player0ModelId.Reset();
    Selection.Player1ModelId.Reset();
    RefreshSelection();
}

void UArenaMatchSetupMenu::HandleMapPrev() { StepMap(-1); }
void UArenaMatchSetupMenu::HandleMapNext() { StepMap(1); }
void UArenaMatchSetupMenu::HandleModePrev() { StepMode(-1); }
void UArenaMatchSetupMenu::HandleModeNext() { StepMode(1); }
void UArenaMatchSetupMenu::HandlePlayer0RolePrev() { StepRole(0, -1); }
void UArenaMatchSetupMenu::HandlePlayer0RoleNext() { StepRole(0, 1); }
void UArenaMatchSetupMenu::HandlePlayer1RolePrev() { StepRole(1, -1); }
void UArenaMatchSetupMenu::HandlePlayer1RoleNext() { StepRole(1, 1); }

void UArenaMatchSetupMenu::RefreshComputerOptions(int32 PlayerIndex)
{
    auto* Combo = PlayerIndex == 0 ? Player0ComputerComboBox.Get() : Player1ComputerComboBox.Get();
    if (!Combo) return;
    const bool bComputer = PlayerIndex == 0 ? Selection.Mode == ERloopMatchMode::CvC : Selection.Mode != ERloopMatchMode::PvP;
    Combo->SetVisibility(bComputer ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    if (!bComputer) return;

    const auto Source = PlayerIndex == 0 ? Selection.Player0Computer : Selection.Player1Computer;
    const FString& Id = PlayerIndex == 0 ? Selection.Player0ModelId : Selection.Player1ModelId;
    const ERloopRobotType Own = PlayerIndex == 0 ? Selection.Player0Role : Selection.Player1Role;
    const ERloopRobotType Opponent = PlayerIndex == 0 ? Selection.Player1Role : Selection.Player0Role;
    TArray<FRloopModelRelease> Releases;
    FString CatalogError;
    RloopModelCatalog::List(Own, Opponent, Releases, CatalogError);

    Combo->ClearOptions();
    Combo->AddOption(TEXT("Teacher"));
    Combo->AddOption(TEXT("AI (Latest)"));
    for (const auto& Release : Releases) Combo->AddOption(Release.Id);
    // Never turn a missing pinned release into a different controller.
    if (Source == ERloopComputerSource::AI && !Id.IsEmpty() && Combo->FindOptionIndex(Id) == INDEX_NONE)
        Combo->AddOption(Id);
    if (Source == ERloopComputerSource::AI && !Id.IsEmpty()) Combo->SetSelectedOption(Id);
    else Combo->SetSelectedIndex(Source == ERloopComputerSource::Teacher ? 0 : 1);
}

void UArenaMatchSetupMenu::RefreshSelection()
{
    if (bRefreshingSelection || !HasSteppers()) return;
    TGuardValue<bool> RefreshGuard(bRefreshingSelection, true);
    const bool bHasMap = Maps.IsValidIndex(MapIndex);
    if (bHasMap) Selection.MapId = Maps[MapIndex].Id;
    MapPrevButton->SetIsEnabled(Maps.Num() > 1);
    MapNextButton->SetIsEnabled(Maps.Num() > 1);
    MapValueText->SetText(bHasMap ? FText::FromString(Maps[MapIndex].Name) : FText::GetEmpty());
    ModeValueText->SetText(FText::FromString(ModeNames[static_cast<int32>(Selection.Mode)]));
    Player0RoleValueText->SetText(FText::FromString(RoleNames[static_cast<int32>(Selection.Player0Role)]));
    Player1RoleValueText->SetText(FText::FromString(RoleNames[static_cast<int32>(Selection.Player1Role)]));
    RefreshComputerOptions(0);
    RefreshComputerOptions(1);

    FString Error;
    const bool bValid = bHasMap && IsValid(Arena) && Selection.Validate(Error);
    if (StartMatchButton) StartMatchButton->SetIsEnabled(bValid);
    if (bHasMap && IsValid(Arena) && IsInViewport() && GetVisibility() == ESlateVisibility::Visible)
    {
        FString PreviewError;
        if (!Arena->RefreshSetupPreview(Selection, PreviewError) && !PreviewError.IsEmpty())
            UE_LOG(LogTemp, Warning, TEXT("Match setup preview: %s"), *PreviewError);
    }
}

void UArenaMatchSetupMenu::HandleSelectionChanged(FString, ESelectInfo::Type)
{
    if (bRefreshingSelection) return;
    const auto ReadComputer = [](UComboBoxString* Combo, ERloopComputerSource& Source, FString& Id)
    {
        if (!Combo || Combo->GetSelectedIndex() == INDEX_NONE) return;
        const int32 Index = Combo->GetSelectedIndex();
        Source = Index == 0 ? ERloopComputerSource::Teacher : ERloopComputerSource::AI;
        Id = Index >= 2 ? Combo->GetSelectedOption() : FString{};
    };
    if (Selection.Mode == ERloopMatchMode::CvC)
        ReadComputer(Player0ComputerComboBox.Get(), Selection.Player0Computer, Selection.Player0ModelId);
    if (Selection.Mode != ERloopMatchMode::PvP)
        ReadComputer(Player1ComputerComboBox.Get(), Selection.Player1Computer, Selection.Player1ModelId);
    RefreshSelection();
}

void UArenaMatchSetupMenu::HandleStart()
{
    if (!IsValid(Arena) || !Maps.IsValidIndex(MapIndex)) return;
    if (RecordMatchCheckBox) Selection.bRecordMatch = RecordMatchCheckBox->IsChecked();
    FString Error;
    if (!Selection.Validate(Error))
    {
        UE_LOG(LogTemp, Warning, TEXT("Match setup validation: %s"), *Error);
        RefreshSelection();
        return;
    }
    if (!Arena->StartConfiguredMatch(Selection))
        UE_LOG(LogTemp, Warning, TEXT("Match setup start: %s"), *Arena->GetLastError());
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
    // Pre-stepper setup assets must still compile. Supply all four selectors at runtime.
    if (!MatchSetupMenu->HasSteppers() && SetupClass != UArenaMatchSetupMenu::StaticClass())
    {
        UE_LOG(LogTemp, Warning, TEXT("Custom setup lacks stepper controls; using native setup until the asset is updated"));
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
        UClass* Class = ReplayMenuClass ? ReplayMenuClass.Get() : UArenaReplayMenu::StaticClass();
        ReplayMenu = CreateWidget<UArenaReplayMenu>(PC, Class);
        if (!IsValid(ReplayMenu)) return;
        ReplayMenu->SetArena(this, ReplayEntryClass);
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
        UClass* Class = MapMenuClass ? MapMenuClass.Get() : UArenaMapMenu::StaticClass();
        MapMenu = CreateWidget<UArenaMapMenu>(PC, Class);
        if (!IsValid(MapMenu)) return;
        MapMenu->SetArena(this, MapEntryClass);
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

FString MapSummary(const FArenaMapEntry& Entry)
{
    return FString::Printf(TEXT("%s [%s]\n%.0f x %.0f cm | Random boxes: %d\nID: %s"),
        *Entry.Name, Entry.bBuiltIn ? TEXT("Built-in") : TEXT("Custom"),
        Entry.Config.WidthCm, Entry.Config.HeightCm, Entry.Config.RandomBoxCount, *Entry.Id);
}
}

void UArenaLibraryEntry::Configure(const FString& InKey, const FString& InText, const FArenaMapConfig* InMap)
{
    Key = InKey;
    Description = InText;
    if (InMap) Preview = *InMap;
    else Preview.Reset();
}

TSharedRef<SWidget> UArenaLibraryEntry::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildLibraryEntry(*WidgetTree);
        EntryButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("EntryButton")));
        Thumbnail = Cast<USizeBox>(WidgetTree->FindWidget(TEXT("Thumbnail")));
        EntryText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("EntryText")));
    }
    return Super::RebuildWidget();
}

void UArenaLibraryEntry::NativeConstruct()
{
    Super::NativeConstruct();
    EntryButton->OnClicked.AddUniqueDynamic(this, &UArenaLibraryEntry::HandleSelect);
    EntryText->SetText(FText::FromString(Description));
    Thumbnail->ClearChildren();
    Thumbnail->SetVisibility(Preview.IsSet() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (Preview.IsSet()) Thumbnail->AddChild(MapThumbnail(*WidgetTree, Preview.GetValue()));
}

void UArenaLibraryEntry::HandleSelect()
{
    OnSelected.ExecuteIfBound(Key);
}

TSharedRef<SWidget> UArenaReplayMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildReplayLibrary(*WidgetTree);
        Entries = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("Entries")));
        Status = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Status")));
        WatchButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("WatchButton")));
        DeleteButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("DeleteButton")));
        ConfirmDeleteButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ConfirmDeleteButton")));
        RefreshButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("RefreshButton")));
        BackButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("BackButton")));
    }
    return Super::RebuildWidget();
}

void UArenaReplayMenu::NativeConstruct()
{
    Super::NativeConstruct();
    WatchButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleWatch);
    DeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleDelete);
    ConfirmDeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleConfirmDelete);
    RefreshButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleRefresh);
    BackButton->OnClicked.AddUniqueDynamic(this, &UArenaReplayMenu::HandleBack);
}

void UArenaReplayMenu::Refresh()
{
    if (!IsValid(Arena) || !Entries) return;
    SelectedFilename.Reset();
    FString ScanError;
    Arena->ListReplays(Catalog, &ScanError);
    UClass* RowClass = EntryClass ? EntryClass.Get() : UArenaLibraryEntry::StaticClass();
    Entries->ClearChildren();
    for (const auto& Entry : Catalog)
    {
        auto* Row = CreateWidget<UArenaLibraryEntry>(this, RowClass);
        if (!Row) continue;
        FString Text = FPaths::GetBaseFilename(Entry.Filename);
        if (Entry.bHeaderValid) Text += TEXT("\n") + ReplaySummary(Entry.Header);
        if (!Entry.bWatchable) Text += TEXT("\nUnavailable: ") + Entry.Error;
        if (!Entry.MapName.IsEmpty()) Text += TEXT("\n") + Entry.MapName;
        Row->Configure(Entry.Filename, Text, Entry.ThumbnailMap.IsSet() ? &Entry.ThumbnailMap.GetValue() : nullptr);
        Row->OnSelected.BindUObject(this, &UArenaReplayMenu::Select);
        Entries->AddChild(Row);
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


TSharedRef<SWidget> UArenaMapMenu::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        ArenaMenuLayout::BuildMapLibrary(*WidgetTree);
        Entries = Cast<UVerticalBox>(WidgetTree->FindWidget(TEXT("Entries")));
        Status = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Status")));
        Details = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Details")));
        NewMapButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("NewMapButton")));
        DeleteButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("DeleteButton")));
        ConfirmDeleteButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("ConfirmDeleteButton")));
        RefreshButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("RefreshButton")));
        BackButton = Cast<UButton>(WidgetTree->FindWidget(TEXT("BackButton")));
    }
    return Super::RebuildWidget();
}

void UArenaMapMenu::NativeConstruct()
{
    Super::NativeConstruct();
    NewMapButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleNewMap);
    DeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleDelete);
    ConfirmDeleteButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleConfirmDelete);
    RefreshButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleRefresh);
    BackButton->OnClicked.AddUniqueDynamic(this, &UArenaMapMenu::HandleBack);
}

void UArenaMapMenu::Refresh()
{
    if (!IsValid(Arena) || !Entries) return;
    SelectedId.Reset();
    Catalog.Reset();
    Entries->ClearChildren();
    FString Error;
    const bool bLoaded = Arena->ListMaps(Catalog, Error);
    NewMapButton->SetVisibility(bLoaded ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    if (bLoaded)
    {
        UClass* RowClass = EntryClass ? EntryClass.Get() : UArenaLibraryEntry::StaticClass();
        for (const auto& Entry : Catalog)
        {
            auto* Row = CreateWidget<UArenaLibraryEntry>(this, RowClass);
            if (!Row) continue;
            Row->Configure(Entry.Id, MapSummary(Entry), &Entry.Config);
            Row->OnSelected.BindUObject(this, &UArenaMapMenu::Select);
            Entries->AddChild(Row);
        }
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
        ArenaMenuLayout::BuildMatchControls(*WidgetTree);
        Countdown = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Countdown")));
    }
    return Super::RebuildWidget();
}

void UArenaMatchControls::Refresh(bool bShowCountdown)
{
    if (!IsValid(Arena) || !Countdown) return;
    const auto State=Arena->GetMatchState();
    const bool bCount=State==EArenaMatchState::Countdown && bShowCountdown;
    Countdown->SetVisibility(bCount?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    if (bCount) Countdown->SetText(FText::AsNumber(FMath::Max(1,FMath::CeilToInt(Arena->GetCountdownRemainingSeconds()))));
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
        UClass* Class = MatchControlsClass ? MatchControlsClass.Get() : UArenaMatchControls::StaticClass();
        MatchControls = CreateWidget<UArenaMatchControls>(PC, Class);
        if (!IsValid(MatchControls)) return;
        MatchControls->SetArena(this);
        MatchControls->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }
    if (!MatchControls->IsInViewport()) MatchControls->AddToViewport(40);
    MatchControls->Refresh(bShowNativeCountdown);
}
