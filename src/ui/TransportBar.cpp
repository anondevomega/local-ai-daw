#include "TransportBar.h"
#include "Appearance.h"

namespace nova
{
static juce::var objWith (const char* key, juce::var value)
{
    auto* o = new juce::DynamicObject();
    o->setProperty (key, value);
    return juce::var (o);
}

TransportBar::TransportBar (CommandApi& a) : api (a)
{
    for (auto* b : { &playButton, &stopButton, &recordButton, &loopButton, &clickButton, &settingsButton, &lookButton, &focusButton, &midiButton })
        addAndMakeVisible (b);

    playButton.onClick   = [this] { run ("play"); };
    stopButton.onClick   = [this]
    {
        // Second press of stop returns to the start, like most DAWs.
        if (! api.getSession().getTransport().isPlaying())
            run ("set_position", objWith ("beats", 0));
        run ("stop");
    };
    recordButton.onClick = [this] { run (api.getSession().getTransport().isRecording() ? "stop" : "record"); };
    clickButton.onClick  = [this] { run ("set_metronome", objWith ("enabled", ! api.getSession().getEdit().clickTrackEnabled.get())); };
    loopButton.onClick   = [this]
    {
        auto& tc = api.getSession().getTransport();
        auto& s = api.getSession();
        auto range = tc.getLoopRange();
        auto start = s.secondsToBeats (range.getStart().inSeconds());
        auto len = s.secondsToBeats (range.getEnd().inSeconds()) - start;

        if (len <= 0.0)
        {
            start = 0.0;
            len = s.getBeatsPerBar() * 4.0;
        }

        auto* o = new juce::DynamicObject();
        o->setProperty ("start_beats", start);
        o->setProperty ("length_beats", len);
        o->setProperty ("enabled", ! tc.looping.get());
        run ("set_loop", juce::var (o));
    };
    settingsButton.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
    focusButton.onClick = [this] { if (onFocus) onFocus(); };
    focusButton.setTooltip ("Full-screen arrangement: hide the browser and bottom panel (Cmd+Shift+A, Esc to return)");
    lookButton.onClick = [this] { if (onAppearance) onAppearance(); };
    lookButton.setTooltip ("Change the background image, panel transparency and accent colour");

    recordButton.setColour (juce::TextButton::buttonOnColourId, Palette::record);
    midiButton.setTooltip ("MIDI keyboards and controllers: choose inputs, or play with the computer keyboard (M)");
    midiButton.onClick = [this]
    {
        auto& s = api.getSession();
        s.refreshMidiPorts();
        juce::PopupMenu m;
        m.addSectionHeader ("MIDI inputs (the selected MIDI track is armed)");
        int ports = 0;
        auto devices = s.describeMidiInputs();
        if (auto* list = devices.getArray())
            for (auto& d : *list)
                if (d.getProperty ("kind", {}).toString() == "port")
                {
                    ++ports;
                    auto name = d.getProperty ("name", {}).toString();
                    bool on = (bool) d.getProperty ("enabled", false);
                    m.addItem (name, true, on, [this, name, on] { api.getSession().setMidiInputEnabled (name, ! on); });
                }
        if (ports == 0)
            m.addItem ("No MIDI keyboard found. Plug one in, it shows up here.", false, false, nullptr);
        m.addSeparator();
        m.addItem ("Computer keyboard as MIDI   (M)", true, isComputerKeyboardOn && isComputerKeyboardOn(),
                   [this] { if (onToggleComputerKeyboard) onToggleComputerKeyboard(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&midiButton));
    };

    auto setupValue = [this] (juce::Label& l)
    {
        addAndMakeVisible (l);
        l.setEditable (false, true, false);
        l.setJustificationType (juce::Justification::centred);
        l.setColour (juce::Label::backgroundColourId, Palette::panelRaised);
        l.setColour (juce::Label::outlineColourId, Palette::outline);
        l.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    };
    setupValue (tempoLabel);
    tempoLabel.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    tempoLabel.setTooltip ("Drag up/down or scroll to change the tempo. Shift = fine. Double-click to type.");
    tempoLabel.minValue = 20.0;
    tempoLabel.maxValue = 300.0;
    tempoLabel.getValue = [this] { return api.getSession().getEdit().tempoSequence.getTempo (0)->getBpm(); };
    tempoLabel.setValue = [this] (double bpm)
    {
        run ("set_tempo", objWith ("bpm", std::round (bpm * 100.0) / 100.0));
        refresh();
    };
    setupValue (sigLabel);

    tempoLabel.onTextChange = [this] { run ("set_tempo", objWith ("bpm", tempoLabel.getText().getDoubleValue())); };
    sigLabel.onTextChange = [this]
    {
        auto parts = juce::StringArray::fromTokens (sigLabel.getText(), "/", "");
        auto* o = new juce::DynamicObject();
        o->setProperty ("numerator", parts[0].getIntValue());
        o->setProperty ("denominator", parts[1].getIntValue());
        run ("set_time_signature", juce::var (o));
    };

    for (auto* c : { &tempoCaption, &sigCaption })
    {
        addAndMakeVisible (c);
        c->setColour (juce::Label::textColourId, Palette::textDim);
        c->setFont (juce::FontOptions (11.0f));
        c->setJustificationType (juce::Justification::centredRight);
    }
    tempoCaption.setText ("BPM", juce::dontSendNotification);
    sigCaption.setText ("SIG", juce::dontSendNotification);

    addAndMakeVisible (positionLabel);
    positionLabel.setJustificationType (juce::Justification::centred);
    positionLabel.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 18.0f, juce::Font::bold));
    refreshLook();

    refresh();
    startTimerHz (30);
}

void TransportBar::refreshLook()
{
    positionLabel.setColour (juce::Label::backgroundColourId, Palette::background.withAlpha (0.85f));
    positionLabel.setColour (juce::Label::textColourId, Appearance::accent().brighter (0.4f));
    positionLabel.setColour (juce::Label::outlineColourId, Appearance::accent().withAlpha (0.35f));
    repaint();
}

void TransportBar::run (const juce::String& name, const juce::var& args)
{
    api.execute (name, args);
    refresh();
}

void TransportBar::refresh()
{
    auto& s = api.getSession();
    auto& edit = s.getEdit();
    auto& tc = s.getTransport();

    playButton.setToggleState (tc.isPlaying(), juce::dontSendNotification);
    recordButton.setToggleState (tc.isRecording(), juce::dontSendNotification);
    loopButton.setToggleState (tc.looping.get(), juce::dontSendNotification);
    clickButton.setToggleState (edit.clickTrackEnabled.get(), juce::dontSendNotification);

    if (! tempoLabel.isBeingEdited())
        tempoLabel.setText (juce::String (edit.tempoSequence.getTempo (0)->getBpm(), 2), juce::dontSendNotification);

    if (! sigLabel.isBeingEdited())
        sigLabel.setText (edit.tempoSequence.getTimeSig (0)->getStringTimeSig(), juce::dontSendNotification);

    auto beats = s.secondsToBeats (tc.getPosition().inSeconds()) + 1.0e-6; // avoid 5.99999 showing as the previous 16th
    auto perBar = s.getBeatsPerBar();
    auto bar = (int) std::floor (beats / perBar) + 1;
    auto beat = (int) std::floor (std::fmod (beats, (double) perBar)) + 1;
    auto sixteenth = (int) std::floor (std::fmod (beats, 1.0) * 4.0) + 1;
    positionLabel.setText (juce::String (bar) + " . " + juce::String (beat) + " . " + juce::String (sixteenth),
                           juce::dontSendNotification);
}

void TransportBar::timerCallback()
{
    if (++portTicks % 60 == 0)
        api.getSession().refreshMidiPorts();   // hot-plug: keyboards appear without restarting

    refresh();
}

void TransportBar::paint (juce::Graphics& g)
{
    g.fillAll (Appearance::panel());
    g.setColour (Appearance::accent().withAlpha (0.55f));
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (10, 8);

    tempoCaption.setBounds (r.removeFromLeft (34));
    tempoLabel.setBounds (r.removeFromLeft (72));
    r.removeFromLeft (8);
    sigCaption.setBounds (r.removeFromLeft (30));
    sigLabel.setBounds (r.removeFromLeft (52));
    r.removeFromLeft (8);
    clickButton.setBounds (r.removeFromLeft (52));

    settingsButton.setBounds (r.removeFromRight (64));
    r.removeFromRight (6);
    midiButton.setBounds (r.removeFromRight (56));
    r.removeFromRight (6);
    lookButton.setBounds (r.removeFromRight (96));
    r.removeFromRight (6);
    focusButton.setBounds (r.removeFromRight (70));

    auto centre = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 420), r.getHeight());
    playButton.setBounds (centre.removeFromLeft (56));
    centre.removeFromLeft (4);
    stopButton.setBounds (centre.removeFromLeft (56));
    centre.removeFromLeft (4);
    recordButton.setBounds (centre.removeFromLeft (56));
    centre.removeFromLeft (4);
    loopButton.setBounds (centre.removeFromLeft (56));
    centre.removeFromLeft (12);
    positionLabel.setBounds (centre);
}

} // namespace nova
