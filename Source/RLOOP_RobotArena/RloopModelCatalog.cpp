#include "RloopModelCatalog.h"
#include "CoreObservation.h"
#include "NNEModelData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/SoftObjectPath.h"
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
bool Parse(const FJsonObject& Entry, const FString& Folder, const FString& Pair, FRloopModelRelease& Out)
{
    FString Dtype, Fingerprint;
    const TSharedPtr<FJsonObject>* Obs = nullptr;
    const TSharedPtr<FJsonObject>* Action = nullptr;
    const TSharedPtr<FJsonObject>* Inputs = nullptr;
    const TSharedPtr<FJsonObject>* Outputs = nullptr;
    const TArray<TSharedPtr<FJsonValue>>* Q = nullptr;
    if (!Entry.TryGetStringField(TEXT("model_id"), Out.Id) ||
        !PositiveInt(Entry, TEXT("version"), Out.Version) ||
        !PositiveInt(Entry, TEXT("repeat"), Out.Repeat) ||
        Out.Id != FString::Printf(TEXT("%s_v%d"), *Pair, Out.Version) ||
        !Entry.TryGetStringField(TEXT("asset_path"), Out.AssetPath) ||
        Out.AssetPath != FString::Printf(TEXT("/Game/AI/Models/%s/%s.%s"), *Folder, *Out.Id, *Out.Id) ||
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
        !Entry.TryGetArrayField(TEXT("zero_q_values"), Q) || Q->Num() != 18) return false;
    for (const auto& Item : *Q)
    {
        double Value = 0;
        if (!Item->TryGetNumber(Value) || !FMath::IsFinite(static_cast<float>(Value))) return false;
        Out.ZeroQValues.Add(static_cast<float>(Value));
    }
    return true;
}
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
    FString Json;
    TSharedPtr<FJsonObject> Root;
    const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
    if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(FPaths::ProjectContentDir(), TEXT("AI/Metadata/ModelCatalog.json"))) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid() ||
        !NumberEquals(*Root, TEXT("schema_version"), 1) || !Root->TryGetArrayField(TEXT("models"), Entries))
    {
        Error = TEXT("Local AI model catalog missing or invalid");
        return false;
    }
    auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    TSet<FString> Seen;
    for (const auto& Value : *Entries)
    {
        const TSharedPtr<FJsonObject>* Obj = nullptr;
        FString Matchup;
        if (!Value->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("matchup"), Matchup) || Matchup != Pair) continue;
        FRloopModelRelease Release;
        if (!Parse(**Obj, Folder, Pair, Release)) continue;
        if (Seen.Contains(Release.Id))
        {
            Error = FString::Printf(TEXT("Duplicate AI model release: %s"), *Release.Id);
            Out.Reset();
            return false;
        }
        Seen.Add(Release.Id);
        const FAssetData Asset = Registry.GetAssetByObjectPath(FSoftObjectPath(Release.AssetPath));
        if (!Asset.IsValid() || Asset.AssetClassPath != UNNEModelData::StaticClass()->GetClassPathName()) continue;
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
    Error = RequestedId.IsEmpty() ? TEXT("No compatible local AI model for this role pair")
        : FString::Printf(TEXT("Selected AI model is missing or incompatible: %s"), *RequestedId);
    return false;
}
}
