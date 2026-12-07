// Editor fixtures for the public FSD-Template resupply class and state enum.
// Cooked Blueprint pin references resolve to the game's fields at runtime.
#pragma once

#include "GameFramework/Actor.h"
#include "Curves/CurveFloat.h"
#include "StockPods.generated.h"

UENUM(BlueprintType)
enum class ERessuplyPodState : uint8
{
    ReadyToDrop,
    Dropping,
    Landed,
    Idle
};

UCLASS(Blueprintable)
class ARessuplyPod : public AActor
{
    GENERATED_BODY()

public:
    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    float DropDelay = 0.0f;

    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    float DropHeight = 0.0f;

    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    FVector TargetLocation = FVector::ZeroVector;

    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    ERessuplyPodState State = ERessuplyPodState::ReadyToDrop;

    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    float TargetDropTime = 0.0f;

    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    float ServerDropProgress = 0.0f;

    UPROPERTY(BlueprintReadWrite, EditAnywhere)
    UCurveFloat* DropCurve = nullptr;

    // The Shipping fixture calls the original placement method on the game-side class.
    UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, meta=(WorldContext="WorldContextObject"))
    static AActor* DropToTarget(UObject* WorldContextObject, TSubclassOf<ARessuplyPod> podClass,
        const FVector& Location, AActor* requester)
    {
        return nullptr;
    }
};
