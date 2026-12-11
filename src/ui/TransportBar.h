#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
{
/** Top bar: play, stop, record, loop, metronome, tempo, time signature, position. */
/** A number box like Ableton's: drag up/down (or scroll) to change it, Shift for fine steps, double-click to type. */
class DragNumberLabel : public juce::Label
{
public:
    std::function<double()> getValue;                 // current value
    std::function<void (double)> setValue;            // apply a new value
    double step = 1.0, fineStep = 0.1, minValue = 20.0, maxValue = 999.0;

    void mouseDown (const juce::MouseEvent&) override   { if (getValue) startValue = getValue(); }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! getValue || ! setValue || isBeingEdited())
            return;
        auto notches = (double) -e.getDistanceFromDragStartY() / 4.0;
        apply (startValue + notches * (e.mods.isShiftDown() ? fineStep : step));
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (! getValue || ! setValue || isBeingEdited())
            return;
        apply (getValue() + (w.deltaY > 0 ? 1.0 : -1.0) * std::ceil (std::abs (w.deltaY) * 10.0) * (e.mods.isShiftDown() ? fineStep : step));
    }

private:
    double startValue = 0.0;
    void apply (double v)   { setValue (juce::jlimit (minValue, maxValue, v)); }
};

class TransportBar : public juce::Component,
                     private juce::Timer
{
public:
    TransportBar (CommandApi&);

    std::function<void()> onAudioSettings, onAppearance, onFocus;
    /** Called when the computer-keyboard-as-MIDI option is toggled from the MIDI menu. */
    std::function<void()> onToggleComputerKeyboard;
    std::function<bool()> isComputerKeyboardOn;

    void resized() override;
    void paint (juce::Graphics&) override;
    /** Re-applies colours that follow the accent. */
    void refreshLook();

private:
    CommandApi& api;

    juce::TextButton playButton { "Play" }, stopButton { "Stop" }, recordButton { "Rec" },
                     loopButton { "Loop" }, clickButton { "Click" }, settingsButton { "Audio" },
                     lookButton { "Appearance" }, focusButton { "Focus" }, midiButton { "MIDI" };
    DragNumberLabel tempoLabel;
    juce::Label sigLabel, positionLabel, tempoCaption, sigCaption;

    int portTicks = 0;
    void timerCallback() override;
    void refresh();
    void run (const juce::String& name, const juce::var& args = {});
};

} // namespace nova
