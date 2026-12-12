#include <thread>
#include <chrono>
#include <csignal>
#include "core/CommandApi.h"
#include "core/ControlServer.h"
#include "ui/MainComponent.h"
#include "ui/PluginWindow.h"
#include "ui/Appearance.h"

namespace nova
{
/** Lets Nova open the audio device itself, so a misbehaving device can't freeze startup for good. */
struct NovaEngineBehaviour : public te::EngineBehaviour
{
    bool autoInitialiseDeviceManager() override   { return false; }
};

class NovaApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override       { return "Nova"; }
    const juce::String getApplicationVersion() override    { return "0.1.0"; }
    // Plugin scanning launches a copy of the app as a child process, so this must be true.
    bool moreThanOneInstanceAllowed() override             { return true; }

    void initialise (const juce::String& commandLine) override
    {
       #if ! JUCE_WINDOWS
        signal (SIGPIPE, SIG_IGN);   // a plugin helper dying must never take Nova down with it
       #endif

        // When launched as the plugin-scanner child process, do only that.
        if (te::PluginManager::startChildProcessPluginScan (commandLine))
            return;

        engine = std::make_unique<te::Engine> ("Nova", std::make_unique<AppUIBehaviour>(), std::make_unique<NovaEngineBehaviour>());
        engine->getPluginManager().setUsesSeparateProcessForScanning (true);
        Appearance::get().load (&engine->getPropertyStorage().getPropertiesFile());

        // Earlier versions scanned inside Nova itself and blacklisted plugins that only crashed because of that.
        // The new per-plugin helper gives them a fair second chance, once.
        if (auto& props = engine->getPropertyStorage().getPropertiesFile(); props.getIntValue ("nova.scanVersion", 1) < 2)
        {
            engine->getPluginManager().knownPluginList.clearBlacklistedFiles();
            props.setValue ("nova.scanVersion", 2);
            props.saveIfNeeded();
        }
        openAudioSafely();

        session = std::make_unique<Session> (*engine);
        api = std::make_unique<CommandApi> (*session);
        control = std::make_unique<ControlServer> (*api);   // lets nova-mcp (Claude Desktop) drive this window
        window = std::make_unique<MainWindow> (*api);

        bool openedExplicit = openFromCommandLine (commandLine);
        if (pendingOpenCommandLine.isNotEmpty())
            openedExplicit = openFromCommandLine (std::exchange (pendingOpenCommandLine, {})) || openedExplicit;

        if (commandLine.contains ("--demo"))
            buildDemoSong();
        else if (! openedExplicit)
            openMostRecentSong();

        startFreezeWatchdog();
        session->startupNotice = audioNotice;
        if (! control->isListening())
            session->startupNotice += juce::String (session->startupNotice.isEmpty() ? "" : "\n\n")
                                    + "Nova could not open its control port (127.0.0.1:47800-47809 are all in use), so Claude Desktop cannot connect. "
                                      "Nova keeps trying every 10 seconds, so closing the other app using them is enough.";
        controlRetry = std::make_unique<ControlRetry> (*this);
        if (control->isListening() && control->getPort() != ControlServer::defaultPort)
            session->startupNotice += juce::String (session->startupNotice.isEmpty() ? "" : "\n\n")
                                    + "Port " + juce::String (ControlServer::defaultPort) + " was taken by another app, so Nova's control server uses port "
                                    + juce::String (control->getPort()) + ". nova-mcp finds it automatically.";

        if (audioNotice.isNotEmpty())
            juce::MessageManager::callAsync ([notice = audioNotice]
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Audio device", notice);
            });
    }

    /** Opens the audio device with a safety net. Some drivers (virtual devices such as eqMac, interfaces that are
        unplugged or asleep) never answer. If opening takes longer than the limit, a watchdog drops the saved device,
        starts Nova again on the default output and quits this stuck copy. After two failed tries audio stays off
        and Nova starts anyway, with a note saying so. */
    void openAudioSafely()
    {
        auto& storage = engine->getPropertyStorage();
        auto& props = storage.getPropertiesFile();
        // Only the watchdog below sets this, when the device open itself timed out. A start that was merely
        // quit or killed (or frozen on something else, like a plugin) never counts against the audio device.
        auto timedOut = props.getBoolValue ("nova.audioTimedOut", false);
        auto hangs = props.getIntValue ("nova.audioHangs", 0);

        // Earlier builds counted any interrupted start as an audio failure and could leave audio switched off for good.
        if (! props.containsKey ("nova.audioTimedOut"))
        {
            hangs = 0;
            props.setValue ("nova.audioHangs", 0);
        }

        juce::String savedName;
        if (auto xml = storage.getXmlProperty (te::SettingID::audio_device_setup))
            savedName = xml->getStringAttribute ("audioOutputDeviceName");

        if (timedOut)
        {
            // The last attempt to open this device never answered: forget it and use the default one.
            storage.removeProperty (te::SettingID::audio_device_setup);
            props.setValue ("nova.audioTimedOut", false);
            audioNotice = "Nova could not open the audio device" + (savedName.isNotEmpty() ? " \"" + savedName + "\"" : juce::String())
                          + " (it did not respond), so it switched to the default output. Choose another one under Options > Audio and MIDI Settings.";
        }

        if (hangs >= 2)
        {
            // Two timeouts in a row: start once without audio, then try again normally next time.
            props.setValue ("nova.audioHangs", 0);
            props.saveIfNeeded();
            audioNotice = "Audio is off: the audio devices did not respond on the last starts. Nova opened without sound. "
                          "Check your audio interface, then choose a device under Options > Audio and MIDI Settings.";
            return;
        }

        props.saveIfNeeded();

        std::atomic<bool> finished { false };
        std::thread watchdog ([&finished, &props, hangs]
        {
            for (int i = 0; i < 100 && ! finished.load(); ++i)   // 10 seconds
                std::this_thread::sleep_for (std::chrono::milliseconds (100));

            if (! finished.load())
            {
                props.setValue ("nova.audioTimedOut", true);
                props.setValue ("nova.audioHangs", hangs + 1);
                props.saveIfNeeded();
                // "open -n" forces a fresh instance; plain startAsProcess would just re-activate this stuck one.
                juce::ChildProcess relaunch;
               #if JUCE_MAC
                relaunch.start (juce::StringArray { "/usr/bin/open", "-n", juce::File::getSpecialLocation (juce::File::currentApplicationFile).getFullPathName() });
               #else
                relaunch.start (juce::StringArray { juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName() });
               #endif
                std::this_thread::sleep_for (std::chrono::milliseconds (500));
                std::_Exit (0);
            }
        });

        engine->getDeviceManager().initialise (te::DeviceManager::defaultNumChannelsToOpen, te::DeviceManager::defaultNumChannelsToOpen);
        finished = true;
        watchdog.join();

        props.setValue ("nova.audioHangs", 0);
        props.setValue ("nova.audioTimedOut", false);
        props.saveIfNeeded();
    }

    // Finder "Open With" / double-click on a song. On macOS this arrives here both at launch and while running.
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        openFromCommandLine (commandLine);
        if (pendingOpenCommandLine.isNotEmpty())
            openFromCommandLine (std::exchange (pendingOpenCommandLine, {}));
    }

    bool openFromCommandLine (const juce::String& commandLine)
    {
        if (commandLine.trim().isEmpty())
            return false;

        // On macOS, "open -a Nova song.novasong" or Finder double-click can deliver application:openFile:
        // (anotherInstanceStarted) before initialise() finishes creating session/api/window. Queue it.
        if (api == nullptr)
        {
            pendingOpenCommandLine = commandLine;
            return false;
        }

        auto f = Session::extractSongFileFromCommandLine (commandLine);
        if (f.existsAsFile())
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("path", f.getFullPathName());
            return api->execute ("open_song", juce::var (o)).ok;
        }
        return false;
    }

    void openMostRecentSong()
    {
        if (api == nullptr || engine == nullptr)
            return;

        juce::File target (engine->getPropertyStorage().getPropertiesFile().getValue ("nova.lastSongFile"));
        if (! target.existsAsFile())
        {
            // Fall back to the most recently modified .novasong in ~/Documents/Nova.
            auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Nova");
            juce::Time newest;
            if (dir.isDirectory())
                for (auto& entry : juce::RangedDirectoryIterator (dir, false, "*.novasong", juce::File::findFiles))
                {
                    auto f = entry.getFile();
                    if (f.getLastModificationTime() > newest)
                    {
                        newest = f.getLastModificationTime();
                        target = f;
                    }
                }
        }

        if (target.existsAsFile())
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("path", target.getFullPathName());
            api->execute ("open_song", juce::var (o));
        }
    }

    juce::String pendingOpenCommandLine;
    //==============================================================================
    /** If the main thread stops responding for two minutes (a plugin waiting on a dead drive or a licence prompt,
        say), Nova restarts itself instead of staying frozen, and says what happened on the next start. */
    struct FreezeWatchdog : private juce::Timer
    {
        explicit FreezeWatchdog (juce::PropertiesFile& p) : props (p)
        {
            beat = juce::Time::getMillisecondCounter();
            startTimer (500);
            thread = std::thread ([this]
            {
                while (! stop.load())
                {
                    std::this_thread::sleep_for (std::chrono::seconds (1));
                    if (! stop.load() && (juce::uint32) (juce::Time::getMillisecondCounter() - beat.load()) > 120000u)
                    {
                        props.setValue ("nova.hangNotice", "Nova stopped responding for two minutes (usually a plugin waiting on a drive or a licence window) "
                                                           "and was restarted. The song that was open was not reopened. Unsaved changes in it were lost.");
                        props.saveIfNeeded();
                       #if JUCE_MAC
                        juce::ChildProcess relaunch;
                        relaunch.start (juce::StringArray { "/usr/bin/open", "-n", juce::File::getSpecialLocation (juce::File::currentApplicationFile).getFullPathName() });
                        std::this_thread::sleep_for (std::chrono::milliseconds (500));
                       #endif
                        std::_Exit (0);
                    }
                }
            });
        }

        ~FreezeWatchdog() override
        {
            stop = true;
            stopTimer();
            thread.join();
        }

    private:
        void timerCallback() override   { beat = juce::Time::getMillisecondCounter(); }

        juce::PropertiesFile& props;
        std::atomic<juce::uint32> beat { 0 };
        std::atomic<bool> stop { false };
        std::thread thread;
    };

    std::unique_ptr<FreezeWatchdog> freezeWatchdog;

    /** Keeps trying to open the control port until it works, so Claude Desktop can connect later. */
    struct ControlRetry : private juce::Timer
    {
        explicit ControlRetry (NovaApplication& a) : app (a)    { startTimer (10000); }
        void timerCallback() override
        {
            if (app.control != nullptr && ! app.control->isListening() && app.control->tryListen())
                if (app.session != nullptr)
                    app.session->startupNotice = "The control port is open now, on port " + juce::String (app.control->getPort()) + ".";
        }
        NovaApplication& app;
    };
    std::unique_ptr<ControlRetry> controlRetry;

    void startFreezeWatchdog()
    {
        auto& props = engine->getPropertyStorage().getPropertiesFile();
        auto notice = props.getValue ("nova.hangNotice");
        if (notice.isNotEmpty())
        {
            audioNotice = (audioNotice.isNotEmpty() ? audioNotice + "\n\n" : juce::String()) + notice;
            props.removeValue ("nova.hangNotice");
            props.saveIfNeeded();
        }
        freezeWatchdog = std::make_unique<FreezeWatchdog> (props);
    }

    juce::String audioNotice;

    void shutdown() override
    {
        controlRetry = nullptr;
        freezeWatchdog = nullptr;
        if (session != nullptr)
            cancelRunningExport (*session);   // never tear the song down under a render thread
        window = nullptr;
        control = nullptr;
        api = nullptr;
        session = nullptr;
        engine = nullptr;
    }

    void systemRequestedQuit() override
    {
        if (window == nullptr)
        {
            quit();
            return;
        }

        window->content().confirmQuit ([] (bool ok) { if (ok) juce::JUCEApplication::quit(); });
    }

private:
    /** A tiny song built only through the command API: the same calls an AI agent makes. */
    void buildDemoSong()
    {
        auto run = [this] (const char* name, const char* json) { api->execute (name, juce::JSON::parse (json)); };

        run ("set_tempo", R"({"bpm": 122})");
        run ("create_track", R"({"kind": "midi", "name": "Drums"})");
        run ("create_track", R"({"kind": "midi", "name": "Bass"})");
        run ("create_track", R"({"kind": "midi", "name": "Chords"})");
        run ("create_track", R"({"kind": "audio", "name": "Vocals"})");

        for (int bar = 0; bar < 4; ++bar)
        {
            auto start = juce::String (bar * 4);
            run ("create_midi_clip", ("{\"track\": 0, \"start_beats\": " + start + ", \"length_beats\": 4, \"name\": \"Beat\"}").toRawUTF8());
            run ("write_notes", ("{\"track\": 0, \"clip\": " + juce::String (bar) + ", \"notes\": ["
                                 "{\"pitch\": 36, \"start\": 0, \"length\": 0.25}, {\"pitch\": 36, \"start\": 1, \"length\": 0.25},"
                                 "{\"pitch\": 36, \"start\": 2, \"length\": 0.25}, {\"pitch\": 36, \"start\": 3, \"length\": 0.25},"
                                 "{\"pitch\": 38, \"start\": 1, \"length\": 0.25}, {\"pitch\": 38, \"start\": 3, \"length\": 0.25},"
                                 "{\"pitch\": 42, \"start\": 0.5, \"length\": 0.25}, {\"pitch\": 42, \"start\": 1.5, \"length\": 0.25},"
                                 "{\"pitch\": 42, \"start\": 2.5, \"length\": 0.25}, {\"pitch\": 42, \"start\": 3.5, \"length\": 0.25}]}").toRawUTF8());
        }

        run ("create_midi_clip", R"({"track": 1, "start_beats": 0, "length_beats": 16, "name": "Bassline"})");
        run ("write_notes", R"({"track": 1, "clip": 0, "notes": [
            {"pitch": 33, "start": 0, "length": 1.5}, {"pitch": 33, "start": 2, "length": 0.5}, {"pitch": 36, "start": 3, "length": 1},
            {"pitch": 29, "start": 4, "length": 1.5}, {"pitch": 29, "start": 6, "length": 0.5}, {"pitch": 31, "start": 7, "length": 1},
            {"pitch": 36, "start": 8, "length": 1.5}, {"pitch": 36, "start": 10, "length": 0.5}, {"pitch": 38, "start": 11, "length": 1},
            {"pitch": 31, "start": 12, "length": 2}, {"pitch": 33, "start": 14, "length": 2}]})");

        run ("create_midi_clip", R"({"track": 2, "start_beats": 0, "length_beats": 16, "name": "Am F C G"})");
        run ("write_notes", R"({"track": 2, "clip": 0, "notes": [
            {"pitch": 57, "start": 0, "length": 4}, {"pitch": 60, "start": 0, "length": 4}, {"pitch": 64, "start": 0, "length": 4},
            {"pitch": 53, "start": 4, "length": 4}, {"pitch": 57, "start": 4, "length": 4}, {"pitch": 60, "start": 4, "length": 4},
            {"pitch": 55, "start": 8, "length": 4}, {"pitch": 60, "start": 8, "length": 4}, {"pitch": 64, "start": 8, "length": 4},
            {"pitch": 55, "start": 12, "length": 4}, {"pitch": 59, "start": 12, "length": 4}, {"pitch": 62, "start": 12, "length": 4}]})");

        run ("load_plugin", R"({"track": 1, "plugin": "Four Osc Synth"})");
        run ("load_plugin", R"({"track": 2, "plugin": "Four Osc Synth"})");
        run ("load_plugin", R"({"track": 2, "plugin": "Reverb"})");
        run ("set_loop", R"({"start_beats": 0, "length_beats": 16})");
        run ("set_position", R"({"beats": 6})");
    }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (CommandApi& api)
            : DocumentWindow ("Nova", Palette::background, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (api), true);
            setResizable (true, true);
            setResizeLimits (900, 560, 10000, 10000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }

        MainComponent& content()    { return *static_cast<MainComponent*> (getContentComponent()); }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    std::unique_ptr<te::Engine> engine;
    std::unique_ptr<Session> session;
    std::unique_ptr<CommandApi> api;
    std::unique_ptr<ControlServer> control;
    std::unique_ptr<MainWindow> window;
};

} // namespace nova

START_JUCE_APPLICATION (nova::NovaApplication)
