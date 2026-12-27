#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SkeinParams.h"
#include "SkeinTelemetry.h"
#include <atomic>
#include <memory>

namespace skein {
class SkeinEngine;
}

class SkeinAudioProcessor final : public juce::AudioProcessor {
public:
    SkeinAudioProcessor();
    ~SkeinAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // Editor & preset helpers
    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    const skein::SkeinTelemetry& getTelemetry() const noexcept { return telemetry; }

    void applyPreset(int index);
    int getCurrentPresetIndex() const noexcept { return currentPresetIndex.load(std::memory_order_relaxed); }

    // UI -> Audio real-time safe gestures
    void pushUiNoteOn(int midiNote, float velocity = 0.78f) noexcept;
    void pushUiNoteOff(int midiNote) noexcept;
    void pushUiStrumHarpString(int stringIndex, float velocity = 0.72f) noexcept;
    void pushUiAuditionChord() noexcept;
    void pushUiAllNotesOff() noexcept;

private:
    skein::SkeinParamSnapshot readParamSnapshot() const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<skein::SkeinEngine> engine;
    skein::SkeinTelemetry telemetry;
    skein::LockFreeCommandQueue<64> uiCommands;

    std::atomic<int> currentPresetIndex { 0 };

    // Cached atomic parameter pointers for allocation-free audio-thread reads
    std::atomic<float>* pBow = nullptr;
    std::atomic<float>* pStrike = nullptr;
    std::atomic<float>* pPluck = nullptr;
    std::atomic<float>* pPosition = nullptr;
    std::atomic<float>* pAttack = nullptr;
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
    std::atomic<float>* pDrone = nullptr;
    std::atomic<float>* pOutputDb = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkeinAudioProcessor)
};
