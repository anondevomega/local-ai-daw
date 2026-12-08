#include "MainComponent.h"

namespace loopwright
{
static constexpr int browserWidth = 210, devicePanelHeight = 150, transportHeight = 50;

MainComponent::MainComponent (CommandApi& a)
    : api (a), transport (a), arrangement (a)
{
    setLookAndFeel (&theme);
    juce::LookAndFeel::setDefaultLookAndFeel (&theme);

    addAndMakeVisible (transport);
    addAndMakeVisible (arrangement);
    transport.onAudioSettings = [this] { showAudioSettings(); };
    arrangement.onSelectionChanged = [this] { repaint(); };

   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (this);
   #else
    menuBar = std::make_unique<juce::MenuBarComponent> (this);
    addAndMakeVisible (*menuBar);
   #endif

    setWantsKeyboardFocus (true);
    setSize (1280, 800);
}

MainComponent::~MainComponent()
{
   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
   #endif
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background);

    auto r = getLocalBounds();
    if (menuBar != nullptr)
        r.removeFromTop (menuBar->getHeight());
    r.removeFromTop (transportHeight);

    // Browser (filled in phase 2: plugins, presets, samples)
    auto browser = r.removeFromLeft (browserWidth);
    g.setColour (Palette::panel);
    g.fillRect (browser);
    g.setColour (Palette::outline);
    g.drawVerticalLine (browser.getRight() - 1, (float) browser.getY(), (float) browser.getBottom());

    auto b = browser.reduced (14, 12);
    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("Browser", b.removeFromTop (20), juce::Justification::centredLeft);
    g.setColour (Palette::textDim);
    g.setFont (juce::FontOptions (12.0f));
    for (auto* item : { "Instruments", "Audio effects", "MIDI effects", "Plugins", "Samples", "Clips" })
        g.drawText (item, b.removeFromTop (22), juce::Justification::centredLeft);

    b.removeFromTop (16);
    g.setFont (juce::FontOptions (11.0f));
    g.drawFittedText ("Plugin scanning and drag-and-drop arrive in phase 2.\n\n"
                      "Space  play / stop\n"
                      "Cmd+Shift+T  MIDI track\n"
                      "Cmd+T  audio track\n"
                      "Double-click lane  new clip\n"
                      "Drag clip  move (Alt = 1/16)\n"
                      "Cmd + / Cmd -  zoom",
                      b.removeFromTop (160), juce::Justification::topLeft, 12);

    // Device chain for the selected track
    auto devices = r.removeFromBottom (devicePanelHeight);
    g.setColour (Palette::panel);
    g.fillRect (devices);
    g.setColour (Palette::outline);
    g.drawHorizontalLine (devices.getY(), (float) devices.getX(), (float) devices.getRight());

    auto d = devices.reduced (14, 12);
    auto* track = api.getSession().getTrack (arrangement.getSelectedTrack());
    g.setColour (Palette::text);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (track != nullptr ? track->getName() + "  -  device chain" : juce::String ("Device chain"),
                d.removeFromTop (20), juce::Justification::centredLeft);
    g.setColour (Palette::textDim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (track != nullptr ? "Instruments and effects (VST3 and AU) load here in phase 2."
                                 : "Select a track to see its instruments and effects.",
                d.removeFromTop (24), juce::Justification::centredLeft);
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    if (menuBar != nullptr)
        menuBar->setBounds (r.removeFromTop (24));
    transport.setBounds (r.removeFromTop (transportHeight));
    r.removeFromLeft (browserWidth);
    r.removeFromBottom (devicePanelHeight);
    arrangement.setBounds (r);
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    auto cmd = key.getModifiers().isCommandDown();
    auto shift = key.getModifiers().isShiftDown();
    auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (key == juce::KeyPress::spaceKey)       { togglePlay(); return true; }
    if (cmd && ch == 'z')                      { api.execute (shift ? "redo" : "undo"); return true; }
    if (cmd && ch == 's')                      { saveSong (shift); return true; }
    if (cmd && ch == 'o')                      { openSong(); return true; }
    if (cmd && ch == 'n')                      { newSong(); return true; }
    if (cmd && ch == 't')                      { addTrack (shift ? "midi" : "audio"); return true; }

    return false;
}

void MainComponent::togglePlay()
{
    api.execute (api.getSession().getTransport().isPlaying() ? "stop" : "play");
}

void MainComponent::addTrack (const char* kind)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("kind", kind);
    api.execute ("create_track", juce::var (o));
}

//==============================================================================
juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "Create", "Options" };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu m;
    auto& undo = api.getSession().getUndoManager();

    switch (index)
    {
        case 0:
            m.addItem ("New Song", [this] { newSong(); });
            m.addItem ("Open...", [this] { openSong(); });
            m.addSeparator();
            m.addItem ("Save", [this] { saveSong (false); });
            m.addItem ("Save As...", [this] { saveSong (true); });
            break;
        case 1:
            m.addItem ("Undo " + undo.getUndoDescription(), undo.canUndo(), false, [this] { api.execute ("undo"); });
            m.addItem ("Redo " + undo.getRedoDescription(), undo.canRedo(), false, [this] { api.execute ("redo"); });
            break;
        case 2:
            m.addItem ("MIDI Track", [this] { addTrack ("midi"); });
            m.addItem ("Audio Track", [this] { addTrack ("audio"); });
            break;
        case 3:
            m.addItem ("Audio and MIDI Settings...", [this] { showAudioSettings(); });
            break;
        default:
            break;
    }

    return m;
}

//==============================================================================
void MainComponent::showAudioSettings()
{
    auto& dm = api.getSession().getEngine().getDeviceManager().deviceManager;

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Audio and MIDI Settings";
    o.dialogBackgroundColour = Palette::panel;
    o.content.setOwned (new juce::AudioDeviceSelectorComponent (dm, 0, 256, 1, 256, true, true, true, false));
    o.content->setSize (520, 560);
    o.resizable = true;
    o.launchAsync();
}

void MainComponent::newSong()
{
    confirmQuit ([this] (bool ok) { if (ok) api.execute ("new_song"); });
}

void MainComponent::openSong()
{
    confirmQuit ([this] (bool ok)
    {
        if (! ok)
            return;

        chooser = std::make_unique<juce::FileChooser> ("Open song", api.getSession().getSongFile().getParentDirectory(), "*.lwsong");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File())
                return;

            auto* o = new juce::DynamicObject();
            o->setProperty ("path", f.getFullPathName());
            auto r = api.execute ("open_song", juce::var (o));
            if (! r.ok)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open song", r.error);
        });
    });
}

void MainComponent::saveSong (bool saveAs)
{
    auto current = api.getSession().getSongFile();

    if (! saveAs && current != juce::File() && current.existsAsFile())
    {
        api.execute ("save_song");
        return;
    }

    chooser = std::make_unique<juce::FileChooser> ("Save song", current, "*.lwsong");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File())
            return;

        auto* o = new juce::DynamicObject();
        o->setProperty ("path", f.withFileExtension ("lwsong").getFullPathName());
        auto r = api.execute ("save_song", juce::var (o));
        if (! r.ok)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not save song", r.error);
    });
}

void MainComponent::confirmQuit (std::function<void (bool)> callback)
{
    if (! api.getSession().getEdit().hasChangedSinceSaved())
    {
        callback (true);
        return;
    }

    JUCE_BEGIN_IGNORE_DEPRECATION_WARNINGS  // result codes: 1 = Save, 2 = Don't Save, 0 = Cancel
    auto options = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon,
                                                                     "Save changes?",
                                                                     "This song has unsaved changes.",
                                                                     "Save", "Don't Save", "Cancel", this);
    JUCE_END_IGNORE_DEPRECATION_WARNINGS
    juce::AlertWindow::showAsync (options, [this, callback] (int result)
    {
        if (result == 1)
        {
            saveSong (false);
            callback (true);
        }
        else
        {
            callback (result == 2);
        }
    });
}

} // namespace loopwright
