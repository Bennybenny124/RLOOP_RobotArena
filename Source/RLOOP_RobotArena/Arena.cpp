#include "Arena.h"
#include "ArenaMenuWidgets.h"
#include "RloopOrtController.h"
#include "Engine/World.h"
#include "Misc/Guid.h"
#include "Templates/UnrealTemplate.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Robot.h"
#include "CoreCombat.h"
#include "CoreReplayHash.h"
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

// Replay reads only the recorded action for the current pre-step tick.
class FReplayRobotController final : public rloop::Controller
{
public:
    explicit FReplayRobotController(std::shared_ptr<const rloop::ReplayV1> InReplay) : Replay(std::move(InReplay)) {}
    rloop::ActionV2 action(const rloop::WorldStateV3& State, std::size_t Player) override
    {
        if (!Replay || Player >= 2 || State.tick >= Replay->ticks.size()) return {-1};
        return Replay->ticks[static_cast<std::size_t>(State.tick)].actions[Player];
    }
private:
    std::shared_ptr<const rloop::ReplayV1> Replay;
};

const char* OriginalControllerKind(ERloopControllerType Type)
{
    switch (Type)
    {
        case ERloopControllerType::Keyboard: return "human";
        case ERloopControllerType::AI: return "ai";
        case ERloopControllerType::TankTeacher:
        case ERloopControllerType::ScoutTeacher:
        case ERloopControllerType::RangedTeacher: return "teacher";
        default: return "";
    }
}

FVector ToPresentationVector(const rloop::Vec2& Value)
{
    return FVector(Value.x, Value.y, 0.0);
}

double ToPresentationHP(rloop::Hp Value)
{
    return static_cast<double>(Value) / static_cast<double>(rloop::hpScale);
}

ERloopRobotType ToPresentationRole(rloop::RobotType Role)
{
    switch (Role)
    {
        case rloop::RobotType::Scout: return ERloopRobotType::Scout;
        case rloop::RobotType::Ranged: return ERloopRobotType::Ranged;
        case rloop::RobotType::Tank: return ERloopRobotType::Tank;
    }
    return ERloopRobotType::Tank;
}

EArenaAttackResult ToPresentationAttackResult(rloop::AttackResult Result)
{
    switch (Result)
    {
        case rloop::AttackResult::OnCooldown: return EArenaAttackResult::OnCooldown;
        case rloop::AttackResult::OutOfRange: return EArenaAttackResult::OutOfRange;
        case rloop::AttackResult::Blocked: return EArenaAttackResult::Blocked;
        case rloop::AttackResult::Reduced: return EArenaAttackResult::Reduced;
        case rloop::AttackResult::Hit: return EArenaAttackResult::Hit;
        case rloop::AttackResult::None: return EArenaAttackResult::None;
    }
    return EArenaAttackResult::None;
}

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
    DebugCamera->SetProjectionMode(ECameraProjectionMode::Perspective);
}

void AArena::BeginPlay()
{
    Super::BeginPlay();
    EnsureFixedPawn();
    if (bEnableGameMenus)
        OpenMainMenu();
    else
        StartMatch();
}

void AArena::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    bCameraShuttingDown=true;
    CloseSandboxSession(false);
    ClearSetupPreview();
    ClearProductionCamera();
    if (MatchControls) MatchControls->RemoveFromParent();
    MatchControls = nullptr;
    if (PauseMenu) PauseMenu->RemoveFromParent();
    PauseMenu = nullptr;
    if (MainMenu) MainMenu->RemoveFromParent();
    if (MatchSetupMenu) MatchSetupMenu->RemoveFromParent();
    if (MatchResultMenu) MatchResultMenu->RemoveFromParent();
    if (ReplayMenu) ReplayMenu->RemoveFromParent();
    if (MapMenu) MapMenu->RemoveFromParent();
    MapMenu = nullptr;
    ReplayMenu = nullptr;
    MainMenu = nullptr;
    MatchSetupMenu = nullptr;
    MatchResultMenu = nullptr;
    bMenusInitialized = false;
    StopMatch();
    Super::EndPlay(EndPlayReason);
}

bool AArena::StartMatch()
{
    return StartMatchWithConfig(MapConfig, RobotAbilities);
}

bool AArena::StartMatchWithConfig(const FArenaMapConfig& Map, const FRobotAbilitySet& Abilities)
{
    if (bSandboxActive || bMutatingMatch) return false;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    rloop::ArenaConfig Config;
    FString Error;
    if (!Abilities.ToCore(Config.robotTypes, Error))
        return FailStart(FString(TEXT("Robot abilities: ")) + Error);
    if (!Map.ToCore(Config.map, Error))
        return FailStart(FString(TEXT("Arena map: ")) + Error);
    return ResetMatch(Config, {Map.Player0.ControllerType, Map.Player1.ControllerType}, false,
                      {Map.Player0.ModelId, Map.Player1.ModelId});
}

bool AArena::StartConfiguredMatch(const FArenaMatchSetup& Setup)
{
    if (bSandboxActive || bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused)
        return false;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    FArenaMapConfig ResolvedMap;
    FString Error;
    FArenaMapEntry Definition;
    if (!MapRepository.Find(Setup.MapId, Definition, Error))
    {
        LastError = Error;
        return false;
    }
    if (!Setup.Resolve(Definition.Config, ResolvedMap, Error))
    {
        LastError = Error;
        return false;
    }
    rloop::ArenaConfig Config;
    if (!RobotAbilities.ToCore(Config.robotTypes, Error))
        return FailStart(FString(TEXT("Robot abilities: ")) + Error);
    if (!ResolvedMap.ToCore(Config.map, Error))
        return FailStart(FString(TEXT("Arena map: ")) + Error);
    rloop::MapConfig Original;
    if (Setup.bRecordMatch && !Definition.Config.ToCore(Original, Error))
        return FailStart(FString(TEXT("Replay base map: ")) + Error);
    return ResetMatch(Config, {ResolvedMap.Player0.ControllerType,
                              ResolvedMap.Player1.ControllerType}, true,
                      {ResolvedMap.Player0.ModelId, ResolvedMap.Player1.ModelId},
                      Setup.bRecordMatch, Setup.bRecordMatch ? &Original : nullptr, Definition.Id);
}

bool AArena::RestartMatch()
{
    if (bSandboxActive || bMutatingMatch) return false;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    if (!bHasCapturedConfig)
        return FailStart(TEXT("No successfully captured match configuration"));
    // Copies avoid aliasing member data while the previous match is invalidated.
    const auto Config = MatchConfig;
    const auto Types = ControllerTypes;
    const auto ModelIds = CapturedModelIds;
    const auto Original = CapturedOriginalMap;
    const auto MapId = CapturedReplayMapId;
    return ResetMatch(Config, Types, bCapturedUsesCountdown, ModelIds, bCapturedRecord,
                      bCapturedRecord ? &Original : nullptr, MapId, CapturedReplay);
}

bool AArena::ResetMatch(const rloop::ArenaConfig& Config,
                        const std::array<ERloopControllerType, 2>& Types, bool bUseCountdown,
                        const std::array<FString, 2>& ModelIds, bool bRecord,
                        const rloop::MapConfig* OriginalMap, const FString& MapId,
                        std::shared_ptr<const rloop::ReplayV1> Playback)
{
    rloop::CoreArena Candidate;
    // A new seed for each start/restart; headless callers supply their own seed.
    const FGuid MatchGuid = FGuid::NewGuid();
    const std::uint64_t Seed = Playback ? Playback->header.seed : (Config.map.randomBoxCount > 0
        ? (static_cast<std::uint64_t>(MatchGuid.A) << 32) | MatchGuid.B : 0);
    if (Candidate.reset(Seed, Config) != rloop::ResetStatus::Ready)
        return FailStart(FString(TEXT("Arena config: ")) + UTF8_TO_TCHAR(Candidate.lastError().c_str()));

    if (Playback)
    {
        std::string Error;
        if (!rloop::verifyReplayInitial(Playback->header, Candidate.state(), Error))
            return FailStart(UTF8_TO_TCHAR(Error.c_str()));
    }

    // Load selected AI models before capturing the new configuration. A failed
    // load leaves the previous successfully captured restart config intact.
    std::array<std::unique_ptr<rloop::Controller>, 2> AIControllers;
    std::array<FString, 2> ConcreteIds;
    for (std::size_t Index = 0; Index < Types.size(); ++Index)
    {
        if (Types[Index] != ERloopControllerType::AI) continue;
        FRloopModelRelease Release;
        FString Error;
        const auto Own = ToPresentationRole(Config.map.robots[Index].type);
        const auto Opponent = ToPresentationRole(Config.map.robots[1 - Index].type);
        if (!RloopModelCatalog::Resolve(Own, Opponent, ModelIds[Index], Release, Error))
            return FailStart(Error);
        AIControllers[Index] = CreateRloopOrtController(Release, Config, Error);
        if (!AIControllers[Index]) return FailStart(Error);
        ConcreteIds[Index] = Release.Id;
    }

    rloop::ReplayRecorder CandidateRecorder;
    if (bRecord && !Playback)
    {
        if (!OriginalMap) return FailStart(TEXT("Missing original replay map"));
        std::array<rloop::ReplayControllerV1, 2> Metadata;
        for (std::size_t Index = 0; Index < Types.size(); ++Index)
            Metadata[Index] = {OriginalControllerKind(Types[Index]), TCHAR_TO_UTF8(*ConcreteIds[Index]), ""};
        std::string Error;
        if (!CandidateRecorder.begin(TCHAR_TO_UTF8(*MapId), *OriginalMap, Config, Metadata, Candidate.state(), Error))
            return FailStart(FString(TEXT("Replay recording: ")) + UTF8_TO_TCHAR(Error.c_str()));
    }

    ClearSetupPreview(); // remove preview actors before spawning committed visuals
    const bool bFirstValidMatch = !bHasSnapshot;
    const auto PreviousState = MatchState;
    const bool bHadScene = Presenter.IsReady();
    const int64 OldGeneration = GetMatchGenerationId();
    InvalidateMatch();
    Simulation = std::move(Candidate);
    MatchConfig = Config;
    ControllerTypes = Types;
    CapturedModelIds = MoveTemp(ConcreteIds);
    bHasCapturedConfig = true;
    bCapturedUsesCountdown = bUseCountdown;
    CapturedReplay = std::move(Playback);
    bCapturedRecord = bRecord && !CapturedReplay;
    CapturedOriginalMap = OriginalMap ? *OriginalMap : rloop::MapConfig{};
    CapturedReplayMapId = MapId;
    Recorder = std::move(CandidateRecorder);
    ReplaySaveMessage.Reset();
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
            case ERloopControllerType::AI:
                Controllers[Index] = MoveTemp(AIControllers[Index]);
                break;
            case ERloopControllerType::Replay:
                Controllers[Index] = std::make_unique<FReplayRobotController>(CapturedReplay);
                break;
            case ERloopControllerType::Keyboard:
                Controllers[Index] = std::make_unique<FBufferedRobotController>(KeyboardActions[Index]);
                break;
        }
    }
    CurrentSnapshot = Simulation.state();
    PreviousSnapshot = CurrentSnapshot;
    bHasSnapshot = true;
    CountdownRemaining = bUseCountdown ? 3.0 : 0.0;
    MatchState = bUseCountdown ? EArenaMatchState::Countdown : EArenaMatchState::Running;
    LastError.Reset();
    if (bEnableVisualPresentation && !Presenter.Build(*this, VisualTheme, CurrentSnapshot))
        UE_LOG(LogTemp, Warning, TEXT("Arena visual scene initialization failed: %s"), *Presenter.GetLastError());
    if (bUseCountdown && bEnableGameMenus) UpdateProductionCamera(0.0f);
    else if (bUseDebugCamera && bFirstValidMatch)
    {
        DebugCamera->SetProjectionMode(ECameraProjectionMode::Perspective);
        FArenaDebugPresentation::ActivateCamera(*this);
    }
    NotifyLifecycle(PreviousState, bHadScene, OldGeneration, Presenter.IsReady());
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
    Recorder.cancel();
    ClearProductionCamera();
    Presenter.Clear();
    CountdownRemaining = 0.0;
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
    const auto PreviousState = MatchState;
    const bool bHadScene = Presenter.IsReady();
    const int64 OldGeneration = GetMatchGenerationId();
    InvalidateMatch();
    LastError = Error;
    MatchState = EArenaMatchState::Error;
    UE_LOG(LogTemp, Error, TEXT("Match start failed: %s"), *LastError);
    NotifyLifecycle(PreviousState, bHadScene, OldGeneration, false);
    return false;
}

void AArena::FailStep(rloop::StepStatus Status)
{
    Recorder.cancel();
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

bool AArena::ListMaps(TArray<FArenaMapEntry>& Out, FString& Error) const
{
    return MapRepository.List(Out, Error);
}

bool AArena::CheckMapRemovalGuard(const FString& MapId, FString& Error) const
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused ||
        (bHasSnapshot && CapturedReplayMapId.Equals(MapId, ESearchCase::CaseSensitive)))
    {
        Error = TEXT("Cannot delete a map used by an active match");
        return false;
    }
    Error.Reset();
    return true;
}

bool AArena::CanDeleteMap(const FString& MapId, FString& Error) const
{
    return CheckMapRemovalGuard(MapId, Error) &&
        MapRepository.CanDelete(MapId, Error, ReplayDirectoryOverride);
}

bool AArena::DeleteMap(const FString& MapId, FString& Error)
{
    if (!CheckMapRemovalGuard(MapId, Error) ||
        !MapRepository.Delete(MapId, Error, ReplayDirectoryOverride)) return false;
    if (CapturedReplayMapId.Equals(MapId, ESearchCase::CaseSensitive))
    {
        bHasCapturedConfig = false;
        CapturedReplay.reset();
    }
    return true;
}

bool AArena::CreateMap(const FString& Name, const FArenaMapConfig& Draft, FString& OutId, FString& Error)
{
    OutId.Reset();
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused)
    {
        Error = TEXT("Cannot create a map during a match");
        return false;
    }
    if (!MapRepository.Create(Name, Draft, OutId, Error)) return false;
    if (IsValid(MapMenu) && MapMenu->IsInViewport() &&
        MapMenu->GetVisibility() == ESlateVisibility::Visible)
        MapMenu->Refresh();
    return true;
}

void AArena::ListReplays(TArray<FArenaReplayEntry>& Out, FString* ScanError) const
{
    TArray<FArenaMapEntry> Maps;
    FString CatalogError, ReplayError;
    MapRepository.List(Maps, CatalogError);
    ArenaReplayRepository::List(Maps, CatalogError, Out, ReplayError, ReplayDirectoryOverride);
    if (ScanError)
        *ScanError = CatalogError.IsEmpty() ? ReplayError
            : ReplayError.IsEmpty() ? CatalogError : CatalogError + TEXT("\n") + ReplayError;
}

bool AArena::DeleteReplay(const FString& Filename, FString& Error)
{
    if (bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused)
    {
        Error = TEXT("Cannot delete a replay during a match"); return false;
    }
    return ArenaReplayRepository::Delete(Filename, Error, ReplayDirectoryOverride);
}

bool AArena::StartReplay(const FString& Filename)
{
    if (bSandboxActive || bMutatingMatch || MatchState == EArenaMatchState::Running ||
        MatchState == EArenaMatchState::Countdown || MatchState == EArenaMatchState::Paused) return false;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    TArray<FArenaMapEntry> Maps;
    if (!MapRepository.List(Maps, LastError)) return false;
    auto Playback = std::make_shared<rloop::ReplayV1>();
    rloop::ArenaConfig Config;
    if (!ArenaReplayRepository::Load(Filename, Maps, *Playback, Config, LastError, ReplayDirectoryOverride))
        return false;
    const FString MapId = UTF8_TO_TCHAR(Playback->header.map.id.c_str());
    return ResetMatch(Config, {ERloopControllerType::Replay, ERloopControllerType::Replay},
                      true, {}, false, nullptr, MapId, Playback);
}

void AArena::FinishRecording()
{
    rloop::ReplayV1 Replay;
    if (!Recorder.takeCompleted(Replay)) return;
    FString Filename, Error;
    FArenaMapEntry Definition;
    bool bMapStillValid = MapRepository.Find(CapturedReplayMapId, Definition, Error);
    if (bMapStillValid && !Definition.ContentHash.Equals(
        UTF8_TO_TCHAR(Replay.header.map.sha256.c_str()), ESearchCase::CaseSensitive))
    {
        Error = TEXT("Original map content changed during the match");
        bMapStillValid = false;
    }
    if (bMapStillValid && ArenaReplayRepository::Save(Replay, CapturedReplayMapId,
        CapturedOriginalMap, Filename, Error, ReplayDirectoryOverride))
    {
        ReplaySaveMessage = FString(TEXT("Replay saved: ")) + Filename;
        UE_LOG(LogTemp, Display, TEXT("%s"), *ReplaySaveMessage);
    }
    else
    {
        ReplaySaveMessage = FString(TEXT("Replay save failed: ")) + Error;
        UE_LOG(LogTemp, Error, TEXT("%s"), *ReplaySaveMessage);
    }
}

void AArena::FailReplayStep(const FString& Error)
{
    FailStep(rloop::StepStatus::InvalidAction);
    LastError = FString(TEXT("Replay verification failed: ")) + Error;
    UE_LOG(LogTemp, Error, TEXT("%s"), *LastError);
}

void AArena::PauseMatch()
{
    if (bMutatingMatch || MatchState != EArenaMatchState::Running) return;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    const auto PreviousState = MatchState;
    ClearFrame();
    Accumulator = 0.0;
    PreviousSnapshot = CurrentSnapshot;
    MatchState = EArenaMatchState::Paused;
    UpdateProductionCamera(0.0f);
    UpdateVisualPresentation();
    NotifyStateChanged(PreviousState);
}

void AArena::ResumeMatch()
{
    if (bMutatingMatch || MatchState != EArenaMatchState::Paused) return;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    const auto PreviousState = MatchState;
    ClearFrame();
    Accumulator = 0.0;
    if (IsProductionMatch() && HasHumanParticipant())
    {
        CountdownRemaining = 3.0;
        MatchState = EArenaMatchState::Countdown;
        bCameraNeedsReset = true;
        UpdateProductionCamera(0.0f);
    }
    else MatchState = EArenaMatchState::Running;
    UpdateProductionCamera(0.0f);
    NotifyStateChanged(PreviousState);
}

void AArena::StopMatch()
{
    if (bSandboxActive || bMutatingMatch) return;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    const auto PreviousState = MatchState;
    const bool bHadScene = Presenter.IsReady();
    const int64 OldGeneration = GetMatchGenerationId();
    InvalidateMatch();
    MatchState = EArenaMatchState::Stopped;
    LastError.Reset();
    NotifyLifecycle(PreviousState, bHadScene, OldGeneration, false);
}

bool AArena::TryGetRobotPresentationState(int32 Slot, FRobotPresentationState& OutState) const
{
    OutState = {};
    if (!bHasSnapshot || Slot < 0 || Slot >= static_cast<int32>(CurrentSnapshot.robots.size()))
        return false;

    const auto& Robot = CurrentSnapshot.robots[Slot];
    OutState.RobotType = ToPresentationRole(Robot.type);
    OutState.Position = ToPresentationVector(Robot.position);
    OutState.Velocity = ToPresentationVector(Robot.velocity);
    OutState.CurrentHP = ToPresentationHP(Robot.hp);
    OutState.MaxHP = ToPresentationHP(Robot.maxHp);
    OutState.CooldownRemainingSeconds = CurrentSnapshot.tickRateHz
        ? static_cast<double>(Robot.cooldownTicks) / CurrentSnapshot.tickRateHz : 0.0;
    OutState.bIsAlive = Robot.hp > 0;
    return true;
}

double AArena::GetSimulationTimeSeconds() const
{
    return bHasSnapshot && CurrentSnapshot.tickRateHz
        ? static_cast<double>(CurrentSnapshot.tick) / CurrentSnapshot.tickRateHz : 0.0;
}

double AArena::GetRemainingTimeSeconds() const
{
    if (!bHasSnapshot || !CurrentSnapshot.tickRateHz) return 0.0;
    const auto Remaining = CurrentSnapshot.tick < CurrentSnapshot.maxTicks
        ? CurrentSnapshot.maxTicks - CurrentSnapshot.tick : 0;
    return static_cast<double>(Remaining) / CurrentSnapshot.tickRateHz;
}

int64 AArena::GetMatchGenerationId() const
{
    return static_cast<int64>(MatchGeneration);
}

void AArena::NotifyLifecycle(EArenaMatchState PreviousState, bool bHadScene,
                             int64 OldGeneration, bool bSceneCreated)
{
    // A reset commits both removal and replacement before publishing either event.
    if (bHadScene)
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (TestPresentationObserver) TestPresentationObserver(FName(TEXT("OnVisualSceneCleared")), OldGeneration, {});
#endif
        OnVisualSceneCleared(OldGeneration);
    }
    if (bSceneCreated)
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (TestPresentationObserver) TestPresentationObserver(FName(TEXT("OnVisualSceneReady")), GetMatchGenerationId(), {});
#endif
        OnVisualSceneReady(GetMatchGenerationId());
    }
    NotifyStateChanged(PreviousState);
}

void AArena::NotifyStateChanged(EArenaMatchState PreviousState)
{
    if (PreviousState == MatchState) return;
    // Let Blueprint finish its HUD cleanup before attaching the result menu.
    // A BP callback may remove widgets from the viewport on terminal transitions.
    const bool bTerminalMenu = MatchState == EArenaMatchState::Finished ||
        MatchState == EArenaMatchState::Error;
    if (!bTerminalMenu) SyncMenuForMatchState();
#if WITH_DEV_AUTOMATION_TESTS
    if (TestPresentationObserver) TestPresentationObserver(FName(TEXT("OnMatchStateChanged")), GetMatchGenerationId(), {});
#endif
    OnMatchStateChanged(PreviousState, MatchState, GetMatchGenerationId());
    if (bTerminalMenu) SyncMenuForMatchState();
}

void AArena::AppendCombatEvents(const FArenaTickEvents& TickEvents, TArray<FArenaCombatEvent>& Events)
{
    // CurrentSnapshot is this tick's committed post-movement state, not the
    // final snapshot of a multi-tick advance. Never modify the raw Core events.
    for (const auto& Event : TickEvents.Events)
    {
        if (Event.kind != rloop::EventKind::Attack && Event.kind != rloop::EventKind::Healed)
            continue;
        if (Event.player >= CurrentSnapshot.robots.size()) continue;

        auto VisualEvent = Event;
        if (Event.kind == rloop::EventKind::Attack &&
            Event.resultCode == rloop::AttackResult::OutOfRange)
        {
            // Presentation-only precedence: show the nearest fixed cover on
            // the full shooter-to-target segment, even beyond attack range.
            // Reuse Core LOS geometry; do not change damage or RL event codes.
            const auto& Target = CurrentSnapshot.robots[1 - Event.player].position;
            const auto Los = rloop::computeLineOfSight(Event.from, Target, CurrentSnapshot.obstacles);
            if (Los.blockedByFixed)
            {
                VisualEvent.resultCode = rloop::AttackResult::Blocked;
                VisualEvent.to = {
                    Event.from.x + (Target.x - Event.from.x) * Los.fixedEntry,
                    Event.from.y + (Target.y - Event.from.y) * Los.fixedEntry
                };
            }
        }

        DebugPresentation.Consume(VisualEvent);
        FArenaCombatEvent& Out = Events.AddDefaulted_GetRef();
        Out.Tick = static_cast<int64>(TickEvents.Tick);
        Out.PlayerSlot = static_cast<int32>(VisualEvent.player);
        Out.From = ToPresentationVector(VisualEvent.from);
        Out.To = ToPresentationVector(VisualEvent.to);
        if (VisualEvent.kind == rloop::EventKind::Attack)
        {
            Out.Type = EArenaCombatEventType::Attack;
            Out.TargetSlot = 1 - Out.PlayerSlot;
            Out.AttackResult = ToPresentationAttackResult(VisualEvent.resultCode);
            Out.ActualDamage = ToPresentationHP(VisualEvent.actualDamage);
        }
        else
        {
            Out.Type = EArenaCombatEventType::Healed;
            Out.TargetSlot = Out.PlayerSlot;
            Out.HealedHP = ToPresentationHP(VisualEvent.healed);
        }
    }
}

void AArena::NotifyCombatEvents(const TArray<FArenaCombatEvent>& Events)
{
    if (Events.IsEmpty()) return;
#if WITH_DEV_AUTOMATION_TESTS
    if (TestPresentationObserver) TestPresentationObserver(FName(TEXT("OnCombatEventsCommitted")), GetMatchGenerationId(), Events);
#endif
    OnCombatEventsCommitted(GetMatchGenerationId(), Events);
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
    if (bSandboxActive || bMutatingMatch) return;
    TGuardValue<bool> Mutation(bMutatingMatch, true);
    const auto PreviousState = MatchState;
    ClearFrame();
    if (MatchState == EArenaMatchState::Countdown)
    {
        // Countdown is wall-clock presentation time, never Core time. Discard
        // the entire transition frame so GO cannot submit stale input/catch up.
        const double Elapsed = FMath::IsFinite(DeltaTime) ? FMath::Max(0.0, DeltaTime) : 0.0;
        CountdownRemaining = FMath::Max(0.0, CountdownRemaining - Elapsed);
        if (CountdownRemaining <= UE_DOUBLE_SMALL_NUMBER)
        {
            CountdownRemaining = 0.0;
            Accumulator = 0.0;
            MatchState = EArenaMatchState::Running;
            NotifyStateChanged(PreviousState);
        }
        return;
    }
    if (MatchState != EArenaMatchState::Running) return;
    KeyboardActions = LocalActions;
    Accumulator += FMath::IsFinite(DeltaTime) ? FMath::Clamp(DeltaTime, 0.0, 0.25) : 0.0;
    const double Dt = 1.0 / MatchConfig.tickRateHz;
    TArray<FArenaCombatEvent> CombatEvents;
    while (Accumulator >= Dt)
    {
        const auto Before = Simulation.state();
        if (CapturedReplay && Before.tick >= CapturedReplay->ticks.size())
        {
            FailReplayStep(TEXT("Missing recorded tick"));
            break;
        }
        const rloop::ActionsV2 Pair{{Controllers[0]->action(Before, 0), Controllers[1]->action(Before, 1)}};
        auto Step = Simulation.step(Pair);
        if (Step.status != rloop::StepStatus::Advanced)
        {
            FailStep(Step.status);
            break;
        }
        if (CapturedReplay)
        {
            std::string Error;
            if (!rloop::verifyReplayStep(CapturedReplay->header,
                CapturedReplay->ticks[static_cast<std::size_t>(Before.tick)], Step, Error))
            {
                FailReplayStep(UTF8_TO_TCHAR(Error.c_str()));
                break;
            }
        }
        if (Recorder.active())
        {
            std::string Error;
            if (!Recorder.append(Pair, Step, Error))
            {
                ReplaySaveMessage = FString(TEXT("Replay recording failed: ")) + UTF8_TO_TCHAR(Error.c_str());
                UE_LOG(LogTemp, Error, TEXT("%s"), *ReplaySaveMessage);
            }
        }
        Accumulator -= Dt;
        PreviousSnapshot = std::move(CurrentSnapshot);
        CurrentSnapshot = std::move(Step.state);
        AdvancedTicks.push_back({CurrentSnapshot.tick, std::move(Step.events)});
        AppendCombatEvents(AdvancedTicks.back(), CombatEvents);
        if (Simulation.isTerminal())
        {
            if (CapturedReplay)
            {
                UE_LOG(LogTemp, Display, TEXT("Replay verification PASS at tick %llu"), static_cast<unsigned long long>(CurrentSnapshot.tick));
            }
            else
            {
                FinishRecording();
            }
            MatchState = EArenaMatchState::Finished;
            Accumulator = 0.0;
            KeyboardActions = {};
            Controllers = {};
            break;
        }
    }
    KeyboardActions = {};
    NotifyCombatEvents(CombatEvents);
    NotifyStateChanged(PreviousState);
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
    if (bSandboxActive)
    {
        UpdateSandboxCamera();
        return; // no live-match input, restart, controller or simulation ticks
    }
    DebugPresentation.Update(DeltaTime);

    APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    const bool bRestart = PC && PC->IsInputKeyDown(EKeys::R);
    const bool bPause = PC && PC->IsInputKeyDown(EKeys::P);
    const bool bPausePressed = bPause && !bPauseKeyHeld;
    bPauseKeyHeld = bPause;
    if (bEnableGameMenus && IsProductionMatch() && bPausePressed)
    {
        if (MatchState == EArenaMatchState::Running) { PauseMatch(); return; }
        if (MatchState == EArenaMatchState::Paused) { ResumeMatch(); return; }
    }
    UpdateProductionCamera(DeltaTime);
    SyncMatchControls();
    if (bEnableGameMenus && !bMenusInitialized && PC && MatchState == EArenaMatchState::Idle)
        OpenMainMenu();

    const bool bCanRestart = !bEnableGameMenus || MatchState == EArenaMatchState::Finished ||
        (MatchState == EArenaMatchState::Running && !IsProductionMatch());
    const bool bRestartRequested = bLocalPvP && bCanRestart && bRestart && !bRestartHeld;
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
    // Recover if a BP HUD removes the result menu after the terminal callback.
    // Do not re-run Core or change the committed result.
    if (bEnableGameMenus && MatchState == EArenaMatchState::Finished &&
        PC && PC->IsLocalController() &&
        (!IsValid(MatchResultMenu) || !MatchResultMenu->IsInViewport() ||
         MatchResultMenu->GetVisibility() != ESlateVisibility::Visible))
        ShowResultMenu();
    if (bHasSnapshot && bDrawDebugArena)
        DebugPresentation.Draw(GetWorld(), CurrentSnapshot, MatchConfig, ControllerTypes, DebugShapeHeightCm);
}
