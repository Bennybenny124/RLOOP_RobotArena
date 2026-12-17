#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaSandboxDraft.h"
#include "../ArenaMapRepository.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSandboxDraftTest, "RLOOP.Arena.SandboxDraft",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSandboxDraftTest::RunTest(const FString&)
{
    FArenaSandboxDraft D;
    FString Error;
    TestTrue(TEXT("Default blank valid"), D.Validate(Error));
    TestEqual(TEXT("Empty obstacles"), D.Get().Obstacles.Num(), 0);
    TestFalse(TEXT("Oversize rejected"), D.Resize(1600,1100,Error));
    TestFalse(TEXT("Off-grid rejected"), D.Resize(1001,700,Error));
    TestTrue(TEXT("Even grid valid"), D.Resize(1000,800,Error));
    FIntPoint Cell;
    TestTrue(TEXT("Negative boundary belongs to first cell"), D.WorldToCell(FVector2D(-500,-400),Cell));
    TestEqual(TEXT("First cell"), Cell, FIntPoint(0,0));
    TestFalse(TEXT("Positive boundary outside"), D.WorldToCell(FVector2D(500,0),Cell));
    TestTrue(TEXT("Reversed rectangle"), D.AddFixed(FIntPoint(4,2), FIntPoint(2,1), Error));
    TestEqual(TEXT("One Core obstacle"), D.Get().Obstacles.Num(), 1);
    if (D.Get().Obstacles.IsEmpty()) return false;
    TestEqual(TEXT("3x2 half extent"), D.Get().Obstacles[0].HalfExtent, FVector2D(150,100));
    TestFalse(TEXT("Overlap rejected"), D.AddFixed(FIntPoint(3,1),FIntPoint(3,1),Error));
    TestFalse(TEXT("Spawn overlap rejected"), D.MoveSpawn(0,FIntPoint(3,1),Error));
    TestTrue(TEXT("Movable box"), D.AddMovable(FIntPoint(0,0),Error));
    TestFalse(TEXT("Obstacle overlap rejected"), D.AddMovable(FIntPoint(0,0),Error));
    TestTrue(TEXT("Erase full rectangle"), D.Erase(D.CellCenter(FIntPoint(4,2)),Error));
    TestEqual(TEXT("Only box remains"), D.Get().Obstacles.Num(),1);
    TestFalse(TEXT("Too many random boxes rejected"), D.SetRandomCount(256,Error));
    TestTrue(TEXT("Resize resets obstacles"), D.Resize(1500,1300,Error));
    TestEqual(TEXT("Resize clears"), D.Get().Obstacles.Num(),0);
    TestTrue(TEXT("New grid valid"), D.Validate(Error));
    return true;
}
#endif
