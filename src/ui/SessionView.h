#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
{
/** The vertical clip grid: tracks as columns, scenes as rows. Click a clip to launch it,
    double-click an empty slot to make a clip, click a scene button to launch the whole row. */
class SessionView : public juce::Component, private juce::Timer
{
public:
    explicit SessionView (CommandApi&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void visibilityChanged() override;

    /** A clip slot was selected (so the piano roll can open it). */
    std::function<void (te::EditItemID clip)> onClipSelected;

    static constexpr int headerHeight = 30, cellHeight = 38, cellWidth = 120, sceneWidth = 64, stopRow = 30;

private:
    struct Cell { bool empty = true; juce::String name, state; };
    CommandApi& api;
    juce::StringArray trackNames;
    juce::Array<juce::Array<Cell>> grid;   // [scene][track]
    int selTrack = -1, selScene = -1;

    void timerCallback() override;
    void refresh();
    juce::Rectangle<int> cellBounds (int track, int scene) const;
    bool hit (juce::Point<int>, int& track, int& scene) const;
};

} // namespace nova
