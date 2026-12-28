#include "Plugin.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace tintype {
bool Plugin::use(const Plate& plate) {
    if (!plate.valid()) return false;
    engine.album.publish(plate);
    set(Tintype::usePrint, 1, true);
    updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
    return true;
}

void Plugin::writeExtra(juce::XmlElement& root) const {
    const auto plate = engine.album.read();
    if (!plate.valid()) return;
    juce::MemoryOutputStream bytes;
    for (const auto word : std::bit_cast<std::array<float, sizeof(Plate) / sizeof(float)>>(plate))
        bytes.writeFloat(word);
    root.setAttribute("print", juce::Base64::toBase64(bytes.getData(), bytes.getDataSize()));
}

bool Plugin::readExtra(const juce::XmlElement& root) {
    if (!root.hasAttribute("print")) {
        engine.album.publish({});
        return true;
    }
    const auto data = root.getStringAttribute("print");
    if (data.length() > static_cast<int>(sizeof(Plate) * 2)) return false;
    juce::MemoryOutputStream decoded;
    if (!juce::Base64::convertFromBase64(decoded, data) || decoded.getDataSize() != sizeof(Plate)) return false;
    juce::MemoryInputStream bytes(decoded.getData(), decoded.getDataSize(), false);
    std::array<float, sizeof(Plate) / sizeof(float)> values {};
    for (auto& f : values) f = bytes.readFloat();
    const auto plate = std::bit_cast<Plate>(values);
    if (!plate.valid()) return false;
    engine.album.publish(plate);
    return true;
}

Exposure readAudio(const juce::File& file) {
    // Explicit, local file import. No sampler playback, device capture or dependency
    // on the source after this job completes. Cap both the input window and memory.
    juce::AudioFormatManager formats;
    formats.registerFormat(new juce::WavAudioFormat(), true);
    formats.registerFormat(new juce::AiffAudioFormat(), false);
    formats.registerFormat(new juce::FlacAudioFormat(), false);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader || !(reader->sampleRate >= 8000 && reader->sampleRate <= 384000) ||
        reader->lengthInSamples <= 0 || reader->numChannels == 0 || reader->numChannels > 2)
        return {{}, "Choose a mono or stereo WAV, AIFF or FLAC recording."};

    const int n = static_cast<int>(std::min(reader->lengthInSamples, static_cast<juce::int64>(12 * reader->sampleRate)));
    juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), n);
    if (!reader->read(&audio, 0, n, 0, true, true))
        return {{}, "Could not read the recording. The previous print is safe."};
    auto* mono = audio.getWritePointer(0);
    if (reader->numChannels == 2) {
        const auto* other = audio.getReadPointer(1);
        double l = 0, r = 0, mid = 0;
        for (int i = 0; i < n; ++i) {
            const auto a = dawn::safeInput(mono[i]), b = dawn::safeInput(other[i]);
            l += a * a;
            r += b * b;
            mid += (a + b) * (a + b);
        }
        // Opposite polarity microphones must not cancel the whole print.
        if (mid < .22 * (l + r)) {
            if (r > l) std::copy_n(other, n, mono);
        } else {
            for (int i = 0; i < n; ++i) mono[i] = .5f * (dawn::safeInput(mono[i]) + dawn::safeInput(other[i]));
        }
    }
    Plate result;
    if (!expose({mono, static_cast<size_t>(n)}, reader->sampleRate, result))
        return {{}, "No clear sound in the first 12 seconds. Try one isolated tap or note."};
    return {result, {}};
}
} // namespace tintype
