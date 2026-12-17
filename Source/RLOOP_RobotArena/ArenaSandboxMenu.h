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
UCLASS()
class RLOOP_ROBOTARENA_API UArenaSandboxMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    void SetArena(AArena* InArena) { Arena = InArena; }
    void RefreshPreview();
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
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
    UPROPERTY(Transient)
    TObjectPtr<UComboBoxString> Width;
    UPROPERTY(Transient)
    TObjectPtr<UComboBoxString> Height;
    UPROPERTY(Transient)
    TObjectPtr<UComboBoxString> Tool;
    UPROPERTY(Transient)
    TObjectPtr<UEditableTextBox> MapName;
    UPROPERTY(Transient)
    TObjectPtr<UEditableTextBox> RandomCount;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Status;
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> Summary;
    UPROPERTY(Transient)
    TObjectPtr<UButton> ResizeButton;

    FArenaSandboxDraft Draft;
    bool bDragging = false;
    bool bHoverValid = false;
    bool bRectangleValid = false;
    FIntPoint DragStart = FIntPoint::ZeroValue;
    FIntPoint DragEnd = FIntPoint::ZeroValue;
    FIntPoint PendingResize = FIntPoint::ZeroValue;
    FString PreviewError;
    void SetStatus(const FString& Message);
    void UpdateSummary();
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
