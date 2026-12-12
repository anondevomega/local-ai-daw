#include "AifcAudioFormat.h"
#include <cmath>
#include <cstring>

namespace nova
{
namespace
{
constexpr juce::uint32 fourCC (const char (&s)[5]) noexcept
{
    return ((juce::uint32) (unsigned char) s[0] << 24)
         | ((juce::uint32) (unsigned char) s[1] << 16)
         | ((juce::uint32) (unsigned char) s[2] << 8)
         |  (juce::uint32) (unsigned char) s[3];
}

double readIeee80 (const unsigned char b[10]) noexcept
{
    const int sign = (b[0] & 0x80) != 0 ? -1 : 1;
    const int expon = ((b[0] & 0x7f) << 8) | b[1];
    juce::uint64 hiMant = ((juce::uint64) b[2] << 24) | ((juce::uint64) b[3] << 16)
                        | ((juce::uint64) b[4] << 8)  |  (juce::uint64) b[5];
    juce::uint64 loMant = ((juce::uint64) b[6] << 24) | ((juce::uint64) b[7] << 16)
                        | ((juce::uint64) b[8] << 8)  |  (juce::uint64) b[9];

    if (expon == 0 && hiMant == 0 && loMant == 0)
        return 0.0;
    if (expon == 0x7fff)
        return 0.0;

    int e = expon - 16383;
    double f = std::ldexp ((double) hiMant, e - 31) + std::ldexp ((double) loMant, e - 63);
    return sign * f;
}

float decodeUlaw (juce::uint8 u) noexcept
{
    u = (juce::uint8) (~u);
    int t = ((u & 0x0f) << 3) + 0x84;
    t <<= ((unsigned) u & 0x70) >> 4;
    int sample = (u & 0x80) ? (0x84 - t) : (t - 0x84);
    return (float) sample / 32768.0f;
}

float decodeAlaw (juce::uint8 a) noexcept
{
    a ^= 0x55;
    int t = (a & 0x0f) << 4;
    int seg = ((unsigned) a & 0x70) >> 4;
    switch (seg)
    {
        case 0:  t += 8; break;
        case 1:  t += 0x108; break;
        default: t += 0x108; t <<= (seg - 1); break;
    }
    int sample = (a & 0x80) ? t : -t;
    return (float) sample / 32768.0f;
}

static constexpr int imaIndexTable[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

static constexpr int imaStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

void decodeIma4Packet (const juce::uint8 packet[34], float out[64]) noexcept
{
    juce::uint16 header = (juce::uint16) (((juce::uint16) packet[0] << 8) | packet[1]);
    int predictor = (juce::int16) (header & 0xff80);
    int stepIndex = juce::jlimit (0, 88, (int) (header & 0x007f));

    for (int i = 0; i < 32; ++i)
    {
        juce::uint8 byte = packet[2 + i];
        for (int n = 0; n < 2; ++n)
        {
            int nibble = (n == 0) ? (byte & 0x0f) : ((byte >> 4) & 0x0f);
            int step = imaStepTable[stepIndex];
            int diff = step >> 3;
            if (nibble & 1) diff += step >> 2;
            if (nibble & 2) diff += step >> 1;
            if (nibble & 4) diff += step;
            if (nibble & 8) predictor -= diff;
            else            predictor += diff;

            predictor = juce::jlimit (-32768, 32767, predictor);
            stepIndex = juce::jlimit (0, 88, stepIndex + imaIndexTable[nibble]);
            out[i * 2 + n] = (float) predictor / 32768.0f;
        }
    }
}

class AifcReader final : public juce::AudioFormatReader
{
public:
    enum class Codec { unknown, pcmBE, pcmLE, fl32, fl64, ulaw, alaw, ima4 };

    explicit AifcReader (juce::InputStream* source)
        : juce::AudioFormatReader (source, "AIFC audio file")
    {
        if (input == nullptr)
            return;

        input->setPosition (0);
        auto form = (juce::uint32) input->readIntBigEndian();
        auto formSize = (juce::uint32) input->readIntBigEndian();
        auto formType = (juce::uint32) input->readIntBigEndian();

        if (form != fourCC ("FORM") || formType != fourCC ("AIFC"))
            return;

        const juce::int64 endPos = juce::jmin (input->getTotalLength(), (juce::int64) 8 + (juce::int64) formSize);
        bool hasComm = false, hasSsnd = false;
        juce::uint32 rawFrames = 0;
        juce::uint32 ssndDataLen = 0;

        while (input->getPosition() + 8 <= endPos)
        {
            auto chunkId = (juce::uint32) input->readIntBigEndian();
            auto chunkLen = (juce::uint32) input->readIntBigEndian();
            auto chunkStart = input->getPosition();
            auto nextChunk = chunkStart + chunkLen + (chunkLen & 1u);

            if (chunkId == fourCC ("COMM") && chunkLen >= 22)
            {
                numChannels = (unsigned int) (juce::uint16) input->readShortBigEndian();
                rawFrames = (juce::uint32) input->readIntBigEndian();
                sourceBits = (unsigned int) (juce::uint16) input->readShortBigEndian();
                unsigned char srBytes[10] {};
                input->read (srBytes, 10);
                sampleRate = readIeee80 (srBytes);
                auto comp = (juce::uint32) input->readIntBigEndian();

                if (comp == fourCC ("NONE") || comp == fourCC ("twos") || comp == fourCC ("in24") || comp == fourCC ("in32"))
                {
                    codec = Codec::pcmBE;
                    if (comp == fourCC ("in24")) sourceBits = 24;
                    if (comp == fourCC ("in32")) sourceBits = 32;
                }
                else if (comp == fourCC ("sowt"))
                {
                    codec = Codec::pcmLE;
                }
                else if (comp == fourCC ("fl32") || comp == fourCC ("FL32"))
                {
                    codec = Codec::fl32;
                }
                else if (comp == fourCC ("fl64") || comp == fourCC ("FL64"))
                {
                    codec = Codec::fl64;
                }
                else if (comp == fourCC ("ulaw") || comp == fourCC ("ULAW"))
                {
                    codec = Codec::ulaw;
                }
                else if (comp == fourCC ("alaw") || comp == fourCC ("ALAW"))
                {
                    codec = Codec::alaw;
                }
                else if (comp == fourCC ("ima4") || comp == fourCC ("IMA4"))
                {
                    codec = Codec::ima4;
                }

                hasComm = true;
            }
            else if (chunkId == fourCC ("SSND") && chunkLen >= 8)
            {
                auto offset = (juce::uint32) input->readIntBigEndian();
                input->readIntBigEndian(); // blockSize
                dataStart = input->getPosition() + offset;
                ssndDataLen = chunkLen >= (8 + offset) ? (chunkLen - 8 - offset) : 0;
                hasSsnd = true;
            }

            if (nextChunk <= chunkStart || nextChunk > endPos)
                break;
            input->setPosition (nextChunk);
        }

        if (! hasComm || ! hasSsnd || codec == Codec::unknown || numChannels == 0 || sampleRate <= 0.0)
            return;

        usesFloatingPointData = true;
        bitsPerSample = 32;

        if (codec == Codec::ima4)
        {
            const juce::int64 packetBytes = (juce::int64) numChannels * 34;
            const juce::int64 maxPackets = packetBytes > 0 ? (juce::int64) ssndDataLen / packetBytes : 0;
            const juce::int64 packets = rawFrames > 0 ? juce::jmin ((juce::int64) rawFrames, maxPackets) : maxPackets;
            lengthInSamples = packets * 64;
        }
        else
        {
            const int bytesPerSample = (codec == Codec::ulaw || codec == Codec::alaw) ? 1
                                     : (codec == Codec::fl32) ? 4
                                     : (codec == Codec::fl64) ? 8
                                     : (int) ((sourceBits + 7) / 8);
            if (bytesPerSample <= 0)
                return;
            bytesPerFrame = bytesPerSample * (int) numChannels;
            const juce::int64 maxFrames = bytesPerFrame > 0 ? (juce::int64) ssndDataLen / bytesPerFrame : 0;
            lengthInSamples = rawFrames > 0 ? juce::jmin ((juce::int64) rawFrames, maxFrames) : maxFrames;
        }

        ok = (lengthInSamples > 0);
    }

    bool readSamples (int* const* destSamples, int numDestChannels, int startOffsetInDestBuffer,
                      juce::int64 startSampleInFile, int numSamples) override
    {
        clearSamplesBeyondAvailableLength (destSamples, numDestChannels, startOffsetInDestBuffer,
                                           startSampleInFile, numSamples, lengthInSamples);
        if (numSamples <= 0)
            return true;

        const int chansToCopy = juce::jmin (numDestChannels, (int) numChannels);

        if (codec == Codec::ima4)
        {
            const juce::int64 firstPacket = startSampleInFile / 64;
            const juce::int64 lastPacket = (startSampleInFile + numSamples - 1) / 64;
            std::vector<juce::uint8> packetBuf ((size_t) numChannels * 34);
            float decoded[64];

            for (juce::int64 pkt = firstPacket; pkt <= lastPacket; ++pkt)
            {
                input->setPosition (dataStart + pkt * (juce::int64) numChannels * 34);
                if (input->read (packetBuf.data(), (int) packetBuf.size()) != (int) packetBuf.size())
                    break;

                const juce::int64 pktStart = pkt * 64;
                const int copyFrom = (int) juce::jmax ((juce::int64) 0, startSampleInFile - pktStart);
                const int copyTo = (int) juce::jmin ((juce::int64) 64, startSampleInFile + numSamples - pktStart);

                for (int ch = 0; ch < chansToCopy; ++ch)
                {
                    if (destSamples[ch] == nullptr)
                        continue;
                    decodeIma4Packet (packetBuf.data() + (size_t) ch * 34, decoded);
                    auto* dst = reinterpret_cast<float*> (destSamples[ch]) + startOffsetInDestBuffer + (pktStart + copyFrom - startSampleInFile);
                    std::memcpy (dst, decoded + copyFrom, (size_t) (copyTo - copyFrom) * sizeof (float));
                }
            }
            return true;
        }

        input->setPosition (dataStart + startSampleInFile * bytesPerFrame);
        juce::HeapBlock<juce::uint8> raw ((size_t) numSamples * (size_t) bytesPerFrame);
        const int bytesRead = input->read (raw.getData(), numSamples * bytesPerFrame);
        const int framesRead = bytesPerFrame > 0 ? bytesRead / bytesPerFrame : 0;
        const int bytesPerSample = bytesPerFrame / (int) numChannels;

        for (int f = 0; f < framesRead; ++f)
        {
            const juce::uint8* framePtr = raw.getData() + (size_t) f * (size_t) bytesPerFrame;
            for (int ch = 0; ch < chansToCopy; ++ch)
            {
                if (destSamples[ch] == nullptr)
                    continue;
                const juce::uint8* p = framePtr + (size_t) ch * (size_t) bytesPerSample;
                float val = 0.0f;

                switch (codec)
                {
                    case Codec::ulaw: val = decodeUlaw (p[0]); break;
                    case Codec::alaw: val = decodeAlaw (p[0]); break;
                    case Codec::fl32:
                    {
                        juce::uint32 u = juce::ByteOrder::bigEndianInt (p);
                        std::memcpy (&val, &u, sizeof (float));
                        break;
                    }
                    case Codec::fl64:
                    {
                        juce::uint64 u = juce::ByteOrder::bigEndianInt64 (p);
                        double d = 0.0;
                        std::memcpy (&d, &u, sizeof (double));
                        val = (float) d;
                        break;
                    }
                    case Codec::pcmBE:
                    {
                        if (bytesPerSample == 1)      val = (float) (juce::int8) p[0] / 128.0f;
                        else if (bytesPerSample == 2) val = (float) (juce::int16) juce::ByteOrder::bigEndianShort (p) / 32768.0f;
                        else if (bytesPerSample == 3) val = (float) juce::ByteOrder::bigEndian24Bit (p) / 8388608.0f;
                        else if (bytesPerSample == 4) val = (float) ((double) (juce::int32) juce::ByteOrder::bigEndianInt (p) / 2147483648.0);
                        break;
                    }
                    case Codec::pcmLE:
                    {
                        if (bytesPerSample == 2)      val = (float) (juce::int16) juce::ByteOrder::littleEndianShort (p) / 32768.0f;
                        else if (bytesPerSample == 3) val = (float) juce::ByteOrder::littleEndian24Bit (p) / 8388608.0f;
                        else if (bytesPerSample == 4) val = (float) ((double) (juce::int32) juce::ByteOrder::littleEndianInt (p) / 2147483648.0);
                        break;
                    }
                    case Codec::unknown:
                    case Codec::ima4:
                        break;
                }

                reinterpret_cast<float*> (destSamples[ch])[startOffsetInDestBuffer + f] = val;
            }
        }

        return true;
    }

    bool ok = false;

private:
    Codec codec = Codec::unknown;
    unsigned int sourceBits = 0;
    int bytesPerFrame = 0;
    juce::int64 dataStart = 0;
};

} // namespace

AifcAudioFormat::AifcAudioFormat()
    : juce::AudioFormat ("AIFC audio file", ".aifc .aiff .aif")
{
}

juce::Array<int> AifcAudioFormat::getPossibleSampleRates()
{
    return { 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
}

juce::Array<int> AifcAudioFormat::getPossibleBitDepths()
{
    return { 8, 16, 24, 32 };
}

bool AifcAudioFormat::canHandleFile (const juce::File& f)
{
    if (juce::AudioFormat::canHandleFile (f))
        return true;

    if (auto in = f.createInputStream())
    {
        auto form = (juce::uint32) in->readIntBigEndian();
        in->readIntBigEndian();
        auto type = (juce::uint32) in->readIntBigEndian();
        return form == fourCC ("FORM") && type == fourCC ("AIFC");
    }

    return false;
}

juce::AudioFormatReader* AifcAudioFormat::createReaderFor (juce::InputStream* sourceStream,
                                                           bool deleteStreamIfOpeningFails)
{
    if (sourceStream == nullptr)
        return nullptr;

   #if JUCE_MAC || JUCE_IOS
    {
        juce::CoreAudioFormat ca (juce::CoreAudioFormat::StreamKind::kAifc);
        sourceStream->setPosition (0);
        if (auto* r = ca.createReaderFor (sourceStream, false))
            return r;
        sourceStream->setPosition (0);
    }
   #endif

    auto reader = std::make_unique<AifcReader> (sourceStream);
    if (reader->ok)
        return reader.release();

    if (! deleteStreamIfOpeningFails)
        reader->input = nullptr;

    return nullptr;
}

std::unique_ptr<juce::AudioFormatWriter> AifcAudioFormat::createWriterFor (std::unique_ptr<juce::OutputStream>&,
                                                                           const juce::AudioFormatWriterOptions&)
{
    return {};
}

} // namespace nova
