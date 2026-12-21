#if WITH_DEV_AUTOMATION_TESTS
#include "../Arena.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include <initializer_list>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaPresentationApiTest, "RLOOP.Arena.BlueprintPresentationAPI",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaPresentationApiTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("World"), World)) return false;
    AArena* Arena = World->SpawnActor<AArena>();
    if (!TestNotNull(TEXT("Arena"), Arena))
    {
        World->DestroyWorld(false);
        return false;
    }

    // Native default classes stand in for the authored BP children.
    TGuardValue<bool> QuarterTurn(GetMutableDefault<AArenaVisualActor>()->bAllowQuarterTurn, true);
    auto& Theme = Arena->VisualTheme;
    Theme.Tank = Theme.Scout = Theme.Ranged = ARobotVisual::StaticClass();
    Theme.WallTile = Theme.WallCorner = AArenaVisualActor::StaticClass();

    FArenaMapConfig Map;
    Map.Obstacles.Reset();
    Map.RandomBoxCount = 0;
    Map.Player0.ControllerType = Map.Player1.ControllerType = ERloopControllerType::Keyboard;
    Map.Player0.RobotType = ERloopRobotType::Tank;
    Map.Player1.RobotType = ERloopRobotType::Scout;
    Map.Player0.Position = FVector2D(-100.0, 0.0);
    Map.Player1.Position = FVector2D(100.0, 0.0);
    FRobotAbilitySet Abilities;

    TArray<FName> Notifications;
    TArray<int64> Generations;
    TArray<FArenaCombatEvent> Combat;
    Arena->TestPresentationObserver = [&](FName Name, int64 Generation, const TArray<FArenaCombatEvent>& Events)
    {
        Notifications.Add(Name);
        Generations.Add(Generation);
        if (Name == FName(TEXT("OnVisualSceneReady")))
        {
            TestTrue(TEXT("Ready observes both current actors"), IsValid(Arena->GetRobotVisual(0)) && IsValid(Arena->GetRobotVisual(1)));
            TestTrue(TEXT("Ready observes committed snapshot"), Arena->HasValidSnapshot());
            TestEqual(TEXT("Ready generation"), Generation, Arena->GetMatchGenerationId());
            TestFalse(TEXT("Reentrant restart rejected"), Arena->RestartMatch());
            Arena->StopMatch();
            TestTrue(TEXT("Reentrant stop rejected"), Arena->HasValidSnapshot());
        }
        if (Name == FName(TEXT("OnCombatEventsCommitted")))
        {
            Combat.Append(Events);
            Arena->AdvanceMatch(0.25, {});
        }
    };
    auto Expect = [&](std::initializer_list<const TCHAR*> Names)
    {
        TestEqual(TEXT("Notification count"), Notifications.Num(), static_cast<int32>(Names.size()));
        int32 Index = 0;
        for (const TCHAR* Name : Names)
        {
            if (Notifications.IsValidIndex(Index))
                TestEqual(TEXT("Notification order"), Notifications[Index], FName(Name));
            ++Index;
        }
        Notifications.Reset();
        Generations.Reset();
    };

    FRobotPresentationState State;
    State.CurrentHP = 42.0;
    TestFalse(TEXT("No snapshot"), Arena->TryGetRobotPresentationState(0, State));
    TestEqual(TEXT("Invalid output reset"), State.CurrentHP, 0.0);
    TestEqual(TEXT("No snapshot time"), Arena->GetSimulationTimeSeconds(), 0.0);
    TestTrue(TEXT("Start"), Arena->StartMatchWithConfig(Map, Abilities));
    Expect({TEXT("OnVisualSceneReady"), TEXT("OnMatchStateChanged")});
    TestTrue(TEXT("Tank snapshot"), Arena->TryGetRobotPresentationState(0, State));
    TestTrue(TEXT("Tank role"), State.RobotType == ERloopRobotType::Tank);
    TestTrue(TEXT("Spawn position"), State.Position.Equals(FVector(-100.0, 0.0, 0.0)));
    TestEqual(TEXT("HP in ordinary units"), State.CurrentHP, Abilities.Tank.MaxHP);
    TestEqual(TEXT("MaxHP in ordinary units"), State.MaxHP, Abilities.Tank.MaxHP);
    TestTrue(TEXT("Alive"), State.bIsAlive);
    TestTrue(TEXT("Scout snapshot"), Arena->TryGetRobotPresentationState(1, State));
    TestTrue(TEXT("Scout role"), State.RobotType == ERloopRobotType::Scout);
    TestFalse(TEXT("Invalid negative slot"), Arena->TryGetRobotPresentationState(-1, State));
    TestFalse(TEXT("Invalid high slot"), Arena->TryGetRobotPresentationState(2, State));
    TestFalse(TEXT("Invalid slot resets alive"), State.bIsAlive);

    const int64 FirstGeneration = Arena->GetMatchGenerationId();
    TWeakObjectPtr<ARobotVisual> OldRobot = Arena->GetRobotVisual(0);
    rloop::ActionsV2 Fire{};
    Fire[0] = rloop::encodeAction(0, 0, true);
    Fire[1] = Fire[0];
    Arena->AdvanceMatch(0.06, Fire);
    Expect({TEXT("OnCombatEventsCommitted")});
    TestEqual(TEXT("Reentrant advance rejected"), Arena->GetCurrentSnapshot().tick, uint64(3));
    TestEqual(TEXT("Six ordered attack attempts"), Combat.Num(), 6);
    for (int32 Index = 0; Index < Combat.Num(); ++Index)
    {
        const auto& E = Combat[Index];
        TestEqual(TEXT("Event tick"), E.Tick, int64(Index / 2 + 1));
        TestEqual(TEXT("Shooter slot"), E.PlayerSlot, Index % 2);
        TestEqual(TEXT("Target slot"), E.TargetSlot, 1 - Index % 2);
        TestTrue(TEXT("Attack type"), E.Type == EArenaCombatEventType::Attack);
        TestTrue(TEXT("Result"), E.AttackResult == (Index < 2 ? EArenaAttackResult::Hit : EArenaAttackResult::OnCooldown));
        TestEqual(TEXT("Actual damage"), E.ActualDamage, Index < 2 ? (Index == 0 ? Abilities.Tank.AttackDamage : Abilities.Scout.AttackDamage) : 0.0);
        TestEqual(TEXT("No healing"), E.HealedHP, 0.0);
    }
    TestTrue(TEXT("Post-attack state"), Arena->TryGetRobotPresentationState(0, State));
    TestEqual(TEXT("Damage converted"), State.CurrentHP, Abilities.Tank.MaxHP - Abilities.Scout.AttackDamage);
    TestTrue(TEXT("Cooldown conversion"), FMath::IsNearlyEqual(State.CooldownRemainingSeconds,
        static_cast<double>(Arena->GetCurrentSnapshot().robots[0].cooldownTicks) / Arena->GetCurrentSnapshot().tickRateHz));
    TestTrue(TEXT("Simulation time"), FMath::IsNearlyEqual(Arena->GetSimulationTimeSeconds(), 0.05));
    Arena->AdvanceMatch(0.0, Fire);
    Expect({});
    Arena->PauseMatch();
    Expect({TEXT("OnMatchStateChanged")});
    Arena->AdvanceMatch(0.25, Fire);
    Expect({});
    TestTrue(TEXT("Pause time frozen"), FMath::IsNearlyEqual(Arena->GetSimulationTimeSeconds(), 0.05));
    Arena->ResumeMatch();
    Expect({TEXT("OnMatchStateChanged")});

    Combat.Reset();
    for (int32 Index = 0; Index < 13; ++Index)
        Arena->AdvanceMatch(0.25, {});
    TestTrue(TEXT("Quiet period produces heal events"), Combat.Num() > 0);
    int64 LastHealTick = 0;
    for (const auto& E : Combat)
    {
        TestTrue(TEXT("Healing preserves tick order"), E.Tick >= LastHealTick);
        LastHealTick = E.Tick;
        TestTrue(TEXT("Healing event type"), E.Type == EArenaCombatEventType::Healed);
        TestEqual(TEXT("Heals own slot"), E.TargetSlot, E.PlayerSlot);
        TestTrue(TEXT("Positive healed HP"), E.HealedHP > 0.0);
        TestEqual(TEXT("Healing carries no damage"), E.ActualDamage, 0.0);
        TestTrue(TEXT("Healing has no attack result"), E.AttackResult == EArenaAttackResult::None);
    }
    rloop::ActionsV2 Move{};
    Move[0] = rloop::encodeAction(1, 0, false);
    Arena->AdvanceMatch(0.02, Move);
    TestTrue(TEXT("Movement snapshot"), Arena->TryGetRobotPresentationState(0, State));
    TestTrue(TEXT("Realized velocity"), FMath::IsNearlyEqual(State.Velocity.X, Abilities.Tank.MoveSpeedCmPerSecond));
    TestEqual(TEXT("Ground-plane velocity"), State.Velocity.Z, 0.0);
    Notifications.Reset();
    Generations.Reset();

    TestTrue(TEXT("Restart"), Arena->RestartMatch());
    if (Generations.Num() == 2)
    {
        TestEqual(TEXT("Cleared old generation"), Generations[0], FirstGeneration);
        TestEqual(TEXT("Ready new generation"), Generations[1], Arena->GetMatchGenerationId());
    }
    Expect({TEXT("OnVisualSceneCleared"), TEXT("OnVisualSceneReady")});
    TestFalse(TEXT("Old robot invalid"), OldRobot.IsValid());
    TestTrue(TEXT("Generation changed"), FirstGeneration != Arena->GetMatchGenerationId());
    TestEqual(TEXT("Restart time"), Arena->GetSimulationTimeSeconds(), 0.0);

    // A visual failure does not invalidate the new Core match or emit Ready.
    Theme.WallTile = nullptr;
    TestTrue(TEXT("Core survives missing visual"), Arena->RestartMatch());
    Expect({TEXT("OnVisualSceneCleared")});
    TestTrue(TEXT("Snapshot still valid"), Arena->HasValidSnapshot());
    TestFalse(TEXT("Scene missing"), Arena->HasVisualScene());
    TestFalse(TEXT("Missing visual diagnostic"), Arena->GetVisualError().IsEmpty());
    Arena->StopMatch();
    Expect({TEXT("OnMatchStateChanged")});
    TestFalse(TEXT("Stopped snapshot invalid"), Arena->TryGetRobotPresentationState(0, State));

    Theme.WallTile = AArenaVisualActor::StaticClass();
    TestTrue(TEXT("Restart after stop"), Arena->RestartMatch());
    Expect({TEXT("OnVisualSceneReady"), TEXT("OnMatchStateChanged")});
    FArenaMapConfig Invalid = Map;
    Invalid.WidthCm = -1.0;
    AddExpectedError(TEXT("Match start failed"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("Invalid start"), Arena->StartMatchWithConfig(Invalid, Abilities));
    Expect({TEXT("OnVisualSceneCleared"), TEXT("OnMatchStateChanged")});
    TestFalse(TEXT("Failed start invalidates snapshot"), Arena->HasValidSnapshot());
    TestTrue(TEXT("Recover captured match"), Arena->RestartMatch());
    Expect({TEXT("OnVisualSceneReady"), TEXT("OnMatchStateChanged")});

    rloop::ActionsV2 InvalidActions{};
    InvalidActions[0].value = -1;
    AddExpectedError(TEXT("Core step failed"), EAutomationExpectedErrorFlags::Contains, 1);
    Arena->AdvanceMatch(0.02, InvalidActions);
    Expect({TEXT("OnMatchStateChanged")});
    TestTrue(TEXT("Failed step keeps scene"), Arena->HasVisualScene());
    TestTrue(TEXT("Failed step keeps snapshot"), Arena->HasValidSnapshot());

    FRobotAbilitySet Lethal = Abilities;
    Lethal.Tank.AttackDamage = Abilities.Scout.MaxHP;
    TestTrue(TEXT("Start terminal fixture"), Arena->StartMatchWithConfig(Map, Lethal));
    Expect({TEXT("OnVisualSceneCleared"), TEXT("OnVisualSceneReady"), TEXT("OnMatchStateChanged")});
    Arena->AdvanceMatch(0.02, Fire);
    Expect({TEXT("OnCombatEventsCommitted"), TEXT("OnMatchStateChanged")});
    TestTrue(TEXT("Terminal state"), Arena->GetMatchState() == EArenaMatchState::Finished);
    TestTrue(TEXT("Dead robot snapshot"), Arena->TryGetRobotPresentationState(1, State));
    TestFalse(TEXT("Dead robot not alive"), State.bIsAlive);
    Arena->AdvanceMatch(0.25, Fire);
    Expect({});
    Arena->StopMatch();
    Expect({TEXT("OnVisualSceneCleared"), TEXT("OnMatchStateChanged")});
    // Isolate the presentation contract from Core results and asset layout.
    Arena->bEnableVisualPresentation = false;
    FArenaMapConfig RayMap = Map;
    RayMap.Player0.Position = FVector2D(-300.0, 0.0);
    RayMap.Player1.Position = FVector2D(300.0, 0.0);
    FArenaMapObstacle Near;
    Near.Id = 1;
    Near.Center = FVector2D(-100.0, 0.0);
    Near.HalfExtent = FVector2D(50.0, 50.0);
    FArenaMapObstacle Far = Near;
    Far.Id = 2;
    Far.Center = FVector2D(100.0, 0.0);
    FRobotAbilitySet RayAbilities = Abilities;
    rloop::ActionsV2 SoloFire{};
    SoloFire[0] = Fire[0];

    auto CheckRay = [&](double Range, EArenaAttackResult VisualResult,
                        rloop::AttackResult CoreResult, double EndX)
    {
        RayAbilities.Tank.AttackRangeCm = Range;
        Combat.Reset();
        if (!TestTrue(TEXT("Start ray fixture"), Arena->StartMatchWithConfig(RayMap, RayAbilities)))
            return;
        Expect({TEXT("OnMatchStateChanged")});
        Arena->AdvanceMatch(0.04, SoloFire);
        Expect({TEXT("OnCombatEventsCommitted")});
        TestEqual(TEXT("Shot and cooldown attempt"), Combat.Num(), 2);
        if (Combat.Num() == 2)
        {
            TestTrue(TEXT("Visual attack result"), Combat[0].AttackResult == VisualResult);
            TestTrue(TEXT("Visual ray origin"), Combat[0].From.Equals(FVector(-300.0, 0.0, 0.0)));
            TestTrue(TEXT("Visual ray endpoint"), Combat[0].To.Equals(FVector(EndX, 0.0, 0.0)));
            TestTrue(TEXT("Beam stays within range"),
                FVector::Dist(Combat[0].From, Combat[0].To) <= Range + UE_KINDA_SMALL_NUMBER);
            TestEqual(TEXT("Zero visual damage"), Combat[0].ActualDamage, 0.0);
            TestTrue(TEXT("Cooldown remains unchanged"), Combat[1].AttackResult == EArenaAttackResult::OnCooldown);
            TestTrue(TEXT("Cooldown has no ray"), Combat[1].From.Equals(Combat[1].To));
        }
        const auto& Ticks = Arena->GetAdvancedTicks();
        TestEqual(TEXT("Two raw ticks"), static_cast<int32>(Ticks.size()), 2);
        if (!Ticks.empty())
        {
            int32 Attacks = 0;
            for (const auto& Event : Ticks.front().Events)
            {
                if (Event.kind != rloop::EventKind::Attack) continue;
                ++Attacks;
                TestTrue(TEXT("Raw Core classification is unchanged"), Event.resultCode == CoreResult);
                TestEqual(TEXT("Raw damage is zero"), Event.actualDamage, rloop::Hp(0));
                const double RawEndX = CoreResult == rloop::AttackResult::OutOfRange ? -300.0 + Range : EndX;
                TestTrue(TEXT("Raw Core ray is unchanged"), FMath::IsNearlyEqual(Event.to.x, RawEndX));
            }
            TestEqual(TEXT("One raw fired attack"), Attacks, 1);
        }
        TestTrue(TEXT("Target state"), Arena->TryGetRobotPresentationState(1, State));
        TestEqual(TEXT("Target HP unchanged"), State.CurrentHP, RayAbilities.Scout.MaxHP);
        TestTrue(TEXT("Shooter state"), Arena->TryGetRobotPresentationState(0, State));
        TestTrue(TEXT("Shot consumes cooldown"), State.CooldownRemainingSeconds > 0.0);
        Arena->StopMatch();
        Expect({TEXT("OnMatchStateChanged")});
    };

    // Near and Far begin 150 and 350 cm from the shooter. Contact at range counts.
    RayMap.Obstacles = {Far, Near};
    CheckRay(100.0, EArenaAttackResult::OutOfRange, rloop::AttackResult::OutOfRange, -200.0);
    CheckRay(150.0, EArenaAttackResult::Blocked, rloop::AttackResult::OutOfRange, -150.0);
    CheckRay(250.0, EArenaAttackResult::Blocked, rloop::AttackResult::OutOfRange, -150.0);
    CheckRay(400.0, EArenaAttackResult::Blocked, rloop::AttackResult::OutOfRange, -150.0);
    CheckRay(700.0, EArenaAttackResult::Blocked, rloop::AttackResult::Blocked, -150.0);
    RayMap.Obstacles.Reset();
    CheckRay(100.0, EArenaAttackResult::OutOfRange, rloop::AttackResult::OutOfRange, -200.0);
    Near.bMovable = true;
    Near.HalfExtent = FVector2D(40.0, 40.0);
    RayMap.Obstacles = {Near};
    CheckRay(250.0, EArenaAttackResult::OutOfRange, rloop::AttackResult::OutOfRange, -50.0);

    // Two fired shots in one advance, while the target moves: each endpoint
    // must follow its own committed ray. Keep the cover in range for both ticks.
    Near.bMovable = false;
    Near.HalfExtent = FVector2D(50.0, 50.0);
    RayMap.Obstacles = {Near};
    RayAbilities.Tank.AttackRangeCm = 250.0;
    RayAbilities.Tank.CooldownMs = 1;
    RayAbilities.Scout.MoveSpeedCmPerSecond = 300.0;
    Combat.Reset();
    TestTrue(TEXT("Start moving target fixture"), Arena->StartMatchWithConfig(RayMap, RayAbilities));
    Expect({TEXT("OnMatchStateChanged")});
    SoloFire[1] = rloop::encodeAction(0, 1, false);
    Arena->AdvanceMatch(0.04, SoloFire);
    Expect({TEXT("OnCombatEventsCommitted")});
    TestEqual(TEXT("Two fired moving-target events"), Combat.Num(), 2);
    if (Combat.Num() == 2)
    {
        TestTrue(TEXT("First tick blocked"), Combat[0].AttackResult == EArenaAttackResult::Blocked);
        TestTrue(TEXT("Second tick blocked"), Combat[1].AttackResult == EArenaAttackResult::Blocked);
        TestTrue(TEXT("First tick contact"), Combat[0].To.Equals(FVector(-150.0, 1.25, 0.0)));
        TestTrue(TEXT("Second tick contact"), Combat[1].To.Equals(FVector(-150.0, 2.5, 0.0)));
    }
    Arena->StopMatch();
    Expect({TEXT("OnMatchStateChanged")});
    Arena->TestPresentationObserver = nullptr;
    World->DestroyWorld(false);
    return true;
}
#endif
