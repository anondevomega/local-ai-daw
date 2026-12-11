#include "BottomPanel.h"

namespace nova
{
BottomPanel::BottomPanel (CommandApi& api) : devices (api), roll (api)
{
    addAndMakeVisible (devices);
    addChildComponent (roll);
    addAndMakeVisible (devicesTab);
    addAndMakeVisible (notesTab);
    addAndMakeVisible (maximiseButton);
    maximiseButton.setTooltip ("Make this panel fill the window (Cmd+Shift+F, Esc to go back)");
    maximiseButton.onClick = [this] { if (onToggleMaximise) onToggleMaximise(); };
    devicesTab.onClick = [this] { showTab (Tab::devices); };
    notesTab.onClick = [this] { showTab (Tab::notes); };
    showTab (Tab::devices);
}

void BottomPanel::showTab (Tab t, bool takeFocus)
{
    auto changed = t != tab;
    tab = t;
    devices.setVisible (t == Tab::devices);
    roll.setVisible (t == Tab::notes);
    devicesTab.setToggleState (t == Tab::devices, juce::dontSendNotification);
    notesTab.setToggleState (t == Tab::notes, juce::dontSendNotification);
    if (t == Tab::notes && takeFocus)
        roll.grabKeyboardFocus();
    if (changed && onTabChanged)
        onTabChanged();
}

void BottomPanel::setMaximised (bool on)
{
    maximiseButton.setButtonText (on ? "Restore" : "Full screen");
    maximiseButton.setToggleState (on, juce::dontSendNotification);
}

void BottomPanel::resized()
{
    devices.setBounds (getLocalBounds());
    roll.setBounds (getLocalBounds());
    notesTab.setBounds (getWidth() - 82, 4, 74, 22);
    devicesTab.setBounds (getWidth() - 160, 4, 74, 22);
    maximiseButton.setBounds (getWidth() - 250, 4, 84, 22);
}

} // namespace nova
