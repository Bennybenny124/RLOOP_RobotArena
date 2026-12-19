#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaMenuLayout.h"
#include "../ArenaMenuWidgets.h"
#include "../ArenaSandboxMenu.h"
#include "UObject/UnrealType.h"
#include "Components/HorizontalBox.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/CheckBox.h"
#include "Components/TextBlock.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMenuLayoutTest, "RLOOP.Arena.MenuLayout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaMenuLayoutTest::RunTest(const FString&)
{
    // The editor generator and native fallback share these exact source trees.
    const auto Build = [this](UClass* Parent, void (*Builder)(UWidgetTree&))
    {
        auto* Tree = NewObject<UWidgetTree>();
        Builder(*Tree);
        TestTrue(*Parent->GetName(), Tree->RootWidget != nullptr);
#if WITH_EDITOR
        for (TFieldIterator<FObjectPropertyBase> It(Parent); It; ++It)
        {
            if (!It->HasMetaData(TEXT("BindWidget")) && !It->HasMetaData(TEXT("BindWidgetOptional"))) continue;
            auto* Widget = Tree->FindWidget(It->GetFName());
            const FString Field = Parent->GetName() + TEXT(".") + It->GetName();
            if (TestNotNull(*Field, Widget))
            {
                TestTrue(*Field, Widget->IsA(It->PropertyClass));
                TestTrue(*Field, Widget->bIsVariable != 0);
            }
        }
#endif
        return Tree;
    };
    auto* Main = Build(UArenaMainMenu::StaticClass(), &ArenaMenuLayout::BuildMain);
    auto* Title = Cast<UTextBlock>(Main->FindWidget(TEXT("TitleText")));
    if (TestNotNull(TEXT("Main title"), Title))
        TestEqual(TEXT("Title punctuation"), Title->GetText().ToString(), FString(TEXT("RLOOP: ROBOT ARENA")));

    auto* Setup = Build(UArenaMatchSetupMenu::StaticClass(), &ArenaMenuLayout::BuildSetup);
    auto* Mode = Cast<UTextBlock>(Setup->FindWidget(TEXT("ModeLabel")));
    if (TestNotNull(TEXT("Mode label"), Mode))
        TestEqual(TEXT("Game mode caption"), Mode->GetText().ToString(), FString(TEXT("Game Mode")));
    for (const TCHAR* Name : {TEXT("TitleText"), TEXT("Player0Label"), TEXT("Player1Label"),
        TEXT("Player0ControllerText"), TEXT("Player1ControllerText"), TEXT("ErrorText"),
        TEXT("MapComboBox"), TEXT("ModeComboBox"), TEXT("Player0RoleComboBox"), TEXT("Player1RoleComboBox")})
        TestNull(Name, Setup->FindWidget(FName(Name)));
    for (const TCHAR* Prefix : {TEXT("Map"), TEXT("Mode"), TEXT("Player0Role"), TEXT("Player1Role")})
    {
        const auto Find = [Setup, Prefix](const TCHAR* Suffix)
        {
            return Setup->FindWidget(FName(*(FString(Prefix) + Suffix)));
        };
        auto* Row = Cast<UHorizontalBox>(Find(TEXT("Stepper")));
        if (!TestNotNull(Prefix, Row)) continue;
        TestEqual(TEXT("Stepper width"), Row->GetChildrenCount(), 3);
        TestTrue(TEXT("Previous button"), Row->GetChildAt(0) == Find(TEXT("PrevButton")));
        TestTrue(TEXT("Value in center"), Row->GetChildAt(1) == Find(TEXT("ValueText")));
        TestTrue(TEXT("Next button"), Row->GetChildAt(2) == Find(TEXT("NextButton")));
    }
    TestEqual(TEXT("Previous wraps"), ArenaMenuLayout::StepIndex(0, -1, 3), 2);
    TestEqual(TEXT("Next wraps"), ArenaMenuLayout::StepIndex(2, 1, 3), 0);
    TestEqual(TEXT("Only one map"), ArenaMenuLayout::StepIndex(0, 1, 1), 0);
    TestEqual(TEXT("Empty catalog"), ArenaMenuLayout::StepIndex(-1, 1, 0), -1);

    auto* Record = Cast<UCheckBox>(Setup->FindWidget(TEXT("RecordMatchCheckBox")));
    if (TestNotNull(TEXT("RecordMatchCheckBox"), Record))
        TestTrue(TEXT("Record Match defaults to checked"), Record->IsChecked());

    auto* Replay = Build(UArenaReplayMenu::StaticClass(), &ArenaMenuLayout::BuildReplayLibrary);
    TestNull(TEXT("No replay details line"), Replay->FindWidget(TEXT("Details")));
    TestNotNull(TEXT("Replay status retained"), Replay->FindWidget(TEXT("Status")));
    auto* Maps = Build(UArenaMapMenu::StaticClass(), &ArenaMenuLayout::BuildMapLibrary);
    TestNotNull(TEXT("Map details retained"), Maps->FindWidget(TEXT("Details")));
    Build(UArenaLibraryEntry::StaticClass(), &ArenaMenuLayout::BuildLibraryEntry);
    Build(UArenaSandboxMenu::StaticClass(), &ArenaMenuLayout::BuildSandbox);
    Build(UArenaMatchControls::StaticClass(), &ArenaMenuLayout::BuildMatchControls);
    Build(UArenaMatchResultMenu::StaticClass(), &ArenaMenuLayout::BuildResult);
    Build(UArenaPauseMenu::StaticClass(), &ArenaMenuLayout::BuildPause);
    return true;
}
#endif
