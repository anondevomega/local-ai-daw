#pragma once

#include "Theme.h"
#include "Appearance.h"

namespace loopwright
{
/** A thin horizontal handle between two panels. Drag to resize; double-click to toggle full screen. */
class ResizeBar : public juce::Component
{
public:
    ResizeBar() { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

    std::function<void (int dy)> onDrag;
    std::function<void()> onDoubleClick;

    void paint (juce::Graphics& g) override
    {
        auto active = isMouseOverOrDragging();
        g.setColour (active ? Appearance::accent().withAlpha (0.8f) : Palette::outline);
        g.fillRect (getLocalBounds().withSizeKeepingCentre (getWidth(), active ? 3 : 1));

        g.setColour (active ? Appearance::accent() : Palette::textDim.withAlpha (0.6f));
        for (int i = -2; i <= 2; ++i)
            g.fillEllipse ((float) getWidth() * 0.5f + (float) i * 8.0f - 1.5f, (float) getHeight() * 0.5f - 1.5f, 3.0f, 3.0f);
    }

    void mouseEnter (const juce::MouseEvent&) override  { repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { repaint(); }
    void mouseDown (const juce::MouseEvent& e) override { lastY = e.getScreenY(); }
    void mouseUp (const juce::MouseEvent&) override     { repaint(); }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        auto dy = e.getScreenY() - lastY;
        lastY = e.getScreenY();
        if (dy != 0 && onDrag)
            onDrag (dy);
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (onDoubleClick)
            onDoubleClick();
    }

private:
    int lastY = 0;
};

} // namespace loopwright
