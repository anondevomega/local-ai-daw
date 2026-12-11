#include "PluginScanService.h"

namespace nova
{
PluginScanService::PluginScanService (te::Engine& e) : juce::Thread ("Nova plugin scan"), engine (e)
{
    startTimer (1000);
}

PluginScanService::~PluginScanService()
{
    stopTimer();
    signalThreadShouldExit();
    stopThread (4000);
}

void PluginScanService::log (const juce::String& line)
{
    const juce::ScopedLock sl (lock);
    lines.add (juce::Time::getCurrentTime().formatted ("%H:%M:%S  ") + line);
    while (lines.size() > 60)
        lines.remove (0);
}

juce::Result PluginScanService::start (const juce::String& formatName, int secondsPerPlugin)
{
    {
        const juce::ScopedLock sl (lock);
        if (running)
            return juce::Result::fail ("A scan is already running (" + format + ").");
    }

    auto& pm = engine.getPluginManager();
    bool known = false;
    for (auto* f : pm.pluginFormatManager.getFormats())
        known = known || (f->getName() == formatName && f->canScanForPlugins());

    if (! known)
        return juce::Result::fail ("Unknown plugin format '" + formatName + "'. Use VST3 or AudioUnit.");

    {
        const juce::ScopedLock sl (lock);
        format = formatName;
        limitSeconds = juce::jlimit (10, 1800, secondsPerPlugin);
        current = {};
        progress = 0.0f;
        found = skipped = 0;
        running = true;
        lines.clear();
    }

    pm.setUsesSeparateProcessForScanning (true);
    startThread();
    return juce::Result::ok();
}

void PluginScanService::cancel()
{
    signalThreadShouldExit();
}

void PluginScanService::run()
{
    auto& pm = engine.getPluginManager();
    juce::AudioPluginFormat* fmt = nullptr;

    for (auto* f : pm.pluginFormatManager.getFormats())
        if (f->getName() == format)
            fmt = f;

    auto pedal = engine.getPropertyStorage().getAppPrefsFolder().getChildFile ("plugin-scan-service.txt");
    auto before = pm.knownPluginList.getNumTypes();
    log ("Scanning " + format + " in " + fmt->getDefaultLocationsToSearch().toString());

    juce::PluginDirectoryScanner scanner (pm.knownPluginList, *fmt, fmt->getDefaultLocationsToSearch(), true, pedal, false);
    juce::String name;

    for (;;)
    {
        if (threadShouldExit())
        {
            log ("Cancelled");
            break;
        }

        auto next = scanner.getNextPluginFileThatWillBeScanned();
        if (next.isEmpty())
            break;

        {
            const juce::ScopedLock sl (lock);
            current = next;
            currentSince = juce::Time::getMillisecondCounter();
            progress = scanner.getProgress();
        }

        auto typesBefore = pm.knownPluginList.getNumTypes();
        auto started = juce::Time::getMillisecondCounter();
        bool more = scanner.scanNextFile (true, name);
        auto took = (int) (juce::Time::getMillisecondCounter() - started);
        auto added = pm.knownPluginList.getNumTypes() - typesBefore;

        {
            const juce::ScopedLock sl (lock);
            found = pm.knownPluginList.getNumTypes() - before;
            skipped = scanner.getFailedFiles().size();
        }

        log (juce::File (next).getFileName() + ": " + (added > 0 ? "+" + juce::String (added) + " plugin(s)" : "nothing added") + " (" + juce::String (took) + " ms)");

        if (! more)
            break;
    }

    {
        const juce::ScopedLock sl (lock);
        for (auto& f : scanner.getFailedFiles())
            lines.add ("   skipped (crashed or hung): " + juce::File (f).getFileName());
        current = {};
        progress = 1.0f;
        running = false;
    }

    log ("Done: " + juce::String (pm.knownPluginList.getNumTypes() - before) + " new plugin(s)");
}

// Message thread: if the plugin being tested has taken too long, kill the scan helper so the scan moves on.
void PluginScanService::timerCallback()
{
    bool hung = false;
    juce::String name;
    {
        const juce::ScopedLock sl (lock);
        hung = running && current.isNotEmpty() && (juce::Time::getMillisecondCounter() - currentSince) > (juce::uint32) limitSeconds * 1000u;
        name = current;
        if (hung)
            currentSince = juce::Time::getMillisecondCounter();
    }

    if (hung)
    {
        log ("Timed out after " + juce::String (limitSeconds) + " s, stopping the helper: " + juce::File (name).getFileName());
       #if JUCE_MAC || JUCE_LINUX
        juce::ChildProcess().start ("pkill -KILL -P " + juce::String ((int) getpid()));
       #endif
    }
}

juce::var PluginScanService::getStatus()
{
    const juce::ScopedLock sl (lock);
    auto* o = new juce::DynamicObject();
    juce::Array<juce::var> l;
    for (auto& s : lines)
        l.add (s);
    o->setProperty ("running", running);
    o->setProperty ("format", format);
    o->setProperty ("current", juce::File (current).getFileName());
    o->setProperty ("progress", (double) progress);
    o->setProperty ("new_plugins", found);
    o->setProperty ("skipped", skipped);
    o->setProperty ("total_known", engine.getPluginManager().knownPluginList.getNumTypes());
    o->setProperty ("log", l);
    return juce::var (o);
}

} // namespace nova
