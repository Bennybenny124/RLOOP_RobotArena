// UE match execution boundary. CoreArena is the only simulation authority.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CoreController.h"
#include "RobotAbilityConfig.h"
#include "ArenaMapConfig.h"
#include "ArenaMatchSetup.h"
#include "ArenaDebugPresentation.h"
#include "ArenaPresenter.h"
#include "ArenaPresentationTypes.h"
#include "ArenaReplayRepository.h"
#include "ArenaMapRepository.h"
#include <memory>
#include "Arena.generated.h"

class UCameraComponent;
class ACameraActor;
class ADefaultPawn;
class APawn;
class UArenaSandboxMenu;
class UArenaMatchControls;
class UArenaPauseMenu;
class USceneComponent;
class UArenaMainMenu;
class UArenaMatchSetupMenu;
class UArenaMatchResultMenu;
class UArenaReplayMenu;
class UArenaMapMenu;

UENUM(BlueprintType)
enum class EArenaMatchState : uint8
{
    Idle, Running, Paused, Finished, Stopped, Error, Countdown
};

UENUM(BlueprintType)
enum class EArenaMatchResult : uint8
{
    NotStarted, Running, Player0Win, Player1Win, Draw
};

// One entry for every advanced tick, even when its event list is empty.
struct FArenaTickEvents
{
    uint64 Tick = 0;
    std::vector<rloop::EventV2> Events;
};

UCLASS()
class RLOOP_ROBOTARENA_API AArena : public AActor
{
    GENERATED_BODY()

public:
    AArena();
    virtual void Tick(float DeltaTime) override;

    // Start captures the current inline settings; restart uses the last
    // successfully captured config (including controller selections).
    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    bool StartMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    bool StartMatchWithConfig(const FArenaMapConfig& Map, const FRobotAbilitySet& Abilities);

    // Production entry: catalog map ID, inline abilities, mode-derived controllers, tick-zero countdown.
    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    bool StartConfiguredMatch(const FArenaMatchSetup& Setup);

    UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
    void OpenMainMenu();

    UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
    void OpenMatchSetup();

    UFUNCTION(BlueprintCallable, Category = "Arena|Replay")
    void OpenReplayLibrary();

    UFUNCTION(BlueprintCallable, Category = "Arena|Map")
    void OpenMapLibrary();

    UFUNCTION(BlueprintCallable, Category = "Arena|Map")
    bool OpenSandbox(FString& Error);

    UFUNCTION(BlueprintCallable, Category = "Arena|Map")
    void CloseSandbox();

    UFUNCTION(BlueprintPure, Category = "Arena|Map")
    bool IsSandboxActive() const { return bSandboxActive; }

    // Presentation-only preview; never updates the committed match snapshot.
    bool RefreshMapPreview(const FArenaMapConfig& Map, FString& Error);
    bool RefreshSetupPreview(const FArenaMatchSetup& Setup, FString& Error);

    bool ListMaps(TArray<FArenaMapEntry>& Out, FString& Error) const;
    bool CanDeleteMap(const FString& MapId, FString& Error) const;
    bool DeleteMap(const FString& MapId, FString& Error);
    FString GetMapCatalogPath() const { return MapRepository.Path(); }

    // Sandbox submits a complete draft; existing IDs are never overwritten.
    UFUNCTION(BlueprintCallable, Category = "Arena|Map")
    bool CreateMap(const FString& Name, const FArenaMapConfig& Draft, FString& OutId, FString& Error);

    UFUNCTION(BlueprintCallable, Category = "Arena|Replay")
    bool StartReplay(const FString& Filename);

    UFUNCTION(BlueprintPure, Category = "Arena|Replay")
    bool IsReplayPlayback() const { return bHasSnapshot && CapturedReplay != nullptr; }

    UFUNCTION(BlueprintCallable, Category = "Arena|Replay")
    void ExitReplay();

    void ListReplays(TArray<FArenaReplayEntry>& Out, FString* ScanError = nullptr) const;
    bool DeleteReplay(const FString& Filename, FString& Error);
    FString GetReplaySaveMessage() const { return ReplaySaveMessage; }

    // Result Widget calls this outside lifecycle callbacks; never quits the application.
    UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
    void ExitMatchToSetup();

    // Creates editable starter WBP assets in the editor, never overwrites assets.
    UFUNCTION(CallInEditor, Category = "Arena Menu")
    void GenerateMenuWidgetBlueprints();

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    double GetCountdownRemainingSeconds() const { return CountdownRemaining; }

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    double GetRemainingTimeSeconds() const;

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    bool RestartMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void PauseMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void ResumeMatch();
    UFUNCTION(BlueprintPure, Category = "Arena|Camera")
    bool CanNavigateMatchCamera() const;

    // World-space transform for the default map, scaled about the arena origin.
    // Override in BP_Arena for a custom map-size response.
    UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "Arena|Camera")
    FTransform CalculateMatchCameraTransform(double WidthCm, double HeightCm) const;
    virtual FTransform CalculateMatchCameraTransform_Implementation(double WidthCm, double HeightCm) const;

    UFUNCTION(BlueprintPure, Category = "Arena|Camera")
    ACameraActor* GetActiveMenuCamera() const;

    // Called once when entering a menu background. Animate the returned
    // camera in Blueprint Tick/Timeline; C++ never resets its transform.
    UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Camera")
    void OnMenuCameraActivated(ACameraActor* Camera);
    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void ExitPausedMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void StopMatch();

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    EArenaMatchState GetMatchState() const { return MatchState; }

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    EArenaMatchResult GetMatchResult() const;

    // Concrete captured model identity; empty for non-model slots.
    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    FString GetModelId(int32 Slot) const { return Slot >= 0 && Slot < 2 ? CapturedModelIds[Slot] : FString{}; }

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    FString GetLastError() const { return LastError; }

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    bool HasValidSnapshot() const { return bHasSnapshot; }

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    bool HasVisualScene() const { return Presenter.IsReady(); }

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    FString GetVisualError() const { return Presenter.GetLastError(); }

    UFUNCTION(BlueprintPure, Category = "Arena|Visual")
    ARobotVisual* GetRobotVisual(int32 Slot) const { return Presenter.GetRobotVisual(Slot); }

    AArenaVisualActor* GetObstacleVisual(uint32 Id) const { return Presenter.GetObstacleVisual(Id); }

    // Committed state (not interpolated visual transforms). Invalid queries reset OutState.
    UFUNCTION(BlueprintPure, Category = "Arena|Robot")
    bool TryGetRobotPresentationState(int32 Slot, FRobotPresentationState& OutState) const;

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    double GetSimulationTimeSeconds() const;

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    int64 GetMatchGenerationId() const;

    // Scene callbacks run after the lifecycle operation has committed. A cleared
    // generation can already have a replacement; discard only old references.
    UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Visual")
    void OnVisualSceneReady(int64 Generation);

    UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Visual")
    void OnVisualSceneCleared(int64 Generation);

    UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Match")
    void OnMatchStateChanged(EArenaMatchState PreviousState, EArenaMatchState NewState, int64 Generation);

    // One nonempty ordered combat batch per advance, before terminal/error notification.
    // Lifecycle calls from these callbacks are rejected; defer them to a later frame.
    UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Combat")
    void OnCombatEventsCommitted(int64 Generation, const TArray<FArenaCombatEvent>& Events);

    // Game-thread only. External callers must not also enable automatic
    // advancement for the same frame. Keyboard values are held for this call.
    void AdvanceMatch(double DeltaTime, const rloop::ActionsV2& LocalActions);

    // Read-only borrowed data, valid until the next mutation of AArena.
    // Consumers read the entire batch before the next advance/lifecycle call.
    const rloop::WorldStateV3& GetCurrentSnapshot() const { return CurrentSnapshot; }
    const rloop::WorldStateV3& GetPreviousSnapshot() const { return PreviousSnapshot; }
    const std::vector<FArenaTickEvents>& GetAdvancedTicks() const { return AdvancedTicks; }
    const rloop::ArenaConfig& GetMatchConfig() const { return MatchConfig; }
    const std::array<ERloopControllerType, 2>& GetControllerTypes() const { return ControllerTypes; }
    uint64 GetMatchGeneration() const { return MatchGeneration; }
    uint64 GetAdvanceSequence() const { return AdvanceSequence; }
    double GetInterpolationAlpha() const;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    // Preserve serialized editor properties and existing debug camera component.
    UPROPERTY(EditAnywhere, Category = "Arena Debug")
    bool bDrawDebugArena = true;

    UPROPERTY(EditAnywhere, Category = "Arena Debug", meta = (ClampMin = "1.0"))
    double DebugShapeHeightCm = 100.0;

    UPROPERTY(EditAnywhere, Category = "Arena Map")
    FArenaMapConfig MapConfig;

    // Legacy property name: enables automatic match advancement in Tick.
    UPROPERTY(EditAnywhere, Category = "Local PvP")
    bool bLocalPvP = true;

    UPROPERTY(EditAnywhere, Category = "Local PvP")
    bool bUseDebugCamera = true;

    UPROPERTY(VisibleAnywhere, Category = "Local PvP")
    TObjectPtr<USceneComponent> DebugRoot;

    UPROPERTY(VisibleAnywhere, Category = "Local PvP")
    TObjectPtr<UCameraComponent> DebugCamera;

    UPROPERTY(EditAnywhere, Category = "Robot Abilities")
    FRobotAbilitySet RobotAbilities;

    UPROPERTY(EditAnywhere, Category = "Arena Visual")
    bool bEnableVisualPresentation = true;

    UPROPERTY(EditAnywhere, Category = "Arena Visual")
    bool bInterpolateVisuals = true;

    UPROPERTY(EditAnywhere, Category = "Arena Visual")
    FArenaVisualTheme VisualTheme;

    // Disable for the legacy automatic Debug match.
    UPROPERTY(EditAnywhere, Category = "Arena Menu")
    bool bEnableGameMenus = true;

    // Native classes have a minimal fallback layout; assign UMG children here.
    UPROPERTY(EditAnywhere, Category = "Arena Menu")
    TSubclassOf<UArenaMainMenu> MainMenuClass;

    UPROPERTY(EditAnywhere, Category = "Arena Menu")
    TSubclassOf<UArenaMatchSetupMenu> MatchSetupMenuClass;

    UPROPERTY(EditAnywhere, Category = "Arena Menu")
    TSubclassOf<UArenaMatchResultMenu> MatchResultMenuClass;

    UPROPERTY(EditAnywhere, Category = "Arena Menu")
    TSubclassOf<UArenaPauseMenu> PauseMenuClass;

    UPROPERTY(Transient)
    TObjectPtr<UArenaPauseMenu> PauseMenu;

    UPROPERTY(Transient)
    TObjectPtr<UArenaMainMenu> MainMenu;

    UPROPERTY(Transient)
    TObjectPtr<UArenaMatchSetupMenu> MatchSetupMenu;

    UPROPERTY(Transient)
    TObjectPtr<UArenaMatchResultMenu> MatchResultMenu;

    UPROPERTY(Transient)
    TObjectPtr<UArenaReplayMenu> ReplayMenu;

    UPROPERTY(Transient)
    TObjectPtr<UArenaMapMenu> MapMenu;

    UPROPERTY(Transient)
    TObjectPtr<UArenaSandboxMenu> SandboxMenu;
    UPROPERTY(Transient)
    TObjectPtr<ACameraActor> SandboxCamera;
    TWeakObjectPtr<AActor> PreSandboxViewTarget;
    FIntPoint SandboxViewport = FIntPoint::ZeroValue;
    bool bSandboxActive = false;
    FArenaPresenter PreviewPresenter;
    bool bSetupPreviewActive = false;
    bool bMenuBackgroundActive = false;
    FVector2D PreviewDimensions = FVector2D(1300,1100);
    void ShowMenuBackground();
    FString PreviewMapId, PreviewMapHash;
    int32 PreviewRoles[2] = {INDEX_NONE, INDEX_NONE};
    void ClearSetupPreview();
    void UpdateSandboxCamera();
    void CloseSandboxSession(bool bRestoreCamera = true);

    UPROPERTY(Transient)
    TObjectPtr<ACameraActor> ProductionCamera;
    UPROPERTY(Transient)
    TObjectPtr<UArenaMatchControls> MatchControls;
    // Optional placed camera for menu art/Blueprint animation. Never owned
    // or destroyed by AArena. Fallback is a transient perspective actor.
    UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Arena Camera", meta = (AllowPrivateAccess = "true"))
    TObjectPtr<ACameraActor> MainMenuCamera;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena Camera", meta = (AllowPrivateAccess = "true"))
    FTransform MenuCameraTransform = FTransform(FRotator(-38,-125,0), FVector(1250,1785,1700));
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena Camera", meta = (AllowPrivateAccess = "true", ClampMin = "5", ClampMax = "170"))
    float MenuCameraFOV = 65.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena Camera", meta = (AllowPrivateAccess = "true"))
    FTransform MatchCameraTransform = FTransform(FRotator(-55,-90,0), FVector(0,1450,2070));
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena Camera", meta = (AllowPrivateAccess = "true", ClampMin = "5", ClampMax = "170"))
    float MatchCameraFOV = 65.0f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena Camera", meta = (AllowPrivateAccess = "true", ClampMin = "0"))
    double MatchCameraSizeResponse = 1.0;
    UPROPERTY(Transient)
    TObjectPtr<ACameraActor> MenuFallbackCamera;
    UPROPERTY(Transient)
    TObjectPtr<ADefaultPawn> NavigationPawn;
    TWeakObjectPtr<APawn> FixedPawn;
    bool bCameraNeedsReset = true;
    bool bPauseKeyHeld = false;
    bool bCameraShuttingDown = false;
    void EnsureFixedPawn();
    void ReleaseNavigationPawn();
    bool EnterNavigationPawn();
    UPROPERTY(EditAnywhere, Category = "Arena Menu")
    bool bShowNativeCountdown = true;
    void UpdateProductionCamera(float DeltaTime);
    void ClearProductionCamera();
    void SyncMatchControls();
    bool IsProductionMatch() const { return bHasSnapshot && bCapturedUsesCountdown; }
    bool HasHumanParticipant() const;

    FArenaMapRepository MapRepository;
    // Empty in production; automation isolates local replay files.
    FString ReplayDirectoryOverride;
    bool CheckMapRemovalGuard(const FString& MapId, FString& Error) const;

    bool EnsureMenus();
    void ApplyMenuInput();
    void ApplyGameplayInput();
    void SyncMenuForMatchState();
    void HideMenus();
    void ShowResultMenu();

    double CountdownRemaining = 0.0;
    bool bCapturedUsesCountdown = false;
    bool bMenusInitialized = false;

    FArenaPresenter Presenter;

    rloop::ArenaConfig MatchConfig;
    std::array<ERloopControllerType, 2> ControllerTypes{};
    std::array<FString, 2> CapturedModelIds{};
    rloop::CoreArena Simulation;
    rloop::ReplayRecorder Recorder;
    std::shared_ptr<const rloop::ReplayV1> CapturedReplay;
    rloop::MapConfig CapturedOriginalMap;
    FString CapturedReplayMapId;
    FString ReplaySaveMessage;
    bool bCapturedRecord = false;
    rloop::ActionsV2 KeyboardActions{};
    std::array<std::unique_ptr<rloop::Controller>, 2> Controllers;
    rloop::WorldStateV3 PreviousSnapshot;
    rloop::WorldStateV3 CurrentSnapshot;
    std::vector<FArenaTickEvents> AdvancedTicks;
    EArenaMatchState MatchState = EArenaMatchState::Idle;
    FString LastError;
    double Accumulator = 0.0;
    uint64 MatchGeneration = 0;
    uint64 AdvanceSequence = 0;
    bool bHasSnapshot = false;
    bool bHasCapturedConfig = false;
    bool bRestartHeld = false;
    bool bMutatingMatch = false;
    FArenaDebugPresentation DebugPresentation;

    bool ResetMatch(const rloop::ArenaConfig& Config,
                    const std::array<ERloopControllerType, 2>& Types, bool bUseCountdown = false,
                    const std::array<FString, 2>& ModelIds = {},
                    bool bRecord = false, const rloop::MapConfig* OriginalMap = nullptr,
                    const FString& MapId = FString{},
                    std::shared_ptr<const rloop::ReplayV1> Playback = {});
    void FinishRecording();
    void FailReplayStep(const FString& Error);
    void ClearFrame();
    void InvalidateMatch();
    bool FailStart(const FString& Error);
    void FailStep(rloop::StepStatus Status);
    bool RequiresKeyboard() const;
    void UpdateVisualPresentation();
    void NotifyLifecycle(EArenaMatchState PreviousState, bool bHadScene,
                         int64 OldGeneration, bool bSceneCreated);
    void NotifyStateChanged(EArenaMatchState PreviousState);
    void AppendCombatEvents(const FArenaTickEvents& TickEvents, TArray<FArenaCombatEvent>& Events);
    void NotifyCombatEvents(const TArray<FArenaCombatEvent>& Events);

#if WITH_DEV_AUTOMATION_TESTS
    // Native observation of the same dispatch sites, without binary BP test assets.
    friend class FArenaPresentationApiTest;
    friend class FArenaReplayLifecycleTest;
    TFunction<void(FName, int64, const TArray<FArenaCombatEvent>&)> TestPresentationObserver;
#endif
};
