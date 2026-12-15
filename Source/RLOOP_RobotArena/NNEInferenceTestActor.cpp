#include "NNEInferenceTestActor.h"

#include "HAL/PlatformTime.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeCPU.h"
#include "NNETypes.h"

#include <limits>

DEFINE_LOG_CATEGORY_STATIC(LogRloopNNE, Log, All);

namespace
{
constexpr int32 ProbeCount = 2 * 25 * 25;
constexpr int32 VectorCount = 16;
constexpr int32 ActionCount = 18;
const TCHAR* RuntimeName = TEXT("NNERuntimeORTCpu");

template <typename Dimension, typename ExpectedDimension>
bool MatchesShape(TConstArrayView<Dimension> Actual, TConstArrayView<ExpectedDimension> Expected)
{
    if (Actual.Num() != Expected.Num())
    {
        return false;
    }
    for (int32 Index = 0; Index < Actual.Num(); ++Index)
    {
        if (static_cast<int64>(Actual[Index]) != static_cast<int64>(Expected[Index]))
        {
            return false;
        }
    }
    return true;
}

bool CheckTensor(const UE::NNE::FTensorDesc& Desc, TConstArrayView<int32> Expected)
{
    const auto Actual = Desc.GetShape().GetData();
    FString Dimensions;
    for (const int32 Dim : Actual)
    {
        if (!Dimensions.IsEmpty())
        {
            Dimensions += TEXT(", ");
        }
        Dimensions += FString::FromInt(Dim);
    }
    UE_LOG(LogRloopNNE, Display, TEXT("Tensor '%s': [%s], dtype=%d"),
        *Desc.GetName(), *Dimensions, static_cast<int32>(Desc.GetDataType()));

    if (Desc.GetDataType() != decltype(Desc.GetDataType())::Float ||
        !MatchesShape(Actual, Expected))
    {
        UE_LOG(LogRloopNNE, Error, TEXT("Tensor '%s' must have the expected fixed FP32 shape."),
            *Desc.GetName());
        return false;
    }
    return true;
}

bool FillInput(const TArray<float>& Source, int32 Count, bool bBinary,
               const TCHAR* Name, TArray<float>& Destination)
{
    if (Source.IsEmpty())
    {
        Destination.Init(0.0f, Count);
        return true;
    }
    if (Source.Num() != Count)
    {
        UE_LOG(LogRloopNNE, Error, TEXT("%s has %d values; expected %d or an empty array."),
            Name, Source.Num(), Count);
        return false;
    }
    for (const float Value : Source)
    {
        if (!FMath::IsFinite(Value) || (bBinary && Value != 0.0f && Value != 1.0f))
        {
            UE_LOG(LogRloopNNE, Error, TEXT("%s contains an invalid value."), Name);
            return false;
        }
    }
    Destination = Source;
    return true;
}

int32 ArgMax(const TArray<float>& Values)
{
    int32 Best = 0;
    for (int32 Index = 1; Index < Values.Num(); ++Index)
    {
        // First index wins a tie, matching torch.argmax.
        if (Values[Index] > Values[Best])
        {
            Best = Index;
        }
    }
    return Best;
}

bool AllFinite(const TArray<float>& Values)
{
    for (const float Value : Values)
    {
        if (!FMath::IsFinite(Value))
        {
            return false;
        }
    }
    return true;
}
} // namespace

ANNEInferenceTestActor::ANNEInferenceTestActor()
{
    PrimaryActorTick.bCanEverTick = false;
}

void ANNEInferenceTestActor::BeginPlay()
{
    Super::BeginPlay();
    if (bRunOnBeginPlay)
    {
        RunInferenceTest();
    }
}

void ANNEInferenceTestActor::RunInferenceTest()
{
    using namespace UE::NNE;

    UE_LOG(LogRloopNNE, Display, TEXT("BEGIN NNE inference test; runtime=%s"), RuntimeName);
    if (!IsValid(ModelAsset.Get()))
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: assign a local NNE Model Data asset to Model Asset."));
        return;
    }
    UE_LOG(LogRloopNNE, Display, TEXT("Model asset: %s"), *ModelAsset->GetPathName());

    TArray<float> Probe;
    TArray<float> Vector;
    if (!FillInput(ProbeInput, ProbeCount, true, TEXT("Probe Input"), Probe) ||
        !FillInput(VectorInput, VectorCount, false, TEXT("Vector Input"), Vector))
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: invalid test inputs."));
        return;
    }
    if (!ExpectedQValues.IsEmpty() &&
        (ExpectedQValues.Num() != ActionCount || !AllFinite(ExpectedQValues) ||
         !FMath::IsFinite(AbsoluteTolerance) || !FMath::IsFinite(RelativeTolerance) ||
         AbsoluteTolerance < 0 || RelativeTolerance < 0))
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: invalid reference Q-values or tolerance."));
        return;
    }

    const auto Runtime = GetRuntime<INNERuntimeCPU>(FString(RuntimeName));
    if (!Runtime.IsValid())
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: CPU runtime unavailable; check NNERuntimeORT plugin/platform."));
        return;
    }
    auto CanCreate = Runtime->CanCreateModelCPU(ModelAsset);
    if (CanCreate != decltype(CanCreate)::Ok)
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: CanCreateModelCPU returned %d; check asset import/cook and ONNX operators."),
            static_cast<int32>(CanCreate));
        return;
    }
    const auto Model = Runtime->CreateModelCPU(ModelAsset);
    if (!Model.IsValid())
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: CreateModelCPU failed."));
        return;
    }
    const auto Instance = Model->CreateModelInstanceCPU();
    if (!Instance.IsValid())
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: CreateModelInstanceCPU failed."));
        return;
    }

    const auto InputDescs = Instance->GetInputTensorDescs();
    const auto OutputDescs = Instance->GetOutputTensorDescs();
    if (InputDescs.Num() != 2 || OutputDescs.Num() != 1)
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: expected 2 inputs and 1 output, got %d and %d."),
            InputDescs.Num(), OutputDescs.Num());
        return;
    }

    const TArray<int32> ProbeDims{1, 2, 25, 25};
    const TArray<int32> VectorDims{1, 16};
    const TArray<int32> OutputDims{1, ActionCount};
    const TArray<uint32> ConcreteOutputDims{1, ActionCount};
    TArray<FTensorShape> InputShapes;
    TArray<FTensorBindingCPU> Inputs;
    bool bFoundProbe = false;
    bool bFoundVector = false;
    // NNE binds tensors by descriptor order, not our desired order.
    for (const FTensorDesc& Desc : InputDescs)
    {
        if (Desc.GetName() == TEXT("probe") && !bFoundProbe)
        {
            if (!CheckTensor(Desc, MakeArrayView(ProbeDims)))
            {
                return;
            }
            bFoundProbe = true;
            InputShapes.Add(FTensorShape::MakeFromSymbolic(Desc.GetShape()));
            FTensorBindingCPU Binding{};
            Binding.Data = Probe.GetData();
            Binding.SizeInBytes = uint64(Probe.Num()) * sizeof(float);
            Inputs.Add(Binding);
        }
        else if (Desc.GetName() == TEXT("vec") && !bFoundVector)
        {
            if (!CheckTensor(Desc, MakeArrayView(VectorDims)))
            {
                return;
            }
            bFoundVector = true;
            InputShapes.Add(FTensorShape::MakeFromSymbolic(Desc.GetShape()));
            FTensorBindingCPU Binding{};
            Binding.Data = Vector.GetData();
            Binding.SizeInBytes = uint64(Vector.Num()) * sizeof(float);
            Inputs.Add(Binding);
        }
        else
        {
            UE_LOG(LogRloopNNE, Error, TEXT("FAIL: unexpected/duplicate input '%s'. Expected probe and vec."),
                *Desc.GetName());
            return;
        }
    }
    if (!bFoundProbe || !bFoundVector || OutputDescs[0].GetName() != TEXT("q_values"))
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: expected inputs probe, vec and output q_values."));
        return;
    }
    if (!CheckTensor(OutputDescs[0], MakeArrayView(OutputDims)))
    {
        return;
    }

    auto ShapeStatus = Instance->SetInputTensorShapes(InputShapes);
    if (ShapeStatus != decltype(ShapeStatus)::Ok)
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: SetInputTensorShapes returned %d."),
            static_cast<int32>(ShapeStatus));
        return;
    }
    const auto Resolved = Instance->GetOutputTensorShapes();
    if (Resolved.Num() != 1 ||
        !MatchesShape(Resolved[0].GetData(), TConstArrayView<uint32>(ConcreteOutputDims)))
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: runtime did not resolve output shape to [1,18]."));
        return;
    }

    TArray<float> QValues;
    QValues.Init(std::numeric_limits<float>::quiet_NaN(), ActionCount);
    TArray<FTensorBindingCPU> Outputs;
    FTensorBindingCPU OutputBinding{};
    OutputBinding.Data = QValues.GetData();
    OutputBinding.SizeInBytes = uint64(QValues.Num()) * sizeof(float);
    Outputs.Add(OutputBinding);

    const auto Run = [&]() -> bool
    {
        auto Status = Instance->RunSync(Inputs, Outputs);
        if (Status != decltype(Status)::Ok)
        {
            UE_LOG(LogRloopNNE, Error, TEXT("FAIL: RunSync returned %d."), static_cast<int32>(Status));
            return false;
        }
        if (!AllFinite(QValues))
        {
            UE_LOG(LogRloopNNE, Error, TEXT("FAIL: output contains NaN/Inf or unwritten values."));
            return false;
        }
        return true;
    };

    if (!Run())
    {
        return;
    }
    const int32 Action = ArgMax(QValues);
    for (int32 Index = 0; Index < QValues.Num(); ++Index)
    {
        UE_LOG(LogRloopNNE, Display, TEXT("Q[%02d] = %.9g"), Index, double(QValues[Index]));
    }
    UE_LOG(LogRloopNNE, Display, TEXT("Argmax action = %d"), Action);

    bool bReferencePassed = true;
    if (ExpectedQValues.IsEmpty())
    {
        UE_LOG(LogRloopNNE, Display, TEXT("Reference comparison: NOT RUN (no reference supplied)."));
    }
    else
    {
        double MaxAbsError = 0.0;
        for (int32 Index = 0; Index < ActionCount; ++Index)
        {
            const double Expected = ExpectedQValues[Index];
            const double Error = FMath::Abs(double(QValues[Index]) - Expected);
            MaxAbsError = FMath::Max(MaxAbsError, Error);
            if (Error > double(AbsoluteTolerance) + double(RelativeTolerance) * FMath::Abs(Expected))
            {
                bReferencePassed = false;
                UE_LOG(LogRloopNNE, Warning, TEXT("Reference mismatch Q[%d]: expected %.9g, got %.9g"),
                    Index, Expected, double(QValues[Index]));
            }
        }
        const int32 ExpectedAction = ArgMax(ExpectedQValues);
        bReferencePassed = bReferencePassed && Action == ExpectedAction;
        UE_LOG(LogRloopNNE, Display, TEXT("Reference comparison: %s; max abs error=%.9g; reference action=%d"),
            bReferencePassed ? TEXT("PASS") : TEXT("FAIL"), MaxAbsError, ExpectedAction);
    }

    const int32 Runs = FMath::Clamp(BenchmarkRuns, 0, 10000);
    if (Runs > 0)
    {
        const int32 Warmups = FMath::Clamp(WarmupRuns, 0, 1000);
        for (int32 Index = 0; Index < Warmups; ++Index)
        {
            if (!Run())
            {
                return;
            }
        }
        TArray<double> TimesMs;
        TimesMs.Reserve(Runs);
        double TotalMs = 0.0;
        for (int32 Index = 0; Index < Runs; ++Index)
        {
            const double Start = FPlatformTime::Seconds();
            auto Status = Instance->RunSync(Inputs, Outputs);
            const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
            if (Status != decltype(Status)::Ok || !AllFinite(QValues))
            {
                UE_LOG(LogRloopNNE, Error, TEXT("FAIL: benchmark run %d failed (status %d or invalid output)."),
                    Index, static_cast<int32>(Status));
                return;
            }
            TimesMs.Add(Ms);
            TotalMs += Ms;
        }
        TimesMs.Sort();
        const int32 P95Index = FMath::Clamp(FMath::CeilToInt(0.95 * Runs) - 1, 0, Runs - 1);
        UE_LOG(LogRloopNNE, Display,
            TEXT("Benchmark: %d runs (%d warmups), RunSync ms min=%.4f mean=%.4f p95=%.4f max=%.4f"),
            Runs, Warmups, TimesMs[0], TotalMs / Runs, TimesMs[P95Index], TimesMs.Last());
    }

    if (bReferencePassed)
    {
        UE_LOG(LogRloopNNE, Display, TEXT("PASS: NNE inference smoke test%s."),
            ExpectedQValues.IsEmpty() ? TEXT(" (reference parity not tested)") : TEXT(" and supplied reference"));
    }
    else
    {
        UE_LOG(LogRloopNNE, Error, TEXT("FAIL: reference parity; inspect Q-value errors and near-ties."));
    }
}
