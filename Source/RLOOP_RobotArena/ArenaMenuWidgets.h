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
class USizeBox;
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
    bool HasSteppers() const;

protected:
    // Optional for pre-stepper WBP assets. EnsureMenus checks the complete
    // set and uses the native layout for an old or incomplete setup screen.
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> MapPrevButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> MapValueText;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> MapNextButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> ModePrevButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> ModeValueText;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> ModeNextButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> Player0RolePrevButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> Player0RoleValueText;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> Player0RoleNextButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> Player1RolePrevButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> Player1RoleValueText;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UButton> Player1RoleNextButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UComboBoxString> Player0ComputerComboBox;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UComboBoxString> Player1ComputerComboBox;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UCheckBox> RecordMatchCheckBox;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> StartMatchButton;
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UButton> BackButton;

    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;

    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText PvPCaption = FText::FromString(TEXT("PvP"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText PvCCaption = FText::FromString(TEXT("PvC"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText CvCCaption = FText::FromString(TEXT("CvC"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText TankCaption = FText::FromString(TEXT("Tank"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText ScoutCaption = FText::FromString(TEXT("Scout"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText RangedCaption = FText::FromString(TEXT("Ranged"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText TeacherCaption = FText::FromString(TEXT("Teacher"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText LatestAICaption = FText::FromString(TEXT("AI (Latest)"));

    FArenaMatchSetup Selection;
    TArray<FArenaMapEntry> Maps;
    int32 MapIndex = INDEX_NONE;
    bool bRefreshingSelection = false;

    void StepMap(int32 Direction);
    void StepMode(int32 Direction);
    void StepRole(int32 PlayerIndex, int32 Direction);
    void RefreshComputerOptions(int32 PlayerIndex);
    void RefreshSelection();

    UFUNCTION()
    void HandleMapPrev();
    UFUNCTION()
    void HandleMapNext();
    UFUNCTION()
    void HandleModePrev();
    UFUNCTION()
    void HandleModeNext();
    UFUNCTION()
    void HandlePlayer0RolePrev();
    UFUNCTION()
    void HandlePlayer0RoleNext();
    UFUNCTION()
    void HandlePlayer1RolePrev();
    UFUNCTION()
    void HandlePlayer1RoleNext();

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

    UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional), Category = "Menu")
    TObjectPtr<UTextBlock> ReplaySaveText;

    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText PlayerOneWins = FText::FromString(TEXT("Player 1 Wins"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText PlayerTwoWins = FText::FromString(TEXT("Player 2 Wins"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText DrawCaption = FText::FromString(TEXT("Draw"));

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

    FText SavedCaption;
    FText DefaultResult;
    bool bCapturedCaptions = false;

    UFUNCTION()
    void HandleRestart();

    UFUNCTION()
    void HandleExitMatch();
};


// Both libraries use the same row contract, with separate editable WBP classes.
// Selection always carries the stable filename or map ID, never a list index.
DECLARE_DELEGATE_OneParam(FOnArenaEntrySelected, const FString&);

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaLibraryEntry : public UUserWidget
{
    GENERATED_BODY()
public:
    void Configure(const FString& InKey, const FString& InText, const FString& InDetail,
                   const FArenaMapConfig* InMap);
    FOnArenaEntrySelected OnSelected;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
private:
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> EntryButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<USizeBox> Thumbnail;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> EntryText;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> EntryDetailText;
    FString Key;
    FString Description;
    FString Detail;
    TOptional<FArenaMapConfig> Preview;
    UFUNCTION()
    void HandleSelect();
};

// A second click must refer to the exact same file or map. The caption
// is presentation only and may be edited or translated in the WBP.
struct FArenaDeleteConfirmation
{
    static FText DefaultCaption() { return FText::FromString(TEXT("Confirm Deletion")); }
    bool Click(const FString& Key, UTextBlock* Label, const FText& Confirmation);
    void Cancel(UTextBlock* Label);

private:
    FString PendingKey;
    FText OriginalCaption;
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaReplayMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena, TSubclassOf<UArenaLibraryEntry> InEntryClass)
    {
        Arena = InArena;
        EntryClass = InEntryClass;
    }
    void Refresh();
    void Select(const FString& Filename);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UPROPERTY(Transient)
    TSubclassOf<UArenaLibraryEntry> EntryClass;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UVerticalBox> Entries;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> WatchButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> DeleteButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> DeleteButtonText;
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText ConfirmDeleteCaption = FArenaDeleteConfirmation::DefaultCaption();
    FArenaDeleteConfirmation DeleteConfirmation;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FArenaLibraryActionsTest;
#endif
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> RefreshButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> BackButton;

    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText PlayerOneWins = FText::FromString(TEXT("Player 1 wins"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText PlayerTwoWins = FText::FromString(TEXT("Player2 wins"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText DrawCaption = FText::FromString(TEXT("Draw"));

    TArray<FArenaReplayEntry> Catalog;
    FString SelectedFilename;
    void UpdateSelection();
    UFUNCTION()
    void HandleWatch();
    UFUNCTION()
    void HandleDelete();
    UFUNCTION()
    void HandleBack();
    UFUNCTION()
    void HandleRefresh();
};


UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaMapMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena, TSubclassOf<UArenaLibraryEntry> InEntryClass)
    {
        Arena = InArena;
        EntryClass = InEntryClass;
    }
    void Refresh();
    void Select(const FString& Id);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UPROPERTY(Transient)
    TSubclassOf<UArenaLibraryEntry> EntryClass;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UVerticalBox> Entries;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> Details;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> NewMapButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> DeleteButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> DeleteButtonText;
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText ConfirmDeleteCaption = FArenaDeleteConfirmation::DefaultCaption();
    FArenaDeleteConfirmation DeleteConfirmation;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FArenaLibraryActionsTest;
#endif
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> RefreshButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> BackButton;

    FText EmptyDetails;
    TArray<FArenaMapEntry> Catalog;
    FString SelectedId;
    UFUNCTION()
    void HandleNewMap();
    void UpdateSelection();
    UFUNCTION()
    void HandleDelete();
    UFUNCTION()
    void HandleBack();
    UFUNCTION()
    void HandleRefresh();
};

// Intentionally empty. Existing HUD Blueprints can reparent without any
// required widgets, variables, or graph events.
UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaHUD : public UUserWidget
{
    GENERATED_BODY()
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
