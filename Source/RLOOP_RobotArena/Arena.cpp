#include "Arena.h"
#include "Engine/World.h"
#include "Misc/Guid.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Robot.h"
#include "CoreTankTeacher.h"
#include "CoreScoutTeacher.h"
#include "CoreRangedTeacher.h"
#include <utility>

namespace {
// Per-slot keyboard adapter. No dependency on a PlayerController lifetime.
class FBufferedRobotController final : public rloop::Controller
{
public:
    explicit FBufferedRobotController(const rloop::ActionV2& InAction) : Action(InAction) {}
    rloop::ActionV2 action(const rloop::WorldStateV3&, std::size_t) override { return Action; }
private:
    const rloop::ActionV2& Action;
};

const TCHAR* StepStatusName(rloop::StepStatus Status)
{
    switch (Status)
    {
        case rloop::StepStatus::NotInitialized: return TEXT("NotInitialized");
        case rloop::StepStatus::InvalidAction: return TEXT("InvalidAction");
        case rloop::StepStatus::Terminal: return TEXT("Terminal");
        default: return TEXT("Advanced");
    }
}
}

AArena::AArena()
{
    PrimaryActorTick.bCanEverTick = true;
    DebugRoot = CreateDefaultSubobject<USceneComponent>(TEXT("DebugRoot"));
    SetRootComponent(DebugRoot);
    DebugCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("DebugCamera"));
    DebugCamera->SetupAttachment(DebugRoot);
}

void AArena::BeginPlay()
{
    Super::BeginPlay();
    StartMatch();
}

void AArena::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopMatch();
    Super::EndPlay(EndPlayReason);
}

bool AArena::StartMatch()
{
    return StartMatchWithConfig(MapConfig, RobotAbilities);
}

bool AArena::StartMatchWithConfig(const FArenaMapConfig& Map, const FRobotAbilitySet& Abilities)
{
    rloop::ArenaConfig Config;
    FString Error;
    if (!Abilities.ToCore(Config.robotTypes, Error))
        return FailStart(FString(TEXT("Robot abilities: ")) + Error);
    if (!Map.ToCore(Config.map, Error))
        return FailStart(FString(TEXT("Arena map: ")) + Error);
    return ResetMatch(Config, {Map.Player0.ControllerType, Map.Player1.ControllerType});
}

bool AArena::RestartMatch()
{
    if (!bHasCapturedConfig)
        return FailStart(TEXT("No successfully captured match configuration"));
    // Copies avoid aliasing member data while the previous match is invalidated.
    const auto Config = MatchConfig;
    const auto Types = ControllerTypes;
    return ResetMatch(Config, Types);
}

bool AArena::ResetMatch(const rloop::ArenaConfig& Config,
                        const std::array<ERloopControllerType, 2>& Types)
{
    rloop::CoreArena Candidate;
    // A new seed for each start/restart; headless callers supply their own seed.
    const FGuid MatchGuid = FGuid::NewGuid();
    const std::uint64_t Seed = Config.map.randomBoxCount > 0
        ? (static_cast<std::uint64_t>(MatchGuid.A) << 32) | MatchGuid.B : 0;
    if (Candidate.reset(Seed, Config) != rloop::ResetStatus::Ready)
        return FailStart(FString(TEXT("Arena config: ")) + UTF8_TO_TCHAR(Candidate.lastError().c_str()));

    const bool bFirstValidMatch = !bHasSnapshot;
    InvalidateMatch();
    Simulation = std::move(Candidate);
    MatchConfig = Config;
    ControllerTypes = Types;
    bHasCapturedConfig = true;
    for (std::size_t Index = 0; Index < Controllers.size(); ++Index)
    {
        switch (ControllerTypes[Index])
        {
            case ERloopControllerType::TankTeacher:
                Controllers[Index] = std::make_unique<rloop::TankTeacherController>(MatchConfig);
                break;
            case ERloopControllerType::ScoutTeacher:
                Controllers[Index] = std::make_unique<rloop::ScoutTeacherController>(MatchConfig);
                break;
            case ERloopControllerType::RangedTeacher:
                Controllers[Index] = std::make_unique<rloop::RangedTeacherController>(MatchConfig);
                break;
            case ERloopControllerType::Keyboard:
                Controllers[Index] = std::make_unique<FBufferedRobotController>(KeyboardActions[Index]);
                break;
        }
    }
    CurrentSnapshot = Simulation.state();
    PreviousSnapshot = CurrentSnapshot;
    bHasSnapshot = true;
    MatchState = EArenaMatchState::Running;
    LastError.Reset();
    if (bEnableVisualPresentation && !Presenter.Build(*this, VisualTheme, CurrentSnapshot))
        UE_LOG(LogTemp, Warning, TEXT("Arena visual scene initialization failed: %s"), *Presenter.GetLastError());
    if (bUseDebugCamera && bFirstValidMatch) FArenaDebugPresentation::ActivateCamera(*this);
    return true;
}

void AArena::ClearFrame()
{
    AdvancedTicks.clear();
    ++AdvanceSequence;
    KeyboardActions = {};
}

void AArena::InvalidateMatch()
{
    Presenter.Clear();
    ClearFrame();
    Accumulator = 0.0;
    Controllers = {};
    Simulation = rloop::CoreArena{};
    CurrentSnapshot = {};
    PreviousSnapshot = {};
    bHasSnapshot = false;
    ++MatchGeneration;
    DebugPresentation.Reset();
}

bool AArena::FailStart(const FString& Error)
{
    InvalidateMatch();
    LastError = Error;
    MatchState = EArenaMatchState::Error;
    UE_LOG(LogTemp, Error, TEXT("Match start failed: %s"), *LastError);
    return false;
}

void AArena::FailStep(rloop::StepStatus Status)
{
    Accumulator = 0.0;
    KeyboardActions = {};
    Controllers = {};
    PreviousSnapshot = CurrentSnapshot;
    MatchState = EArenaMatchState::Error;
    LastError = FString::Printf(TEXT("Core step failed at tick %llu: %s"),
        static_cast<unsigned long long>(CurrentSnapshot.tick), StepStatusName(Status));
    UE_LOG(LogTemp, Error, TEXT("%s"), *LastError);
    // Keep committed snapshots and earlier successful ticks from this advance.
}

void AArena::PauseMatch()
{
    if (MatchState != EArenaMatchState::Running) return;
    ClearFrame();
    Accumulator = 0.0;
    PreviousSnapshot = CurrentSnapshot;
    MatchState = EArenaMatchState::Paused;
    UpdateVisualPresentation();
}

void AArena::ResumeMatch()
{
    if (MatchState != EArenaMatchState::Paused) return;
    ClearFrame();
    Accumulator = 0.0;
    MatchState = EArenaMatchState::Running;
}

void AArena::StopMatch()
{
    InvalidateMatch();
    MatchState = EArenaMatchState::Stopped;
    LastError.Reset();
}

EArenaMatchResult AArena::GetMatchResult() const
{
    switch (CurrentSnapshot.result)
    {
        case rloop::MatchResult::Running: return EArenaMatchResult::Running;
        case rloop::MatchResult::Player0Win: return EArenaMatchResult::Player0Win;
        case rloop::MatchResult::Player1Win: return EArenaMatchResult::Player1Win;
        case rloop::MatchResult::Draw: return EArenaMatchResult::Draw;
        default: return EArenaMatchResult::NotStarted;
    }
}

double AArena::GetInterpolationAlpha() const
{
    return MatchState == EArenaMatchState::Running
        ? FMath::Clamp(Accumulator * MatchConfig.tickRateHz, 0.0, 1.0)
        : 1.0;
}

bool AArena::RequiresKeyboard() const
{
    return ControllerTypes[0] == ERloopControllerType::Keyboard ||
           ControllerTypes[1] == ERloopControllerType::Keyboard;
}

void AArena::AdvanceMatch(double DeltaTime, const rloop::ActionsV2& LocalActions)
{
    ClearFrame();
    if (MatchState != EArenaMatchState::Running) return;
    KeyboardActions = LocalActions;
    Accumulator += FMath::IsFinite(DeltaTime) ? FMath::Clamp(DeltaTime, 0.0, 0.25) : 0.0;
    const double Dt = 1.0 / MatchConfig.tickRateHz;
    while (Accumulator >= Dt)
    {
        auto Step = rloop::stepControllers(Simulation, *Controllers[0], *Controllers[1]);
        if (Step.status != rloop::StepStatus::Advanced)
        {
            FailStep(Step.status);
            break;
        }
        Accumulator -= Dt;
        PreviousSnapshot = std::move(CurrentSnapshot);
        CurrentSnapshot = std::move(Step.state);
        AdvancedTicks.push_back({CurrentSnapshot.tick, std::move(Step.events)});
        if (Simulation.isTerminal())
        {
            MatchState = EArenaMatchState::Finished;
            Accumulator = 0.0;
            KeyboardActions = {};
            Controllers = {};
            break;
        }
    }
    KeyboardActions = {};
    for (const auto& TickEvents : AdvancedTicks)
        for (const auto& Event : TickEvents.Events)
            DebugPresentation.Consume(Event);
}

void AArena::UpdateVisualPresentation()
{
    if (!bHasSnapshot || !Presenter.IsReady()) return;
    const double Alpha = bInterpolateVisuals ? GetInterpolationAlpha() : 1.0;
    Presenter.Update(PreviousSnapshot, CurrentSnapshot, Alpha);
}

void AArena::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    DebugPresentation.Update(DeltaTime);

    APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    const bool bRestart = PC && PC->IsInputKeyDown(EKeys::R);
    const bool bRestartRequested = bLocalPvP && bRestart && !bRestartHeld;
    bRestartHeld = bRestart;
    if (bRestartRequested)
    {
        // Do not advance the newly reset match using the old frame's delta/input.
        RestartMatch();
    }
    else if (bLocalPvP && (!RequiresKeyboard() || PC))
    {
        rloop::ActionsV2 Actions{};
        if (PC && MatchState == EArenaMatchState::Running)
        {
            for (std::size_t Index = 0; Index < Actions.size(); ++Index)
                if (ControllerTypes[Index] == ERloopControllerType::Keyboard)
                    Actions[Index] = ARobot::ReadLocalAction(*PC, Index);
        }
        AdvanceMatch(DeltaTime, Actions);
    }
    else if (bLocalPvP)
    {
        // Missing required keyboard source: discard time rather than catch up.
        ClearFrame();
        Accumulator = 0.0;
        PreviousSnapshot = CurrentSnapshot;
    }
    else
    {
        // No auto-advance. A caller may drive AdvanceMatch explicitly.
    }

    UpdateVisualPresentation();
    if (bHasSnapshot && bDrawDebugArena)
        DebugPresentation.Draw(GetWorld(), CurrentSnapshot, MatchConfig, ControllerTypes, DebugShapeHeightCm);
}
