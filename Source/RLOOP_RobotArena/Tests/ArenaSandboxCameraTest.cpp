#if WITH_DEV_AUTOMATION_TESTS
#include "../ArenaSandboxCamera.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSandboxCameraTest, "RLOOP.Arena.SandboxCamera",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSandboxCameraTest::RunTest(const FString&)
{
    using namespace ArenaSandboxCamera;
    TestTrue(TEXT("Tool panel reserves the right quarter"), ToolLeft == 0.75);
    for (const auto Size : {FIntPoint(1920,1080),FIntPoint(1280,720),
        FIntPoint(1024,768),FIntPoint(2560,1080),FIntPoint(800,1200)})
    {
        const auto Frame = Calculate(Size);
        const double Height = Frame.OrthoWidth * Size.Y / Size.X;
        const double Left = 0.5 + (-FrameWidthCm/2-Frame.Location.X)/Frame.OrthoWidth;
        const double Right = 0.5 + (FrameWidthCm/2-Frame.Location.X)/Frame.OrthoWidth;
        TestTrue(TEXT("Maximum including walls fits horizontally"), Left >= SafeLeft-1e-9 && Right <= SafeRight+1e-9);
        TestTrue(TEXT("Maximum including walls fits vertically"), 0.5-FrameHeightCm/2/Height >= SafeTop-1e-9 &&
            0.5+FrameHeightCm/2/Height <= SafeBottom+1e-9);
        TestTrue(TEXT("Map does not overlap tools"), Right < ToolLeft);
        TestTrue(TEXT("Map is centered in the editing area"), FMath::Abs((Left + Right) * 0.5 - 0.375) < 1e-9);
    }
    return true;
}
#endif
