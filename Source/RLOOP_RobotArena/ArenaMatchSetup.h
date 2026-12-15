#pragma once

#include "CoreMinimal.h"
#include "ArenaMapConfig.h"
#include "ArenaMatchSetup.generated.h"

UENUM(BlueprintType)
enum class ERloopMatchMode : uint8
{
    PvP,
    PvC,
    CvC
};

// For now each computer slot uses the existing teacher for its selected role.
USTRUCT(BlueprintType)
struct RLOOP_ROBOTARENA_API FArenaMatchSetup
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopMatchMode Mode = ERloopMatchMode::PvP;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopRobotType Player0Role = ERloopRobotType::Tank;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopRobotType Player1Role = ERloopRobotType::Ranged;

    bool Validate(FString& Error) const;
    bool Resolve(const FArenaMapConfig& BaseMap, FArenaMapConfig& Out, FString& Error) const;
};
