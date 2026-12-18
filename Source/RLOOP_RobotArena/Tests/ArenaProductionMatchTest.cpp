#if WITH_DEV_AUTOMATION_TESTS
#include "../Arena.h"
#include "../ArenaMatchSetup.h"
#include "../ArenaMatchCamera.h"
#include "../RloopArenaGameMode.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/DefaultPawn.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProductionSetupTest, "RLOOP.Arena.ProductionMatchSetup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaProductionSetupTest::RunTest(const FString&)
{
    const FArenaMapConfig Base;
    FArenaMapConfig Resolved;
    FString Error;
    FArenaMatchSetup Setup;
    for (auto Mode : {ERloopMatchMode::PvP, ERloopMatchMode::PvC, ERloopMatchMode::CvC})
    {
        Setup.Mode = Mode;
        TestTrue(TEXT("Valid setup"), Setup.Resolve(Base, Resolved, Error));
        TestTrue(TEXT("P0 role retained"), Resolved.Player0.RobotType == ERloopRobotType::Tank);
        TestTrue(TEXT("P1 role retained"), Resolved.Player1.RobotType == ERloopRobotType::Ranged);
        TestTrue(TEXT("P0 mode controller"), Resolved.Player0.ControllerType ==
            (Mode == ERloopMatchMode::CvC ? ERloopControllerType::TankTeacher : ERloopControllerType::Keyboard));
        TestTrue(TEXT("P1 mode controller"), Resolved.Player1.ControllerType ==
            (Mode == ERloopMatchMode::PvP ? ERloopControllerType::Keyboard : ERloopControllerType::RangedTeacher));
        TestTrue(TEXT("Spawn positions retained"), Resolved.Player0.Position == Base.Player0.Position &&
            Resolved.Player1.Position == Base.Player1.Position);
        TestEqual(TEXT("Random box count retained"), Resolved.RandomBoxCount, Base.RandomBoxCount);
        TestEqual(TEXT("Obstacles retained"), Resolved.Obstacles.Num(), Base.Obstacles.Num());
    }
    Setup.Mode = ERloopMatchMode::PvC;
    Setup.Player0Role = ERloopRobotType::Ranged;
    Setup.Player1Role = ERloopRobotType::Scout;
    TestTrue(TEXT("PvC always P0 Human"), Setup.Resolve(Base, Resolved, Error));
    TestTrue(TEXT("P0 keyboard regardless of role"), Resolved.Player0.ControllerType == ERloopControllerType::Keyboard);
    TestTrue(TEXT("P1 teacher by role"), Resolved.Player1.ControllerType == ERloopControllerType::ScoutTeacher);
    Setup.Player1Role = Setup.Player0Role;
    TestFalse(TEXT("Mirror roles rejected"), Setup.Resolve(Base, Resolved, Error));
    Setup.Player1Role = ERloopRobotType::Scout;
    Setup.Mode = static_cast<ERloopMatchMode>(255);
    TestFalse(TEXT("Invalid mode rejected"), Setup.Validate(Error));
    Setup.Mode = ERloopMatchMode::CvC;
    Setup.Player0Role = static_cast<ERloopRobotType>(255);
    TestFalse(TEXT("Invalid role rejected"), Setup.Validate(Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaProductionCountdownTest, "RLOOP.Arena.ProductionCountdown",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaProductionCountdownTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;
    AArena* Arena = World->SpawnActor<AArena>();
    if (!TestNotNull(TEXT("Arena"), Arena))
    {
        World->DestroyWorld(false);
        return false;
    }

    FArenaMatchSetup Setup;
    Setup.bRecordMatch = false; // this suite does not exercise file publication
    const rloop::ActionsV2 Idle{};
    if (!TestTrue(TEXT("Production start"), Arena->StartConfiguredMatch(Setup)))
    {
        World->DestroyWorld(false);
        return false;
    }
    TestTrue(TEXT("Countdown state"), Arena->GetMatchState() == EArenaMatchState::Countdown);
    TestFalse(TEXT("PvP countdown camera locked"), Arena->CanNavigateMatchCamera());
    TestEqual(TEXT("Three seconds"), Arena->GetCountdownRemainingSeconds(), 3.0);
    TestFalse(TEXT("Duplicate start rejected"), Arena->StartConfiguredMatch(Setup));
    const double MatchTime = Arena->GetRemainingTimeSeconds();
    const auto Seed = Arena->GetCurrentSnapshot().seed;
    const auto HP = Arena->GetCurrentSnapshot().robots[0].hp;
    rloop::ActionsV2 InvalidInput{};
    InvalidInput[0].value = -1; // must not reach Core during countdown or GO frame.
    Arena->AdvanceMatch(2.5, InvalidInput);
    TestEqual(TEXT("Half a second left"), Arena->GetCountdownRemainingSeconds(), 0.5);
    TestEqual(TEXT("Tick zero"), Arena->GetCurrentSnapshot().tick, uint64(0));
    TestEqual(TEXT("Match clock unchanged"), Arena->GetRemainingTimeSeconds(), MatchTime);
    TestTrue(TEXT("HP unchanged"), Arena->GetCurrentSnapshot().robots[0].hp == HP);
    TestTrue(TEXT("No committed ticks"), Arena->GetAdvancedTicks().empty());
    Arena->AdvanceMatch(1.0, InvalidInput);
    TestTrue(TEXT("GO"), Arena->GetMatchState() == EArenaMatchState::Running);
    TestEqual(TEXT("GO frame does not advance"), Arena->GetCurrentSnapshot().tick, uint64(0));
    Arena->AdvanceMatch(0.02, Idle);
    TestEqual(TEXT("First tick"), Arena->GetCurrentSnapshot().tick, uint64(1));
    TestTrue(TEXT("Match clock decreases"), Arena->GetRemainingTimeSeconds() < MatchTime);
    TestFalse(TEXT("PvP running camera locked"), Arena->CanNavigateMatchCamera());
    TestTrue(TEXT("Production restart"), Arena->RestartMatch());
    TestTrue(TEXT("Restart countdown"), Arena->GetMatchState() == EArenaMatchState::Countdown);
    TestEqual(TEXT("Restart at tick zero"), Arena->GetCurrentSnapshot().tick, uint64(0));
    if (Arena->GetMatchConfig().map.randomBoxCount > 0)
        TestTrue(TEXT("Restart seed refreshed"), Arena->GetCurrentSnapshot().seed != Seed);
    Arena->AdvanceMatch(3.0, Idle);
    for (int32 Index = 0; Index < 300 && Arena->GetMatchState() == EArenaMatchState::Running; ++Index)
        Arena->AdvanceMatch(0.25, Idle);
    TestTrue(TEXT("Finished"), Arena->GetMatchState() == EArenaMatchState::Finished);
    TestTrue(TEXT("Final snapshot available for HUD"), Arena->HasValidSnapshot());
    Arena->ExitMatchToSetup();
    TestTrue(TEXT("Exit match stops session"), Arena->GetMatchState() == EArenaMatchState::Stopped);
    TestFalse(TEXT("Exit clears snapshot"), Arena->HasValidSnapshot());
    TestTrue(TEXT("Another match can start"), Arena->StartConfiguredMatch(Setup));
    Arena->StopMatch();
    for (const auto Mode : {ERloopMatchMode::PvC,ERloopMatchMode::CvC})
    {
        Setup.Mode=Mode;
        if (!TestTrue(TEXT("Computer match starts"),Arena->StartConfiguredMatch(Setup))) break;
        const bool bFree=Mode==ERloopMatchMode::CvC;
        TestEqual(TEXT("Countdown permission"),Arena->CanNavigateMatchCamera(),bFree);
        Arena->AdvanceMatch(3.0,Idle);
        TestEqual(TEXT("Running permission"),Arena->CanNavigateMatchCamera(),bFree);
        Arena->PauseMatch();
        TestTrue(TEXT("Paused permission"),Arena->CanNavigateMatchCamera());
        Arena->ResumeMatch();
        TestTrue(TEXT("Resume policy"),Arena->GetMatchState()==(bFree?EArenaMatchState::Running:EArenaMatchState::Countdown));
        TestEqual(TEXT("Resume camera permission"),Arena->CanNavigateMatchCamera(),bFree);
        Arena->StopMatch();
    }
    World->DestroyWorld(false);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMatchCameraFrameTest, "RLOOP.Arena.MatchCameraFrame",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaMatchCameraFrameTest::RunTest(const FString&)
{
    const auto* Mode=GetDefault<ARloopArenaGameMode>();
    TestTrue(TEXT("GameMode default is inert pawn"),Mode->DefaultPawnClass.Get()==APawn::StaticClass());
    TestFalse(TEXT("GameMode does not auto-spawn flying pawn"),Mode->DefaultPawnClass->IsChildOf(ADefaultPawn::StaticClass()));
    const FTransform Base(FRotator(-55,-90,0),FVector(0,1450,2070));
    const auto Default=ArenaMatchCamera::Calculate(Base,1300,1100,1.0);
    TestTrue(TEXT("Default uses authored transform"),Default.Equals(Base));
    const auto Larger=ArenaMatchCamera::Calculate(Base,1500,1300,1.0);
    TestTrue(TEXT("Larger map dollies back"),Larger.GetLocation().Size()>Base.GetLocation().Size());
    TestTrue(TEXT("Angle unchanged"),Larger.GetRotation().Equals(Base.GetRotation()));
    TestTrue(TEXT("Zero response locks position"),ArenaMatchCamera::Calculate(Base,900,700,0).Equals(Base));
    return true;
}
#endif
