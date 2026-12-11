// nova-scan: tests ONE plugin file and writes what it finds to an XML file.
// Usage: nova-scan <VST3|AudioUnit> <plugin file or identifier> <output.xml>
// Nova runs one of these per plugin. If a plugin crashes or hangs, only this little process dies and Nova
// records that plugin as skipped. It has no window and no Dock icon.
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <juce_events/juce_events.h>

int main (int argc, char** argv)
{
    if (argc < 4)
        return 2;

    juce::ScopedJuceInitialiser_GUI init;
    juce::String formatName (argv[1]), file (juce::String::fromUTF8 (argv[2]));
    juce::File out (juce::String::fromUTF8 (argv[3]));

    juce::AudioPluginFormatManager formats;
    juce::addHeadlessDefaultFormatsToManager (formats);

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
