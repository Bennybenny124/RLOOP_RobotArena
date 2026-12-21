#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaMapRepository.h"
#include "../CoreReplayHash.h"
#include "../RloopDataPaths.h"
#include "../RloopModelCatalog.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRloopPlayDataPathsTest, "RLOOP.Arena.PlayDataPaths",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRloopPlayDataPathsTest::RunTest(const FString&)
{
    const FString Root = FPaths::ConvertRelativePathToFull(
        FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Data Test")));
    const FString Direct = FPaths::Combine(Root, TEXT("Play/RLOOP_RobotArena"));
    const FString Nested = FPaths::Combine(Root, TEXT("Play/Windows/RLOOP_RobotArena"));
    const FString Other = FPaths::Combine(Root, TEXT("Playtest/Windows/RLOOP_RobotArena"));
    const FString Deep = FPaths::Combine(Root, TEXT("Play/Other/Windows/RLOOP_RobotArena"));
    using RloopDataPaths::ResolveRoot;
    TestEqual(TEXT("Play uses its parent even without staged files"), ResolveRoot(Direct + TEXT("/"), true), Root);
    TestEqual(TEXT("UE Windows subfolder uses the same parent"), ResolveRoot(Nested, true), Root);
    TestEqual(TEXT("Development retains local data"), ResolveRoot(Nested, false), Nested);
    TestEqual(TEXT("Playtest is not Play"), ResolveRoot(Other, true), Other);
    TestEqual(TEXT("No unrestricted ancestor search"), ResolveRoot(Deep, true), Deep);
    TestEqual(TEXT("Editor model location"), RloopModelCatalog::GetModelsDirectory(),
        FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Models"))));
    TestEqual(TEXT("Editor map location"), FArenaMapRepository().Path(),
        FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Maps/Maps.json"))));
    const FString Override = FPaths::Combine(Root, TEXT("Isolated.json"));
    TestEqual(TEXT("Explicit catalog path wins"), FArenaMapRepository(Override).Path(), Override);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMapRepositoryTest, "RLOOP.Arena.MapRepository",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaMapRepositoryTest::RunTest(const FString&)
{
    FArenaMapRepository Source;
    FArenaMapEntry BuiltIn;
    FString Error;
    if (!TestTrue(TEXT("Tracked default map loads"), Source.Find(TEXT("default"), BuiltIn, Error)))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("Default is built-in"), BuiltIn.bBuiltIn);
    const auto Expected = rloop::replayMapSha256(rloop::MapConfig{});
    TestTrue(TEXT("Default ReplayV1 hash retained"), BuiltIn.ContentHash == UTF8_TO_TCHAR(Expected.c_str()));

    const FString Filename = FPaths::Combine(FPaths::ProjectSavedDir(),
        TEXT("MapCatalogTest-") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
    FString Original;
    IFileManager::Get().MakeDirectory(*FPaths::ProjectSavedDir(), true);
    if (!FFileHelper::LoadFileToString(Original, *Source.Path()) ||
        !FFileHelper::SaveStringToFile(Original, *Filename))
    {
        AddError(TEXT("Could not create isolated test catalog"));
        return false;
    }
    const FString ReplayDir = Filename + TEXT(".replays");
    struct FCleanup
    {
        FString Path, Replays;
        ~FCleanup()
        {
            IFileManager::Get().Delete(*Path, false, true);
            IFileManager::Get().DeleteDirectory(*Replays, false, true);
        }
    } Cleanup{Filename, ReplayDir};
    FArenaMapRepository Repo(Filename);
    TestTrue(TEXT("Create isolated replay directory"), IFileManager::Get().MakeDirectory(*ReplayDir, true));
    TestFalse(TEXT("Cannot delete built-in"), Repo.Delete(TEXT("default"), Error, ReplayDir));

    FArenaMapConfig Draft = BuiltIn.Config;
    Draft.RandomBoxCount = 0;
    Draft.Player0.ControllerType = ERloopControllerType::AI;
    Draft.Player0.ModelId = TEXT("not-layout");
    FString Id;
    if (!TestTrue(TEXT("Create new map"), Repo.Create(TEXT("Test map"), Draft, Id, Error)))
    {
        AddError(Error);
        return false;
    }
    FArenaMapEntry Entry;
    TestTrue(TEXT("Reload map from disk"), Repo.Find(Id, Entry, Error));
    TestFalse(TEXT("User map"), Entry.bBuiltIn);
    TestEqual(TEXT("Random count"), Entry.Config.RandomBoxCount, 0);
    TestTrue(TEXT("Controllers not persisted"), Entry.Config.Player0.ControllerType == ERloopControllerType::Keyboard);
    TestTrue(TEXT("Model not persisted"), Entry.Config.Player0.ModelId.IsEmpty());
    TestTrue(TEXT("Hash differs from default"), Entry.ContentHash != BuiltIn.ContentHash);
    const FString UnknownReplay = FPaths::Combine(ReplayDir, TEXT("unknown.rloopreplay"));
    TestTrue(TEXT("Create unreadable replay header"), FFileHelper::SaveStringToFile(TEXT("invalid"), *UnknownReplay));
    TestFalse(TEXT("Uncertain reference guard prevents deletion"), Repo.Delete(Id, Error, ReplayDir));
    TestTrue(TEXT("Still present"), Repo.Find(Id, Entry, Error));
    TestTrue(TEXT("Remove uncertain replay"), IFileManager::Get().Delete(*UnknownReplay, true, false, true));
    TestTrue(TEXT("Delete unreferenced map"), Repo.Delete(Id, Error, ReplayDir));
    TestFalse(TEXT("Removed"), Repo.Find(Id, Entry, Error));

    Draft.WidthCm = 1234.0;
    TestFalse(TEXT("Off-grid map rejected"), Repo.Create(TEXT("Invalid"), Draft, Id, Error));
    const FString Broken = TEXT("{\"schemaVersion\":999,\"maps\":[]}");
    TestTrue(TEXT("Write incompatible catalog for test"), FFileHelper::SaveStringToFile(Broken, *Filename));
    TArray<FArenaMapEntry> Entries;
    TestFalse(TEXT("Incompatible schema rejected"), Repo.List(Entries, Error));
    TestFalse(TEXT("Corrupt catalog not overwritten"), Repo.Create(TEXT("New"), BuiltIn.Config, Id, Error));
    FString After;
    TestTrue(TEXT("Read original corrupt catalog"), FFileHelper::LoadFileToString(After, *Filename));
    TestEqual(TEXT("Failed create preserves bytes"), After, Broken);
    return true;
}
#endif
