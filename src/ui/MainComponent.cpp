#include <unistd.h>
#include "MainComponent.h"
#include "KeyUtil.h"
#include "AppearanceDialog.h"

namespace nova
{
static constexpr int browserWidth = 230, devicePanelHeight = 160, transportHeight = 50;

MainComponent::MainComponent (CommandApi& a)
    : api (a), transport (a), arrangement (a), session (a), browser (a), bottom (a)
{
    setLookAndFeel (&theme);
    juce::LookAndFeel::setDefaultLookAndFeel (&theme);
    juce::Desktop::getInstance().addFocusChangeListener (this);

    addAndMakeVisible (transport);
    addAndMakeVisible (arrangement);
    addChildComponent (session);
    session.onClipSelected = [this] (te::EditItemID id)
    {
        bottom.roll.setClip (id);
        bottom.showTab (BottomPanel::Tab::notes, false);
    };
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
    transport.onToggleComputerKeyboard = [this] { setComputerKeyboard (! computerKeys); };
    transport.isComputerKeyboardOn = [this] { return computerKeys; };
    arrangement.onSelectionChanged = [this] { selectionChanged(); };
    arrangement.onPluginDropped = [this] (int track, const juce::String& id) { loadPlugin (id, track); };
    arrangement.onSampleDropped = [this] (int track, const juce::String& path, double beats) { importSample (path, track, beats); };
    browser.onLoad = [this] (const PluginEntry& e) { loadPlugin (e.id, -2); };
    browser.onLoadSample = [this] (const juce::String& path) { importSample (path, -2, -1.0); };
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
    juce::Desktop::getInstance().removeFocusChangeListener (this);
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
    arrangement.fitAll();
    arrangement.grabKeyboardFocus();
}

void MainComponent::setSessionShown (bool on)
{
    sessionShown = on;
    arrangement.viewName = on ? "session" : "arrangement";
    resized();
    (on ? static_cast<juce::Component&> (session) : static_cast<juce::Component&> (arrangement)).grabKeyboardFocus();
}

// Ableton's computer-keyboard MIDI: A W S E D F T G Y H U J K = one octave from C, Z / X change octave.
static int keyToSemitone (int ch)
{
    static const juce::String keys = "awsedftgyhujkolp";
    auto i = keys.indexOfChar ((juce::juce_wchar) ch);
    return i;
}

void MainComponent::setComputerKeyboard (bool on)
{
    if (! on)
        for (auto& [k, note] : heldKeys)
            api.getSession().sendKeyboardNote (note, 0);
    heldKeys.clear();
    computerKeys = on;
    ArrangementView::computerKeyboardActive = on;
}

bool MainComponent::keyStateChanged (bool)
{
    bool used = false;
    for (auto it = heldKeys.begin(); it != heldKeys.end();)
    {
        if (! juce::KeyPress::isKeyCurrentlyDown (it->first))
        {
            api.getSession().sendKeyboardNote (it->second, 0);
            it = heldKeys.erase (it);
            used = true;
        }
        else
            ++it;
    }
    return used;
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
        session.setBounds (r);
        session.setVisible (sessionShown);
        arrangement.setVisible (! sessionShown);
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
    // The Session view takes the arrangement's place.
    session.setVisible (sessionShown && ! bottomMaximised);
    session.setBounds (arrangement.getBounds());
    arrangement.setVisible (! sessionShown && ! bottomMaximised);
    rebuildBackdrop();
}

// Space must always start and stop playback. Buttons and drop-downs would swallow it (a focused
// button "clicks" on Space), so when one takes focus, hand focus straight back to the timeline.
void MainComponent::globalFocusChanged (juce::Component* focused)
{
    if (focused == nullptr || ! isParentOf (focused))
        return;

    if (dynamic_cast<juce::Button*> (focused) != nullptr || dynamic_cast<juce::ComboBox*> (focused) != nullptr)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe == nullptr)
                return;
            auto* f = juce::Component::getCurrentlyFocusedComponent();
            if (f == nullptr || dynamic_cast<juce::Button*> (f) != nullptr || dynamic_cast<juce::ComboBox*> (f) != nullptr)
                (safe->sessionShown ? static_cast<juce::Component&> (safe->session) : static_cast<juce::Component&> (safe->arrangement)).grabKeyboardFocus();
        });
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    auto cmd = key.getModifiers().isCommandDown();
    auto shift = key.getModifiers().isShiftDown();
    auto ch = keyLetter (key);

    if (key == juce::KeyPress::spaceKey)       { togglePlay(); return true; }

    if (! cmd && ! shift && ch == 'm')         { setComputerKeyboard (! computerKeys); return true; }
    if (computerKeys && ! cmd && ! key.getModifiers().isAltDown())
    {
        if (ch == 'z') { keyOctave = juce::jmax (0, keyOctave - 1); return true; }
        if (ch == 'x') { keyOctave = juce::jmin (8, keyOctave + 1); return true; }
        auto semis = keyToSemitone (ch);
        if (semis >= 0)
        {
            auto code = (int) juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) ch);
            if (heldKeys.find (code) == heldKeys.end())
            {
                auto note = juce::jlimit (0, 127, (keyOctave + 1) * 12 + semis);
                heldKeys[code] = note;
                api.getSession().sendKeyboardNote (note, 100);
            }
            return true;
        }
    }
    // The Session (clip grid) view is switched off for now: it needs a full rework.
    // if (key == juce::KeyPress::tabKey && ! cmd) { setSessionShown (! sessionShown); return true; }
    if (! cmd && ! shift && ch == 'a')          { arrangement.setAutomationMode (! arrangement.isAutomationMode()); return true; }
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
    api.execute (api.getSession().isPlaying() ? "stop" : "play");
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
        bottom.showTab (BottomPanel::Tab::notes, false);   // keep keyboard focus in the arrangement
    }
    else
    {
        bottom.roll.setClip ({});
        bottom.showTab (BottomPanel::Tab::devices, false);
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
    struct ScannerContent : public juce::Component, private juce::Timer
    {
        explicit ScannerContent (CommandApi& a) : api (a), bar (progress)
        {
            intro.setText ("Nova tests each plugin in its own small helper process, three at a time. A plugin that crashes or "
                           "hangs only stops its own test: it is skipped and the scan carries on. Plugins found earlier are not tested again.",
                           juce::dontSendNotification);
            intro.setColour (juce::Label::textColourId, Palette::textDim);
            addAndMakeVisible (intro);

            for (auto* b : { &vst3, &au, &retry, &stop })
                addAndMakeVisible (b);

            vst3.onClick  = [this] { start ("VST3"); };
            au.onClick    = [this] { start ("AudioUnit"); };
            stop.onClick  = [this] { api.execute ("cancel_scan"); };
            retry.setTooltip ("Forget plugins that crashed or hung and scan them again");
            retry.onClick = [this]
            {
                api.getSession().getEngine().getPluginManager().knownPluginList.clearBlacklistedFiles();
                status.setText ("Skipped plugins forgotten. Press Scan to test them again.", juce::dontSendNotification);
            };

            addAndMakeVisible (bar);
            status.setColour (juce::Label::textColourId, Palette::text);
            addAndMakeVisible (status);
            log.setMultiLine (true);
            log.setReadOnly (true);
            log.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain));
            addAndMakeVisible (log);
            setSize (720, 520);
            startTimer (400);
            timerCallback();
        }

        void start (const juce::String& format)
        {
            auto r = api.execute ("scan_plugins", juce::JSON::parse ("{\"format\": \"" + format + "\", \"retry_skipped\": false}"));
            if (! r.ok)
                status.setText (r.error, juce::dontSendNotification);
        }

        void timerCallback() override
        {
            auto s = api.getScanService().getStatus();
            bool running = (bool) s["running"];
            progress = (double) s["progress"];
            vst3.setEnabled (! running);
            au.setEnabled (! running);
            retry.setEnabled (! running);
            stop.setEnabled (running);

            juce::String text;
            if (running)
                text = "Scanning " + s["format"].toString() + ": " + s["current"].toString();
            else if (s["format"].toString().isNotEmpty())
                text = "Finished. " + juce::String ((int) s["new_plugins"]) + " new, " + juce::String ((int) s["skipped"]) + " skipped, "
                         + juce::String ((int) s["total_known"]) + " plugins known in total.";
            else
                text = juce::String ((int) s["total_known"]) + " plugins known. Choose what to scan.";

            if (! status.getText().startsWith ("Skipped plugins") || running)
                status.setText (text, juce::dontSendNotification);

            juce::StringArray lines;
            if (auto* arr = s["log"].getArray())
                for (auto& l : *arr)
                    lines.add (l.toString());
            auto joined = lines.joinIntoString ("\n");
            if (joined != log.getText())
            {
                log.setText (joined, false);
                log.moveCaretToEnd();
            }
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            intro.setBounds (r.removeFromTop (48));
            auto row = r.removeFromTop (30);
            for (auto* b : { &vst3, &au, &retry })
            {
                b->setBounds (row.removeFromLeft (b == &retry ? 190 : 150));
                row.removeFromLeft (8);
            }
            stop.setBounds (row.removeFromRight (90));
            r.removeFromTop (10);
            bar.setBounds (r.removeFromTop (18));
            status.setBounds (r.removeFromTop (26));
            log.setBounds (r);
        }

        CommandApi& api;
        double progress = 0.0;
        juce::ProgressBar bar;
        juce::Label intro, status;
        juce::TextButton vst3 { "Scan VST3" }, au { "Scan Audio Units" }, retry { "Retry skipped plugins" }, stop { "Stop" };
        juce::TextEditor log;
    };

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "Scan Plugins";
    o.dialogBackgroundColour = Palette::panel;
    o.content.setOwned (new ScannerContent (api));
    o.resizable = true;
    o.useNativeTitleBar = true;
    o.launchAsync();
}

void MainComponent::showAudioSettings()
{
    auto& s = api.getSession();
    auto& dm = s.getEngine().getDeviceManager().deviceManager;
    s.getEngine().getPropertyStorage().getPropertiesFile().setValue ("nova.audioHangs", 0);
    s.getEdit().getTransport().ensureContextAllocated();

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

void MainComponent::importSample (const juce::String& path, int track, double startBeats)
{
    auto& s = api.getSession();
    int target = track == -2 ? arrangement.getSelectedTrack() : track;
    auto* existing = target >= 0 ? s.getTrack (target) : nullptr;

    if (existing == nullptr || Session::getKind (*existing) != TrackKind::audio)
    {
        auto* createArgs = new juce::DynamicObject();
        createArgs->setProperty ("kind", "audio");
        createArgs->setProperty ("name", juce::File (path).getFileNameWithoutExtension());
        auto created = api.execute ("create_track", juce::var (createArgs));
        if (! created.ok)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not import sample", created.error);
            return;
        }
        target = (int) created.data["index"];
    }

    auto beats = startBeats >= 0.0 ? startBeats
                                   : s.secondsToBeats (s.getTransportPosition().inSeconds());
    auto* args = new juce::DynamicObject();
    args->setProperty ("track", target);
    args->setProperty ("path", path);
    args->setProperty ("start_beats", juce::jmax (0.0, beats));

    auto r = api.execute ("import_audio_clip", juce::var (args));
    if (! r.ok)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not import sample", r.error);
        return;
    }

    if (auto* t = s.getTrack (target))
    {
        auto clips = Session::getClipsInOrder (*t);
        auto idx = (int) r.data["index"];
        if (juce::isPositiveAndBelow (idx, (int) clips.size()))
            arrangement.setSelection (target, clips[(size_t) idx]->itemID);
        else
            arrangement.selectTrack (target);
    }
}

} // namespace nova
