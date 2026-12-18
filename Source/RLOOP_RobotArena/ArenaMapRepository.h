#pragma once

#include "CoreMinimal.h"
#include "ArenaMapConfig.h"

// Catalog entries are immutable through the game API. The legacy UE config
// is reused in memory, but only layout fields are serialized. Base roles are
// canonical ReplayV1 hash inputs, not selectable match roles.
struct FArenaMapEntry
{
    FString Id;
    FString Name;
    bool bBuiltIn = false;
    FArenaMapConfig Config;
    FString ContentHash;
};

// Game-thread, single-writer local catalog. Each operation reloads the file
// so external edits are visible and failures never replace the last good file.
class RLOOP_ROBOTARENA_API FArenaMapRepository
{
public:
    // Explicit path is intended for isolated tests.
    explicit FArenaMapRepository(FString InPath = FString{}) : OverridePath(MoveTemp(InPath)) {}

    // Shared production geometry checks; no match seed or random layout.
    static bool ValidateDraft(const FArenaMapConfig& Draft, FString& Error);
    FString Path() const;
    bool List(TArray<FArenaMapEntry>& Out, FString& Error) const;
    bool Find(const FString& Id, FArenaMapEntry& Out, FString& Error) const;
    bool Create(const FString& Name, const FArenaMapConfig& Draft, FString& OutId, FString& Error) const;

    // Both operations check built-in status and current replay headers.
    // AArena separately checks active/captured match state. The optional
    // replay-directory override is for isolated automation only.
    bool CanDelete(const FString& Id, FString& Error,
                   const FString& ReplayDirectoryOverride = FString{}) const;
    bool Delete(const FString& Id, FString& Error,
                const FString& ReplayDirectoryOverride = FString{}) const;

private:
    FString OverridePath;
    bool Write(const TArray<FArenaMapEntry>& Entries, FString& Error) const;
};
