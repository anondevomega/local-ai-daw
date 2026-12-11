#include "PluginClassifier.h"

namespace nova::PluginClassifier
{
namespace
{
struct Rule { const char* type; const char* words; };   // words: '|' separated, matched case-insensitively in the name

// Curated first: specific products people own whose names don't say what they do.
const Rule curated[] = {
    { "Compressor",   "FET-76|1176|LA-2A|CLA-2A|CLA-3A|CLA-76|Kickstart|Pro-C|Bus Comp|Glue|SSL Comp|Vocal Rider|Oxford Inflator|Neutron Comp|Compact|Ozone Dynamics|Pultec Comp|DynaMaster|Dynamics|Compress" },
    { "Sidechain",    "Trackspacer|Kickstart|Gatekeeper|Duck|Sidechain|LFOTool|Volume Shaper|VolumeShaper|Nicky Romero" },
    { "EQ",           "Pro-Q|Pultec|EQP|Q10|Linear Phase|Equaliz|EQ|Filterbank|Neutron EQ|Tonal Balance|Curve" },
    { "Limiter",      "Pro-L|L1|L2|L3|Limit|Maximizer|Ozone|Elevate|Clipper|Loudness|Gold Clip|Slick EQ" },
    { "Reverb",       "Reverb|Valhalla|VintageVerb|Room|Hall|Plate|Spring|Space|Seventh Heaven|Rverb|RVerb|H-Reverb|Convolution|Cathedral|Shimmer|Verb|Blackhole|Supermassive|Raum|Phoenixverb|Lexicon|Eventide|Rev-X|Superspace" },
    { "Delay",        "Delay|Echo|EchoBoy|Tape Echo|Timeless|Dub|ReelBus|Repeat|Ping Pong|Bucket|H-Delay|Supermassive|Mono-Delay|Tel-Ray|DL-4" },
    { "Saturation",   "Saturn|Saturat|Distort|Decapitator|Satin|Tape|Tube|Overdrive|Fuzz|Drive|Crunch|Warmth|Warm|Exciter|Sausage|Trash|Devil-Loc|Culture Vulture|Thermal|Bite|Heat|Vinyl|Lo-Fi|LoFi|Bitcrush|Crusher|Wavefolder|Sculpt|Amp |Guitar Rig|Neural|Amplifier" },
    { "Filter",       "Filter|Cutoff|Low Pass|LowPass|High Pass|HighPass|Wah|Vowel|Formant|Autofilter|Filterstep|Cream|Moog|MF-101|Moogerfooger" },
    { "Modulation",   "Chorus|Phaser|Flanger|Tremolo|Vibrato|Rotary|Ensemble|Modulat|Shaper|Panner|Pan |AutoPan|Auto-Pan|Doubler|Stutter|Gate|Slicer|Phase|Twist|Rhythmizer|ShaperBox|Motion|Movement|Cycle" },
    { "Pitch",        "Pitch|Tune|Auto-Tune|Autotune|Melodyne|Harmonizer|Harmony|Vocal Synth|Nectar|Waves Tune|Vocalign|Shift|Octave|Whammy" },
    { "Utility",      "Utility|Gain|Meter|Analyz|Analys|Spectrum|Scope|Tuner|Imager|Width|Stereo|Widener|Mono|Phase|Correlat|Test|Signal|Oscillos|Insight|Youlean|Loudness|Tonal|Mid/Side|Mid Side|M/S|MidSide|Splitter|Mixer|Send|Receive|Net|Router|Matrix" },
    { "Drums",        "Drum|Kit|BreakTweaker|Beat|Perc|808|909|Kick|Snare|Hat|Groove|Battery|Geist|Stylus|Rhythm|Superior" },
    { "Strings",      "Strings|Violin|Cello|Viola|Epic|Orchestr|Brass|Woodwind|Horn|Trumpet|Flute|Choir|Choral|Voices|Spitfire|BBC|Kontakt|Symphon|Albion|Hans Zimmer" },
    { "Keys",         "Piano|Keys|Rhodes|Wurli|Organ|B-3|B3|Clav|Mellotron|Harpsichord|Electric Piano|Stage|Mark I|Vintage Keys|Analog Lab|Pigments Keys" },
    { "Sampler",      "Sampler|Sample|Kontakt|Battery|Sfz|Sitala|Slice|Granular|Phase Plant Sampler|Loop|Audio Player|AudioFilePlayer|Player" },
    { "Synth",        "Synth|Serum|Massive|Diva|Hive|Repro|Prophet|Juno|Jupiter|Minimoog|Mini V|Moog|Wavetable|FM|Operator|Vital|Pigments|Sylenth|Spire|Omnisphere|Phase Plant|Zebra|Bazille|Dune|Reaktor|Arp|OB-|OB-X|SEM|CS-80|Buchla|Modular|Analog|Poly|Lead|Bass|Pad|Wasp|Memorymoon|Oscillator|Four Osc|Retro|Cube|Hybrid|DX|Sound Source|Tyrell|Podolski|Bazille|Monark|MIDISynth|DLSMusicDevice|Surge" },
};

bool matches (const juce::String& hay, const char* words)
{
    for (auto& w : juce::StringArray::fromTokens (juce::String (words), "|", ""))
        if (w.isNotEmpty() && hay.containsIgnoreCase (w))
            return true;
    return false;
}
}

const juce::StringArray& allTypes()
{
    static const juce::StringArray types { "Synth", "Keys", "Strings", "Drums", "Sampler", "EQ", "Compressor", "Limiter", "Sidechain",
                                          "Reverb", "Delay", "Saturation", "Filter", "Modulation", "Pitch", "Utility", "Other" };
    return types;
}

juce::String classify (const juce::String& name, const juce::String& vendor, const juce::String& hostCategory, bool isInstrument)
{
    // 1. The host's own category, when it says something specific (AU types and VST3 sub-categories).
    auto cat = hostCategory.toLowerCase();
    auto byCategory = [&] () -> juce::String
    {
        if (cat.contains ("reverb"))                                   return "Reverb";
        if (cat.contains ("delay") || cat.contains ("echo"))           return "Delay";
        if (cat.contains ("eq"))                                       return "EQ";
        if (cat.contains ("dynamics") || cat.contains ("compress"))    return "Compressor";
        if (cat.contains ("distortion") || cat.contains ("saturat"))   return "Saturation";
        if (cat.contains ("filter"))                                   return "Filter";
        if (cat.contains ("modulation") || cat.contains ("chorus") || cat.contains ("flanger") || cat.contains ("phaser")) return "Modulation";
        if (cat.contains ("pitch"))                                    return "Pitch";
        if (cat.contains ("analyzer") || cat.contains ("tools") || cat.contains ("spatial") || cat.contains ("mastering")) return "Utility";
        if (cat.contains ("sampler"))                                  return "Sampler";
        if (cat.contains ("drum"))                                     return "Drums";
        return {};
    };

    auto fromHost = byCategory();
    auto hay = name + " " + vendor;

    // 2. Rules that read the name (and vendor), instruments and effects kept apart so "Warm Pad" isn't an effect.
    static const char* instrumentOrder[] = { "Drums", "Strings", "Keys", "Sampler", "Synth" };
    static const char* effectOrder[] = { "Sidechain", "Compressor", "EQ", "Limiter", "Reverb", "Delay", "Saturation", "Filter", "Modulation", "Pitch", "Utility" };

    if (isInstrument)
    {
        for (auto* t : instrumentOrder)
            for (auto& r : curated)
                if (juce::String (r.type) == t && matches (name, r.words))
                    return t;
        return fromHost.isNotEmpty() ? fromHost : "Synth";
    }

    if (fromHost.isNotEmpty())
        return fromHost;

    for (auto* t : effectOrder)
        for (auto& r : curated)
            if (juce::String (r.type) == t && matches (hay, r.words))
                return t;

    return "Other";
}

juce::String tidyBrand (const juce::String& vendor, const juce::String& name)
{
    auto v = vendor.trim();
    if (v.isEmpty())
    {
        if (name.containsIgnoreCase ("Waves") || name.containsIgnoreCase ("WaveShell"))  return "Waves";
        return "Unknown";
    }

    for (auto* junk : { " SA", " Inc.", " Inc", " LLC", " Ltd.", " Ltd", " GmbH", " Co.", " AG", " Audio Software", " Software", " Music Software", " Plugins" })
        if (v.endsWithIgnoreCase (junk) && v.length() > juce::String (junk).length() + 2)
            v = v.dropLastCharacters (juce::String (junk).length()).trim();

    if (v.equalsIgnoreCase ("Native Instruments GmbH")) v = "Native Instruments";
    if (v.equalsIgnoreCase ("Apple"))                   v = "Apple";
    if (v.containsIgnoreCase ("U-he") || v.equalsIgnoreCase ("u-he")) v = "u-he";
    if (v.containsIgnoreCase ("FabFilter"))             v = "FabFilter";
    if (v.containsIgnoreCase ("iZotope"))               v = "iZotope";
    if (v.containsIgnoreCase ("Soundtoys"))             v = "Soundtoys";
    if (v.containsIgnoreCase ("Spitfire"))              v = "Spitfire Audio";
    if (v.containsIgnoreCase ("Valhalla"))              v = "Valhalla DSP";
    if (v.containsIgnoreCase ("Plugin Alliance") || v.containsIgnoreCase ("Brainworx")) v = "Plugin Alliance";
    return v;
}
}
