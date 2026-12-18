#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "RloopArenaGameMode.generated.h"

// A fixed view does not need a flying DefaultPawn. Only the native
// observer session spawns that class, and destroys it when leaving.
UCLASS()
class RLOOP_ROBOTARENA_API ARloopArenaGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ARloopArenaGameMode();
};
