#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "ResonatorParams.h"
#include "SkeinTelemetry.h"
#include <atomic>
#include <memory>

namespace skein {
class ResonatorEngine;
}

class SkeinResonatorProcessor final : public juce::AudioProcessor {
public:
    SkeinResonatorProcessor();
    ~SkeinResonatorProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }   // Optional MIDI note retunes Shadow harp root!
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    const skein::SkeinTelemetry& getTelemetry() const noexcept { return telemetry; }

    // Extra FX telemetry (lock-free atomics for the Resonator UI)
    float getInputPeakL() const noexcept { return inPeakL.load(std::memory_order_relaxed); }
    float getInputPeakR() const noexcept { return inPeakR.load(std::memory_order_relaxed); }
    int   getTrackedMidiNote() const noexcept { return trackedMidiNote.load(std::memory_order_relaxed); }
    float getTrackedConfidence() const noexcept { return trackedConfidence.load(std::memory_order_relaxed); }

    void applyPreset(int index);
    int getCurrentPresetIndex() const noexcept { return currentPresetIndex.load(std::memory_order_relaxed); }

    void pushUiStrumHarpString(int stringIndex, float velocity = 0.72f) noexcept;
    void pushUiCatchFreeze() noexcept;
    void pushUiAllNotesOff() noexcept;

private:
    skein::ResonatorParamSnapshot readParamSnapshot() const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<skein::ResonatorEngine> engine;
    skein::SkeinTelemetry telemetry;
    skein::LockFreeCommandQueue<64> uiCommands;

    std::atomic<int>   currentPresetIndex { 0 };
    std::atomic<float> inPeakL { 0.0f };
    std::atomic<float> inPeakR { 0.0f };
    std::atomic<int>   trackedMidiNote { 50 }; // D3 default
    std::atomic<float> trackedConfidence { 0.0f };

    std::atomic<float>* pSensitivity = nullptr;
    std::atomic<float>* pMaterial = nullptr;
    std::atomic<float>* pBrightness = nullptr;
    std::atomic<float>* pDecay = nullptr;
    std::atomic<float>* pBody = nullptr;
    std::atomic<float>* pSympathy = nullptr;
    std::atomic<float>* pHarpKey = nullptr;
    std::atomic<float>* pHarpTuning = nullptr;
    std::atomic<float>* pHarpOctave = nullptr;
    std::atomic<float>* pAge = nullptr;
    std::atomic<float>* pSpace = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pFreeze = nullptr;
    std::atomic<float>* pOutputDb = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkeinResonatorProcessor)
};
