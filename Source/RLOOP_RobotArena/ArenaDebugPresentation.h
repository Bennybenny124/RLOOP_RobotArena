#pragma once

#include "CoreMinimal.h"
#include "ArenaMapConfig.h"
#include "CoreTypes.h"

class AActor;
class UWorld;

// Temporary visual-only consumer. Never owns or advances the simulation.
class FArenaDebugPresentation
{
public:
    void Reset();
    void Update(double DeltaTime);
    void Consume(const rloop::EventV2& Event);
    void Draw(UWorld* World, const rloop::WorldStateV3& State,
              const rloop::ArenaConfig& MatchConfig,
              const std::array<ERloopControllerType, 2>& ControllerTypes,
              double DebugShapeHeightCm) const;
    static void ActivateCamera(AActor& Arena);

private:
    std::array<rloop::EventV2, 2> LastAttack{};
    std::array<rloop::EventV2, 2> LastRay{};
    std::array<double, 2> RaySeconds{};
};
