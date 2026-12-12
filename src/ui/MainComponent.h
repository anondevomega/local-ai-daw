#pragma once

#include "core/CommandApi.h"
#include "ArrangementView.h"
#include "SessionView.h"
#include "TransportBar.h"
#include "BrowserPanel.h"
#include "BottomPanel.h"
#include "ResizeBar.h"
#include "Appearance.h"

namespace nova
{
/** The single main window: transport on top, browser left, arrangement centre,
    device chain along the bottom. */
class MainComponent : public juce::Component,
                      public juce::MenuBarModel,
                      public juce::DragAndDropContainer,
                      private juce::ChangeListener,
                      private juce::FocusChangeListener
{
public:
    explicit MainComponent (CommandApi&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isDown) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int, const juce::String&) override;
    void menuItemSelected (int, int) override {}

    /** Asks to save unsaved changes, then calls back with true if it's OK to quit. */
    void confirmQuit (std::function<void (bool)>);

private:
    CommandApi& api;
    Theme theme;
    TransportBar transport;
    ArrangementView arrangement;
    SessionView session;
    bool sessionShown = false;
    bool computerKeys = false;
    int keyOctave = 4;
    std::map<int, int> heldKeys;   // key char -> MIDI note currently sounding
    void setComputerKeyboard (bool);
    BrowserPanel browser;
    BottomPanel bottom;
    ResizeBar resizer;
    int devicesHeight = 170, notesHeight = 330;
    bool bottomMaximised = false, arrangementFull = false;
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Image backdropImage;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void rebuildBackdrop();
    void showAppearance();
    void setBottomMaximised (bool);
    void setArrangementFull (bool);
    void setSessionShown (bool);
    void globalFocusChanged (juce::Component*) override;
    void toggleWindowFullScreen();
    int getBottomHeight() const;
    void showAudioSettings();
    void newSong();
    void openSong();
    void saveSong (bool saveAs);
    void togglePlay();
    void addTrack (const char* kind);
    void showPluginScanner();
    void selectionChanged();

    /** Loads a plugin onto a track. track -2 = the selected track, -1 = a new track.
        Instruments without a suitable track get a new MIDI track named after them. */
    void loadPlugin (const juce::String& pluginId, int track);

    /** Imports an audio sample onto an audio track (creating one if needed). */
    void importSample (const juce::String& path, int track, double startBeats);
};

} // namespace nova
