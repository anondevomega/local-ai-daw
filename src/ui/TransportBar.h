#pragma once

#include "core/CommandApi.h"
#include "Theme.h"

namespace nova
{
/** Top bar: play, stop, record, loop, metronome, tempo, time signature, position. */
class TransportBar : public juce::Component,
                     private juce::Timer
{
public:
    TransportBar (CommandApi&);

    std::function<void()> onAudioSettings, onAppearance, onFocus;

    void resized() override;
    void paint (juce::Graphics&) override;
    /** Re-applies colours that follow the accent. */
    void refreshLook();

private:
    CommandApi& api;

    juce::TextButton playButton { "Play" }, stopButton { "Stop" }, recordButton { "Rec" },
                     loopButton { "Loop" }, clickButton { "Click" }, settingsButton { "Audio" },
                     lookButton { "Appearance" }, focusButton { "Focus" };
    juce::Label tempoLabel, sigLabel, positionLabel, tempoCaption, sigCaption;

    void timerCallback() override;
    void refresh();
    void run (const juce::String& name, const juce::var& args = {});
};

} // namespace nova
