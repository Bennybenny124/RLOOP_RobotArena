#pragma once

class UWidgetTree;

// One source of truth for widget names and starter layouts, used in game and editor.
namespace ArenaMenuLayout
{
    // Direction is -1 or +1. Empty selectors have no active option.
    constexpr int StepIndex(int Index, int Direction, int Count)
    {
        return Count > 0 ? (Index + Direction + Count) % Count : -1;
    }

    void BuildMain(UWidgetTree& Tree);
    void BuildSetup(UWidgetTree& Tree);
    void BuildReplayLibrary(UWidgetTree& Tree);
    void BuildMapLibrary(UWidgetTree& Tree);
    void BuildLibraryEntry(UWidgetTree& Tree);
    void BuildSandbox(UWidgetTree& Tree);
    void BuildMatchControls(UWidgetTree& Tree);
    void BuildResult(UWidgetTree& Tree);
    void BuildPause(UWidgetTree& Tree);
}
