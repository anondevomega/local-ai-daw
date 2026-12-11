#pragma once

#include <tracktion_engine/tracktion_engine.h>
#if ! JUCE_WINDOWS
 #include <unistd.h>
#endif

namespace nova
{
namespace te = tracktion;

/** Scans a plugin format in the background with progress, a per-plugin time limit and a log.
    Each plugin is tested in the scan helper process (see Main.cpp); if one sits for too long the helper is
    killed, the plugin is skipped and the scan carries on. Used by the scan_plugins / get_scan_status commands. */
class PluginScanService : private juce::Thread, private juce::Timer
{
public:
    explicit PluginScanService (te::Engine&);
    ~PluginScanService() override;

    juce::Result start (const juce::String& formatName, int secondsPerPlugin);
    void cancel();
    juce::var getStatus();

private:
    void run() override;
    void timerCallback() override;
    void log (const juce::String&);

    te::Engine& engine;
    juce::CriticalSection lock;
    juce::String format, current;
    juce::uint32 currentSince = 0;
    float progress = 0.0f;
    int found = 0, skipped = 0, limitSeconds = 60;
    bool running = false;
    juce::StringArray lines;
};

} // namespace nova
