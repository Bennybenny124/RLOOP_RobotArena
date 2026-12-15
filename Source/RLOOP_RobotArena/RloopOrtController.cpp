#include "RloopOrtController.h"
#include "CorePolicy.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#if RLOOP_WITH_NATIVE_ORT
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <bcrypt.h>
#include <onnxruntime_c_api.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogRloopAI, Log, All);

namespace
{
#if RLOOP_WITH_NATIVE_ORT
constexpr int32 RloopAIActionCount = 18;

int32 RloopAIArgmax(const TArray<float>& Values)
{
    int32 Best = 0;
    for (int32 I = 1; I < Values.Num(); ++I)
        if (Values[I] > Values[Best]) Best = I;
    return Best;
}

// Hash the exact in-memory bytes that are handed to CreateSessionFromArray,
// so replacement of a file between checking it and loading it cannot bypass
// the check. This verifies integrity, not the trustworthiness of an ONNX file.
bool RloopOrtSha256(TArray<uint8>& Bytes, FString& Out)
{
    BCRYPT_ALG_HANDLE Algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        return false;

    // Use the standard CNG hash lifecycle rather than BCryptHash, whose
    // one-shot declaration depends on the Windows SDK target version.
    unsigned long ObjectLength = 0;
    unsigned long ResultLength = 0;
    BCRYPT_HASH_HANDLE Hash = nullptr;
    TArray<uint8> HashObject;
    uint8 Digest[32]{};
    auto Status = BCryptGetProperty(Algorithm, BCRYPT_OBJECT_LENGTH,
        reinterpret_cast<uint8*>(&ObjectLength), sizeof(ObjectLength), &ResultLength, 0);
    bool bSuccess = false;
    if (Status >= 0 && ResultLength == sizeof(ObjectLength) &&
        ObjectLength > 0 && ObjectLength <= MAX_int32)
    {
        HashObject.SetNumUninitialized(static_cast<int32>(ObjectLength));
        Status = BCryptCreateHash(Algorithm, &Hash, HashObject.GetData(), ObjectLength, nullptr, 0, 0);
        if (Status >= 0)
        {
            Status = BCryptHashData(Hash, Bytes.GetData(), static_cast<unsigned long>(Bytes.Num()), 0);
            if (Status >= 0)
            {
                Status = BCryptFinishHash(Hash, Digest, sizeof(Digest), 0);
                bSuccess = Status >= 0;
            }
        }
    }
    if (Hash) BCryptDestroyHash(Hash);
    BCryptCloseAlgorithmProvider(Algorithm, 0);
    if (!bSuccess) return false;
    Out = BytesToHex(Digest, UE_ARRAY_COUNT(Digest)).ToLower();
    return true;
}

// Process-wide runtime, shared by all matches and PIE worlds. ORT can retain
// thread-local/process-global state beyond an individual Session's lifetime.
// Never unload its DLL while the engine's threads are still running. Keep one
// handle and one Env until process exit, not one extra allocation per match.
// Creation and inference are game-thread only (including editor automation).
struct FRloopOrtRuntime
{
    void* Dll = nullptr;
    const OrtApi* Api = nullptr;
    OrtEnv* Env = nullptr;

    bool Acquire(FString& Error)
    {
        if (Env) return true;
        if (!Dll)
        {
            const FString DllPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(
                FPaths::ProjectDir(), TEXT("ThirdParty/ONNXRuntime/1.22.0/bin/RloopOnnxRuntime.dll")));
            Dll = FPlatformProcess::GetDllHandle(*DllPath);
            if (!Dll)
            {
                Error = FString(TEXT("Native ORT DLL missing or failed to load: ")) + DllPath;
                return false;
            }
        }

        const auto GetBase = reinterpret_cast<decltype(&OrtGetApiBase)>(
            FPlatformProcess::GetDllExport(Dll, TEXT("OrtGetApiBase")));
        if (!GetBase)
        {
            Error = TEXT("Native ORT export OrtGetApiBase missing");
            return false;
        }
        const OrtApiBase* Base = GetBase();
        if (!Base || FCStringAnsi::Strcmp(Base->GetVersionString(), "1.22.0") != 0)
        {
            Error = TEXT("Expected native ONNX Runtime 1.22.0");
            return false;
        }
        Api = Base->GetApi(ORT_API_VERSION);
        if (!Api)
        {
            Error = TEXT("Native ORT C API version mismatch");
            return false;
        }
        OrtEnv* Candidate = nullptr;
        OrtStatus* Status = Api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "RLOOP", &Candidate);
        if (!Status) Status = Api->DisableTelemetryEvents(Candidate);
        if (Status)
        {
            Error = UTF8_TO_TCHAR(Api->GetErrorMessage(Status));
            Api->ReleaseStatus(Status);
            if (Candidate) Api->ReleaseEnv(Candidate);
            return false;
        }
        Env = Candidate;
        UE_LOG(LogRloopAI, Display, TEXT("NativeORT 1.22.0 process runtime initialized (DLL/Env retained across matches)"));
        return true;
    }
};

FRloopOrtRuntime& RloopOrtRuntime()
{
    static FRloopOrtRuntime Runtime;
    return Runtime;
}

class FRloopOrtPolicy final : public rloop::Policy
{
public:
    ~FRloopOrtPolicy() override
    {
        if (!Api) return;
        UE_LOG(LogRloopAI, Display, TEXT("NativeORT releasing session resources: %s"), *Id);
        if (Output) Api->ReleaseValue(Output);
        for (OrtValue* Input : Inputs) if (Input) Api->ReleaseValue(Input);
        if (Session) Api->ReleaseSession(Session);
        if (Memory) Api->ReleaseMemoryInfo(Memory);
        if (Options) Api->ReleaseSessionOptions(Options);
        // Env and DLL are borrowed from the process-wide runtime.
        UE_LOG(LogRloopAI, Display, TEXT("NativeORT session resources released: %s"), *Id);
    }

    bool Initialize(const FRloopModelRelease& Release, FString& Error)
    {
        Id = Release.Id;
        TArray<uint8> Bytes;
        FString Hash;
        if (Release.OnnxBytes < 1 || Release.OnnxBytes > 256ll * 1024 * 1024 ||
            IFileManager::Get().FileSize(*Release.OnnxPath) != Release.OnnxBytes ||
            !FFileHelper::LoadFileToArray(Bytes, *Release.OnnxPath) ||
            Bytes.Num() != Release.OnnxBytes || !RloopOrtSha256(Bytes, Hash) ||
            Hash != Release.OnnxSha256)
            return Fail(Error, TEXT("Loose ONNX file missing, unreadable, or SHA-256/size mismatch (git lfs pull if developing)"));

        auto& Runtime = RloopOrtRuntime();
        FString RuntimeError;
        if (!Runtime.Acquire(RuntimeError)) return Fail(Error, RuntimeError);
        Api = Runtime.Api;

        if (!Check(Api->CreateSessionOptions(&Options), Error) ||
            !Check(Api->SetIntraOpNumThreads(Options, 1), Error) ||
            !Check(Api->SetInterOpNumThreads(Options, 1), Error) ||
            !Check(Api->SetSessionExecutionMode(Options, ORT_SEQUENTIAL), Error) ||
            !Check(Api->SetSessionGraphOptimizationLevel(Options, ORT_ENABLE_ALL), Error) ||
            !Check(Api->CreateSessionFromArray(Runtime.Env, Bytes.GetData(), static_cast<size_t>(Bytes.Num()),
                Options, &Session), Error))
            return false;

        size_t InputCount = 0, OutputCount = 0;
        if (!Check(Api->SessionGetInputCount(Session, &InputCount), Error) ||
            !Check(Api->SessionGetOutputCount(Session, &OutputCount), Error)) return false;
        if (InputCount != 2 || OutputCount != 1) return Fail(Error, TEXT("Expected two input tensors and one output tensor"));
        OrtAllocator* Allocator = nullptr;
        if (!Check(Api->GetAllocatorWithDefaultOptions(&Allocator), Error)) return false;
        const int64 ProbeDims[] = {1, 2, 25, 25}, VecDims[] = {1, 16}, QDims[] = {1, RloopAIActionCount};
        bool bProbe = false, bVec = false;
        for (size_t Index = 0; Index < InputCount; ++Index)
        {
            char* Name = nullptr;
            if (!Check(Api->SessionGetInputName(Session, Index, Allocator, &Name), Error)) return false;
            const bool IsProbe = Name && FCStringAnsi::Strcmp(Name, "probe") == 0;
            const bool IsVec = Name && FCStringAnsi::Strcmp(Name, "vec") == 0;
            if (Name) Allocator->Free(Allocator, Name);
            if ((!IsProbe && !IsVec) || (IsProbe && bProbe) || (IsVec && bVec))
                return Fail(Error, TEXT("Unexpected or duplicate input tensor name"));
            if (!ValidateTensor(Index, true, IsProbe ? ProbeDims : VecDims, IsProbe ? 4 : 2, Error)) return false;
            bProbe |= IsProbe;
            bVec |= IsVec;
        }
        char* Name = nullptr;
        if (!Check(Api->SessionGetOutputName(Session, 0, Allocator, &Name), Error)) return false;
        const bool bQ = Name && FCStringAnsi::Strcmp(Name, "q_values") == 0;
        if (Name) Allocator->Free(Allocator, Name);
        if (!bProbe || !bVec || !bQ) return Fail(Error, TEXT("Tensor names do not match probe / vec / q_values"));
        if (!ValidateTensor(0, false, QDims, 2, Error)) return false;

        Probe.Init(0.f, static_cast<int32>(rloop::ObservationV1::probeCells));
        Vector.Init(0.f, static_cast<int32>(rloop::ObservationV1::vecSize));
        QValues.Init(0.f, RloopAIActionCount);
        if (!Check(Api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &Memory), Error) ||
            !Check(Api->CreateTensorWithDataAsOrtValue(Memory, Probe.GetData(), Probe.Num() * sizeof(float),
                ProbeDims, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &Inputs[0]), Error) ||
            !Check(Api->CreateTensorWithDataAsOrtValue(Memory, Vector.GetData(), Vector.Num() * sizeof(float),
                VecDims, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &Inputs[1]), Error) ||
            !Check(Api->CreateTensorWithDataAsOrtValue(Memory, QValues.GetData(), QValues.Num() * sizeof(float),
                QDims, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &Output), Error)) return false;

        if (Release.ZeroQValues.Num() != RloopAIActionCount) return Fail(Error, TEXT("Missing zero-input reference"));
        if (!Run(Error)) return false;
        for (int32 I = 0; I < QValues.Num(); ++I)
            if (FMath::Abs(QValues[I] - Release.ZeroQValues[I]) > 1.e-4f + 1.e-4f * FMath::Abs(Release.ZeroQValues[I]))
                return Fail(Error, TEXT("Loose ONNX does not match reference Q-values"));
        if (RloopAIArgmax(QValues) != RloopAIArgmax(Release.ZeroQValues))
            return Fail(Error, TEXT("Loose ONNX does not match reference action"));
        UE_LOG(LogRloopAI, Display, TEXT("NativeORT 1.22.0 CPU SHA256/reference PASS: %s"), *Release.OnnxPath);
        return true;
    }

    rloop::ActionV2 act(const rloop::ObservationV1& Observation) override
    {
        for (int32 I = 0; I < Probe.Num(); ++I) Probe[I] = Observation.probe[I] ? 1.f : 0.f;
        for (int32 I = 0; I < Vector.Num(); ++I) Vector[I] = Observation.vec[I];
        FString Error;
        if (!Run(Error))
        {
            UE_LOG(LogRloopAI, Error, TEXT("%s"), *Error);
            return {-1}; // No UAsset or Teacher fallback; reject the tick.
        }
        const int32 Action = RloopAIArgmax(QValues);
        if (!bLoggedFirstDecision)
        {
            bLoggedFirstDecision = true;
            UE_LOG(LogRloopAI, Display, TEXT("First gameplay decision: %s backend=NativeORT action=%d"), *Id, Action);
        }
        return {Action};
    }

private:
    bool Fail(FString& Error, const FString& Reason)
    {
        Error = FString::Printf(TEXT("AI model %s: %s"), *Id, *Reason);
        return false;
    }
    bool Check(OrtStatus* Status, FString& Error)
    {
        if (!Status) return true;
        const FString Message = UTF8_TO_TCHAR(Api->GetErrorMessage(Status));
        Api->ReleaseStatus(Status);
        return Fail(Error, Message);
    }
    bool ValidateTensor(size_t Index, bool bInput, const int64* Expected, size_t Rank, FString& Error)
    {
        OrtTypeInfo* Info = nullptr;
        if (!Check(bInput ? Api->SessionGetInputTypeInfo(Session, Index, &Info)
                          : Api->SessionGetOutputTypeInfo(Session, Index, &Info), Error)) return false;
        const OrtTensorTypeAndShapeInfo* Tensor = nullptr;
        ONNXTensorElementDataType Type = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
        size_t ActualRank = 0;
        int64 Dims[4]{};
        const bool bValid = Check(Api->CastTypeInfoToTensorInfo(Info, &Tensor), Error) && Tensor &&
            Check(Api->GetTensorElementType(Tensor, &Type), Error) &&
            Check(Api->GetDimensionsCount(Tensor, &ActualRank), Error) &&
            Type == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT && ActualRank == Rank &&
            Check(Api->GetDimensions(Tensor, Dims, Rank), Error);
        Api->ReleaseTypeInfo(Info);
        if (!bValid) return Fail(Error, TEXT("Expected fixed FP32 tensor with matching rank"));
        for (size_t I = 0; I < Rank; ++I)
            if (Dims[I] != Expected[I]) return Fail(Error, TEXT("Tensor dimension mismatch"));
        return true;
    }
    bool Run(FString& Error)
    {
        for (float& Q : QValues) Q = std::numeric_limits<float>::quiet_NaN();
        const char* InputNames[] = {"probe", "vec"};
        const char* OutputNames[] = {"q_values"};
        const OrtValue* InputValues[] = {Inputs[0], Inputs[1]};
        if (!Check(Api->Run(Session, nullptr, InputNames, InputValues, 2, OutputNames, 1, &Output), Error))
            return false;
        for (float Q : QValues)
            if (!FMath::IsFinite(Q)) return Fail(Error, TEXT("Non-finite or unwritten Q-value"));
        return true;
    }

    FString Id;
    const OrtApi* Api = nullptr;
    OrtSessionOptions* Options = nullptr;
    OrtSession* Session = nullptr;
    OrtMemoryInfo* Memory = nullptr;
    TArray<float> Probe, Vector, QValues;
    OrtValue* Inputs[2]{};
    OrtValue* Output = nullptr;
    bool bLoggedFirstDecision = false;
};
#endif // RLOOP_WITH_NATIVE_ORT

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

std::unique_ptr<rloop::Controller> CreateRloopOrtController(
    const FRloopModelRelease& Release, const rloop::ArenaConfig& Config, FString& Error)
{
    if (!IsInGameThread())
    {
        Error = TEXT("Native ORT controllers must be created on the game thread");
        return nullptr;
    }
    if (Release.Repeat < 1)
    {
        Error = TEXT("Invalid AI decision repeat");
        return nullptr;
    }
#if RLOOP_WITH_NATIVE_ORT
    auto Policy = std::make_unique<FRloopOrtPolicy>();
    if (!Policy->Initialize(Release, Error)) return nullptr;
    UE_LOG(LogRloopAI, Display, TEXT("Ready: %s backend=NativeORT repeat=%d onnx=%s"), *Release.Id, Release.Repeat, *Release.OnnxPath);
    return std::make_unique<FRloopRepeatController>(MoveTemp(Policy), Config, Release.Repeat);
#else
    Error = TEXT("Native ONNX Runtime is currently supported only on Win64");
    return nullptr;
#endif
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
