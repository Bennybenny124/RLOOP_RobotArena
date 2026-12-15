#include "RloopNNEController.h"
#include "CorePolicy.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeCPU.h"
#include "NNETypes.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogRloopAI, Log, All);

namespace
{
using namespace UE::NNE;
constexpr int32 RloopAIActionCount = 18;
template <typename A, typename B>
bool RloopAIShapeMatches(TConstArrayView<A> Actual, TConstArrayView<B> Expected)
{
    if (Actual.Num() != Expected.Num()) return false;
    for (int32 I = 0; I < Actual.Num(); ++I)
        if (static_cast<int64>(Actual[I]) != static_cast<int64>(Expected[I])) return false;
    return true;
}
bool RloopAIDescMatches(const FTensorDesc& Desc, TConstArrayView<int32> Expected)
{
    return Desc.GetDataType() == decltype(Desc.GetDataType())::Float &&
        RloopAIShapeMatches(Desc.GetShape().GetData(), Expected);
}
int32 RloopAIArgmax(const TArray<float>& Values)
{
    int32 Best = 0;
    for (int32 I = 1; I < Values.Num(); ++I)
        if (Values[I] > Values[Best]) Best = I;
    return Best;
}

class FRloopNNEPolicy final : public rloop::Policy
{
public:
    bool Initialize(const FRloopModelRelease& Release, FString& Error)
    {
        Id = Release.Id;
        Asset.Reset(Cast<UNNEModelData>(FSoftObjectPath(Release.AssetPath).TryLoad()));
        if (!IsValid(Asset.Get())) return Fail(Error, TEXT("Missing NNE Model Data asset"));
        const auto Runtime = GetRuntime<INNERuntimeCPU>(FString(TEXT("NNERuntimeORTCpu")));
        if (!Runtime.IsValid()) return Fail(Error, TEXT("NNERuntimeORTCpu unavailable"));
        auto CanCreate = Runtime->CanCreateModelCPU(Asset.Get());
        if (CanCreate != decltype(CanCreate)::Ok) return Fail(Error, TEXT("CanCreateModelCPU failed"));
        Model = Runtime->CreateModelCPU(Asset.Get());
        if (!Model.IsValid()) return Fail(Error, TEXT("CreateModelCPU failed"));
        Instance = Model->CreateModelInstanceCPU();
        if (!Instance.IsValid()) return Fail(Error, TEXT("CreateModelInstanceCPU failed"));

        const auto InputDescs = Instance->GetInputTensorDescs();
        const auto OutputDescs = Instance->GetOutputTensorDescs();
        const TArray<int32> ProbeDims{1, 2, 25, 25}, VectorDims{1, 16}, OutputDims{1, RloopAIActionCount};
        const TArray<uint32> ConcreteOutputDims{1, RloopAIActionCount};
        if (InputDescs.Num() != 2 || OutputDescs.Num() != 1 ||
            OutputDescs[0].GetName() != TEXT("q_values") ||
            !RloopAIDescMatches(OutputDescs[0], MakeArrayView(OutputDims)))
            return Fail(Error, TEXT("Incompatible output tensor contract"));

        Probe.Init(0.f, static_cast<int32>(rloop::ObservationV1::probeCells));
        Vector.Init(0.f, static_cast<int32>(rloop::ObservationV1::vecSize));
        QValues.Init(0.f, RloopAIActionCount);
        TArray<FTensorShape> Shapes;
        bool bProbe = false, bVector = false;
        for (const auto& Desc : InputDescs)
        {
            TArray<float>* Buffer = nullptr;
            if (Desc.GetName() == TEXT("probe") && !bProbe && RloopAIDescMatches(Desc, MakeArrayView(ProbeDims)))
            {
                bProbe = true;
                Buffer = &Probe;
            }
            else if (Desc.GetName() == TEXT("vec") && !bVector && RloopAIDescMatches(Desc, MakeArrayView(VectorDims)))
            {
                bVector = true;
                Buffer = &Vector;
            }
            else return Fail(Error, TEXT("Incompatible input tensor contract"));
            Shapes.Add(FTensorShape::MakeFromSymbolic(Desc.GetShape()));
            FTensorBindingCPU Binding{};
            Binding.Data = Buffer->GetData();
            Binding.SizeInBytes = uint64(Buffer->Num()) * sizeof(float);
            Inputs.Add(Binding);
        }
        if (!bProbe || !bVector) return Fail(Error, TEXT("Missing probe or vec tensor"));
        auto ShapeStatus = Instance->SetInputTensorShapes(Shapes);
        if (ShapeStatus != decltype(ShapeStatus)::Ok) return Fail(Error, TEXT("SetInputTensorShapes failed"));
        const auto Resolved = Instance->GetOutputTensorShapes();
        if (Resolved.Num() != 1 || !RloopAIShapeMatches(Resolved[0].GetData(), TConstArrayView<uint32>(ConcreteOutputDims)))
            return Fail(Error, TEXT("Unresolved output shape"));
        FTensorBindingCPU Binding{};
        Binding.Data = QValues.GetData();
        Binding.SizeInBytes = uint64(QValues.Num()) * sizeof(float);
        Outputs.Add(Binding);

        // Catch stale/wrong imports; this is a numerical check, not a cooked-asset hash.
        if (Release.ZeroQValues.Num() != RloopAIActionCount || !Run())
            return Fail(Error, TEXT("Zero-input reference inference failed"));
        for (int32 I = 0; I < QValues.Num(); ++I)
            if (FMath::Abs(QValues[I] - Release.ZeroQValues[I]) > 1.e-4f + 1.e-4f * FMath::Abs(Release.ZeroQValues[I]))
                return Fail(Error, TEXT("Imported asset does not match reference Q-values"));
        if (RloopAIArgmax(QValues) != RloopAIArgmax(Release.ZeroQValues))
            return Fail(Error, TEXT("Imported asset does not match reference action"));
        return true;
    }

    rloop::ActionV2 act(const rloop::ObservationV1& Observation) override
    {
        for (int32 I = 0; I < Probe.Num(); ++I) Probe[I] = Observation.probe[I] ? 1.f : 0.f;
        for (int32 I = 0; I < Vector.Num(); ++I) Vector[I] = Observation.vec[I];
        if (!Run())
        {
            UE_LOG(LogRloopAI, Error, TEXT("AI inference failed: %s"), *Id);
            return {-1}; // Core rejects the entire tick; no silent fallback.
        }
        return {RloopAIArgmax(QValues)};
    }

private:
    bool Fail(FString& Error, const TCHAR* Reason)
    {
        Error = FString::Printf(TEXT("AI model %s: %s"), *Id, Reason);
        return false;
    }
    bool Run()
    {
        for (float& Q : QValues) Q = std::numeric_limits<float>::quiet_NaN();
        auto Status = Instance->RunSync(Inputs, Outputs);
        if (Status != decltype(Status)::Ok) return false;
        for (float Q : QValues) if (!FMath::IsFinite(Q)) return false;
        return true;
    }
    FString Id;
    TStrongObjectPtr<UNNEModelData> Asset;
    TSharedPtr<IModelCPU> Model;
    TSharedPtr<IModelInstanceCPU> Instance;
    TArray<float> Probe, Vector, QValues;
    TArray<FTensorBindingCPU> Inputs, Outputs;
};

// Policy outlives the adapter borrowing it. Only decision ticks build observations.
class FRloopRepeatController final : public rloop::Controller
{
public:
    FRloopRepeatController(std::unique_ptr<rloop::Policy> InPolicy,
                          const rloop::ArenaConfig& Config, int32 InRepeat)
        : Policy(MoveTemp(InPolicy)), Adapter(*Policy, Config), Repeat(InRepeat) {}
    rloop::ActionV2 action(const rloop::WorldStateV3& State, std::size_t Player) override
    {
        if (Remaining == 0)
        {
            Held = Adapter.action(State, Player);
            Remaining = Repeat;
        }
        --Remaining;
        return Held;
    }
private:
    std::unique_ptr<rloop::Policy> Policy;
    rloop::PolicyController Adapter;
    int32 Repeat;
    int32 Remaining = 0;
    rloop::ActionV2 Held{};
};
}

std::unique_ptr<rloop::Controller> CreateRloopNNEController(
    const FRloopModelRelease& Release, const rloop::ArenaConfig& Config, FString& Error)
{
    if (Release.Repeat < 1)
    {
        Error = TEXT("Invalid AI decision repeat");
        return nullptr;
    }
    auto Policy = std::make_unique<FRloopNNEPolicy>();
    if (!Policy->Initialize(Release, Error)) return nullptr;
    UE_LOG(LogRloopAI, Display, TEXT("Ready: %s repeat=%d"), *Release.Id, Release.Repeat);
    return std::make_unique<FRloopRepeatController>(MoveTemp(Policy), Config, Release.Repeat);
}

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
class FRloopCountedTestPolicy final : public rloop::Policy
{
public:
    rloop::ActionV2 act(const rloop::ObservationV1&) override { return {Calls++}; }
    int32 Calls = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRloopAIDecisionRepeatTest,
    "RLOOP.AI.DecisionRepeat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRloopAIDecisionRepeatTest::RunTest(const FString& Parameters)
{
    rloop::ArenaConfig Config;
    Config.map.randomBoxCount = 0;
    rloop::CoreArena Arena;
    if (!TestTrue(TEXT("Core reset"), Arena.reset(0, Config) == rloop::ResetStatus::Ready)) return false;
    auto Policy0 = std::make_unique<FRloopCountedTestPolicy>();
    auto Policy1 = std::make_unique<FRloopCountedTestPolicy>();
    const auto* Count0 = Policy0.get();
    const auto* Count1 = Policy1.get();
    FRloopRepeatController Controller0(MoveTemp(Policy0), Config, 6);
    FRloopRepeatController Controller1(MoveTemp(Policy1), Config, 3);
    for (int32 Tick = 0; Tick < 13; ++Tick)
    {
        TestEqual(TEXT("P0 held decision"), Controller0.action(Arena.state(), 0).value, Tick / 6);
        TestEqual(TEXT("P1 held decision"), Controller1.action(Arena.state(), 1).value, Tick / 3);
        TestEqual(TEXT("P0 actual policy calls"), Count0->Calls, Tick / 6 + 1);
        TestEqual(TEXT("P1 actual policy calls"), Count1->Calls, Tick / 3 + 1);
    }
    return true;
}
#endif
