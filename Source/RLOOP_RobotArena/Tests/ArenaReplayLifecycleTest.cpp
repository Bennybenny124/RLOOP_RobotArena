#if WITH_DEV_AUTOMATION_TESTS
#include "../Arena.h"
#include "../CoreReplayHash.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReplayLifecycleTest, "RLOOP.Arena.ReplayLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaReplayLifecycleTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;
    AArena* Arena = World->SpawnActor<AArena>();
    if (!TestNotNull(TEXT("Arena"), Arena))
    {
        World->DestroyWorld(false);
        return false;
    }
    // Unique map identity lets us identify and remove only our own recording.
    Arena->ReplayMapId = FString(TEXT("automation-")) + FGuid::NewGuid().ToString();
    Arena->bEnableGameMenus = false;
    Arena->bEnableVisualPresentation = false;
    const FString Id = Arena->ReplayMapId;
    auto Count = [&]() {
        TArray<FArenaReplayEntry> Entries;
        Arena->ListReplays(Entries);
        int32 Total = 0;
        for (const auto& Entry : Entries)
            if (Entry.bHeaderValid && Entry.Header.map.id == TCHAR_TO_UTF8(*Id)) ++Total;
        return Total;
    };
    FArenaMatchSetup Setup;
    Setup.Mode = ERloopMatchMode::PvP;
    const rloop::ActionsV2 Idle{};
    if (!TestTrue(TEXT("Start recording"), Arena->StartConfiguredMatch(Setup)))
    {
        World->DestroyWorld(false);
        return false;
    }
    Arena->AdvanceMatch(3.0, Idle);
    Arena->AdvanceMatch(0.25, Idle);
    Arena->StopMatch();
    TestEqual(TEXT("Aborted match not published"), Count(), 0);
    Setup.bRecordMatch = false;
    if (!TestTrue(TEXT("Recording disabled start"), Arena->StartConfiguredMatch(Setup)))
    {
        World->DestroyWorld(false);
        return false;
    }
    Arena->AdvanceMatch(3.0, Idle);
    for (int32 I=0; I<300 && Arena->GetMatchState()==EArenaMatchState::Running; ++I)
        Arena->AdvanceMatch(0.25, Idle);
    TestTrue(TEXT("Unrecorded match finished"), Arena->GetMatchState()==EArenaMatchState::Finished);
    TestEqual(TEXT("Recording off writes nothing"), Count(), 0);
    Arena->StopMatch();
    Setup.bRecordMatch = true;
    if (!TestTrue(TEXT("Recorded match start"), Arena->StartConfiguredMatch(Setup)))
    {
        World->DestroyWorld(false);
        return false;
    }
    Arena->AdvanceMatch(3.0, Idle);
    const rloop::ActionsV2 Move{{{6},{14}}};
    Arena->AdvanceMatch(0.1, Move);
    Arena->PauseMatch();
    const auto PausedTick = Arena->GetCurrentSnapshot().tick;
    Arena->AdvanceMatch(0.25, Move);
    TestEqual(TEXT("Recording pause freezes tick"), Arena->GetCurrentSnapshot().tick, PausedTick);
    Arena->ResumeMatch();
    for (int32 I=0; I<300 && Arena->GetMatchState()==EArenaMatchState::Running; ++I)
        Arena->AdvanceMatch(0.25, Idle);
    TestTrue(TEXT("Recorded match finished"), Arena->GetMatchState()==EArenaMatchState::Finished);
    const auto FinalHash = rloop::replayStateSha256(Arena->GetCurrentSnapshot());
    const auto FinalTick = Arena->GetCurrentSnapshot().tick;
    const auto Seed = Arena->GetCurrentSnapshot().seed;
    TArray<FArenaReplayEntry> Entries;
    Arena->ListReplays(Entries);
    FString Filename;
    for (const auto& Entry : Entries)
        if (Entry.bHeaderValid && Entry.Header.map.id == TCHAR_TO_UTF8(*Id))
        {
            TestTrue(TEXT("Header compatible"), Entry.bWatchable);
            Filename = Entry.Filename;
            TestEqual(TEXT("Terminal tick metadata"), Entry.Header.result.ticks, FinalTick);
        }
    if (!TestFalse(TEXT("Replay saved"), Filename.IsEmpty()))
    {
        World->DestroyWorld(false);
        return false;
    }
    Arena->StopMatch();
    if (TestTrue(TEXT("Start replay"), Arena->StartReplay(Filename)))
    {
        TestTrue(TEXT("Replay mode"), Arena->IsReplayPlayback());
        TestEqual(TEXT("Original seed"), Arena->GetCurrentSnapshot().seed, Seed);
        TestTrue(TEXT("Both replay controllers"), Arena->GetControllerTypes()[0]==ERloopControllerType::Replay
            && Arena->GetControllerTypes()[1]==ERloopControllerType::Replay);
        const rloop::ActionsV2 Invalid{{{-1},{-1}}};
        Arena->AdvanceMatch(3.0, Invalid);
        TestEqual(TEXT("GO tick zero"), Arena->GetCurrentSnapshot().tick, uint64(0));
        Arena->AdvanceMatch(0.1, Invalid);
        Arena->PauseMatch();
        const auto Tick = Arena->GetCurrentSnapshot().tick;
        Arena->AdvanceMatch(0.25, Invalid);
        TestEqual(TEXT("Playback pause freezes tick"), Arena->GetCurrentSnapshot().tick, Tick);
        Arena->ResumeMatch();
        for (int32 I=0; I<300 && Arena->GetMatchState()==EArenaMatchState::Running; ++I)
            Arena->AdvanceMatch(0.25, Invalid);
        TestTrue(TEXT("Playback finished"), Arena->GetMatchState()==EArenaMatchState::Finished);
        TestTrue(TEXT("Final state exact"), rloop::replayStateSha256(Arena->GetCurrentSnapshot())==FinalHash);
        TestEqual(TEXT("Final tick"), Arena->GetCurrentSnapshot().tick, FinalTick);
        TestEqual(TEXT("Playback never records"), Count(), 1);
        TestTrue(TEXT("Replay restart"), Arena->RestartMatch());
        TestEqual(TEXT("Restart preserves seed"), Arena->GetCurrentSnapshot().seed, Seed);
        TestEqual(TEXT("Restart tick zero"), Arena->GetCurrentSnapshot().tick, uint64(0));
    }
    Arena->StopMatch();
    FString Error;
    TestTrue(TEXT("Delete replay"), Arena->DeleteReplay(Filename, Error));
    TestEqual(TEXT("No replay remains for test map"), Count(), 0);
    World->DestroyWorld(false);
    return true;
}
#endif
