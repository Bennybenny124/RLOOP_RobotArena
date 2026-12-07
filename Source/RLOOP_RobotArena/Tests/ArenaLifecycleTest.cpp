#if WITH_DEV_AUTOMATION_TESTS
#include "../Arena.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLifecycleTest, "RLOOP.Arena.MatchLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaLifecycleTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;
    AArena* Arena = World->SpawnActor<AArena>();
    if (!TestNotNull(TEXT("Arena"), Arena))
    {
        World->DestroyWorld(false);
        return false;
    }
    FArenaMapConfig Map;
    Map.Player0.ControllerType = ERloopControllerType::Keyboard;
    Map.Player1.ControllerType = ERloopControllerType::Keyboard;
    FRobotAbilitySet Abilities;
    const rloop::ActionsV2 Idle{};
    TestTrue(TEXT("Start"), Arena->StartMatchWithConfig(Map, Abilities));
    TestTrue(TEXT("Valid snapshot"), Arena->HasValidSnapshot());
    const auto FirstSeed = Arena->GetCurrentSnapshot().seed;
    TestEqual(TEXT("Default adds three random boxes"), int32(Arena->GetCurrentSnapshot().obstacles.size()), Map.Obstacles.Num() + 3);
    Arena->AdvanceMatch(0.06, Idle);
    TestEqual(TEXT("Three committed ticks"), uint64(Arena->GetCurrentSnapshot().tick), uint64(3));
    const auto& Batch = Arena->GetAdvancedTicks();
    TestEqual(TEXT("Three tick batches"), int32(Batch.size()), 3);
    for (std::size_t Index = 0; Index < Batch.size(); ++Index)
        TestEqual(TEXT("Ordered tick"), Batch[Index].Tick, uint64(Index + 1));
    TestEqual(TEXT("Previous committed tick"), uint64(Arena->GetPreviousSnapshot().tick), uint64(2));
    Arena->AdvanceMatch(0.0, Idle);
    TestTrue(TEXT("No stale events"), Arena->GetAdvancedTicks().empty());
    Arena->PauseMatch();
    Arena->AdvanceMatch(0.25, Idle);
    TestEqual(TEXT("Pause freezes tick"), uint64(Arena->GetCurrentSnapshot().tick), uint64(3));
    Arena->ResumeMatch();
    Arena->AdvanceMatch(0.01, Idle);
    TestEqual(TEXT("No accumulated paused time"), uint64(Arena->GetCurrentSnapshot().tick), uint64(3));
    TestTrue(TEXT("Restart"), Arena->RestartMatch());
    TestTrue(TEXT("Restart samples a new seed"), Arena->GetCurrentSnapshot().seed != FirstSeed);
    TestEqual(TEXT("Restart does not accumulate boxes"), int32(Arena->GetCurrentSnapshot().obstacles.size()), Map.Obstacles.Num() + 3);
    TestEqual(TEXT("Restart resets tick"), uint64(Arena->GetCurrentSnapshot().tick), uint64(0));
    TestTrue(TEXT("Restart clears events"), Arena->GetAdvancedTicks().empty());
    Arena->StopMatch();
    Arena->AdvanceMatch(0.25, Idle);
    TestFalse(TEXT("Stop invalidates snapshot"), Arena->HasValidSnapshot());
    TestTrue(TEXT("Stop clears batch"), Arena->GetAdvancedTicks().empty());
    TestTrue(TEXT("Restart after stop"), Arena->RestartMatch());

    FArenaMapConfig Invalid = Map;
    Invalid.WidthCm = -1.0;
    AddExpectedError(TEXT("Match start failed"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Invalid config fails"), Arena->StartMatchWithConfig(Invalid, Abilities));
    TestTrue(TEXT("Invalid start enters Error"), Arena->GetMatchState() == EArenaMatchState::Error);
    TestFalse(TEXT("Invalid start hides old snapshot"), Arena->HasValidSnapshot());
    TestFalse(TEXT("Error is useful"), Arena->GetLastError().IsEmpty());
    TestTrue(TEXT("Recover last captured config"), Arena->RestartMatch());
    rloop::ActionsV2 InvalidActions{};
    InvalidActions[0].value = -1;
    AddExpectedError(TEXT("Core step failed"), EAutomationExpectedErrorFlags::Contains, 1);
    Arena->AdvanceMatch(0.02, InvalidActions);
    TestTrue(TEXT("Invalid step enters Error"), Arena->GetMatchState() == EArenaMatchState::Error);
    TestTrue(TEXT("Last committed snapshot retained"), Arena->HasValidSnapshot());
    TestEqual(TEXT("Invalid step does not advance"), uint64(Arena->GetCurrentSnapshot().tick), uint64(0));
    TestTrue(TEXT("Restart after failed step"), Arena->RestartMatch());

    // Empty actions eventually reach the configured timeout. At most 0.25s per call.
    for (int32 Index = 0; Index < 300 && Arena->GetMatchState() == EArenaMatchState::Running; ++Index)
        Arena->AdvanceMatch(0.25, Idle);
    TestTrue(TEXT("Terminal state"), Arena->GetMatchState() == EArenaMatchState::Finished);
    const uint64 TerminalTick = Arena->GetCurrentSnapshot().tick;
    bool bEnded = false;
    for (const auto& Tick : Arena->GetAdvancedTicks())
        for (const auto& Event : Tick.Events)
            bEnded |= Event.kind == rloop::EventKind::MatchEnded;
    TestTrue(TEXT("Terminal event retained"), bEnded);
    Arena->AdvanceMatch(0.25, Idle);
    TestEqual(TEXT("Terminal does not advance"), uint64(Arena->GetCurrentSnapshot().tick), TerminalTick);
    TestTrue(TEXT("Terminal event not repeated"), Arena->GetAdvancedTicks().empty());
    World->DestroyWorld(false);
    return true;
}
#endif
