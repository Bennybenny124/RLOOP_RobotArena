#pragma once
#include "CoreMinimal.h"
#include "ArenaMapConfig.h"

// Production limits are shared by the catalog, editor and fixed camera.
namespace ArenaMapLimits
{
    inline constexpr int32 MinWidth = 900, MaxWidth = 1500;
    inline constexpr int32 MinHeight = 700, MaxHeight = 1300;
    inline constexpr int32 CellSize = 100;
    inline constexpr int32 MaxObstacles = 256;
    RLOOP_ROBOTARENA_API bool ValidateSize(double Width, double Height, FString& Error);
}

// Pure game-thread draft; no world, controllers, replay writes or match seed.
class RLOOP_ROBOTARENA_API FArenaSandboxDraft
{
public:
    FArenaSandboxDraft() { Reset(); }
    void Reset();
    const FArenaMapConfig& Get() const { return Map; }
    bool Resize(int32 Width, int32 Height, FString& Error);
    bool WorldToCell(FVector2D World, FIntPoint& Cell) const;
    FVector2D CellCenter(FIntPoint Cell) const;
    bool IsCellValid(FIntPoint Cell) const;
    bool TryFixedRectangle(FIntPoint A, FIntPoint B, FArenaMapConfig& Candidate, FString& Error) const;
    bool AddFixed(FIntPoint A, FIntPoint B, FString& Error);
    bool AddMovable(FIntPoint Cell, FString& Error);
    bool MoveSpawn(int32 Slot, FIntPoint Cell, FString& Error);
    bool Erase(FVector2D World, FString& Error);
    bool SetRandomCount(int32 Count, FString& Error);
    bool Validate(FString& Error) const;
private:
    FArenaMapConfig Map;
    int32 FreeId() const;
    bool Commit(FArenaMapConfig&& Candidate, FString& Error);
};
