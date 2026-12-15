#include "RloopModelCatalog.h"
#include "CoreObservation.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <initializer_list>

namespace RloopModelCatalog
{
namespace
{
FString RoleFolder(ERloopRobotType Role)
{
    switch (Role)
    {
        case ERloopRobotType::Tank: return TEXT("Tank");
        case ERloopRobotType::Scout: return TEXT("Scout");
        case ERloopRobotType::Ranged: return TEXT("Ranged");
    }
    return {};
}
bool NumberEquals(const FJsonObject& Obj, const TCHAR* Key, double Expected)
{
    double Value = 0;
    return Obj.TryGetNumberField(Key, Value) && Value == Expected;
}
bool PositiveInt(const FJsonObject& Obj, const TCHAR* Key, int32& Out)
{
    double Value = 0;
    if (!Obj.TryGetNumberField(Key, Value) || !FMath::IsFinite(Value) ||
        Value < 1 || Value > MAX_int32 || static_cast<double>(static_cast<int32>(Value)) != Value) return false;
    Out = static_cast<int32>(Value);
    return true;
}
bool ValidHash(const FString& Hash)
{
    if (Hash.Len() != 64) return false;
    for (TCHAR C : Hash)
        if (!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'f'))) return false;
    return true;
}
bool Shape(const FJsonObject& Obj, const TCHAR* Key, std::initializer_list<int32> Expected)
{
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if (!Obj.TryGetArrayField(Key, Values) || Values->Num() != static_cast<int32>(Expected.size())) return false;
    int32 Index = 0;
    for (int32 Dim : Expected)
    {
        double Value = 0;
        if (!(*Values)[Index++]->TryGetNumber(Value) || Value != Dim) return false;
    }
    return true;
}
bool ParseVersion(const FString& Id, const FString& Pair, int32& Version)
{
    const FString Prefix = Pair + TEXT("_v");
    if (!Id.StartsWith(Prefix, ESearchCase::CaseSensitive)) return false;
    const FString Suffix = Id.Mid(Prefix.Len());
    if (Suffix.IsEmpty() || Suffix[0] == '0' || Suffix.Len() > 10) return false;
    int64 Value = 0;
    for (TCHAR C : Suffix)
    {
        if (C < '0' || C > '9') return false;
        Value = Value * 10 + C - '0';
        if (Value > MAX_int32) return false;
    }
    Version = static_cast<int32>(Value);
    return Version > 0;
}

bool Parse(const FJsonObject& Entry, const FString& Pair, const FString& Id, FRloopModelRelease& Out)
{
    FString Dtype, Fingerprint, Matchup;
    double Bytes = 0;
    const TSharedPtr<FJsonObject>* Obs = nullptr;
    const TSharedPtr<FJsonObject>* Action = nullptr;
    const TSharedPtr<FJsonObject>* Inputs = nullptr;
    const TSharedPtr<FJsonObject>* Outputs = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* References = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Q = nullptr;
    if (!NumberEquals(Entry, TEXT("export_schema_version"), 1) ||
        !Entry.TryGetStringField(TEXT("model_id"), Out.Id) || Out.Id != Id ||
        !Entry.TryGetStringField(TEXT("matchup"), Matchup) || Matchup != Pair ||
        !ParseVersion(Out.Id, Pair, Out.Version) ||
        !PositiveInt(Entry, TEXT("repeat"), Out.Repeat) ||
        !Entry.TryGetNumberField(TEXT("onnx_bytes"), Bytes) ||
        !FMath::IsFinite(Bytes) || Bytes < 1 || Bytes > 256.0 * 1024 * 1024 ||
        static_cast<double>(static_cast<int64>(Bytes)) != Bytes ||
        !Entry.TryGetStringField(TEXT("onnx_sha256"), Out.OnnxSha256) || !ValidHash(Out.OnnxSha256) ||
        !Entry.TryGetStringField(TEXT("checkpoint_sha256"), Out.CheckpointSha256) || !ValidHash(Out.CheckpointSha256) ||
        !Entry.TryGetStringField(TEXT("dtype"), Dtype) || Dtype != TEXT("float32") ||
        !NumberEquals(Entry, TEXT("opset"), 17) ||
        !Entry.TryGetObjectField(TEXT("observation"), Obs) ||
        !NumberEquals(**Obs, TEXT("schema_version"), rloop::ObservationV1::schemaVersion) ||
        !(*Obs)->TryGetStringField(TEXT("fingerprint"), Fingerprint) ||
        Fingerprint != FString::Printf(TEXT("0x%016llx"), static_cast<unsigned long long>(rloop::observationSpec().fingerprint)) ||
        !Entry.TryGetObjectField(TEXT("action"), Action) ||
        !NumberEquals(**Action, TEXT("schema_version"), rloop::ActionV2::schemaVersion) ||
        !NumberEquals(**Action, TEXT("num_actions"), 18) ||
        !Entry.TryGetObjectField(TEXT("inputs"), Inputs) || (*Inputs)->Values.Num() != 2 ||
        !Shape(**Inputs, TEXT("probe"), {1, 2, 25, 25}) || !Shape(**Inputs, TEXT("vec"), {1, 16}) ||
        !Entry.TryGetObjectField(TEXT("outputs"), Outputs) || (*Outputs)->Values.Num() != 1 ||
        !Shape(**Outputs, TEXT("q_values"), {1, 18}) ||
        !Entry.TryGetArrayField(TEXT("references"), References)) return false;
    Out.OnnxBytes = static_cast<int64>(Bytes);
    for (const auto& Value : *References)
    {
        const TSharedPtr<FJsonObject>* Ref = nullptr;
        FString Name;
        if (!Value->TryGetObject(Ref) || !(*Ref)->TryGetStringField(TEXT("name"), Name) || Name != TEXT("zeros")) continue;
        if (Q) return false; // duplicate zero reference
        const TArray<TSharedPtr<FJsonValue>>* Probe = nullptr;
        const TArray<TSharedPtr<FJsonValue>>* Vec = nullptr;
        if (!(*Ref)->TryGetArrayField(TEXT("probe"), Probe) || Probe->Num() != 1250 ||
            !(*Ref)->TryGetArrayField(TEXT("vec"), Vec) || Vec->Num() != 16 ||
            !(*Ref)->TryGetArrayField(TEXT("q_values"), Q) || Q->Num() != 18) return false;
        for (const auto* Values : {Probe, Vec})
            for (const auto& Item : *Values)
            {
                double ValueNumber = 0;
                if (!Item->TryGetNumber(ValueNumber) || ValueNumber != 0.0) return false;
            }
    }
    if (!Q) return false;
    for (const auto& Item : *Q)
    {
        double Value = 0;
        if (!Item->TryGetNumber(Value) || !FMath::IsFinite(static_cast<float>(Value))) return false;
        Out.ZeroQValues.Add(static_cast<float>(Value));
    }
    return true;
}
}

FString GetModelsDirectory()
{
    return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("Models")));
}

bool List(ERloopRobotType Own, ERloopRobotType Opponent, TArray<FRloopModelRelease>& Out, FString& Error)
{
    Out.Reset();
    Error.Reset();
    const FString Folder = RoleFolder(Own), OppFolder = RoleFolder(Opponent);
    if (Own == Opponent || Folder.IsEmpty() || OppFolder.IsEmpty())
    {
        Error = TEXT("Select two different valid robot roles");
        return false;
    }
    const FString Pair = Folder.ToLower() + TEXT("_vs_") + OppFolder.ToLower();
    const FString Directory = FPaths::Combine(GetModelsDirectory(), Pair);
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(Directory, TEXT("*.json")), true, false);
    for (const FString& File : Files)
    {
        const FString Id = FPaths::GetBaseFilename(File);
        int32 Version = 0;
        if (!ParseVersion(Id, Pair, Version)) continue;
        const FString JsonPath = FPaths::Combine(Directory, File);
        const int64 JsonSize = IFileManager::Get().FileSize(*JsonPath);
        if (JsonSize < 1 || JsonSize > 16 * 1024 * 1024) continue;
        FString Json;
        TSharedPtr<FJsonObject> Entry;
        if (!FFileHelper::LoadFileToString(Json, *JsonPath) ||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Entry) || !Entry.IsValid()) continue;
        FRloopModelRelease Release;
        if (!Parse(*Entry, Pair, Id, Release)) continue;
        Release.OnnxPath = FPaths::Combine(Directory, Id + TEXT(".onnx"));
        if (IFileManager::Get().FileSize(*Release.OnnxPath) != Release.OnnxBytes) continue;
        Out.Add(MoveTemp(Release));
    }
    Out.Sort([](const FRloopModelRelease& A, const FRloopModelRelease& B) { return A.Version > B.Version; });
    return true;
}

bool Resolve(ERloopRobotType Own, ERloopRobotType Opponent, const FString& RequestedId,
             FRloopModelRelease& Out, FString& Error)
{
    TArray<FRloopModelRelease> Entries;
    if (!List(Own, Opponent, Entries, Error)) return false;
    for (const auto& Entry : Entries)
        if (RequestedId.IsEmpty() || Entry.Id == RequestedId)
        {
            Out = Entry;
            return true;
        }
    Error = RequestedId.IsEmpty() ? FString::Printf(TEXT("No compatible loose ONNX + JSON model in %s"), *GetModelsDirectory())
        : FString::Printf(TEXT("Selected AI model is missing or incompatible: %s"), *RequestedId);
    return false;
}
}
