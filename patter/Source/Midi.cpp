#include "Plugin.h"

namespace patter {
using juce::MidiMessage;
void Plugin::writeExtra(juce::XmlElement& root) const {
    // Only completed takes belong in sessions. No microphone audio or transport.
    const auto p = engine.pattern();
    auto* take = root.createNewChildElement("Take");
    take->setAttribute("microseconds", static_cast<int>(p.duration));
    for (int i = 0; i < p.size; ++i) {
        const auto& hit = p.hits[static_cast<size_t>(i)];
        auto* e = take->createNewChildElement("Hit");
        e->setAttribute("t", static_cast<int>(hit.us));
        e->setAttribute("lane", hit.lane);
        e->setAttribute("velocity", hit.velocity);
    }
}

bool Plugin::readExtra(const juce::XmlElement& root) {
    auto* take = root.getChildByName("Take");
    if (take == nullptr) return false;
    Pattern p;
    p.duration = static_cast<uint32_t>(take->getIntAttribute("microseconds", -1));
    for (const auto* e : take->getChildWithTagNameIterator("Hit")) {
        if (p.size == Pattern::limit) return false;
        p.hits[static_cast<size_t>(p.size++)] = {static_cast<uint32_t>(e->getIntAttribute("t", -1)),
            e->getIntAttribute("lane", -1), e->getIntAttribute("velocity", -1)};
    }
    return engine.restore(p);
}

bool writeMidi(const Pattern& p, const Grid& grid, const juce::File& file) {
    if (!p.valid() || p.size == 0) return false;
    constexpr int resolution = 3840;
    const auto length = juce::roundToInt(grid.quarters() * resolution);
    const auto time = grid.measure;
    juce::MidiMessageSequence track;
    const int micros = juce::jlimit(1, 0x00ffffff, juce::roundToInt(6.e7 / grid.bpm(p)));
    track.addEvent(MidiMessage::tempoMetaEvent(micros));
    // FF 58. Clock the metronome in dotted quarters in compound time.
    track.addEvent(MidiMessage{0xff, 0x58, 4, time.numerator, time.denominator == 8 ? 3 : 2,
                               time.group == 3 ? 36 : 24, 8});
    for (int lane = 0; lane < 3; ++lane) {
        const int pitch = noteNumbers[static_cast<size_t>(lane)];
        int on = -1, vel = 0;
        auto emit = [&](int next) {
            if (on < 0) return;
            track.addEvent(MidiMessage::noteOn(10, pitch, static_cast<juce::uint8>(vel)), on);
            track.addEvent(MidiMessage::noteOff(10, pitch), std::min(on + resolution / 16, next));
        };
        for (int i = 0; i < p.size; ++i) {
            const auto& hit = p.hits[static_cast<size_t>(i)];
            if (hit.lane != lane) continue;
            const auto start = std::min(length - 1, juce::roundToInt(length * grid.position(p, i)));
            // Two attacks snapped onto one pad at the same tick form one accent.
            if (start == on) { vel = std::max(vel, hit.velocity); continue; }
            emit(start);
            on = start;
            vel = hit.velocity;
        }
        emit(length);
    }
    track.addEvent(MidiMessage::endOfTrack(), length);
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(resolution);
    midi.addTrack(track);
    juce::TemporaryFile temp(file);
    {
        juce::FileOutputStream stream(temp.getFile());
        if (!stream.openedOk() || !midi.writeTo(stream, 0)) return false;
        stream.flush();
        if (stream.getStatus().failed()) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}
} // namespace patter
