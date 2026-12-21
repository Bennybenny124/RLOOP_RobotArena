#include "Arena.h"
#include "ArenaMenuWidgets.h"
#include "ArenaSandboxMenu.h"

#if WITH_EDITOR
#include "ArenaMenuLayout.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintFactory.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Widget.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "UObject/UnrealType.h"

namespace
{
// Treat optional bindings as required on fresh templates too. They are
// optional at runtime only to keep hand-authored legacy assets compatible.
bool CheckMenuBindings(const FString& Name, UClass* Parent, UWidgetTree& Tree)
{
    bool bValid = true;
    for (TFieldIterator<FObjectPropertyBase> It(Parent); It; ++It)
    {
        if (!It->HasMetaData(TEXT("BindWidget")) && !It->HasMetaData(TEXT("BindWidgetOptional"))) continue;
        UWidget* Widget = Tree.FindWidget(It->GetFName());
        if (!Widget || !Widget->IsA(It->PropertyClass) || !Widget->bIsVariable)
        {
            UE_LOG(LogTemp, Error, TEXT("%s needs a variable named %s of type %s"),
                *Name, *It->GetName(), *It->PropertyClass->GetName());
            bValid = false;
        }
    }
    return bValid;
}

UClass* FindOrCreateMenuBlueprint(const FString& Name, UClass* Parent,
    void (*BuildLayout)(UWidgetTree&))
{
    // Keep earlier templates and the hand-authored /Game/UI/WBP_HUD intact.
    const FString Folder = TEXT("/Game/UI/Generated/PolishV2");
    const FString PackageName = Folder / Name;
    const FString ObjectPath = PackageName + TEXT(".") + Name;

    // Never replace or edit a user's asset, even when it has the wrong parent.
    if (UObject* Existing = LoadObject<UObject>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn))
    {
        auto* Blueprint = Cast<UWidgetBlueprint>(Existing);
        if (Blueprint && Blueprint->WidgetTree && Blueprint->GeneratedClass &&
            Blueprint->GeneratedClass->IsChildOf(Parent) && Blueprint->Status != BS_Error)
        {
            // Re-running checks the edited tree without rewriting it.
            if (!CheckMenuBindings(Name, Parent, *Blueprint->WidgetTree)) return nullptr;
            return Blueprint->GeneratedClass;
        }
        UE_LOG(LogTemp, Warning, TEXT("Existing menu asset is incompatible; leaving unchanged: %s"), *ObjectPath);
        return nullptr;
    }
    if (FPackageName::DoesPackageExist(PackageName))
    {
        UE_LOG(LogTemp, Warning, TEXT("Menu package already exists; leaving unchanged: %s"), *PackageName);
        return nullptr;
    }

    auto* Factory = NewObject<UWidgetBlueprintFactory>();
    Factory->ParentClass = Parent;
    auto& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
    auto* Blueprint = Cast<UWidgetBlueprint>(
        AssetTools.CreateAsset(Name, Folder, UWidgetBlueprint::StaticClass(), Factory));
    if (!Blueprint || !Blueprint->WidgetTree)
    {
        UE_LOG(LogTemp, Error, TEXT("Failed to create menu asset: %s"), *ObjectPath);
        return nullptr;
    }

    Blueprint->Modify();
    UWidgetTree* Tree = Blueprint->WidgetTree;
    Tree->Modify();
    // Factory settings may create an empty root. Only touch the newly created asset.
    if (UWidget* Root = Tree->RootWidget)
    {
        Blueprint->WidgetVariableNameToGuidMap.Remove(Root->GetFName());
        Tree->RemoveWidget(Root);
    }
    Tree->RootWidget = nullptr;
    BuildLayout(*Tree);
    // These widgets were not dragged in through the Designer. Register their
    // identities before compiling so edits and graph references survive reload.
    Tree->ForEachWidget([Blueprint](UWidget* Widget)
    {
        Widget->SetFlags(RF_Transactional);
        const FName WidgetName = Widget->GetFName();
        if (!Blueprint->WidgetVariableNameToGuidMap.Contains(WidgetName))
            Blueprint->OnVariableAdded(WidgetName);
    });
    if (!CheckMenuBindings(Name, Parent, *Tree)) return nullptr;

    // The normal UMG compiler binds native properties by name/type.
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
    FKismetEditorUtilities::CompileBlueprint(Blueprint);
    Blueprint->MarkPackageDirty();
    if (Blueprint->Status == BS_Error || !Blueprint->GeneratedClass ||
        !Blueprint->GeneratedClass->IsChildOf(Parent))
    {
        UE_LOG(LogTemp, Error, TEXT("Menu asset compile failed: %s; inspect Compiler Results"), *ObjectPath);
        return nullptr;
    }
    UE_LOG(LogTemp, Display, TEXT("Created editable menu asset: %s (Save All to persist)"), *ObjectPath);
    return Blueprint->GeneratedClass;
}
}
#endif

void AArena::GenerateMenuWidgetBlueprints()
{
#if WITH_EDITOR
    if (IsTemplate() || !GetWorld() || GetWorld()->IsGameWorld())
    {
        UE_LOG(LogTemp, Warning, TEXT("Generate menus from a placed Arena actor in the editor, not during play"));
        return;
    }

    Modify();
    const auto Generate = []<typename T>(TSubclassOf<T>& Assigned, const TCHAR* Name,
                                          void (*BuildLayout)(UWidgetTree&))
    {
        UClass* Created = FindOrCreateMenuBlueprint(Name, T::StaticClass(), BuildLayout);
        if (!Created) return;
        if (!Assigned) Assigned = Created;
        else if (Assigned.Get() != Created)
            UE_LOG(LogTemp, Display, TEXT("%s ready. Keeping existing assignment %s"), Name, *Assigned->GetPathName());
    };
    Generate(MainMenuClass, TEXT("WBP_MainMenu"), &ArenaMenuLayout::BuildMain);
    Generate(MatchSetupMenuClass, TEXT("WBP_MatchSetup"), &ArenaMenuLayout::BuildSetup);
    Generate(ReplayMenuClass, TEXT("WBP_ReplayLibrary"), &ArenaMenuLayout::BuildReplayLibrary);
    Generate(ReplayEntryClass, TEXT("WBP_ReplayEntry"), &ArenaMenuLayout::BuildLibraryEntry);
    Generate(MapMenuClass, TEXT("WBP_MapLibrary"), &ArenaMenuLayout::BuildMapLibrary);
    Generate(MapEntryClass, TEXT("WBP_MapEntry"), &ArenaMenuLayout::BuildLibraryEntry);
    Generate(SandboxMenuClass, TEXT("WBP_Sandbox"), &ArenaMenuLayout::BuildSandbox);
    // Keep the optional empty parent template, but only BP_Arena owns HUD instances.
    FindOrCreateMenuBlueprint(TEXT("WBP_HUD"), UArenaHUD::StaticClass(), &ArenaMenuLayout::BuildHUD);
    Generate(PauseMenuClass, TEXT("WBP_PauseMenu"), &ArenaMenuLayout::BuildPause);
    Generate(MatchResultMenuClass, TEXT("WBP_MatchResult"), &ArenaMenuLayout::BuildResult);
    MarkPackageDirty();
#endif
}
