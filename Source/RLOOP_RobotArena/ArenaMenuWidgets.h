#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ComboBoxString.h"
#include "ArenaMatchSetup.h"
#include "ArenaReplayRepository.h"
#include "ArenaMapRepository.h"
#include "Components/Button.h"
#include "ArenaMenuWidgets.generated.h"

class AArena;
class UButton;
class UTextBlock;
class UCheckBox;
class UScrollBox;
class UVerticalBox;
class UArenaReplayMenu;
class UArenaMapMenu;

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaMainMenu : public UUserWidget
{
    GENERATED_BODY()

public:
    void SetArena(AArena* InArena);

protected:
    // Exact names/types required in a UMG child. Native fallback needs no assets.
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> StartGameButton;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> ManageReplaysButton;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> ManageMapsButton;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> ExitGameButton;

    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;

    UFUNCTION()
    void HandleStart();

    UFUNCTION()
    void HandleExit();

    UFUNCTION()
    void HandleReplays();

    UFUNCTION()
    void HandleMaps();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaMatchSetupMenu : public UUserWidget
{
    GENERATED_BODY()

public:
    void SetArena(AArena* InArena);
    // Refresh catalog and model availability each time setup opens.
    void RefreshMaps();
    void RefreshModels() { RefreshSelection(); }
    bool HasMapSelector() const { return IsValid(MapComboBox.Get()); }

protected:
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UComboBoxString> ModeComboBox;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UComboBoxString> MapComboBox;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UComboBoxString> Player0RoleComboBox;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UComboBoxString> Player1RoleComboBox;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> StartMatchButton;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> BackButton;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> ErrorText;

    // Optional for existing Blueprint layouts. Native fallback includes both.
    // Options: Teacher, AI (Latest), and concrete compatible release IDs.
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UComboBoxString> Player0ComputerComboBox;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UComboBoxString> Player1ComputerComboBox;

    // Optional labels; update automatically based on the selected mode.
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> Player0ControllerText;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> Player1ControllerText;

    // Optional to preserve existing custom WBP compatibility. A native fallback
    // is provided for legacy layouts without this checkbox.
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UCheckBox> RecordMatchCheckBox;

    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;

    FArenaMatchSetup Selection;
    TArray<FString> MapIds;
    FString MapCatalogError;
    bool bRefreshingSelection = false;

    void RefreshComputerOptions(int32 PlayerIndex);
    bool ReadSelection(FArenaMatchSetup& Out) const;
    void RefreshSelection();
    void SetError(const FString& Message);

    UFUNCTION()
    void HandleSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

    UFUNCTION()
    void HandleStart();

    UFUNCTION()
    void HandleBack();
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaMatchResultMenu : public UUserWidget
{
    GENERATED_BODY()

public:
    void SetArena(AArena* InArena);
    // Called after the terminal state and final snapshot are committed.
    void RefreshResult();

protected:
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UTextBlock> ResultText;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> RestartButton;

    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> ExitMatchButton;

    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;

    UFUNCTION()
    void HandleRestart();

    UFUNCTION()
    void HandleExitMatch();
};


// A native button with its own stable filename, not an array-index callback.
UCLASS()
class UArenaReplayEntryButton : public UButton
{
    GENERATED_BODY()
public:
    void Configure(UArenaReplayMenu* InMenu, const FString& InFilename);
private:
    UPROPERTY(Transient)
    TObjectPtr<UArenaReplayMenu> Menu;
    FString Filename;
    UFUNCTION()
    void HandleSelect();
};

UCLASS()
class RLOOP_ROBOTARENA_API UArenaReplayMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena) { Arena = InArena; }
    void Refresh();
    void Select(const FString& Filename);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UPROPERTY(Transient)
    TObjectPtr<UScrollBox> Entries;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Details;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Status;
    UPROPERTY(Transient)
    TObjectPtr<UButton> WatchButton;
    UPROPERTY(Transient)
    TObjectPtr<UButton> DeleteButton;
    UPROPERTY(Transient)
    TObjectPtr<UButton> ConfirmDeleteButton;

    TArray<FArenaReplayEntry> Catalog;
    FString SelectedFilename;
    void UpdateSelection();
    UFUNCTION()
    void HandleWatch();
    UFUNCTION()
    void HandleDelete();
    UFUNCTION()
    void HandleConfirmDelete();
    UFUNCTION()
    void HandleBack();
    UFUNCTION()
    void HandleRefresh();
};


// Native map library mirrors the Replay Library's stable-ID row buttons.
UCLASS()
class UArenaMapEntryButton : public UButton
{
    GENERATED_BODY()
public:
    void Configure(UArenaMapMenu* InMenu, const FString& InId);
private:
    UPROPERTY(Transient)
    TObjectPtr<UArenaMapMenu> Menu;
    FString Id;
    UFUNCTION()
    void HandleSelect();
};

UCLASS()
class RLOOP_ROBOTARENA_API UArenaMapMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena) { Arena = InArena; }
    void Refresh();
    void Select(const FString& Id);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UPROPERTY(Transient)
    TObjectPtr<UScrollBox> Entries;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Details;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Status;
    UPROPERTY(Transient)
    TObjectPtr<UButton> DeleteButton;
    UPROPERTY(Transient)
    TObjectPtr<UButton> ConfirmDeleteButton;

    TArray<FArenaMapEntry> Catalog;
    FString SelectedId;
    UFUNCTION()
    void HandleNewMap();
    void UpdateSelection();
    UFUNCTION()
    void HandleDelete();
    UFUNCTION()
    void HandleConfirmDelete();
    UFUNCTION()
    void HandleBack();
    UFUNCTION()
    void HandleRefresh();
};

UCLASS()
class RLOOP_ROBOTARENA_API UArenaMatchControls : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena) { Arena=InArena; }
    void Refresh(bool bShowCountdown);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Countdown;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Hint;
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaPauseMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena) { Arena=InArena; }
protected:
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> ContinueButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> QuitButton;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UFUNCTION()
    void HandleContinue();
    UFUNCTION()
    void HandleQuit();
};
