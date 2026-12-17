#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaMenuLayout.h"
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
    UWidgetTree* Main = NewObject<UWidgetTree>();
    ArenaMenuLayout::BuildMain(*Main);
    for (const TCHAR* Name : {TEXT("StartGameButton"), TEXT("ManageReplaysButton"),
        TEXT("ManageMapsButton"), TEXT("ExitGameButton")})
        TestNotNull(Name, Cast<UButton>(Main->FindWidget(FName(Name))));

    UWidgetTree* Setup = NewObject<UWidgetTree>();
    ArenaMenuLayout::BuildSetup(*Setup);
    for (const TCHAR* Name : {TEXT("MapComboBox"), TEXT("ModeComboBox"), TEXT("Player0RoleComboBox"),
        TEXT("Player1RoleComboBox")})
        TestNotNull(Name, Cast<UComboBoxString>(Setup->FindWidget(FName(Name))));
    for (const TCHAR* Name : {TEXT("StartMatchButton"), TEXT("BackButton")})
        TestNotNull(Name, Cast<UButton>(Setup->FindWidget(FName(Name))));

    auto* Record = Cast<UCheckBox>(Setup->FindWidget(TEXT("RecordMatchCheckBox")));
    if (TestNotNull(TEXT("RecordMatchCheckBox"), Record))
        TestTrue(TEXT("Record Match defaults to checked"), Record->IsChecked());

    UWidgetTree* Result = NewObject<UWidgetTree>();
    ArenaMenuLayout::BuildResult(*Result);
    TestNotNull(TEXT("ResultText"), Cast<UTextBlock>(Result->FindWidget(TEXT("ResultText"))));
    TestNotNull(TEXT("RestartButton"), Cast<UButton>(Result->FindWidget(TEXT("RestartButton"))));
    TestNotNull(TEXT("ExitMatchButton"), Cast<UButton>(Result->FindWidget(TEXT("ExitMatchButton"))));
    UWidgetTree* Pause = NewObject<UWidgetTree>();
    ArenaMenuLayout::BuildPause(*Pause);
    TestNotNull(TEXT("ContinueButton"), Cast<UButton>(Pause->FindWidget(TEXT("ContinueButton"))));
    TestNotNull(TEXT("QuitButton"), Cast<UButton>(Pause->FindWidget(TEXT("QuitButton"))));
    return true;
}
#endif
