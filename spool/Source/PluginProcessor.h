#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SpoolParams.h"
#include "SpoolTelemetry.h"
#include <atomic>
#include <memory>

namespace spool {
class SpoolEngine;
}

class SpoolAudioProcessor final : public juce::AudioProcessor {
public:
    SpoolAudioProcessor();
    ~SpoolAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; } // the sustain pedal holds the loops
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 120.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    const spool::SpoolTelemetry& getTelemetry() const noexcept { return telemetry; }

    // Sets everything except the transport, arm and mute switches (see spool::isTransport).
    void applyPreset(int index);
    int getCurrentPresetIndex() const noexcept { return currentPresetIndex.load(std::memory_order_relaxed); }

    // UI -> Audio gestures
    void pushUiClearLoop(int loop) noexcept;
    void pushUiClearAll() noexcept;

private:
    struct LoopPointers {
        std::atomic<float>* length = nullptr;
        std::atomic<float>* level = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* arm = nullptr;
        std::atomic<float>* mute = nullptr;
    };

    spool::SpoolParamSnapshot readParamSnapshot() const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<spool::SpoolEngine> engine;
    spool::SpoolTelemetry telemetry;
    spool::LockFreeCommandQueue<64> uiCommands;
    std::atomic<int> currentPresetIndex { 0 };

    std::array<LoopPointers, spool::kNumLoops> pLoops {};
    std::atomic<float>* pRecord = nullptr;
    std::atomic<float>* pFreeze = nullptr;
    std::atomic<float>* pReverse = nullptr;
    std::atomic<float>* pMotor = nullptr;
    std::atomic<float>* pVarispeed = nullptr;
    std::atomic<float>* pFeedback = nullptr;
    std::atomic<float>* pWear = nullptr;
    std::atomic<float>* pFlutter = nullptr;
    std::atomic<float>* pDropouts = nullptr;
    std::atomic<float>* pBleed = nullptr;
    std::atomic<float>* pRoom = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pOutputDb = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpoolAudioProcessor)
};
