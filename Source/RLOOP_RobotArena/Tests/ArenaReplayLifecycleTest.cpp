#if WITH_DEV_AUTOMATION_TESTS
#include "../Arena.h"
#include "../CoreReplayHash.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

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
    const FString Root = FPaths::Combine(FPaths::ProjectSavedDir(),
        FString(TEXT("ReplayCatalogTest-")) + FGuid::NewGuid().ToString(EGuidFormats::Digits));
    struct FCleanup
    {
        FString Path;
        ~FCleanup() { IFileManager::Get().DeleteDirectory(*Path, false, true); }
    } Cleanup{Root};
    FString Json, Error;
    const FString CatalogPath = FPaths::Combine(Root, TEXT("Maps.json"));
    if (!IFileManager::Get().MakeDirectory(*Root, true) ||
        !FFileHelper::LoadFileToString(Json, *Arena->MapRepository.Path()) ||
        !FFileHelper::SaveStringToFile(Json, *CatalogPath))
    {
        AddError(TEXT("Could not isolate map catalog"));
        World->DestroyWorld(false);
        return false;
    }
    Arena->MapRepository = FArenaMapRepository(CatalogPath);
    Arena->ReplayDirectoryOverride = FPaths::Combine(Root, TEXT("Replays"));
    Arena->bEnableGameMenus = false;
    Arena->bEnableVisualPresentation = false;
    FArenaMapConfig Draft;
    Draft.WidthCm = 1500.0;
    Draft.RandomBoxCount = 1;
    FString Id;
    if (!TestTrue(TEXT("Create custom catalog map"), Arena->CreateMap(TEXT("Replay test"), Draft, Id, Error)))
    {
        AddError(Error);
        World->DestroyWorld(false);
        return false;
    }
    TestFalse(TEXT("Built-in protected"), Arena->CanDeleteMap(TEXT("default"), Error));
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
    Setup.MapId = Id;
    const rloop::ActionsV2 Idle{};
    if (!TestTrue(TEXT("Start recording"), Arena->StartConfiguredMatch(Setup)))
    {
        World->DestroyWorld(false);
        return false;
    }
    TestEqual(TEXT("Selected custom map width"), Arena->GetMatchConfig().map.width, 1500.0);
    TestFalse(TEXT("Active map protected"), Arena->DeleteMap(Id, Error));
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
    TestTrue(TEXT("Paused human match allows navigation"), Arena->CanNavigateMatchCamera());
    const auto PausedHash = rloop::replayStateSha256(Arena->GetCurrentSnapshot());
    Arena->ResumeMatch();
    TestTrue(TEXT("Human resume countdown"), Arena->GetMatchState()==EArenaMatchState::Countdown);
    TestFalse(TEXT("Human resume locks camera"), Arena->CanNavigateMatchCamera());
    Arena->AdvanceMatch(2.0, Move);
    TestTrue(TEXT("Resume countdown preserves state"), rloop::replayStateSha256(Arena->GetCurrentSnapshot())==PausedHash);
    Arena->AdvanceMatch(1.0, Move);
    TestEqual(TEXT("Resume GO preserves tick"), Arena->GetCurrentSnapshot().tick, PausedTick);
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
            TestTrue(TEXT("Catalog thumbnail resolved"), Entry.ThumbnailMap.IsSet());
            TestEqual(TEXT("Referenced map name"), Entry.MapName, FString(TEXT("Replay test")));
            Filename = Entry.Filename;
            TestEqual(TEXT("Terminal tick metadata"), Entry.Header.result.ticks, FinalTick);
        }
    if (!TestFalse(TEXT("Replay saved"), Filename.IsEmpty()))
    {
        World->DestroyWorld(false);
        return false;
    }
    TestTrue(TEXT("Saved caption enabled for a published recording"), Arena->WasReplaySaved());
    Arena->StopMatch();
    TestFalse(TEXT("Stop clears the successful save flag"), Arena->WasReplaySaved());
    TestTrue(TEXT("Stop clears the save message"), Arena->GetReplaySaveMessage().IsEmpty());
    TestFalse(TEXT("Referenced map protected even while stopped"), Arena->CanDeleteMap(Id, Error));
    TestFalse(TEXT("Repository refuses referenced map deletion"), Arena->MapRepository.Delete(Id, Error, Arena->ReplayDirectoryOverride));
    TestFalse(TEXT("AArena refuses referenced map deletion"), Arena->DeleteMap(Id, Error));
    Setup.MapId = TEXT("default");
    Setup.bRecordMatch = false;
    TestTrue(TEXT("Different map starts"), Arena->StartConfiguredMatch(Setup));
    Arena->StopMatch();
    if (TestTrue(TEXT("Start replay"), Arena->StartReplay(Filename)))
    {
        TestTrue(TEXT("Replay mode"), Arena->IsReplayPlayback());
        TestTrue(TEXT("Replay spectator camera from countdown"), Arena->CanNavigateMatchCamera());
        TestEqual(TEXT("Replay resolves own custom geometry"), Arena->GetMatchConfig().map.width, 1500.0);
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
        TestTrue(TEXT("Replay resumes immediately"), Arena->GetMatchState()==EArenaMatchState::Running);
        TestTrue(TEXT("Replay retains spectator navigation"), Arena->CanNavigateMatchCamera());
        for (int32 I=0; I<300 && Arena->GetMatchState()==EArenaMatchState::Running; ++I)
            Arena->AdvanceMatch(0.25, Invalid);
        TestTrue(TEXT("Playback finished"), Arena->GetMatchState()==EArenaMatchState::Finished);
        TestTrue(TEXT("Final state exact"), rloop::replayStateSha256(Arena->GetCurrentSnapshot())==FinalHash);
        TestEqual(TEXT("Final tick"), Arena->GetCurrentSnapshot().tick, FinalTick);
        TestEqual(TEXT("Playback never records"), Count(), 1);
        TestFalse(TEXT("No saved caption on playback"), Arena->WasReplaySaved());
        TestTrue(TEXT("Replay restart"), Arena->RestartMatch());
        TestEqual(TEXT("Restart preserves seed"), Arena->GetCurrentSnapshot().seed, Seed);
        TestEqual(TEXT("Restart tick zero"), Arena->GetCurrentSnapshot().tick, uint64(0));
    }
    Arena->StopMatch();
    TestTrue(TEXT("Delete replay"), Arena->DeleteReplay(Filename, Error));
    TestEqual(TEXT("No replay remains for test map"), Count(), 0);
    TestTrue(TEXT("Last reference removed"), Arena->CanDeleteMap(Id, Error));
    TestTrue(TEXT("Custom map now deletable"), Arena->DeleteMap(Id, Error));
    FArenaMapEntry Missing;
    TestFalse(TEXT("Deleted map no longer in catalog"), Arena->MapRepository.Find(Id, Missing, Error));
    World->DestroyWorld(false);
    return true;
}
#endif
