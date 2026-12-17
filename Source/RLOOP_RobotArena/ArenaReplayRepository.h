#pragma once
#include "CoreMinimal.h"
#include "CoreReplayFiles.h"

// Local UE adapter. Until #69 lands, the level's immutable inline map is the
// only map resolver. All compatibility checks still use the shared Core.
struct FArenaReplayEntry
{
    FString Filename;
    rloop::ReplayHeaderV1 Header;
    FString Error;
    bool bHeaderValid = false;
    bool bWatchable = false;
};

namespace ArenaReplayRepository
{
    FString Directory();
    // Header-only scan; a filesystem enumeration error is distinct from an empty directory.
    bool ScanHeaders(TArray<FArenaReplayEntry>& Out, FString& Error,
                     const FString& DirectoryOverride = FString{});
    // Invalid/unreadable headers fail closed; even a digest-mismatched replay
    // retains its reference by ID. No action stream is loaded.
    bool CheckMapReferences(const FString& MapId, FString& Error,
                            const FString& DirectoryOverride = FString{});
    void List(const FString& MapId, const rloop::MapConfig& Map, TArray<FArenaReplayEntry>& Out);
    bool Load(const FString& Filename, const FString& MapId, const rloop::MapConfig& Map,
              rloop::ReplayV1& Out, FString& Error);
    bool Save(const rloop::ReplayV1& Replay, const FString& MapId, const rloop::MapConfig& Map,
              FString& Filename, FString& Error);
    bool Delete(const FString& Filename, FString& Error);
}
