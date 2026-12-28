#pragma once

#include "Sound.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <span>

namespace dawn {
using State = juce::AudioProcessorValueTreeState;
juce::String display(const Control&, float);
float parse(const Control&, const juce::String&);

class ProcessorBase : public juce::AudioProcessor {
public:
    using juce::AudioProcessor::processBlock;
    ProcessorBase(bool instrument, const char* product, std::span<const Control> specs, std::span<const float> defaults);
    const juce::String getName() const override { return productName; }
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    int getCurrentProgram() override { return program.load(); }
    void changeProgramName(int, const juce::String&) override {}
    virtual juce::String hint() const = 0;
    virtual void recall(int index, bool gesture) = 0;
    void setCurrentProgram(int index) override { recall(index, false); }
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    std::unique_ptr<juce::XmlElement> snapshot() const;
    bool restore(const juce::XmlElement&, bool gesture);
    float value(size_t index) const noexcept { return values[index]->load(std::memory_order_relaxed); }
    void set(size_t index, float actual, bool gesture);
    juce::RangedAudioParameter& parameter(size_t index) const noexcept { return *parameters[index]; }
    void post(Event event) noexcept { if (!actions.push(event)) overflow.store(true); }

    State state;
    const std::span<const Control> specs;
    std::array<Meter, 2> meter;
    std::atomic<int> program {0};
    std::atomic<int> recallCount {0};

protected:
    virtual void writeExtra(juce::XmlElement&) const {}
    virtual bool readExtra(const juce::XmlElement&) { return true; }
    Queue<Event, 256> actions;
    std::atomic<bool> overflow {};
private:
    const juce::String productName;
    const bool synth;
    std::vector<std::atomic<float>*> values;
    std::vector<juce::RangedAudioParameter*> parameters;
};

template <class Engine>
class Processor : public ProcessorBase {
public:
    Processor() : ProcessorBase(Engine::instrument, Engine::name, Engine::controls, Engine::presets[0].values) {}
    using ProcessorBase::processBlock;

    // A mixing effect declares `audioOnly` and is then offered to hosts as a plain insert.
    static constexpr bool audioOnly = requires { Engine::audioOnly; };
    bool acceptsMidi() const override { return !audioOnly; }
    double getTailLengthSeconds() const override { return Engine::tail; }
    int getNumPrograms() override { return static_cast<int>(Engine::presets.size()); }
    const juce::String getProgramName(int index) override {
        if (!juce::isPositiveAndBelow(index, getNumPrograms())) return {};
        return juce::String::fromUTF8(Engine::presets[static_cast<size_t>(index)].name);
    }
    juce::String hint() const override {
        return juce::String::fromUTF8(Engine::presets[static_cast<size_t>(program.load())].hint);
    }
    void recall(int index, bool gesture) override {
        if (!juce::isPositiveAndBelow(index, getNumPrograms())) return;
        const auto& patch = Engine::presets[static_cast<size_t>(index)];
        for (size_t i = 0; i < specs.size(); ++i)
            if (specs[i].inPreset) set(i, patch.values[i], gesture);
        program.store(index);
        ++recallCount;
    }

    void reset() override {
        engine.reset();
        Event action;
        while (actions.pop(action)) {}
        overflow.store(false);
        for (auto& m : meter) m.read();
    }
    void prepareToPlay(double rate, int) override {
        engine.prepare(static_cast<float>(rate));
        ready = true;
    }
    void releaseResources() override { ready = false; reset(); }
    typename Engine::Settings settings() const noexcept {
        typename Engine::Settings p;
        for (size_t i = 0; i < p.size(); ++i) p[i] = value(i);
        return p;
    }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override {
        juce::ScopedNoDenormals noDenormals;
        if (!ready || audio.getNumChannels() == 0) { audio.clear(); midi.clear(); return; }
        Transport time;
        if constexpr (requires { Engine::usesTempo; }) {
            if (auto* playHead = getPlayHead())
                if (auto info = playHead->getPosition())
                    if (auto bpm = info->getBpm()) time.bpm = *bpm;
        }
        if constexpr (requires { Engine::usesTransport; }) {
            time.offline = isNonRealtime();
            if (auto* playHead = getPlayHead())
                if (auto info = playHead->getPosition()) time.playing = info->getIsPlaying();
        }
        engine.update(settings(), time);
        Event e;
        while (actions.pop(e)) engine.event(e);
        if (overflow.exchange(false)) engine.reset();

        const int n = audio.getNumSamples();
        if (n == 0) { midi.clear(); engine.publish(); return; }
        auto* const l = audio.getWritePointer(0);
        auto* const r = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        const bool stereoIn = !Engine::instrument && getTotalNumInputChannels() == 2 && r != nullptr;
        float peakL = 0, peakR = 0;
        int pos = 0;
        auto until = [&](int end) {
            for (; pos < end; ++pos) {
                Frame x;
                if constexpr (!Engine::instrument) x = {l[pos], stereoIn ? r[pos] : l[pos]};
                const auto y = engine.process(x);
                peakL = std::max(peakL, std::abs(y.l));
                peakR = std::max(peakR, std::abs(y.r));
                if (r != nullptr) { l[pos] = y.l; r[pos] = y.r; }
                else l[pos] = .5f * (y.l + y.r);
            }
        };
        // Raw metadata avoids allocating long MIDI messages on the render thread.
        for (const auto data : midi) {
            if (data.numBytes < 2 || data.numBytes > 3 || data.data[0] < 0x80 || data.data[0] >= 0xf0) continue;
            until(std::clamp(data.samplePosition, 0, n));
            engine.event({data.data[0], data.data[1], data.numBytes == 3 ? data.data[2] : 0});
        }
        until(n);
        midi.clear();
        engine.publish();
        meter[0].push(peakL);
        meter[1].push(peakR);
    }

    Engine engine;
private:
    bool ready = false;
};
} // namespace dawn
