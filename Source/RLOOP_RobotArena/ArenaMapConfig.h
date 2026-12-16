#pragma once

#include "CoreMinimal.h"
#include "CoreTypes.h"
#include "RobotAbilityConfig.h"
#include "ArenaMapConfig.generated.h"

USTRUCT(BlueprintType)
struct FArenaMapObstacle
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Obstacle", meta = (ClampMin = "0"))
    int32 Id = 0;

    UPROPERTY(EditAnywhere, Category = "Obstacle")
    bool bMovable = false;

    UPROPERTY(EditAnywhere, Category = "Obstacle")
    FVector2D Center = FVector2D::ZeroVector;

    UPROPERTY(EditAnywhere, Category = "Obstacle")
    FVector2D HalfExtent = FVector2D(50.0, 50.0);
};

UENUM(BlueprintType)
enum class ERloopControllerType : uint8
{
    Keyboard,
    TankTeacher UMETA(DisplayName = "Tank Teacher"),
    ScoutTeacher UMETA(DisplayName = "Scout Teacher"),
    RangedTeacher UMETA(DisplayName = "Ranged Teacher"),
    AI UMETA(DisplayName = "AI Model"),
    Replay UMETA(Hidden)
};

USTRUCT(BlueprintType)
struct FArenaRobotSpawn
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Spawn")
    ERloopControllerType ControllerType = ERloopControllerType::Keyboard;

    // Teachers always use their corresponding role ability configuration.
    UPROPERTY(EditAnywhere, Category = "Spawn", meta = (EditCondition = "ControllerType == ERloopControllerType::Keyboard || ControllerType == ERloopControllerType::AI", EditConditionHides))
    ERloopRobotType RobotType = ERloopRobotType::Tank;

    // Empty selects the highest compatible local numeric release.
    UPROPERTY(EditAnywhere, Category = "Spawn", meta = (EditCondition = "ControllerType == ERloopControllerType::AI", EditConditionHides))
    FString ModelId;

    UPROPERTY(EditAnywhere, Category = "Spawn")
    FVector2D Position = FVector2D::ZeroVector;
};

USTRUCT(BlueprintType)
struct FArenaMapConfig
{
    GENERATED_BODY()

    FArenaMapConfig();

    UPROPERTY(EditAnywhere, Category = "Map", meta = (ClampMin = "1"))
    double WidthCm = 1300.0;

    UPROPERTY(EditAnywhere, Category = "Map", meta = (ClampMin = "1"))
    double HeightCm = 1100.0;

    // Exactly two players; one struct for each spawn.
    UPROPERTY(EditAnywhere, Category = "Map")
    FArenaRobotSpawn Player0;

    UPROPERTY(EditAnywhere, Category = "Map")
    FArenaRobotSpawn Player1;

    // Array length determines the number of obstacles; no redundant count.
    UPROPERTY(EditAnywhere, Category = "Map")
    TArray<FArenaMapObstacle> Obstacles;

    // Extra movable boxes generated at match reset, in addition to Obstacles.
    UPROPERTY(EditAnywhere, Category = "Map", meta = (ClampMin = "0", ClampMax = "256"))
    int32 RandomBoxCount = 3;

    bool ToCore(rloop::MapConfig& Out, FString& Error) const;
};

