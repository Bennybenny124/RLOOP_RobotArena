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

UENUM(BlueprintType)
enum class ERloopComputerSource : uint8
{
    Teacher,
    AI
};

// Human slots are derived from mode; computer slots can use Teacher or AI.
USTRUCT(BlueprintType)
struct RLOOP_ROBOTARENA_API FArenaMatchSetup
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopMatchMode Mode = ERloopMatchMode::PvP;

    // Stable ID from the immutable, local map catalog.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    FString MapId = TEXT("default");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopRobotType Player0Role = ERloopRobotType::Tank;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopRobotType Player1Role = ERloopRobotType::Ranged;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopComputerSource Player0Computer = ERloopComputerSource::Teacher;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    ERloopComputerSource Player1Computer = ERloopComputerSource::Teacher;

    // Empty means highest compatible numeric version. Human/Teacher ignore IDs.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    FString Player0ModelId;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    FString Player1ModelId;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Match")
    bool bRecordMatch = true;

    bool Validate(FString& Error) const;
    bool Resolve(const FArenaMapConfig& BaseMap, FArenaMapConfig& Out, FString& Error) const;
};
