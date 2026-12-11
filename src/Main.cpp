#include <csignal>
#include "core/CommandApi.h"
#include "core/ControlServer.h"
#include "ui/MainComponent.h"
#include "ui/PluginWindow.h"
#include "ui/Appearance.h"

namespace nova
{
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

        engine = std::make_unique<te::Engine> ("Nova", std::make_unique<AppUIBehaviour>(), nullptr);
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
        session = std::make_unique<Session> (*engine);
        api = std::make_unique<CommandApi> (*session);
        control = std::make_unique<ControlServer> (*api);   // lets nova-mcp (Claude Desktop) drive this window
        window = std::make_unique<MainWindow> (*api);

        openFromCommandLine (commandLine);

        if (commandLine.contains ("--demo"))
            buildDemoSong();
    }

    // Finder "Open With" / double-click on a song. On macOS this arrives here both at launch and while running.
    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        openFromCommandLine (commandLine);
    }

    void openFromCommandLine (const juce::String& commandLine)
    {
        if (api == nullptr)
            return;

        for (auto& arg : juce::StringArray::fromTokens (commandLine, true))
        {
            auto path = arg.unquoted();
            juce::File f (path);

            if (f.existsAsFile() && (f.hasFileExtension ("novasong") || f.hasFileExtension ("lwsong")))
            {
                api->execute ("open_song", juce::JSON::parse ("{\"path\": " + juce::JSON::toString (path, true) + "}"));
                break;
            }
        }
    }

    void shutdown() override
    {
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
