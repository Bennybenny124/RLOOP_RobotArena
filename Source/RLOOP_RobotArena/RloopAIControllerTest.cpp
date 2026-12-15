#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "ArenaMatchSetup.h"
#include "RloopOrtController.h"
#include "CoreArena.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRloopLocalAIModelTest,
    "RLOOP.AI.LocalModels",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRloopLocalAIModelTest::RunTest(const FString& Parameters)
{
    // Requires the six published loose LFS ONNX + JSON pairs in a normal
    // Editor checkout and the pinned native SDK. No internet, Python, map or presenter is used.
    const ERloopRobotType Roles[] = {ERloopRobotType::Tank, ERloopRobotType::Ranged};
    FString Error;
    TArray<FRloopModelRelease> Entries;
    for (int32 Direction = 0; Direction < 2; ++Direction)
    {
        const auto Own = Roles[Direction], Opponent = Roles[1 - Direction];
        if (!TestTrue(TEXT("List compatible local releases"), RloopModelCatalog::List(Own, Opponent, Entries, Error)))
        {
            AddError(Error);
            return false;
        }
        if (!TestTrue(TEXT("At least the three published versions"), Entries.Num() >= 3)) return false;
        FRloopModelRelease Latest;
        if (!TestTrue(TEXT("Resolve latest"), RloopModelCatalog::Resolve(Own, Opponent, FString{}, Latest, Error))) return false;
        TestEqual(TEXT("Latest is numeric maximum"), Latest.Id, Entries[0].Id);
        for (int32 I = 1; I < Entries.Num(); ++I)
            TestTrue(TEXT("Descending numeric versions"), Entries[I - 1].Version > Entries[I].Version);

        rloop::ArenaConfig Config;
        Config.map.robots[0].type = static_cast<rloop::RobotType>(Own);
        Config.map.robots[1].type = static_cast<rloop::RobotType>(Opponent);
        Config.map.randomBoxCount = 0;
        rloop::CoreArena Arena;
        if (!TestTrue(TEXT("Core reset"), Arena.reset(0, Config) == rloop::ResetStatus::Ready)) return false;
        for (const auto& Release : Entries)
        {
            FRloopModelRelease Explicit;
            TestTrue(TEXT("Resolve explicit release"), RloopModelCatalog::Resolve(Own, Opponent, Release.Id, Explicit, Error));
            auto Controller = CreateRloopOrtController(Release, Config, Error);
            if (!Controller)
            {
                AddError(Error);
                continue;
            }
            // Initial actual Core observation, then held decisions. Initialization
            // already checks the loose ONNX model's zero-input reference.
            const auto First = Controller->action(Arena.state(), 0);
            TestTrue(Release.Id + TEXT(" returns valid action"), First.value >= 0 && First.value < 18);
            for (int32 Tick = 1; Tick < FMath::Min(Release.Repeat, 6); ++Tick)
                TestEqual(TEXT("Repeat holds action"), Controller->action(Arena.state(), 0).value, First.value);
        }
    }
    FRloopModelRelease Missing;
    TestFalse(TEXT("Unknown model rejected"), RloopModelCatalog::Resolve(Roles[0], Roles[1], TEXT("missing"), Missing, Error));

    // Exercise two independent native ORT controllers on the same actual pre-step
    // snapshots, with no render frames or keyboard dependency.
    FRloopModelRelease TankRelease, RangedRelease;
    if (!TestTrue(TEXT("Tank latest"), RloopModelCatalog::Resolve(Roles[0], Roles[1], FString{}, TankRelease, Error)) ||
        !TestTrue(TEXT("Ranged latest"), RloopModelCatalog::Resolve(Roles[1], Roles[0], FString{}, RangedRelease, Error))) return false;
    rloop::ArenaConfig DualConfig;
    DualConfig.map.robots[0].type = rloop::RobotType::Tank;
    DualConfig.map.robots[1].type = rloop::RobotType::Ranged;
    DualConfig.map.randomBoxCount = 0;
    rloop::CoreArena DualArena;
    if (!TestTrue(TEXT("Dual Core reset"), DualArena.reset(0, DualConfig) == rloop::ResetStatus::Ready)) return false;
    auto Tank = CreateRloopOrtController(TankRelease, DualConfig, Error);
    if (!Tank) { AddError(Error); return false; }
    auto Ranged = CreateRloopOrtController(RangedRelease, DualConfig, Error);
    if (!Ranged) { AddError(Error); return false; }
    for (int32 Tick = 0; Tick < 30 && !DualArena.isTerminal(); ++Tick)
        if (!TestTrue(TEXT("Dual model tick advanced"), rloop::stepControllers(DualArena, *Tank, *Ranged).status == rloop::StepStatus::Advanced))
            return false;

    // Regression: release both sessions at a terminal match, then create
    // fresh ones in the same process. Destroy one and keep using the other.
    Tank.reset();
    const auto SurvivingAction = Ranged->action(DualArena.state(), 1);
    TestTrue(TEXT("Other session remains valid after first release"), SurvivingAction.value >= 0 && SurvivingAction.value < 18);
    Ranged.reset();
    DualConfig.maxTicks = 12;
    for (int32 Match = 0; Match < 3; ++Match)
    {
        if (!TestTrue(TEXT("Lifecycle Core reset"), DualArena.reset(0, DualConfig) == rloop::ResetStatus::Ready)) return false;
        Tank = CreateRloopOrtController(TankRelease, DualConfig, Error);
        if (!Tank) { AddError(Error); return false; }
        Ranged = CreateRloopOrtController(RangedRelease, DualConfig, Error);
        if (!Ranged) { AddError(Error); return false; }
        for (int32 Tick = 0; Tick < 12 && !DualArena.isTerminal(); ++Tick)
            if (!TestTrue(TEXT("Lifecycle tick advanced"), rloop::stepControllers(DualArena, *Tank, *Ranged).status == rloop::StepStatus::Advanced))
                return false;
        if (!TestTrue(TEXT("Match reached terminal"), DualArena.isTerminal())) return false;
        Tank.reset();
        Ranged.reset();
    }

    FArenaMatchSetup Setup;
    Setup.Mode = ERloopMatchMode::CvC;
    Setup.Player0Computer = ERloopComputerSource::AI;
    Setup.Player1Computer = ERloopComputerSource::AI;
    FArenaMapConfig Map, Resolved;
    TestTrue(TEXT("AI vs AI setup resolves"), Setup.Resolve(Map, Resolved, Error));
    TestTrue(TEXT("Player 0 AI"), Resolved.Player0.ControllerType == ERloopControllerType::AI);
    TestTrue(TEXT("Player 1 AI"), Resolved.Player1.ControllerType == ERloopControllerType::AI);
    Setup.Mode = ERloopMatchMode::PvC;
    TestTrue(TEXT("Human vs AI setup resolves"), Setup.Resolve(Map, Resolved, Error));
    TestTrue(TEXT("PvC player 0 keyboard"), Resolved.Player0.ControllerType == ERloopControllerType::Keyboard);
    Setup.Mode = ERloopMatchMode::PvP;
    TestTrue(TEXT("Human vs Human ignores AI selection"), Setup.Resolve(Map, Resolved, Error));
    TestTrue(TEXT("PvP player 1 keyboard"), Resolved.Player1.ControllerType == ERloopControllerType::Keyboard);
    return true;
}
#endif
