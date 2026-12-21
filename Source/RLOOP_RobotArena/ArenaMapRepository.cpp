#include "ArenaMapRepository.h"
#include "RloopDataPaths.h"
#include "ArenaSandboxDraft.h"
#include "ArenaReplayRepository.h"
#include "ArenaPresenter.h"
#include "ArenaVisualLayout.h"
#include "CoreArena.h"
#include "CoreReplayHash.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include <cmath>
#include <filesystem>
#include <utility>

namespace ArenaMapCatalogDetail
{
constexpr int32 SchemaVersion = 1;
constexpr int32 MaxMaps = 1024;
constexpr int64 MaxBytes = 8 * 1024 * 1024;
constexpr int32 MaxText = 128;

bool Fail(FString& Error, const FString& Message)
{
    Error = Message;
    return false;
}

bool IsId(const FString& Id)
{
    if (Id.IsEmpty() || Id.Len() > MaxText) return false;
    for (const TCHAR C : Id)
        if (!((C >= TEXT('a') && C <= TEXT('z')) ||
              (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('-') || C == TEXT('_')))
            return false;
    return true;
}

// ReplayV1 hashes original MapConfig including base roles. Use the original
// Core default roles as stable placeholders, regardless of episode roles.
void NormalizeSpawns(FArenaMapConfig& Config)
{
    const FVector2D P0 = Config.Player0.Position, P1 = Config.Player1.Position;
    Config.Player0 = FArenaRobotSpawn{};
    Config.Player1 = FArenaRobotSpawn{};
    Config.Player0.Position = P0;
    Config.Player1.Position = P1;
    Config.Player0.RobotType = ERloopRobotType::Ranged;
    Config.Player1.RobotType = ERloopRobotType::Scout;
}

bool Validate(FArenaMapEntry& Entry, FString& Error)
{
    if (!IsId(Entry.Id) || Entry.Name.TrimStartAndEnd().IsEmpty() || Entry.Name.Len() > MaxText)
        return Fail(Error, TEXT("Invalid map ID or name"));
    if (Entry.Id == TEXT("default") && !Entry.bBuiltIn)
        return Fail(Error, TEXT("The default map must be built-in"));

    if (!ArenaMapLimits::ValidateSize(Entry.Config.WidthCm, Entry.Config.HeightCm, Error)) return false;
    NormalizeSpawns(Entry.Config);
    rloop::MapConfig Original;
    if (!Entry.Config.ToCore(Original, Error)) return false;
    FArenaVisualTileLayout Layout;
    if (!ArenaVisualLayout::TryBuildArenaLayout(Original.width, Original.height, Layout, Error)) return false;
    int64 TileCount = 0;
    const auto Count = [&TileCount](const FArenaVisualTileRegion& R) {
        TileCount += static_cast<int64>(R.Count.X) * R.Count.Y;
    };
    for (const auto& R : Layout.Walls) Count(R);
    for (const auto& R : Layout.Corners) Count(R);
    for (const auto& O : Original.obstacles)
    {
        if (O.type == rloop::ObstacleType::Fixed)
        {
            FArenaVisualTileRegion Region;
            if (!ArenaVisualLayout::TryBuildFixedCoverRegion(Original.width, Original.height, O, Region, Error))
                return false;
            Count(Region);
        }
        else if (!ArenaVisualLayout::MatchesFootprint(
            FVector2D(O.halfExtent.x * 2.0, O.halfExtent.y * 2.0), FVector2D(80.0, 80.0)))
            return Fail(Error, TEXT("Authored movable boxes must be 80 x 80 cm"));
    }
    if (TileCount > FArenaPresenter::MaxTileInstances)
        return Fail(Error, TEXT("Map exceeds the visual tile budget"));

    // Validate authored geometry with the shared Core. Do not sample random
    // boxes (or choose a match seed) while browsing or saving a map.
    rloop::ArenaConfig Check;
    Check.map = Original;
    Check.map.randomBoxCount = 0;
    rloop::CoreArena Core;
    if (Core.reset(0, Check) != rloop::ResetStatus::Ready)
        return Fail(Error, UTF8_TO_TCHAR(Core.lastError().c_str()));
    // Necessary (not sufficient) free-area test. Actual random placement is
    // still seed-dependent and only performed on real match reset.
    double FreeArea = Original.width * Original.height - 2.0 * 50.0 * 50.0;
    for (const auto& O : Original.obstacles)
        FreeArea -= 4.0 * O.halfExtent.x * O.halfExtent.y;
    if (Original.randomBoxCount * 80.0 * 80.0 > FreeArea + 1e-6)
        return Fail(Error, TEXT("Not enough free area for requested random boxes"));
    const auto Hash = rloop::replayMapSha256(Original);
    if (Hash.empty()) return Fail(Error, TEXT("Cannot hash map configuration"));
    Entry.ContentHash = UTF8_TO_TCHAR(Hash.c_str());
    return true;
}

TSharedPtr<FJsonValue> Field(const FJsonObject& Object, const TCHAR* Name, EJson Type)
{
    const auto* Value = Object.Values.Find(Name);
    return Value && Value->IsValid() && (*Value)->Type == Type ? *Value : nullptr;
}

bool Number(const FJsonObject& Object, const TCHAR* Name, double& Out)
{
    const auto V = Field(Object, Name, EJson::Number);
    if (!V) return false;
    Out = V->AsNumber();
    return std::isfinite(Out);
}

bool Integer(const FJsonObject& Object, const TCHAR* Name, int32 Max, int32& Out)
{
    double V;
    if (!Number(Object, Name, V) || V < 0.0 || V > Max || std::floor(V) != V) return false;
    Out = static_cast<int32>(V);
    return true;
}

bool Vector(const TSharedPtr<FJsonValue>& V, FVector2D& Out)
{
    if (!V || V->Type != EJson::Array) return false;
    const auto& A = V->AsArray();
    if (A.Num() != 2 || !A[0] || !A[1] ||
        A[0]->Type != EJson::Number || A[1]->Type != EJson::Number) return false;
    Out = FVector2D(A[0]->AsNumber(), A[1]->AsNumber());
    return std::isfinite(Out.X) && std::isfinite(Out.Y);
}

bool DecodeEntry(const FJsonObject& Object, FArenaMapEntry& Out, FString& Error)
{
    const auto Id = Field(Object, TEXT("id"), EJson::String);
    const auto Name = Field(Object, TEXT("name"), EJson::String);
    const auto BuiltIn = Field(Object, TEXT("builtIn"), EJson::Boolean);
    const auto Spawns = Field(Object, TEXT("spawnPositions"), EJson::Array);
    const auto Obstacles = Field(Object, TEXT("obstacles"), EJson::Array);
    auto& C = Out.Config;
    // Reject unknown v1 fields rather than silently dropping them on rewrite.
    if (Object.Values.Num() != 8 || !Id || !Name || !BuiltIn || !Spawns || !Obstacles ||
        !Number(Object, TEXT("widthCm"), C.WidthCm) ||
        !Number(Object, TEXT("heightCm"), C.HeightCm) ||
        !Integer(Object, TEXT("randomBoxCount"), 256, C.RandomBoxCount) ||
        Spawns->AsArray().Num() != 2 ||
        !Vector(Spawns->AsArray()[0], C.Player0.Position) ||
        !Vector(Spawns->AsArray()[1], C.Player1.Position) ||
        Obstacles->AsArray().Num() > 256 - C.RandomBoxCount)
        return Fail(Error, TEXT("Missing or invalid map fields"));

    Out.Id = Id->AsString();
    Out.Name = Name->AsString();
    Out.bBuiltIn = BuiltIn->AsBool();
    C.Obstacles.Reset();
    for (const auto& Value : Obstacles->AsArray())
    {
        if (!Value || Value->Type != EJson::Object)
            return Fail(Error, TEXT("Invalid obstacle object"));
        const auto& O = *Value->AsObject();
        FArenaMapObstacle Obstacle;
        const auto Movable = Field(O, TEXT("movable"), EJson::Boolean);
        if (O.Values.Num() != 4 || !Movable || !Integer(O, TEXT("id"), MAX_int32, Obstacle.Id) ||
            !Vector(Field(O, TEXT("center"), EJson::Array), Obstacle.Center) ||
            !Vector(Field(O, TEXT("halfExtent"), EJson::Array), Obstacle.HalfExtent))
            return Fail(Error, TEXT("Invalid obstacle fields"));
        Obstacle.bMovable = Movable->AsBool();
        C.Obstacles.Add(Obstacle);
    }
    return Validate(Out, Error);
}

TSharedPtr<FJsonValue> EncodeVector(FVector2D V)
{
    TArray<TSharedPtr<FJsonValue>> Values;
    Values.Add(MakeShared<FJsonValueNumber>(V.X));
    Values.Add(MakeShared<FJsonValueNumber>(V.Y));
    return MakeShared<FJsonValueArray>(MoveTemp(Values));
}

TSharedRef<FJsonObject> EncodeEntry(const FArenaMapEntry& Entry)
{
    auto Object = MakeShared<FJsonObject>();
    Object->SetStringField(TEXT("id"), Entry.Id);
    Object->SetStringField(TEXT("name"), Entry.Name);
    Object->SetBoolField(TEXT("builtIn"), Entry.bBuiltIn);
    const auto& C = Entry.Config;
    Object->SetNumberField(TEXT("widthCm"), C.WidthCm);
    Object->SetNumberField(TEXT("heightCm"), C.HeightCm);
    Object->SetNumberField(TEXT("randomBoxCount"), C.RandomBoxCount);
    TArray<TSharedPtr<FJsonValue>> Spawns;
    Spawns.Add(EncodeVector(C.Player0.Position));
    Spawns.Add(EncodeVector(C.Player1.Position));
    Object->SetArrayField(TEXT("spawnPositions"), Spawns);
    TArray<TSharedPtr<FJsonValue>> Obstacles;
    for (const auto& O : C.Obstacles)
    {
        auto Item = MakeShared<FJsonObject>();
        Item->SetNumberField(TEXT("id"), O.Id);
        Item->SetBoolField(TEXT("movable"), O.bMovable);
        Item->SetField(TEXT("center"), EncodeVector(O.Center));
        Item->SetField(TEXT("halfExtent"), EncodeVector(O.HalfExtent));
        Obstacles.Add(MakeShared<FJsonValueObject>(Item));
    }
    Object->SetArrayField(TEXT("obstacles"), Obstacles);
    return Object;
}

std::filesystem::path NativePath(const FString& Path)
{
    const FString Full = FPaths::ConvertRelativePathToFull(Path);
#if PLATFORM_WINDOWS
    return std::filesystem::path(*Full);
#else
    const FTCHARToUTF8 Utf8(*Full);
#if defined(__cpp_char8_t)
    const auto* Begin = reinterpret_cast<const char8_t*>(Utf8.Get());
    return std::filesystem::path(std::u8string(Begin, Begin + Utf8.Length()));
#else
    return std::filesystem::u8path(Utf8.Get(), Utf8.Get() + Utf8.Length());
#endif
#endif
}
}

bool FArenaMapRepository::ValidateDraft(const FArenaMapConfig& Draft, FString& Error)
{
    FArenaMapEntry Entry;
    Entry.Id = TEXT("draft");
    Entry.Name = TEXT("Draft");
    Entry.Config = Draft;
    Error.Reset();
    return ArenaMapCatalogDetail::Validate(Entry, Error);
}

FString FArenaMapRepository::Path() const
{
    if (!OverridePath.IsEmpty()) return FPaths::ConvertRelativePathToFull(OverridePath);
    return FPaths::Combine(RloopDataPaths::Root(), TEXT("Maps"), TEXT("Maps.json"));
}

bool FArenaMapRepository::List(TArray<FArenaMapEntry>& Out, FString& Error) const
{
    using namespace ArenaMapCatalogDetail;
    Out.Reset();
    Error.Reset();
    const FString Filename = Path();
    const int64 Size = IFileManager::Get().FileSize(*Filename);
    if (Size < 0 || Size > MaxBytes)
        return Fail(Error, FString(TEXT("Missing, unreadable or oversized map catalog: ")) + Filename);

    FString Json;
    TSharedPtr<FJsonObject> Root;
    if (!FFileHelper::LoadFileToString(Json, *Filename) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
        return Fail(Error, FString(TEXT("Invalid map catalog JSON: ")) + Filename);
    int32 Version = 0;
    const auto Maps = Field(*Root, TEXT("maps"), EJson::Array);
    if (Root->Values.Num() != 2 || !Integer(*Root, TEXT("schemaVersion"), SchemaVersion, Version) ||
        Version != SchemaVersion || !Maps || Maps->AsArray().Num() > MaxMaps)
        return Fail(Error, TEXT("Unsupported map catalog schema or map count"));

    TArray<FArenaMapEntry> Candidate;
    TSet<FString> Ids;
    for (const auto& Value : Maps->AsArray())
    {
        FArenaMapEntry Entry;
        if (!Value || Value->Type != EJson::Object)
            return Fail(Error, TEXT("Invalid map entry object"));
        if (!DecodeEntry(*Value->AsObject(), Entry, Error))
        {
            Error = FString::Printf(TEXT("Map entry %d: %s"), Candidate.Num(), *Error);
            return false;
        }
        if (Ids.Contains(Entry.Id)) return Fail(Error, FString(TEXT("Duplicate map ID: ")) + Entry.Id);
        Ids.Add(Entry.Id);
        Candidate.Add(MoveTemp(Entry));
    }
    if (!Ids.Contains(TEXT("default"))) return Fail(Error, TEXT("Map catalog is missing the built-in default map"));
    Out = MoveTemp(Candidate);
    return true;
}

bool FArenaMapRepository::Find(const FString& Id, FArenaMapEntry& Out, FString& Error) const
{
    TArray<FArenaMapEntry> Entries;
    if (!List(Entries, Error)) return false;
    if (const auto* Entry = Entries.FindByPredicate([&Id](const FArenaMapEntry& E) {
        return E.Id.Equals(Id, ESearchCase::CaseSensitive);
    }))
    {
        Out = *Entry;
        return true;
    }
    Error = FString(TEXT("Map not found: ")) + Id;
    return false;
}

bool FArenaMapRepository::Write(const TArray<FArenaMapEntry>& Entries, FString& Error) const
{
    using namespace ArenaMapCatalogDetail;
    if (Entries.Num() > MaxMaps) return Fail(Error, TEXT("Map catalog is full"));
    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("schemaVersion"), SchemaVersion);
    TArray<TSharedPtr<FJsonValue>> Maps;
    for (const auto& Entry : Entries)
        Maps.Add(MakeShared<FJsonValueObject>(EncodeEntry(Entry)));
    Root->SetArrayField(TEXT("maps"), Maps);
    FString Json;
    const auto Writer = TJsonWriterFactory<>::Create(&Json);
    if (!FJsonSerializer::Serialize(Root, Writer))
        return Fail(Error, TEXT("Cannot serialize map catalog"));
    Json += TEXT("\n");
    if (FTCHARToUTF8(*Json).Length() > MaxBytes)
        return Fail(Error, TEXT("Map catalog exceeds file size limit"));

    // Verify that JSON encoding preserves immutable geometry hashes exactly.
    TSharedPtr<FJsonObject> RoundTrip;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), RoundTrip) || !RoundTrip)
        return Fail(Error, TEXT("Cannot reread serialized catalog"));
    const auto RoundTripMaps = Field(*RoundTrip, TEXT("maps"), EJson::Array);
    if (!RoundTripMaps || RoundTripMaps->AsArray().Num() != Entries.Num())
        return Fail(Error, TEXT("Map catalog round-trip count mismatch"));
    for (int32 Index = 0; Index < Entries.Num(); ++Index)
    {
        FArenaMapEntry Decoded;
        const auto& V = RoundTripMaps->AsArray()[Index];
        if (!V || V->Type != EJson::Object || !DecodeEntry(*V->AsObject(), Decoded, Error))
            return Fail(Error, TEXT("Cannot reread serialized map"));
        const auto& Original = Entries[Index];
        if (Decoded.Id != Original.Id || Decoded.ContentHash != Original.ContentHash ||
            !Decoded.Name.Equals(Original.Name, ESearchCase::CaseSensitive) ||
            Decoded.bBuiltIn != Original.bBuiltIn)
            return Fail(Error, TEXT("Map catalog round trip would change immutable data"));
    }

    // Same-directory replacement: never remove the live file before the new
    // file has been written. A failed rename preserves the old catalog.
    const FString Filename = Path();
    const FString Temp = Filename + TEXT(".tmp-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    if (!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        IFileManager::Get().Delete(*Temp, false, true);
        return Fail(Error, TEXT("Cannot write temporary map catalog"));
    }
    std::error_code Ec;
    std::filesystem::rename(NativePath(Temp), NativePath(Filename), Ec);
    if (Ec)
    {
        IFileManager::Get().Delete(*Temp, false, true);
        return Fail(Error, TEXT("Cannot replace map catalog (check filesystem permissions)"));
    }
    Error.Reset();
    return true;
}

bool FArenaMapRepository::Create(const FString& Name, const FArenaMapConfig& Draft,
                                FString& OutId, FString& Error) const
{
    using namespace ArenaMapCatalogDetail;
    OutId.Reset();
    TArray<FArenaMapEntry> Entries;
    if (!List(Entries, Error)) return false;
    FArenaMapEntry Entry;
    do {
        Entry.Id = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
    } while (Entries.ContainsByPredicate([&Entry](const FArenaMapEntry& E) { return E.Id == Entry.Id; }));
    Entry.Name = Name.TrimStartAndEnd();
    Entry.Config = Draft;
    if (!Validate(Entry, Error)) return false;
    const FString NewId = Entry.Id;
    Entries.Add(MoveTemp(Entry));
    if (!Write(Entries, Error)) return false;
    OutId = NewId;
    return true;
}

bool FArenaMapRepository::CanDelete(const FString& Id, FString& Error,
    const FString& ReplayDirectoryOverride) const
{
    using namespace ArenaMapCatalogDetail;
    FArenaMapEntry Entry;
    if (!Find(Id, Entry, Error)) return false;
    if (Entry.bBuiltIn) return Fail(Error, TEXT("Built-in maps cannot be deleted"));
    return ArenaReplayRepository::CheckMapReferences(Id, Error, ReplayDirectoryOverride);
}

bool FArenaMapRepository::Delete(const FString& Id, FString& Error,
    const FString& ReplayDirectoryOverride) const
{
    using namespace ArenaMapCatalogDetail;
    TArray<FArenaMapEntry> Entries;
    if (!List(Entries, Error)) return false;
    const int32 Index = Entries.IndexOfByPredicate([&Id](const FArenaMapEntry& E) {
        return E.Id.Equals(Id, ESearchCase::CaseSensitive);
    });
    if (Index == INDEX_NONE) return Fail(Error, FString(TEXT("Map not found: ")) + Id);
    if (Entries[Index].bBuiltIn) return Fail(Error, TEXT("Built-in maps cannot be deleted"));
    if (!ArenaReplayRepository::CheckMapReferences(Id, Error, ReplayDirectoryOverride)) return false;
    Entries.RemoveAt(Index);
    return Write(Entries, Error);
}
