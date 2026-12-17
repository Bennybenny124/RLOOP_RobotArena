#include "ArenaReplayRepository.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include <fstream>

namespace ArenaReplayRepository
{
namespace
{
    bool PathFor(const FString& Filename, FString& Out, const FString& DirectoryOverride)
    {
        if (Filename.IsEmpty() || Filename != FPaths::GetCleanFilename(Filename) ||
            Filename.Contains(TEXT("/")) || Filename.Contains(TEXT("\\")) ||
            Filename.Contains(TEXT(":")) ||
            !Filename.EndsWith(TEXT(".rloopreplay"), ESearchCase::IgnoreCase)) return false;
        Out = FPaths::Combine(DirectoryOverride.IsEmpty() ? Directory() : DirectoryOverride, Filename);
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
bool ScanHeaders(TArray<FArenaReplayEntry>& Out, FString& Error,
                 const FString& DirectoryOverride)
{
    Out.Reset();
    Error.Reset();
    const FString Root = DirectoryOverride.IsEmpty() ? Directory() : DirectoryOverride;
    const auto Dir = NativePath(Root);
    std::error_code Ec;
    const bool bExists = std::filesystem::exists(Dir, Ec);
    if (Ec)
    {
        Error = TEXT("Cannot inspect replay directory");
        return false;
    }
    if (!bExists) return true;
    std::filesystem::directory_iterator It(Dir, Ec), End;
    for (; !Ec && It != End; It.increment(Ec))
    {
        const auto Name = It->path().filename().u8string();
        const std::string Utf8(Name.begin(), Name.end());
        const FString Filename = UTF8_TO_TCHAR(Utf8.c_str());
        if (!Filename.EndsWith(TEXT(".rloopreplay"), ESearchCase::IgnoreCase)) continue;
        FArenaReplayEntry& Entry = Out.AddDefaulted_GetRef();
        Entry.Filename = Filename;
        // Treat an unreadable/non-regular replay path as an uncertain
        // reference, rather than silently skipping it during deletion.
        std::error_code FileEc;
        if (!It->is_regular_file(FileEc) || FileEc)
        {
            Entry.Error = TEXT("Replay path is not a readable regular file");
            continue;
        }
        std::ifstream In(It->path(), std::ios::binary);
        if (!In)
        {
            Entry.Error = TEXT("Cannot open replay");
            continue;
        }
        std::string Reason;
        Entry.bHeaderValid = rloop::readReplayHeader(In, Entry.Header, Reason);
        Entry.Error = UTF8_TO_TCHAR(Reason.c_str());
    }
    Out.Sort([](const FArenaReplayEntry& A, const FArenaReplayEntry& B) {
        return A.Filename < B.Filename;
    });
    if (Ec)
    {
        Error = TEXT("Cannot enumerate replay directory; references are uncertain");
        return false;
    }
    return true;
}

bool CheckMapReferences(const FString& MapId, FString& Error, const FString& DirectoryOverride)
{
    TArray<FArenaReplayEntry> Entries;
    if (!ScanHeaders(Entries, Error, DirectoryOverride)) return false;
    int32 References = 0;
    FString Unreadable;
    for (const auto& Entry : Entries)
    {
        if (!Entry.bHeaderValid)
        {
            if (Unreadable.IsEmpty()) Unreadable = Entry.Filename;
        }
        else if (Entry.Header.map.id == TCHAR_TO_UTF8(*MapId))
            ++References;
    }
    if (References > 0)
    {
        Error = FString::Printf(TEXT("Map is referenced by %d replay(s)"), References);
        return false;
    }
    if (!Unreadable.IsEmpty())
    {
        Error = FString(TEXT("Cannot confirm map references; unreadable replay: ")) + Unreadable;
        return false;
    }
    Error.Reset();
    return true;
}

namespace
{
const FArenaMapEntry* ResolveMap(const rloop::ReplayHeaderV1& Header,
    const TArray<FArenaMapEntry>& Maps, rloop::MapConfig& Map, FString& Error)
{
    const FString Id = UTF8_TO_TCHAR(Header.map.id.c_str());
    const auto* Entry = Maps.FindByPredicate([&Id](const FArenaMapEntry& E) {
        return E.Id.Equals(Id, ESearchCase::CaseSensitive);
    });
    if (!Entry)
    {
        Error = FString(TEXT("Replay map is missing: ")) + Id;
        return nullptr;
    }
    if (!Entry->ContentHash.Equals(UTF8_TO_TCHAR(Header.map.sha256.c_str()), ESearchCase::CaseSensitive))
    {
        Error = FString(TEXT("Replay map content hash mismatch: ")) + Id;
        return nullptr;
    }
    if (!Entry->Config.ToCore(Map, Error)) return nullptr;
    return Entry;
}
}

bool List(const TArray<FArenaMapEntry>& Maps, const FString& CatalogError,
          TArray<FArenaReplayEntry>& Out, FString& ScanError,
          const FString& DirectoryOverride)
{
    const bool bScanned = ScanHeaders(Out, ScanError, DirectoryOverride);
    for (auto& Entry : Out)
    {
        if (!Entry.bHeaderValid) continue;
        if (!CatalogError.IsEmpty())
        {
            Entry.Error = CatalogError;
            continue;
        }
        rloop::MapConfig Map;
        const auto* Definition = ResolveMap(Entry.Header, Maps, Map, Entry.Error);
        if (!Definition) continue;
        Entry.MapName = Definition->Name;
        Entry.ThumbnailMap = Definition->Config;
        rloop::ArenaConfig Config;
        std::string Reason;
        Entry.bWatchable = rloop::prepareReplay(Entry.Header,
            TCHAR_TO_UTF8(*Definition->Id), Map, Config, Reason);
        Entry.Error = UTF8_TO_TCHAR(Reason.c_str());
    }
    return bScanned;
}

bool Load(const FString& Filename, const TArray<FArenaMapEntry>& Maps,
          rloop::ReplayV1& Out, rloop::ArenaConfig& Config, FString& Error,
          const FString& DirectoryOverride)
{
    Error.Reset();
    FString Path;
    if (!PathFor(Filename, Path, DirectoryOverride))
    {
        Error = TEXT("Invalid replay filename");
        return false;
    }
    std::ifstream In(NativePath(Path), std::ios::binary);
    if (!In) { Error = TEXT("Cannot open replay"); return false; }
    rloop::ReplayV1 Candidate;
    std::string Reason;
    if (!rloop::readReplay(In, Candidate, Reason))
    {
        Error = UTF8_TO_TCHAR(Reason.c_str());
        return false;
    }
    rloop::MapConfig Map;
    const auto* Definition = ResolveMap(Candidate.header, Maps, Map, Error);
    if (!Definition) return false;
    rloop::ArenaConfig Resolved;
    if (!rloop::prepareReplay(Candidate.header, TCHAR_TO_UTF8(*Definition->Id), Map, Resolved, Reason) ||
        !rloop::verifyReplay(Candidate, TCHAR_TO_UTF8(*Definition->Id), Map, Reason))
    {
        Error = UTF8_TO_TCHAR(Reason.c_str());
        return false;
    }
    Config = std::move(Resolved);
    Out = std::move(Candidate);
    return true;
}
bool Save(const rloop::ReplayV1& Replay, const FString& MapId, const rloop::MapConfig& Map,
          FString& Filename, FString& Error, const FString& DirectoryOverride)
{
    Error.Reset();
    std::filesystem::path Published;
    std::string Reason;
    if (!rloop::saveReplayFile(NativePath(DirectoryOverride.IsEmpty() ? Directory() : DirectoryOverride), rloop::ReplayFileSource::Game, Replay,
                               TCHAR_TO_UTF8(*MapId), Map, Published, Reason))
    {
        Error = UTF8_TO_TCHAR(Reason.c_str()); return false;
    }
    const auto Name = Published.filename().u8string();
    const std::string Utf8(Name.begin(), Name.end());
    Filename = UTF8_TO_TCHAR(Utf8.c_str());
    return true;
}
bool Delete(const FString& Filename, FString& Error, const FString& DirectoryOverride)
{
    Error.Reset();
    FString Path;
    if (!PathFor(Filename, Path, DirectoryOverride)) { Error = TEXT("Invalid replay filename"); return false; }
    if (!IFileManager::Get().Delete(*Path, true, false, true))
    {
        Error = TEXT("Cannot delete replay file"); return false;
    }
    return true;
}
}
