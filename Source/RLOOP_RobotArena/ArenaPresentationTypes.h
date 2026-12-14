#pragma once

#include "CoreMinimal.h"
#include "RobotAbilityConfig.h"
#include "ArenaPresentationTypes.generated.h"

// UE-only value copies of committed Core data. Never write back to Core.
USTRUCT(BlueprintType)
struct RLOOP_ROBOTARENA_API FRobotPresentationState
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    ERloopRobotType RobotType = ERloopRobotType::Tank;

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    FVector Position = FVector::ZeroVector;

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    FVector Velocity = FVector::ZeroVector;

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    double CurrentHP = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    double MaxHP = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    double CooldownRemainingSeconds = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Robot")
    bool bIsAlive = false;
};

UENUM(BlueprintType)
enum class EArenaCombatEventType : uint8
{
    Attack, Healed
};

UENUM(BlueprintType)
enum class EArenaAttackResult : uint8
{
    None, OnCooldown, OutOfRange, Blocked, Reduced, Hit
};

USTRUCT(BlueprintType)
struct RLOOP_ROBOTARENA_API FArenaCombatEvent
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    int64 Tick = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    EArenaCombatEventType Type = EArenaCombatEventType::Attack;

    // Shooter for Attack; healed robot for Healed.
    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    int32 PlayerSlot = INDEX_NONE;

    // Opposing slot for Attack (including attempts); self for Healed.
    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    int32 TargetSlot = INDEX_NONE;

    // Presentation result: fixed cover on an out-of-range ray takes priority here only.
    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    EArenaAttackResult AttackResult = EArenaAttackResult::None;

    // Committed ground-plane endpoints in cm, not mesh sockets; for Blocked,
    // To is the nearest fixed-cover entry, even beyond the nominal attack range.
    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    FVector From = FVector::ZeroVector;

    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    FVector To = FVector::ZeroVector;

    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    double ActualDamage = 0.0;

    UPROPERTY(BlueprintReadOnly, Category = "Combat")
    double HealedHP = 0.0;
};
