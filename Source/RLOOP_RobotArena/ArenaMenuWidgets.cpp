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
#include "ArenaMenuLayout.h"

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
        ArenaMenuLayout::BuildSetup(*WidgetTree);
        ModeComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("ModeComboBox")));
        Player0RoleComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player0RoleComboBox")));
        Player1RoleComboBox = Cast<UComboBoxString>(WidgetTree->FindWidget(TEXT("Player1RoleComboBox")));
        Player0ControllerText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Player0ControllerText")));
        Player1ControllerText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("Player1ControllerText")));
        ErrorText = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("ErrorText")));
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
    MatchSetupMenu->SetVisibility(ESlateVisibility::Visible);
    if (!MatchSetupMenu->IsInViewport()) MatchSetupMenu->AddToViewport(10);
    ApplyMenuInput();
}

void AArena::ExitMatchToSetup()
{
    if (bMutatingMatch || !bEnableGameMenus ||
        (MatchState != EArenaMatchState::Finished && MatchState != EArenaMatchState::Error)) return;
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
    else if (MatchState == EArenaMatchState::Stopped)
    {
        HideMenus();
    }
}
