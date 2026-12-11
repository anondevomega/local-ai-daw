#include "PluginScanService.h"

namespace nova
{
PluginScanService::PluginScanService (te::Engine& e) : juce::Thread ("Nova plugin scan"), engine (e)
{
}

PluginScanService::~PluginScanService()
{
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

namespace
{
juce::File findScanHelper()
{
    if (auto env = juce::SystemStats::getEnvironmentVariable ("NOVA_SCAN_HELPER", {}); env.isNotEmpty())
        return juce::File (env);

    auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    for (auto candidate : { exe.getSiblingFile ("../Resources/nova-scan"), exe.getSiblingFile ("nova-scan"), exe.getSiblingFile ("NovaScan") })
        if (candidate.existsAsFile())
            return candidate;
    return {};
}

struct Job
{
    std::unique_ptr<juce::ChildProcess> process;
    juce::String file;
    juce::File output;
    juce::uint32 started = 0;
};
} // namespace

void PluginScanService::run()
{
    auto& pm = engine.getPluginManager();
    auto& known = pm.knownPluginList;
    juce::AudioPluginFormat* fmt = nullptr;

    for (auto* f : pm.pluginFormatManager.getFormats())
        if (f->getName() == format)
            fmt = f;

    auto helper = findScanHelper();
    if (fmt == nullptr || ! helper.existsAsFile())
    {
        log ("Cannot scan: the nova-scan helper was not found next to Nova.");
        const juce::ScopedLock sl (lock);
        running = false;
        return;
    }

    auto before = known.getNumTypes();
    auto files = fmt->searchPathsForPlugins (fmt->getDefaultLocationsToSearch(), true, true);
    juce::StringArray todo;

    for (auto& f : files)
        if (! known.getBlacklistedFiles().contains (f) && ! known.isListingUpToDate (f, *fmt))
            todo.add (f);

    log (juce::String (files.size()) + " " + format + " files found, " + juce::String (todo.size()) + " to test");

    auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("nova-scan");
    tmp.createDirectory();

    const int parallel = 3;
    std::vector<Job> active;
    int next = 0, done = 0;
    juce::StringArray failed;

    auto finish = [&] (Job& j, bool timedOut)
    {
        int exitCode = timedOut ? -1 : j.process->getExitCode();
        if (exitCode == 0 && ! j.output.existsAsFile())
            exitCode = -2;   // killed by a signal (a crash) before it could write its answer
        auto name = juce::File (j.file).getFileName();
        int added = 0;

        if (! timedOut && exitCode == 0)
        {
            if (auto xml = juce::parseXML (j.output))
                for (auto* e : xml->getChildIterator())
                {
                    juce::PluginDescription d;
                    if (d.loadFromXml (*e))
                    {
                        d.lastInfoUpdateTime = juce::Time::getCurrentTime();
                        added += known.addType (d) ? 1 : 0;
                    }
                }
            log (name + ": " + (added > 0 ? "+" + juce::String (added) + " plugin(s)" : "nothing usable"));
        }
        else
        {
            known.addToBlacklist (j.file);
            failed.add (name + (timedOut ? " (hung)" : " (crashed, exit " + juce::String (exitCode) + ")"));
            log (name + ": skipped, " + (timedOut ? "no answer within " + juce::String (limitSeconds) + " s" : "its test process crashed"));
        }

        j.output.deleteFile();
        ++done;
    };

    while (! threadShouldExit() && (next < todo.size() || ! active.empty()))
    {
        while ((int) active.size() < parallel && next < todo.size() && ! threadShouldExit())
        {
            Job j;
            j.file = todo[next++];
            j.output = tmp.getChildFile (juce::String (juce::Random::getSystemRandom().nextInt64()) + ".xml");
            j.process = std::make_unique<juce::ChildProcess>();
            j.started = juce::Time::getMillisecondCounter();

            if (j.process->start (juce::StringArray { helper.getFullPathName(), format, j.file, j.output.getFullPathName() }))
                active.push_back (std::move (j));
            else
            {
                known.addToBlacklist (j.file);
                log ("Could not start the test process for " + juce::File (j.file).getFileName());
            }
        }

        for (size_t i = 0; i < active.size();)
        {
            auto& j = active[i];
            // Shell plugins (Waves) load their whole catalogue and check licences, so they get five times longer.
            auto limitMs = (juce::uint32) limitSeconds * (j.file.containsIgnoreCase ("WaveShell") ? 5000u : 1000u);
            bool timedOut = (juce::Time::getMillisecondCounter() - j.started) > limitMs;

            if (! j.process->isRunning() || timedOut)
            {
                if (timedOut)
                    j.process->kill();
                finish (j, timedOut);
                active.erase (active.begin() + (long) i);
            }
            else
                ++i;
        }

        {
            const juce::ScopedLock sl (lock);
            current = active.empty() ? juce::String() : active.front().file;
            progress = todo.isEmpty() ? 1.0f : (float) done / (float) todo.size();
            found = known.getNumTypes() - before;
            skipped = failed.size();
        }

        juce::Thread::sleep (100);
    }

    for (auto& j : active)
        j.process->kill();

    {
        const juce::ScopedLock sl (lock);
        for (auto& f : failed)
            lines.add ("   skipped: " + f);
        current = {};
        progress = 1.0f;
        found = known.getNumTypes() - before;
        skipped = failed.size();
        running = false;
    }

    log (threadShouldExit() ? "Cancelled" : "Done: " + juce::String (known.getNumTypes() - before) + " new plugin(s), " + juce::String (failed.size()) + " skipped");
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
