#pragma once
#include "CoreMinimal.h"
#include "CoreReplayFiles.h"
#include "ArenaMapRepository.h"

// Local UE adapter. Resolve each replay by immutable catalog ID and SHA-256.
struct FArenaReplayEntry
{
    FString Filename;
    rloop::ReplayHeaderV1 Header;
    FString Error;
    bool bHeaderValid = false;
    bool bWatchable = false;
    FString MapName;
    // Exact map ID/digest match only.
    TOptional<FArenaMapConfig> ThumbnailMap;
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
    bool List(const TArray<FArenaMapEntry>& Maps, const FString& CatalogError,
              TArray<FArenaReplayEntry>& Out, FString& ScanError,
              const FString& DirectoryOverride = FString{});
    bool Load(const FString& Filename, const TArray<FArenaMapEntry>& Maps,
              rloop::ReplayV1& Out, rloop::ArenaConfig& Config, FString& Error,
              const FString& DirectoryOverride = FString{});
    bool Save(const rloop::ReplayV1& Replay, const FString& MapId, const rloop::MapConfig& Map,
              FString& Filename, FString& Error, const FString& DirectoryOverride = FString{});
    bool Delete(const FString& Filename, FString& Error, const FString& DirectoryOverride = FString{});
}
