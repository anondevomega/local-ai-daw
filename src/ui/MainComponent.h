#pragma once

#include "core/CommandApi.h"
#include "ArrangementView.h"
#include "TransportBar.h"

namespace loopwright
{
/** The single main window: transport on top, browser left, arrangement centre,
    device chain along the bottom. */
class MainComponent : public juce::Component,
                      public juce::MenuBarModel
{
public:
    explicit MainComponent (CommandApi&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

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
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    std::unique_ptr<juce::FileChooser> chooser;

    void showAudioSettings();
    void newSong();
    void openSong();
    void saveSong (bool saveAs);
    void togglePlay();
    void addTrack (const char* kind);
};

} // namespace loopwright
