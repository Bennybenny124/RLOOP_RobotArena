// UE match execution boundary. CoreArena is the only simulation authority.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CoreController.h"
#include "RobotAbilityConfig.h"
#include "ArenaMapConfig.h"
#include "ArenaDebugPresentation.h"
#include "ArenaPresenter.h"
#include <memory>
#include "Arena.generated.h"

class UCameraComponent;
class USceneComponent;

UENUM(BlueprintType)
enum class EArenaMatchState : uint8
{
    Idle, Running, Paused, Finished, Stopped, Error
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

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    bool RestartMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void PauseMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void ResumeMatch();

    UFUNCTION(BlueprintCallable, Category = "Arena|Match")
    void StopMatch();

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    EArenaMatchState GetMatchState() const { return MatchState; }

    UFUNCTION(BlueprintPure, Category = "Arena|Match")
    EArenaMatchResult GetMatchResult() const;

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

    FArenaPresenter Presenter;

    rloop::ArenaConfig MatchConfig;
    std::array<ERloopControllerType, 2> ControllerTypes{};
    rloop::CoreArena Simulation;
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
    FArenaDebugPresentation DebugPresentation;

    bool ResetMatch(const rloop::ArenaConfig& Config,
                    const std::array<ERloopControllerType, 2>& Types);
    void ClearFrame();
    void InvalidateMatch();
    bool FailStart(const FString& Error);
    void FailStep(rloop::StepStatus Status);
    bool RequiresKeyboard() const;
    void UpdateVisualPresentation();
};
