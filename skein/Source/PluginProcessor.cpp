#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SkeinEngine.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr auto presetKey = "factoryPreset";

float read(const std::atomic<float>* value) noexcept {
    const auto sample = value->load(std::memory_order_relaxed);
    return std::isfinite(sample) ? sample : 0.0f;
}
} // namespace

SkeinAudioProcessor::SkeinAudioProcessor()
    : juce::AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Skein", skein::createParameterLayout()),
      engine(std::make_unique<skein::SkeinEngine>()) {
    namespace id = skein::ParamID;
    pBow = apvts.getRawParameterValue(id::bow);
    pStrike = apvts.getRawParameterValue(id::strike);
    pPluck = apvts.getRawParameterValue(id::pluck);
    pPosition = apvts.getRawParameterValue(id::position);
    pAttack = apvts.getRawParameterValue(id::attack);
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
    pDrone = apvts.getRawParameterValue(id::drone);
    pOutputDb = apvts.getRawParameterValue(id::outputDb);
    telemetry.reset();
    applyPreset(0);
}

SkeinAudioProcessor::~SkeinAudioProcessor() = default;

void SkeinAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    telemetry.reset();
    engine->prepare(sampleRate);
}

void SkeinAudioProcessor::releaseResources() {
    engine->reset();
    telemetry.reset();
}

bool SkeinAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto output = layouts.getMainOutputChannelSet();
    return layouts.getMainInputChannels() == 0
        && (output == juce::AudioChannelSet::mono() || output == juce::AudioChannelSet::stereo());
}

skein::SkeinParamSnapshot SkeinAudioProcessor::readParamSnapshot() const noexcept {
    skein::SkeinParamSnapshot p;
    p.bow = read(pBow);
    p.strike = read(pStrike);
    p.pluck = read(pPluck);
    p.position = read(pPosition);
    p.attack = read(pAttack);
    p.material = read(pMaterial);
    p.brightness = read(pBrightness);
    p.decay = read(pDecay);
    p.body = read(pBody);
    p.sympathy = read(pSympathy);
    p.harpKey = static_cast<int>(std::lround(std::clamp(read(pHarpKey), 0.0f, 11.0f)));
    p.harpTuning = static_cast<int>(std::lround(std::clamp(read(pHarpTuning), 0.0f, 9.0f)));
    p.harpOctave = static_cast<int>(std::lround(std::clamp(read(pHarpOctave), 0.0f, 2.0f))) - 1;
    p.age = read(pAge);
    p.space = read(pSpace);
    p.drone = read(pDrone) >= 0.5f;
    p.outputDb = read(pOutputDb);
    return p;
}

void SkeinAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    engine->processBlock(buffer, midi, readParamSnapshot(), uiCommands, telemetry);
    midi.clear();
}

juce::AudioProcessorEditor* SkeinAudioProcessor::createEditor() {
    return new SkeinAudioProcessorEditor(*this);
}

int SkeinAudioProcessor::getNumPrograms() {
    return std::max(1, static_cast<int>(skein::getFactoryPresets().size()));
}

int SkeinAudioProcessor::getCurrentProgram() { return getCurrentPresetIndex(); }

void SkeinAudioProcessor::setCurrentProgram(int index) { applyPreset(index); }

const juce::String SkeinAudioProcessor::getProgramName(int index) {
    const auto& presets = skein::getFactoryPresets();
    if (! juce::isPositiveAndBelow(index, static_cast<int>(presets.size()))) return {};
    return juce::String::fromUTF8(presets[static_cast<size_t>(index)].name.c_str());
}

void SkeinAudioProcessor::changeProgramName(int, const juce::String&) {
    // Factory names are immutable. Hosts can name their own state snapshots.
}

void SkeinAudioProcessor::applyPreset(int index) {
    const auto& presets = skein::getFactoryPresets();
    if (! juce::isPositiveAndBelow(index, static_cast<int>(presets.size()))) return;
    const auto& p = presets[static_cast<size_t>(index)].params;
    const auto set = [this](const char* key, float value) {
        if (auto* parameter = apvts.getParameter(key))
            parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
    };
    namespace id = skein::ParamID;
    set(id::bow, p.bow);
    set(id::strike, p.strike);
    set(id::pluck, p.pluck);
    set(id::position, p.position);
    set(id::attack, p.attack);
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
    set(id::outputDb, p.outputDb);
    set(id::drone, p.drone ? 1.0f : 0.0f);
    currentPresetIndex.store(index, std::memory_order_relaxed);
}

void SkeinAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty(presetKey, getCurrentPresetIndex(), nullptr);
    if (const auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void SkeinAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0) return;
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName(apvts.state.getType().toString())) return;
    auto restored = juce::ValueTree::fromXml(*xml);
    if (! restored.isValid()) return;
    // v0.2 sessions stored one of five keyed tunings. Their indices now
    // describe other scales. Preserve the host's edits to every other control.
    namespace id = skein::ParamID;
    auto tuning = restored.getChildWithProperty("id", id::harpTuning);
    if (tuning.isValid() && ! restored.getChildWithProperty("id", id::harpKey).isValid()
                         && ! restored.getChildWithProperty("id", id::harpOctave).isValid()) {
        using T = skein::HarpTuning;
        constexpr std::array modes { T::OpenChord, T::OpenChord, T::Fifths, T::NaturalMinor, T::Shadow };
        constexpr std::array keys { 2, 7, 0, 2, 2 };
        const auto old = static_cast<size_t>(std::clamp(static_cast<int>(tuning["value"]), 0, 4));
        tuning.setProperty("value", static_cast<int>(modes[old]), nullptr);
        restored.appendChild({ "PARAM", { { "id", id::harpKey }, { "value", keys[old] } } }, nullptr);
        restored.appendChild({ "PARAM", { { "id", id::harpOctave }, { "value", 1 } } }, nullptr);
    }
    const int index = restored.getProperty(presetKey, 0);
    // Keep host edits to individual controls when reloading a named preset.
    apvts.replaceState(restored);
    currentPresetIndex.store(std::clamp(index, 0, getNumPrograms() - 1), std::memory_order_relaxed);
}

void SkeinAudioProcessor::pushUiNoteOn(int midiNote, float velocity) noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::NoteOn, midiNote, velocity });
}

void SkeinAudioProcessor::pushUiNoteOff(int midiNote) noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::NoteOff, midiNote, 0.0f });
}

void SkeinAudioProcessor::pushUiStrumHarpString(int stringIndex, float velocity) noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::StrumHarpString, stringIndex, velocity });
}

void SkeinAudioProcessor::pushUiAuditionChord() noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::TriggerAudition, 0, 0.0f });
}

void SkeinAudioProcessor::pushUiAllNotesOff() noexcept {
    engine->enqueue(uiCommands, { skein::UiAudioCommand::Type::AllNotesOff, 0, 0.0f });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new SkeinAudioProcessor();
}
