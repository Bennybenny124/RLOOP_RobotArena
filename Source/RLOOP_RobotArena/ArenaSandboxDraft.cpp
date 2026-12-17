#include "ArenaSandboxDraft.h"
#include "ArenaMapRepository.h"

namespace
{
bool DraftError(FString& Error, const TCHAR* Message)
{
    Error = Message;
    return false;
}
}
bool ArenaMapLimits::ValidateSize(double Width, double Height, FString& Error)
{
    if (!FMath::IsFinite(Width) || !FMath::IsFinite(Height) ||
        Width < MinWidth || Width > MaxWidth || Height < MinHeight || Height > MaxHeight ||
        FMath::Abs(Width - FMath::RoundToDouble(Width / CellSize) * CellSize) > 1e-6 ||
        FMath::Abs(Height - FMath::RoundToDouble(Height / CellSize) * CellSize) > 1e-6)
        return DraftError(Error, TEXT("Production map must be 900-1500 x 700-1300 cm, in 100 cm steps"));
    Error.Reset();
    return true;
}

void FArenaSandboxDraft::Reset()
{
    Map = FArenaMapConfig{};
    FString Error;
    Resize(1300, 1100, Error);
}

bool FArenaSandboxDraft::Resize(int32 Width, int32 Height, FString& Error)
{
    if (!ArenaMapLimits::ValidateSize(Width, Height, Error)) return false;
    FArenaMapConfig Candidate;
    Candidate.WidthCm = Width;
    Candidate.HeightCm = Height;
    Candidate.Obstacles.Reset();
    Candidate.RandomBoxCount = Map.RandomBoxCount;
    // Both start at grid centers, two cells in from the left/right edge.
    const int32 Rows = Height / ArenaMapLimits::CellSize;
    const double Y = -Height / 2.0 + (Rows / 2 + 0.5) * ArenaMapLimits::CellSize;
    Candidate.Player0.Position = FVector2D(-Width / 2.0 + 150.0, Y);
    Candidate.Player1.Position = FVector2D( Width / 2.0 - 150.0, Y);
    return Commit(MoveTemp(Candidate), Error);
}

bool FArenaSandboxDraft::IsCellValid(FIntPoint Cell) const
{
    return Cell.X >= 0 && Cell.Y >= 0 &&
        Cell.X < Map.WidthCm / ArenaMapLimits::CellSize &&
        Cell.Y < Map.HeightCm / ArenaMapLimits::CellSize;
}
bool FArenaSandboxDraft::WorldToCell(FVector2D World, FIntPoint& Cell) const
{
    if (!FMath::IsFinite(World.X) || !FMath::IsFinite(World.Y) ||
        World.X < -Map.WidthCm/2 || World.X >= Map.WidthCm/2 ||
        World.Y < -Map.HeightCm/2 || World.Y >= Map.HeightCm/2) return false;
    Cell = FIntPoint(FMath::FloorToInt((World.X + Map.WidthCm/2)/ArenaMapLimits::CellSize),
                     FMath::FloorToInt((World.Y + Map.HeightCm/2)/ArenaMapLimits::CellSize));
    return IsCellValid(Cell);
}
FVector2D FArenaSandboxDraft::CellCenter(FIntPoint Cell) const
{
    return FVector2D(-Map.WidthCm/2 + (Cell.X+0.5)*ArenaMapLimits::CellSize,
                     -Map.HeightCm/2 + (Cell.Y+0.5)*ArenaMapLimits::CellSize);
}
int32 FArenaSandboxDraft::FreeId() const
{
    for (int32 Id = 1; Id <= ArenaMapLimits::MaxObstacles; ++Id)
        if (!Map.Obstacles.ContainsByPredicate([Id](const FArenaMapObstacle& O){ return O.Id == Id; }))
            return Id;
    return INDEX_NONE;
}
bool FArenaSandboxDraft::Commit(FArenaMapConfig&& Candidate, FString& Error)
{
    if (!FArenaMapRepository::ValidateDraft(Candidate, Error)) return false;
    Map = MoveTemp(Candidate);
    return true;
}
bool FArenaSandboxDraft::TryFixedRectangle(FIntPoint A, FIntPoint B,
    FArenaMapConfig& Candidate, FString& Error) const
{
    if (!IsCellValid(A) || !IsCellValid(B))
        return DraftError(Error, TEXT("Select cells inside the arena"));
    const int32 Id = FreeId();
    if (Id == INDEX_NONE) return DraftError(Error, TEXT("Obstacle limit reached"));
    Candidate = Map;
    FArenaMapObstacle O;
    O.Id = Id;
    O.Center = (CellCenter(A) + CellCenter(B)) * 0.5;
    O.HalfExtent = FVector2D((FMath::Abs(A.X-B.X)+1)*50.0, (FMath::Abs(A.Y-B.Y)+1)*50.0);
    Candidate.Obstacles.Add(O);
    return FArenaMapRepository::ValidateDraft(Candidate, Error);
}
bool FArenaSandboxDraft::AddFixed(FIntPoint A, FIntPoint B, FString& Error)
{
    FArenaMapConfig Candidate;
    if (!TryFixedRectangle(A,B,Candidate,Error)) return false;
    Map = MoveTemp(Candidate);
    return true;
}
bool FArenaSandboxDraft::AddMovable(FIntPoint Cell, FString& Error)
{
    if (!IsCellValid(Cell)) return DraftError(Error, TEXT("Select a cell inside the arena"));
    const int32 Id = FreeId();
    if (Id == INDEX_NONE) return DraftError(Error, TEXT("Obstacle limit reached"));
    FArenaMapConfig Candidate = Map;
    FArenaMapObstacle O;
    O.Id = Id;
    O.bMovable = true;
    O.Center = CellCenter(Cell);
    O.HalfExtent = FVector2D(40,40);
    Candidate.Obstacles.Add(O);
    return Commit(MoveTemp(Candidate), Error);
}
bool FArenaSandboxDraft::MoveSpawn(int32 Slot, FIntPoint Cell, FString& Error)
{
    if ((Slot != 0 && Slot != 1) || !IsCellValid(Cell))
        return DraftError(Error, TEXT("Select a valid spawn cell"));
    FArenaMapConfig Candidate = Map;
    (Slot == 0 ? Candidate.Player0 : Candidate.Player1).Position = CellCenter(Cell);
    return Commit(MoveTemp(Candidate), Error);
}
bool FArenaSandboxDraft::Erase(FVector2D World, FString& Error)
{
    FArenaMapConfig Candidate = Map;
    const int32 Index = Candidate.Obstacles.IndexOfByPredicate([World](const FArenaMapObstacle& O) {
        const FVector2D D = World - O.Center;
        return D.X >= -O.HalfExtent.X && D.X < O.HalfExtent.X &&
               D.Y >= -O.HalfExtent.Y && D.Y < O.HalfExtent.Y;
    });
    if (Index == INDEX_NONE) return DraftError(Error, TEXT("No obstacle at this position"));
    Candidate.Obstacles.RemoveAt(Index);
    return Commit(MoveTemp(Candidate), Error);
}
bool FArenaSandboxDraft::SetRandomCount(int32 Count, FString& Error)
{
    FArenaMapConfig Candidate = Map;
    Candidate.RandomBoxCount = Count;
    return Commit(MoveTemp(Candidate), Error);
}
bool FArenaSandboxDraft::Validate(FString& Error) const
{
    return FArenaMapRepository::ValidateDraft(Map, Error);
}
