#include "ArenaReplayRepository.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include <fstream>

namespace ArenaReplayRepository
{
namespace
{
    bool PathFor(const FString& Filename, FString& Out)
    {
        if (Filename.IsEmpty() || Filename != FPaths::GetCleanFilename(Filename) ||
            Filename.Contains(TEXT("/")) || Filename.Contains(TEXT("\\")) ||
            Filename.Contains(TEXT(":")) ||
            !Filename.EndsWith(TEXT(".rloopreplay"), ESearchCase::IgnoreCase)) return false;
        Out = FPaths::Combine(Directory(), Filename);
        return true;
    }
    std::filesystem::path NativePath(const FString& Path)
    {
        const FString FullPath = FPaths::ConvertRelativePathToFull(Path);
#if PLATFORM_WINDOWS
        // TCHAR and the native filesystem path character type are wchar_t on Win64.
        return std::filesystem::path(*FullPath);
#else
        const FTCHARToUTF8 Utf8(*FullPath);
#if defined(__cpp_char8_t)
        const auto* Begin = reinterpret_cast<const char8_t*>(Utf8.Get());
        return std::filesystem::path(std::u8string(Begin, Begin + Utf8.Length()));
#else
        return std::filesystem::u8path(Utf8.Get(), Utf8.Get() + Utf8.Length());
#endif
#endif
    }
}
FString Directory()
{
    return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Replays")));
}
void List(const FString& MapId, const rloop::MapConfig& Map, TArray<FArenaReplayEntry>& Out)
{
    Out.Reset();
    TArray<FString> Names;
    // Enumerate all files to also handle manually renamed uppercase extensions.
    IFileManager::Get().FindFiles(Names, *FPaths::Combine(Directory(), TEXT("*")), true, false);
    Names.Sort();
    for (const FString& Name : Names)
    {
        FString Path;
        if (!PathFor(Name, Path)) continue;
        FArenaReplayEntry& Entry = Out.AddDefaulted_GetRef();
        Entry.Filename = Name;
        std::ifstream In(NativePath(Path), std::ios::binary);
        std::string Error;
        if (!In)
        {
            Entry.Error = TEXT("Cannot open replay");
            continue;
        }
        Entry.bHeaderValid = rloop::readReplayHeader(In, Entry.Header, Error);
        if (Entry.bHeaderValid)
        {
            rloop::ArenaConfig Config;
            Entry.bWatchable = rloop::prepareReplay(Entry.Header, TCHAR_TO_UTF8(*MapId), Map, Config, Error);
        }
        Entry.Error = UTF8_TO_TCHAR(Error.c_str());
    }
}
bool Load(const FString& Filename, const FString& MapId, const rloop::MapConfig& Map,
          rloop::ReplayV1& Out, FString& Error)
{
    Error.Reset();
    FString Path;
    if (!PathFor(Filename, Path)) { Error = TEXT("Invalid replay filename"); return false; }
    std::ifstream In(NativePath(Path), std::ios::binary);
    if (!In) { Error = TEXT("Cannot open replay"); return false; }
    rloop::ReplayV1 Candidate;
    std::string Reason;
    if (!rloop::readReplay(In, Candidate, Reason) ||
        !rloop::verifyReplay(Candidate, TCHAR_TO_UTF8(*MapId), Map, Reason))
    {
        Error = UTF8_TO_TCHAR(Reason.c_str()); return false;
    }
    Out = std::move(Candidate);
    return true;
}
bool Save(const rloop::ReplayV1& Replay, const FString& MapId, const rloop::MapConfig& Map,
          FString& Filename, FString& Error)
{
    Error.Reset();
    std::filesystem::path Published;
    std::string Reason;
    if (!rloop::saveReplayFile(NativePath(Directory()), rloop::ReplayFileSource::Game, Replay,
                               TCHAR_TO_UTF8(*MapId), Map, Published, Reason))
    {
        Error = UTF8_TO_TCHAR(Reason.c_str()); return false;
    }
    const auto Name = Published.filename().u8string();
    const std::string Utf8(Name.begin(), Name.end());
    Filename = UTF8_TO_TCHAR(Utf8.c_str());
    return true;
}
bool Delete(const FString& Filename, FString& Error)
{
    Error.Reset();
    FString Path;
    if (!PathFor(Filename, Path)) { Error = TEXT("Invalid replay filename"); return false; }
    if (!IFileManager::Get().Delete(*Path, true, false, true))
    {
        Error = TEXT("Cannot delete replay file"); return false;
    }
    return true;
}
}
