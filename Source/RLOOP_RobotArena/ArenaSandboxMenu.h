#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ArenaSandboxDraft.h"
#include "ArenaSandboxMenu.generated.h"

class AArena;
class UComboBoxString;
class UEditableTextBox;
class UTextBlock;
class UButton;

// The left region captures editor mouse input; the right panel owns UI input.
// All edits operate on a draft, never on the current Core match.
UCLASS(Blueprintable)
class RLOOP_ROBOTARENA_API UArenaSandboxMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena) { Arena = InArena; }
    void RefreshPreview();
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;
    virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry,
        const FSlateRect& CullingRect, FSlateWindowElementList& Elements, int32 LayerId,
        const FWidgetStyle& Style, bool bParentEnabled) const override;
private:
    enum class ETool : uint8 { Fixed, Movable, Spawn0, Spawn1, Erase };
    UPROPERTY(Transient)
    TObjectPtr<AArena> Arena;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UComboBoxString> Width;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UComboBoxString> Height;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UComboBoxString> Tool;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UEditableTextBox> MapName;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UEditableTextBox> RandomCount;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> Status;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
    TObjectPtr<UTextBlock> ResizeButtonText;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> ResizeButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> ApplyRandomButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> SaveButton;
    UPROPERTY(BlueprintReadOnly, Category = "Menu", meta = (BindWidget, AllowPrivateAccess = "true"))
    TObjectPtr<UButton> CancelButton;

    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText ClearResizeCaption = FText::FromString(TEXT("Clear + Resize"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText FixedCoverCaption = FText::FromString(TEXT("Fixed Cover"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText MovableBoxCaption = FText::FromString(TEXT("Movable Box"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText SpawnOneCaption = FText::FromString(TEXT("P1 Spawn"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText SpawnTwoCaption = FText::FromString(TEXT("P2 Spawn"));
    UPROPERTY(EditDefaultsOnly, Category = "Menu|Captions")
    FText EraserCaption = FText::FromString(TEXT("Eraser"));

    FText ResizeCaption;
    FArenaSandboxDraft Draft;
    bool bDragging = false;
    bool bHoverValid = false;
    bool bRectangleValid = false;
    FIntPoint DragStart = FIntPoint::ZeroValue;
    FIntPoint DragEnd = FIntPoint::ZeroValue;
    FIntPoint PendingResize = FIntPoint::ZeroValue;
    FString PreviewError;
    void SetStatus(const FString& Message);
    void CancelDrag();
    void ClearResizeConfirmation();
    bool Pick(const FGeometry& Geometry, const FPointerEvent& Event,
        FVector2D& World, FIntPoint& Cell) const;
    void UpdateDrag(FIntPoint Cell);
    bool ApplyRandomCount(FString& Error);
    UFUNCTION()
    void HandleResize();
    UFUNCTION()
    void HandleRandomCount();
    UFUNCTION()
    void HandleSave();
    UFUNCTION()
    void HandleCancel();
};
