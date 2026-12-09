#pragma once

#include "DevicePanel.h"
#include "PianoRoll.h"

namespace loopwright
{
/** Bottom area with two tabs: the selected track's devices, or the selected clip's notes. */
class BottomPanel : public juce::Component
{
public:
    enum class Tab { devices, notes };

    explicit BottomPanel (CommandApi&);

    DevicePanel devices;
    PianoRoll roll;

    void showTab (Tab);
    Tab getTab() const noexcept     { return tab; }
    std::function<void()> onTabChanged, onToggleMaximise;
    void setMaximised (bool);

    void resized() override;

private:
    Tab tab = Tab::devices;
    juce::TextButton devicesTab { "Devices" }, notesTab { "Notes" }, maximiseButton { "Full screen" };
};

} // namespace loopwright
