#include <unistd.h>
#include "MainComponent.h"
#include "AppearanceDialog.h"

namespace nova
{
static constexpr int browserWidth = 230, devicePanelHeight = 160, transportHeight = 50;

MainComponent::MainComponent (CommandApi& a)
    : api (a), transport (a), arrangement (a), browser (a.getCatalog()), bottom (a)
{
    setLookAndFeel (&theme);
    juce::LookAndFeel::setDefaultLookAndFeel (&theme);

    addAndMakeVisible (transport);
    addAndMakeVisible (arrangement);
    addAndMakeVisible (browser);
    addAndMakeVisible (bottom);
    bottom.onTabChanged = [this] { resized(); };
    bottom.onToggleMaximise = [this] { setBottomMaximised (! bottomMaximised); };
    addAndMakeVisible (resizer);
    resizer.onDrag = [this] (int dy)
    {
        auto& h = bottom.getTab() == BottomPanel::Tab::notes ? notesHeight : devicesHeight;
        h -= dy;
        resized();
    };
    resizer.onDoubleClick = [this] { setBottomMaximised (true); };
    transport.onAudioSettings = [this] { showAudioSettings(); };
    transport.onFocus = [this] { setArrangementFull (! arrangementFull); };
    transport.onAppearance = [this] { showAppearance(); };
    arrangement.onSelectionChanged = [this] { selectionChanged(); };
    arrangement.onPluginDropped = [this] (int track, const juce::String& id) { loadPlugin (id, track); };
    browser.onLoad = [this] (const PluginEntry& e) { loadPlugin (e.id, -2); };
    browser.onScanPlugins = [this] { showPluginScanner(); };
    bottom.devices.onPluginDropped = [this] (const juce::String& id) { loadPlugin (id, -2); };

   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (this);
   #else
    menuBar = std::make_unique<juce::MenuBarComponent> (this);
    addAndMakeVisible (*menuBar);
   #endif

    Appearance::get().addChangeListener (this);

    setWantsKeyboardFocus (true);
    setSize (1280, 800);
}

MainComponent::~MainComponent()
{
    Appearance::get().removeChangeListener (this);
   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
   #endif
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    if (backdropImage.isValid() && Appearance::get().hasBackdrop())
        g.drawImageAt (backdropImage, 0, 0);
    else
        g.fillAll (Palette::background);
}

void MainComponent::rebuildBackdrop()
{
    backdropImage = Appearance::get().hasBackdrop() ? Appearance::get().render (getWidth(), getHeight()) : juce::Image();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    theme.refresh();
    transport.refreshLook();
    rebuildBackdrop();
    sendLookAndFeelChange();
    repaint();
}

int MainComponent::getBottomHeight() const
{
    return bottom.getTab() == BottomPanel::Tab::notes ? notesHeight : devicesHeight;
}

void MainComponent::setBottomMaximised (bool on)
{
    bottomMaximised = on;
    bottom.setMaximised (on);
    resized();
    if (on && bottom.getTab() == BottomPanel::Tab::notes)
        bottom.roll.grabKeyboardFocus();
    else if (! on)
        arrangement.grabKeyboardFocus();
}

void MainComponent::setArrangementFull (bool on)
{
    arrangementFull = on;
    if (on && bottomMaximised)
        bottomMaximised = false, bottom.setMaximised (false);
    resized();
    arrangement.grabKeyboardFocus();
}

void MainComponent::toggleWindowFullScreen()
{
    if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
        w->setFullScreen (! w->isFullScreen());
}

void MainComponent::showAppearance()
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Appearance";
    o.dialogBackgroundColour = Palette::panel;
    o.content.setOwned (new AppearanceDialog());
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    if (menuBar != nullptr)
        menuBar->setBounds (r.removeFromTop (24));
    transport.setBounds (r.removeFromTop (transportHeight));

    // Arrangement full screen: only the transport and the timeline stay.
    browser.setVisible (! arrangementFull);
    bottom.setVisible (! arrangementFull);

    if (arrangementFull)
    {
        resizer.setVisible (false);
        arrangement.setVisible (true);
        arrangement.setBounds (r);
        rebuildBackdrop();
        return;
    }

    browser.setBounds (r.removeFromLeft (browserWidth));
    arrangement.setVisible (! bottomMaximised);
    resizer.setVisible (! bottomMaximised);

    if (bottomMaximised)
    {
        bottom.setBounds (r);
    }
    else
    {
        // Keep at least a thin strip of tabs at the bottom and a few tracks above.
        auto height = juce::jlimit (34, juce::jmax (34, r.getHeight() - 130), getBottomHeight());
        (bottom.getTab() == BottomPanel::Tab::notes ? notesHeight : devicesHeight) = height;
        bottom.setBounds (r.removeFromBottom (height));
        resizer.setBounds (r.removeFromBottom (7));
        arrangement.setBounds (r);
    }
    rebuildBackdrop();
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    auto cmd = key.getModifiers().isCommandDown();
    auto shift = key.getModifiers().isShiftDown();
    auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (key == juce::KeyPress::spaceKey)       { togglePlay(); return true; }
    if (cmd && shift && ch == 'f')             { setBottomMaximised (! bottomMaximised); return true; }
    if (cmd && shift && ch == 'a')             { setArrangementFull (! arrangementFull); return true; }
    if (key == juce::KeyPress::escapeKey && arrangementFull)  { setArrangementFull (false); return true; }
    if (cmd && key.getModifiers().isCtrlDown() && ch == 'f')   { toggleWindowFullScreen(); return true; }
    if (key == juce::KeyPress::escapeKey && bottomMaximised)  { setBottomMaximised (false); return true; }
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
            m.addItem ("Arrangement Full Screen   (Cmd+Shift+A)", true, arrangementFull, [this] { setArrangementFull (! arrangementFull); });
            m.addItem ("Piano Roll / Devices Full Screen   (Cmd+Shift+F)", true, bottomMaximised, [this] { setBottomMaximised (! bottomMaximised); });
            m.addItem ("Window Full Screen   (Ctrl+Cmd+F)", [this] { toggleWindowFullScreen(); });
            m.addSeparator();
            m.addItem ("Appearance...", [this] { showAppearance(); });
            m.addItem ("Audio and MIDI Settings...", [this] { showAudioSettings(); });
            m.addItem ("Scan Plugins...", [this] { showPluginScanner(); });
            break;
        default:
            break;
    }

    return m;
}

//==============================================================================
void MainComponent::selectionChanged()
{
    auto index = arrangement.getSelectedTrack();
    bottom.devices.setTrack (index);

    // Selecting a MIDI clip opens its notes; selecting a track shows its devices.
    auto clip = arrangement.getSelectedClip();
    auto loc = api.getSession().findClip (clip);
    if (loc.ptr != nullptr && dynamic_cast<te::MidiClip*> (loc.ptr) != nullptr)
    {
        bottom.roll.setClip (clip);
        bottom.showTab (BottomPanel::Tab::notes);
    }
    else
    {
        bottom.roll.setClip ({});
        bottom.showTab (BottomPanel::Tab::devices);
    }

    // Like auto-arm: your MIDI keyboard plays the selected MIDI track's instrument.
    auto* track = api.getSession().getTrack (index);
    api.getSession().setLiveMidiTrack (track != nullptr && Session::getKind (*track) == TrackKind::midi ? track : nullptr);
}

void MainComponent::loadPlugin (const juce::String& pluginId, int track)
{
    auto entry = api.getCatalog().find (pluginId);
    if (! entry.has_value())
        return;

    auto& session = api.getSession();
    if (track == -2)
        track = arrangement.getSelectedTrack();

    auto* target = session.getTrack (track);
    auto needsNewTrack = target == nullptr || (entry->instrument && Session::getKind (*target) != TrackKind::midi);

    if (needsNewTrack)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("kind", entry->instrument ? "midi" : "audio");
        o->setProperty ("name", entry->name);
        auto created = api.execute ("create_track", juce::var (o));
        if (! created.ok)
            return;
        track = (int) created.data["index"];
    }

    auto* o = new juce::DynamicObject();
    o->setProperty ("track", track);
    o->setProperty ("plugin", entry->id);
    auto r = api.execute ("load_plugin", juce::var (o));

    arrangement.selectTrack (track);
    selectionChanged();

    if (! r.ok)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not load plugin", r.error);
        return;
    }

    // Open instrument editors straight away, like dropping a synth in most DAWs.
    if (entry->instrument)
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("track", track);
        d->setProperty ("device", (int) r.data["index"]);
        api.execute ("open_device_window", juce::var (d));
    }
}

void MainComponent::showPluginScanner()
{
    auto& engine = api.getSession().getEngine();
    auto& pm = engine.getPluginManager();
    auto deadMansPedal = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("plugin-scan-in-progress.txt");

    struct ScannerContent : public juce::Component, private juce::Timer
    {
        ScannerContent (te::PluginManager& p, const juce::File& pedal, juce::PropertiesFile* props)
            : knownList (p.knownPluginList), pedalFile (pedal), list (p.pluginFormatManager, p.knownPluginList, pedal, props, true)
        {
            startTimer (2000);
            addAndMakeVisible (intro);
            intro.setText ("Scan once to add your plugins to the browser. Each plugin is tested in a separate "
                           "process, so one that crashes or hangs for over a minute is skipped instead of taking Nova down.",
                           juce::dontSendNotification);
            intro.setColour (juce::Label::textColourId, Palette::textDim);

            for (auto* format : p.pluginFormatManager.getFormats())
            {
                if (! format->canScanForPlugins())
                    continue;
                auto* b = buttons.add (new juce::TextButton ("Scan " + (format->getName() == "AudioUnit" ? juce::String ("Audio Units")
                                                                                                         : format->getName())));
                b->onClick = [this, format] { list.scanFor (*format); };
                addAndMakeVisible (b);
            }

            addAndMakeVisible (retryButton);
            retryButton.setTooltip ("Plugins that crashed or hung are skipped. This forgets them so the next scan tries them again.");
            retryButton.onClick = [this]
            {
                knownList.clearBlacklistedFiles();
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Skipped plugins cleared",
                                                        "Press Scan again to retry them. Ones that hang again are skipped after a minute.");
            };
            addAndMakeVisible (list);
            list.setOptionsButtonText ("More options");
            setSize (760, 560);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            intro.setBounds (r.removeFromTop (40));
            auto row = r.removeFromTop (30);
            for (auto* b : buttons)
            {
                b->setBounds (row.removeFromLeft (150));
                row.removeFromLeft (8);
            }
            retryButton.setBounds (row.removeFromRight (170));
            r.removeFromTop (10);
            list.setBounds (r);
        }

        // Watchdog: the scanner writes the plugin it is testing into the pedal file. If that stays the same for
        // too long the plugin has hung (licence dialogs, shell plugins), so kill the scan helper process. The scan
        // then treats the plugin as crashed, blacklists it and carries on with the next one.
        void timerCallback() override
        {
            auto current = pedalFile.existsAsFile() ? pedalFile.loadFileAsString().trim() : juce::String();
            auto now = juce::Time::getMillisecondCounter();

            if (current.isEmpty() || current != lastPedal)
            {
                lastPedal = current;
                since = now;
                return;
            }

            // Shell plugins (Waves) load their whole catalogue and check licences, so they get far longer.
            auto limit = current.containsIgnoreCase ("WaveShell") ? 300000u : 60000u;

            if (now - since > limit)
            {
                since = now;
              #if JUCE_MAC || JUCE_LINUX
                juce::ChildProcess().start ("pkill -KILL -P " + juce::String ((int) getpid()));
              #endif
            }
        }

        juce::KnownPluginList& knownList;
        juce::TextButton retryButton { "Retry skipped plugins" };
        juce::File pedalFile;
        juce::String lastPedal;
        juce::uint32 since = 0;

        juce::Label intro;
        juce::OwnedArray<juce::TextButton> buttons;
        juce::PluginListComponent list;
    };

    pm.setUsesSeparateProcessForScanning (true);

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Scan Plugins";
    o.dialogBackgroundColour = Palette::panel;
    o.content.setOwned (new ScannerContent (pm, deadMansPedal, &engine.getPropertyStorage().getPropertiesFile()));
    o.resizable = true;
    o.useNativeTitleBar = true;
    o.launchAsync();
}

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

        chooser = std::make_unique<juce::FileChooser> ("Open song", api.getSession().getSongFile().getParentDirectory(), "*.novasong;*.lwsong");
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

    chooser = std::make_unique<juce::FileChooser> ("Save song", current, "*.novasong");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File())
            return;

        auto* o = new juce::DynamicObject();
        o->setProperty ("path", f.withFileExtension ("novasong").getFullPathName());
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

} // namespace nova
