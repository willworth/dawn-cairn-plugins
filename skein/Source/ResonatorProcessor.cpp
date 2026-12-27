#include "ResonatorProcessor.h"
#include "ResonatorEngine.h"
#include "ResonatorEditor.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr auto presetKey = "factoryPreset";

float readParam(const std::atomic<float>* value) noexcept {
    const auto sample = value->load(std::memory_order_relaxed);
    return std::isfinite(sample) ? sample : 0.0f;
}
} // namespace

SkeinResonatorProcessor::SkeinResonatorProcessor()
    : juce::AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                            .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "SkeinResonator", skein::createResonatorParameterLayout()),
      engine(std::make_unique<skein::ResonatorEngine>()) {
    namespace id = skein::ResonatorParamID;
    pSensitivity = apvts.getRawParameterValue(id::sensitivity);
    pMaterial = apvts.getRawParameterValue(id::material);
    pBrightness = apvts.getRawParameterValue(id::brightness);
    pDecay = apvts.getRawParameterValue(id::decay);
    pBody = apvts.getRawParameterValue(id::body);
    pSympathy = apvts.getRawParameterValue(id::sympathy);
    pHarpKey = apvts.getRawParameterValue(id::harpKey);
    pHarpTuning = apvts.getRawParameterValue(id::harpTuning);
    pHarpOctave = apvts.getRawParameterValue(id::harpOctave);
    pAge = apvts.getRawParameterValue(id::age);
    pSpace = apvts.getRawParameterValue(id::space);
    pMix = apvts.getRawParameterValue(id::mix);
    pFreeze = apvts.getRawParameterValue(id::freeze);
    pOutputDb = apvts.getRawParameterValue(id::outputDb);
    telemetry.reset();
    applyPreset(0);
}

SkeinResonatorProcessor::~SkeinResonatorProcessor() = default;

void SkeinResonatorProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    releaseResources();
    engine->prepare(sampleRate);
}

void SkeinResonatorProcessor::releaseResources() {
    engine->reset();
    telemetry.reset();
    inPeakL.store(0.0f, std::memory_order_relaxed);
    inPeakR.store(0.0f, std::memory_order_relaxed);
    trackedMidiNote.store(50, std::memory_order_relaxed);
    trackedConfidence.store(0.0f, std::memory_order_relaxed);
    skein::UiAudioCommand discarded;
    while (uiCommands.pop(discarded)) {}
}

bool SkeinResonatorProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& input = layouts.getMainInputChannelSet();
    const auto& output = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();
    return (input == mono && (output == mono || output == stereo))
        || (input == stereo && output == stereo);
}

skein::ResonatorParamSnapshot SkeinResonatorProcessor::readParamSnapshot() const noexcept {
    skein::ResonatorParamSnapshot p;
    p.sensitivity = readParam(pSensitivity);
    p.material = readParam(pMaterial);
    p.brightness = readParam(pBrightness);
    p.decay = readParam(pDecay);
    p.body = readParam(pBody);
    p.sympathy = readParam(pSympathy);
    p.harpKey = static_cast<int>(std::lround(std::clamp(readParam(pHarpKey), 0.0f, 11.0f)));
    p.harpTuning = static_cast<int>(std::lround(std::clamp(readParam(pHarpTuning), 0.0f, 9.0f)));
    p.harpOctave = static_cast<int>(std::lround(std::clamp(readParam(pHarpOctave), 0.0f, 2.0f))) - 1;
    p.age = readParam(pAge);
    p.space = readParam(pSpace);
    p.mix = readParam(pMix);
    p.freeze = readParam(pFreeze) >= 0.5f;
    p.outputDb = readParam(pOutputDb);
    return p;
}

void SkeinResonatorProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    const auto meters = engine->processBlock(buffer, getTotalNumInputChannels(), midi,
                                             readParamSnapshot(), uiCommands, telemetry);
    inPeakL.store(meters.inPeakL, std::memory_order_relaxed);
    inPeakR.store(meters.inPeakR, std::memory_order_relaxed);
    trackedMidiNote.store(meters.trackedMidiNote, std::memory_order_relaxed);
    trackedConfidence.store(meters.trackedConfidence, std::memory_order_relaxed);
    midi.clear();
}

juce::AudioProcessorEditor* SkeinResonatorProcessor::createEditor() {
    return new SkeinResonatorEditor(*this);
}

int SkeinResonatorProcessor::getNumPrograms() {
    return std::max(1, static_cast<int>(skein::getResonatorFactoryPresets().size()));
}

int SkeinResonatorProcessor::getCurrentProgram() { return getCurrentPresetIndex(); }

void SkeinResonatorProcessor::setCurrentProgram(int index) { applyPreset(index); }

const juce::String SkeinResonatorProcessor::getProgramName(int index) {
    const auto& presets = skein::getResonatorFactoryPresets();
    if (! juce::isPositiveAndBelow(index, static_cast<int>(presets.size()))) return {};
    return juce::String::fromUTF8(presets[static_cast<size_t>(index)].name.c_str());
}

void SkeinResonatorProcessor::changeProgramName(int, const juce::String&) {
    // The factory bank is read-only.
}

void SkeinResonatorProcessor::applyPreset(int index) {
    const auto& presets = skein::getResonatorFactoryPresets();
    if (! juce::isPositiveAndBelow(index, static_cast<int>(presets.size()))) return;
    const auto& p = presets[static_cast<size_t>(index)].params;
    const auto set = [this](const char* key, float value) {
        if (auto* parameter = apvts.getParameter(key))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    namespace id = skein::ResonatorParamID;
    set(id::sensitivity, p.sensitivity);
    set(id::material, p.material);
    set(id::brightness, p.brightness);
    set(id::decay, p.decay);
    set(id::body, p.body);
    set(id::sympathy, p.sympathy);
    set(id::harpKey, static_cast<float>(p.harpKey));
    set(id::harpTuning, static_cast<float>(p.harpTuning));
    set(id::harpOctave, static_cast<float>(p.harpOctave + 1));
    set(id::age, p.age);
    set(id::space, p.space);
    set(id::mix, p.mix);
    set(id::outputDb, p.outputDb);
    set(id::freeze, p.freeze ? 1.0f : 0.0f);
    currentPresetIndex.store(index, std::memory_order_relaxed);
}

void SkeinResonatorProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty(presetKey, getCurrentPresetIndex(), nullptr);
    if (const auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void SkeinResonatorProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0) return;
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName(apvts.state.getType().toString())) return;
    auto state = juce::ValueTree::fromXml(*xml);
    if (! state.isValid()) return;
    // v0.2 sessions stored one of five keyed tunings. Their indices now
    // describe other scales. Preserve the host's edits to every other control.
    namespace id = skein::ResonatorParamID;
    auto tuning = state.getChildWithProperty("id", id::harpTuning);
    if (tuning.isValid() && ! state.getChildWithProperty("id", id::harpKey).isValid()
                         && ! state.getChildWithProperty("id", id::harpOctave).isValid()) {
        using T = skein::HarpTuning;
        constexpr std::array modes { T::OpenChord, T::OpenChord, T::Fifths, T::NaturalMinor, T::Shadow };
        constexpr std::array keys { 2, 7, 0, 2, 2 };
        const auto old = static_cast<size_t>(std::clamp(static_cast<int>(tuning["value"]), 0, 4));
        tuning.setProperty("value", static_cast<int>(modes[old]), nullptr);
        state.appendChild({ "PARAM", { { "id", id::harpKey }, { "value", keys[old] } } }, nullptr);
        state.appendChild({ "PARAM", { { "id", id::harpOctave }, { "value", 1 } } }, nullptr);
    }
    const int index = state.getProperty(presetKey, 0);
    // Keep host automation edits instead of applying the named preset again.
    apvts.replaceState(state);
    currentPresetIndex.store(std::clamp(index, 0, getNumPrograms() - 1), std::memory_order_relaxed);
}

void SkeinResonatorProcessor::pushUiStrumHarpString(int stringIndex, float velocity) noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::StrumHarpString, stringIndex, velocity });
}

void SkeinResonatorProcessor::pushUiCatchFreeze() noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::CatchFreeze, 0, 0.0f });
}

void SkeinResonatorProcessor::pushUiAllNotesOff() noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::AllNotesOff, 0, 0.0f });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new SkeinResonatorProcessor();
}
