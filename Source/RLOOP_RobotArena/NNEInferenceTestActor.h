// Local NNE smoke test for #67; deliberately independent of AArena.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "NNEInferenceTestActor.generated.h"

class UNNEModelData;

UCLASS()
class RLOOP_ROBOTARENA_API ANNEInferenceTestActor : public AActor
{
    GENERATED_BODY()

public:
    ANNEInferenceTestActor();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NNE Test")
    TObjectPtr<UNNEModelData> ModelAsset = nullptr;

    // Empty arrays mean all-zero inputs. Probe is channel-major, row-major within a channel.
    UPROPERTY(EditAnywhere, Category = "NNE Test|Inputs")
    TArray<float> ProbeInput;

    UPROPERTY(EditAnywhere, Category = "NNE Test|Inputs")
    TArray<float> VectorInput;

    // Optional PyTorch reference, in action-index order.
    UPROPERTY(EditAnywhere, Category = "NNE Test|Reference")
    TArray<float> ExpectedQValues;

    UPROPERTY(EditAnywhere, Category = "NNE Test|Reference", meta = (ClampMin = "0.0"))
    float AbsoluteTolerance = 0.0001f;

    UPROPERTY(EditAnywhere, Category = "NNE Test|Reference", meta = (ClampMin = "0.0"))
    float RelativeTolerance = 0.0001f;

    // Zero disables benchmarking. Warm-up and setup are excluded from timings.
    UPROPERTY(EditAnywhere, Category = "NNE Test|Benchmark", meta = (ClampMin = "0", ClampMax = "10000"))
    int32 BenchmarkRuns = 1000;

    UPROPERTY(EditAnywhere, Category = "NNE Test|Benchmark", meta = (ClampMin = "0", ClampMax = "1000"))
    int32 WarmupRuns = 10;

    // Opt-in for PIE and packaged Development builds; no tick or gameplay dependency.
    UPROPERTY(EditAnywhere, Category = "NNE Test")
    bool bRunOnBeginPlay = false;

    UFUNCTION(CallInEditor, BlueprintCallable, Category = "NNE Test")
    void RunInferenceTest();

protected:
    virtual void BeginPlay() override;
};
