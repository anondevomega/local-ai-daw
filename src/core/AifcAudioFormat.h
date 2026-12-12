#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace nova
{

/** Decodes AIFC (compressed AIFF) audio files that JUCE's built-in AiffAudioFormat rejects
    (such as ima4 ADPCM, ulaw, alaw, fl64, in24, in32). On macOS it delegates to CoreAudioFormat
    with an explicit kAifc hint first, and falls back to a cross-platform decoder. */
class AifcAudioFormat final : public juce::AudioFormat
{
public:
    AifcAudioFormat();
    ~AifcAudioFormat() override = default;

    juce::Array<int> getPossibleSampleRates() override;
    juce::Array<int> getPossibleBitDepths() override;
    bool canDoStereo() override { return true; }
    bool canDoMono() override   { return true; }
    bool isCompressed() override { return true; }

    bool canHandleFile (const juce::File& fileToTest) override;

    juce::AudioFormatReader* createReaderFor (juce::InputStream* sourceStream,
                                              bool deleteStreamIfOpeningFails) override;

    std::unique_ptr<juce::AudioFormatWriter> createWriterFor (std::unique_ptr<juce::AudioFormatWriterOptions>&) = delete;
    std::unique_ptr<juce::AudioFormatWriter> createWriterFor (std::unique_ptr<juce::OutputStream>&,
                                                              const juce::AudioFormatWriterOptions&) override;
};

} // namespace nova
