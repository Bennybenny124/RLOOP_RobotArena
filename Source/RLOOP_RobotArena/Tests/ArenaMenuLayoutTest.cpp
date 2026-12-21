#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaMenuLayout.h"
#include "../ArenaMenuWidgets.h"
#include "../ArenaSandboxMenu.h"
#include "UObject/UnrealType.h"
#include "Components/HorizontalBox.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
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
    auto* Maps = Build(UArenaMapMenu::StaticClass(), &ArenaMenuLayout::BuildMapLibrary);
    TestNotNull(TEXT("Map details retained"), Maps->FindWidget(TEXT("Details")));
    for (auto* Library : {Replay, Maps})
    {
        TestNull(TEXT("No library status"), Library->FindWidget(TEXT("Status")));
        TestNull(TEXT("No second delete button"), Library->FindWidget(TEXT("ConfirmDeleteButton")));
        auto* Delete = Cast<UButton>(Library->FindWidget(TEXT("DeleteButton")));
        if (TestNotNull(TEXT("Delete"), Delete))
            TestTrue(TEXT("Editable confirmation label"), Delete->GetChildAt(0) == Library->FindWidget(TEXT("DeleteButtonText")));
    }
    auto* Entry = Build(UArenaLibraryEntry::StaticClass(), &ArenaMenuLayout::BuildLibraryEntry);
    TestNotNull(TEXT("Independent row detail"), Entry->FindWidget(TEXT("EntryDetailText")));
    auto* Sandbox = Build(UArenaSandboxMenu::StaticClass(), &ArenaMenuLayout::BuildSandbox);
    TestNull(TEXT("No draft summary"), Sandbox->FindWidget(TEXT("Summary")));
    auto* Surface = Sandbox->FindWidget(TEXT("HitSurface"));
    auto* Tools = Sandbox->FindWidget(TEXT("ToolPanel"));
    auto* SurfaceSlot = Surface ? Cast<UCanvasPanelSlot>(Surface->Slot) : nullptr;
    auto* ToolSlot = Tools ? Cast<UCanvasPanelSlot>(Tools->Slot) : nullptr;
    if (TestNotNull(TEXT("Sandbox grid slot"), SurfaceSlot) && TestNotNull(TEXT("Sandbox tool slot"), ToolSlot))
    {
        const auto Grid = SurfaceSlot->GetAnchors();
        const auto Panel = ToolSlot->GetAnchors();
        TestTrue(TEXT("Grid spans left three quarters"), Grid.Minimum.X == 0 && Grid.Maximum.X == 0.75);
        TestTrue(TEXT("Tools fill right quarter"), Panel.Minimum.X == Grid.Maximum.X && Panel.Maximum.X == 1 &&
            Panel.Minimum.Y == 0 && Panel.Maximum.Y == 1);
    }
    const auto CheckText = [this](UWidgetTree* Tree, const TCHAR* Name, const TCHAR* Expected)
    {
        auto* Label = Cast<UTextBlock>(Tree->FindWidget(FName(Name)));
        if (TestNotNull(Name, Label)) TestEqual(Name, Label->GetText().ToString(), FString(Expected));
    };
    CheckText(Sandbox, TEXT("TitleText"), TEXT("NEW MAP"));
    CheckText(Sandbox, TEXT("ResizeButtonText"), TEXT("Apply size"));
    CheckText(Sandbox, TEXT("RandomLabel"), TEXT("Random Boxes (Not Previewed)"));
    auto* HUD = NewObject<UWidgetTree>();
    ArenaMenuLayout::BuildHUD(*HUD);
    TestTrue(TEXT("HUD leaves hierarchy to Blueprint"), HUD->RootWidget == nullptr);
    auto* Result = Build(UArenaMatchResultMenu::StaticClass(), &ArenaMenuLayout::BuildResult);
    CheckText(Result, TEXT("ReplaySaveText"), TEXT("Replay Saved"));
    Build(UArenaPauseMenu::StaticClass(), &ArenaMenuLayout::BuildPause);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLibraryActionsTest, "RLOOP.Arena.LibraryActions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaLibraryActionsTest::RunTest(const FString&)
{
    auto* Replay = NewObject<UArenaReplayMenu>();
    Replay->WatchButton = NewObject<UButton>();
    Replay->DeleteButton = NewObject<UButton>();
    Replay->DeleteButtonText = NewObject<UTextBlock>();
    Replay->WatchButton->SetVisibility(ESlateVisibility::Collapsed);
    Replay->DeleteButton->SetVisibility(ESlateVisibility::Collapsed);
    const auto CheckReplay = [this, Replay](bool bWatch, bool bDelete)
    {
        TestTrue(TEXT("Watch stays visible"), Replay->WatchButton->GetVisibility() == ESlateVisibility::Visible);
        TestTrue(TEXT("Delete stays visible"), Replay->DeleteButton->GetVisibility() == ESlateVisibility::Visible);
        TestEqual(TEXT("Watch requires a playable selection"), Replay->WatchButton->GetIsEnabled(), bWatch);
        TestEqual(TEXT("Delete requires a selection"), Replay->DeleteButton->GetIsEnabled(), bDelete);
    };
    Replay->Select(FString());
    CheckReplay(false, false);
    auto& Entry = Replay->Catalog.AddDefaulted_GetRef();
    Entry.Filename = TEXT("example.replay");
    Replay->Select(Entry.Filename);
    CheckReplay(false, true);
    Entry.bWatchable = true;
    Replay->Select(Entry.Filename);
    CheckReplay(true, true);
    Replay->Catalog.Reset();
    Replay->UpdateSelection();
    CheckReplay(false, false);

    auto* Maps = NewObject<UArenaMapMenu>();
    Maps->DeleteButton = NewObject<UButton>();
    Maps->Details = NewObject<UTextBlock>();
    Maps->Select(FString());
    TestTrue(TEXT("Map Delete stays visible"), Maps->DeleteButton->GetVisibility() == ESlateVisibility::Visible);
    TestFalse(TEXT("No map selected"), Maps->DeleteButton->GetIsEnabled());
    const FString Caption(TEXT("Confirm Deletion"));
    TestEqual(TEXT("Replay confirmation"), Replay->ConfirmDeleteCaption.ToString(), Caption);
    TestEqual(TEXT("Map confirmation"), Maps->ConfirmDeleteCaption.ToString(), Caption);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaDeleteConfirmationTest, "RLOOP.Arena.DeleteConfirmation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaDeleteConfirmationTest::RunTest(const FString&)
{
    FArenaDeleteConfirmation Confirmation;
    auto* Label = NewObject<UTextBlock>();
    Label->SetText(FText::FromString(TEXT("Remove")));
    const FText Confirm = FArenaDeleteConfirmation::DefaultCaption();
    const FText Legacy = FText::FromString(TEXT("confirm deletion"));
    TestFalse(TEXT("Legacy WBP first click"), Confirmation.Click(TEXT("Map"), Label, Legacy));
    TestEqual(TEXT("Legacy caption upgraded"), Label->GetText().ToString(), FString(TEXT("Confirm Deletion")));
    Confirmation.Cancel(Label);
    const FText Custom = FText::FromString(TEXT("Remove this map?"));
    TestFalse(TEXT("Custom first click"), Confirmation.Click(TEXT("Map"), Label, Custom));
    TestEqual(TEXT("Custom caption retained"), Label->GetText().ToString(), Custom.ToString());
    Confirmation.Cancel(Label);
    TestFalse(TEXT("First click only arms"), Confirmation.Click(TEXT("Map"), Label, Confirm));
    TestEqual(TEXT("Same label changes"), Label->GetText().ToString(), Confirm.ToString());
    TestFalse(TEXT("Different case is a different record"), Confirmation.Click(TEXT("map"), Label, Confirm));
    TestTrue(TEXT("Second click on same item"), Confirmation.Click(TEXT("map"), Label, Confirm));
    TestEqual(TEXT("Restores Designer caption"), Label->GetText().ToString(), FString(TEXT("Remove")));
    TestFalse(TEXT("Confirmation consumed"), Confirmation.Click(TEXT("map"), Label, Confirm));
    Confirmation.Cancel(Label);
    TestFalse(TEXT("Refresh or selection cancels"), Confirmation.Click(TEXT("map"), Label, Confirm));
    TestFalse(TEXT("Missing label cannot confirm"), Confirmation.Click(TEXT("map"), nullptr, Confirm));
    TestFalse(TEXT("Missing key cannot confirm"), Confirmation.Click(FString(), Label, Confirm));
    return true;
}
#endif
