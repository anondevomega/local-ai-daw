#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace loopwright
{
/** Bottom panel: the selected track's instruments and effects, left to right in signal order. */
class DevicePanel : public juce::Component,
                    public juce::DragAndDropTarget,
                    private juce::Timer
{
public:
    explicit DevicePanel (CommandApi&);
    ~DevicePanel() override;

    void setTrack (int trackIndex);
    std::function<void (const juce::String& pluginId)> onPluginDropped;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override  { dragHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override   { dragHover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

private:
    class Card;

    CommandApi& api;
    int track = -1;
    juce::String signature;
    juce::OwnedArray<Card> cards;
    juce::Viewport viewport;
    juce::Component strip;
    bool dragHover = false;

    void timerCallback() override;
    void rebuild();
    juce::String computeSignature();
};

} // namespace loopwright
