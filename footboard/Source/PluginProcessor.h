#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "FootboardParams.h"
#include "FootboardTelemetry.h"
#include <atomic>
#include <memory>

namespace footboard {
class FootboardEngine;
}

class FootboardAudioProcessor final : public juce::AudioProcessor {
public:
    FootboardAudioProcessor();
    ~FootboardAudioProcessor() override;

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
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int index, const juce::String& newName) override;

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }
    const footboard::FootboardTelemetry& getTelemetry() const noexcept { return telemetry; }
    footboard::AtomicPattern& getPattern() noexcept { return pattern; }
    const footboard::AtomicPattern& getPattern() const noexcept { return pattern; }

    void applyPreset(int index);
    int getCurrentPresetIndex() const noexcept { return currentPresetIndex.load(std::memory_order_relaxed); }

    // UI -> Audio gestures
    void pushUiTriggerVoice(int voiceIndex, float velocity = 0.82f) noexcept;
    void pushUiResetBar() noexcept;
    void pushUiAllSoundOff() noexcept;
    void registerTapTempoMs(double nowMs) noexcept;

private:
    footboard::FootboardParamSnapshot readParamSnapshot() const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<footboard::FootboardEngine> engine;
    footboard::FootboardTelemetry telemetry;
    footboard::AtomicPattern pattern;
    footboard::LockFreeCommandQueue<64> uiCommands;

    std::atomic<int> currentPresetIndex { 0 };
    double lastTapMs = 0.0;
    std::array<double, 4> tapIntervals {};
    int tapCount = 0;

    std::atomic<float>* pPlaying = nullptr;
    std::atomic<float>* pHostSync = nullptr;
    std::atomic<float>* pTempo = nullptr;
    std::atomic<float>* pMeter = nullptr;
    std::atomic<float>* pSwing = nullptr;
    std::atomic<float>* pPocket = nullptr;
    std::atomic<float>* pHumanize = nullptr;
    std::atomic<float>* pDensity = nullptr;
    std::array<std::atomic<float>*, footboard::kNumVoices> pLevels {};
    std::atomic<float>* pTone = nullptr;
    std::atomic<float>* pRoom = nullptr;
    std::atomic<float>* pWear = nullptr;
    std::atomic<float>* pOutputDb = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FootboardAudioProcessor)
};
