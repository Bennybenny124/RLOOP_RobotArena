#pragma once

class UWidgetTree;

// One source of truth for widget names and starter layouts, used in game and editor.
namespace ArenaMenuLayout
{
    void BuildMain(UWidgetTree& Tree);
    void BuildSetup(UWidgetTree& Tree);
    void BuildResult(UWidgetTree& Tree);
    void BuildPause(UWidgetTree& Tree);
}
