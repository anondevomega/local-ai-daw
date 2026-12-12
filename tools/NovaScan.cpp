// nova-scan: tests ONE plugin file in an isolated child process.
// Usage:
//   nova-scan <VST3|AudioUnit> <plugin file or identifier> <output.xml>
//   nova-scan --probe <pluginDescription.xml>
// Nova runs one of these per plugin. If a plugin crashes or hangs, only this little process dies and Nova
// stays responsive. It has no window and no Dock icon.
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <juce_events/juce_events.h>
#include <iostream>

int main (int argc, char** argv)
{
    if (argc < 3)
        return 2;

    juce::ScopedJuceInitialiser_GUI init;
    juce::AudioPluginFormatManager formats;
    juce::addHeadlessDefaultFormatsToManager (formats);

    // Pre-flight instantiation check: instantiate + prepareToPlay in a child process so a hanging
    // or crashing plugin (e.g. license IPC deadlock) cannot freeze the main DAW.
    if (juce::String (argv[1]) == "--probe")
    {
        juce::File descFile (juce::String::fromUTF8 (argv[2]));
        auto xml = juce::parseXML (descFile);
        if (xml == nullptr)
        {
            std::cerr << "Invalid plugin description XML\n";
            return 2;
        }

        juce::PluginDescription desc;
        if (! desc.loadFromXml (*xml))
        {
            std::cerr << "Could not parse PluginDescription\n";
            return 2;
        }

        juce::String err;
        auto instance = formats.createPluginInstance (desc, 44100.0, 512, err);
        if (instance == nullptr)
        {
            std::cerr << (err.isNotEmpty() ? err.toStdString() : "createPluginInstance returned null") << "\n";
            return 1;
        }

        instance->prepareToPlay (44100.0, 512);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        instance->releaseResources();
        instance.reset();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        return 0;
    }

    if (argc < 4)
        return 2;

    juce::String formatName (argv[1]), file (juce::String::fromUTF8 (argv[2]));
    juce::File out (juce::String::fromUTF8 (argv[3]));

    for (auto* f : formats.getFormats())
    {
        if (f->getName() != formatName)
            continue;

        juce::OwnedArray<juce::PluginDescription> found;
        f->findAllTypesForFile (found, file);

        juce::XmlElement root ("PLUGINS");
        for (auto* d : found)
            root.addChildElement (d->createXml().release());

        // Let anything the plugin queued on the run loop finish before we exit.
        juce::MessageManager::getInstance()->runDispatchLoopUntil (150);
        return root.writeTo (out) ? 0 : 3;
    }

    return 4;
}
