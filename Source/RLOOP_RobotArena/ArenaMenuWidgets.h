#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ComboBoxString.h"
#include "ArenaMatchSetup.h"
#include "ArenaMenuWidgets.generated.h"

class AArena;
class UButton;
class UTextBlock;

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
};

UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaMatchSetupMenu : public UUserWidget
{
    GENERATED_BODY()

public:
    void SetArena(AArena* InArena);
    // Refresh loose model availability each time the setup page is opened.
    void RefreshModels() { RefreshSelection(); }

protected:
    UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "Menu")
    TObjectPtr<UComboBoxString> ModeComboBox;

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

    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

private:
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;

    FArenaMatchSetup Selection;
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
