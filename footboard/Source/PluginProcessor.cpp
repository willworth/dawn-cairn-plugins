#include "PluginProcessor.h"
#include "FootboardEngine.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace {
namespace ids = footboard::ParamID;
constexpr std::array<const char*, footboard::kNumVoices> levelIds {
    ids::stompLevel, ids::brushLevel, ids::boxLevel,
    ids::blockLevel, ids::jingleLevel, ids::shakerLevel
};

void notify(juce::AudioProcessorValueTreeState& state, const char* id, float value) {
    if (auto* param = state.getParameter(id))
        param->setValueNotifyingHost(param->convertTo0to1(value));
}
} // namespace

FootboardAudioProcessor::FootboardAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Footboard", footboard::createParameterLayout()),
      engine(std::make_unique<footboard::FootboardEngine>()) {
    pPlaying = apvts.getRawParameterValue(ids::playing);
    pHostSync = apvts.getRawParameterValue(ids::hostSync);
    pTempo = apvts.getRawParameterValue(ids::tempo);
    pMeter = apvts.getRawParameterValue(ids::meter);
    pSwing = apvts.getRawParameterValue(ids::swing);
    pPocket = apvts.getRawParameterValue(ids::pocket);
    pHumanize = apvts.getRawParameterValue(ids::humanize);
    pDensity = apvts.getRawParameterValue(ids::density);
    for (size_t i = 0; i < pLevels.size(); ++i)
        pLevels[i] = apvts.getRawParameterValue(levelIds[i]);
    pTone = apvts.getRawParameterValue(ids::tone);
    pRoom = apvts.getRawParameterValue(ids::room);
    pWear = apvts.getRawParameterValue(ids::wear);
    pOutputDb = apvts.getRawParameterValue(ids::outputDb);
    applyPreset(0);
}

FootboardAudioProcessor::~FootboardAudioProcessor() = default;

void FootboardAudioProcessor::prepareToPlay(double sampleRate, int) {
    engine->prepare(sampleRate);
    telemetry.reset();
}

void FootboardAudioProcessor::releaseResources() {
    engine->reset();
    telemetry.reset();
}

bool FootboardAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto output = layouts.getMainOutputChannelSet();
    return layouts.inputBuses.isEmpty() && layouts.outputBuses.size() == 1
        && (output == juce::AudioChannelSet::stereo() || output == juce::AudioChannelSet::mono());
}

footboard::FootboardParamSnapshot FootboardAudioProcessor::readParamSnapshot() const noexcept {
    const auto read = [](const std::atomic<float>* param) { return param->load(std::memory_order_relaxed); };
    footboard::FootboardParamSnapshot p;
    p.playing = read(pPlaying) >= 0.5f;
    p.hostSync = read(pHostSync) >= 0.5f;
    p.tempo = read(pTempo);
    const float meter = read(pMeter);
    p.meter = std::isfinite(meter) ? static_cast<int>(std::clamp(meter, 0.0f, 5.0f) + 0.5f) : 0;
    p.swing = read(pSwing);
    p.pocket = read(pPocket);
    p.humanize = read(pHumanize);
    p.density = read(pDensity);
    for (size_t i = 0; i < pLevels.size(); ++i)
        p.levels[i] = read(pLevels[i]);
    p.tone = read(pTone);
    p.room = read(pRoom);
    p.wear = read(pWear);
    p.outputDb = read(pOutputDb);
    return p;
}

void FootboardAudioProcessor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    const juce::ScopedNoDenormals noDenormals;
    const auto controls = readParamSnapshot();
    juce::AudioPlayHead::PositionInfo transport;
    if (controls.hostSync)
        if (auto* source = getPlayHead())
            if (const auto info = source->getPosition())
                transport = *info;

    engine->processBlock(audio, midi, controls, pattern, telemetry, uiCommands, transport);
    midi.clear();
}

juce::AudioProcessorEditor* FootboardAudioProcessor::createEditor() {
    return new FootboardAudioProcessorEditor(*this);
}

int FootboardAudioProcessor::getNumPrograms() {
    return static_cast<int>(footboard::getFactoryPresets().size());
}

int FootboardAudioProcessor::getCurrentProgram() { return getCurrentPresetIndex(); }
void FootboardAudioProcessor::setCurrentProgram(int index) { applyPreset(index); }

const juce::String FootboardAudioProcessor::getProgramName(int index) {
    if (!juce::isPositiveAndBelow(index, getNumPrograms()))
        return {};
    return juce::String(footboard::getFactoryPresets()[static_cast<size_t>(index)].name);
}

void FootboardAudioProcessor::changeProgramName(int, const juce::String&) {
    // Factory names are immutable. Sessions keep their edited pattern separately.
}

void FootboardAudioProcessor::applyPreset(int index) {
    if (!juce::isPositiveAndBelow(index, getNumPrograms()))
        return;

    const auto& preset = footboard::getFactoryPresets()[static_cast<size_t>(index)];
    const auto& p = preset.params;
    // Leave the transport switches and the running clock alone while browsing.
    notify(apvts, ids::tempo, p.tempo);
    notify(apvts, ids::meter, static_cast<float>(p.meter));
    notify(apvts, ids::swing, p.swing);
    notify(apvts, ids::pocket, p.pocket);
    notify(apvts, ids::humanize, p.humanize);
    notify(apvts, ids::density, p.density);
    for (size_t i = 0; i < p.levels.size(); ++i)
        notify(apvts, levelIds[i], p.levels[i]);
    notify(apvts, ids::tone, p.tone);
    notify(apvts, ids::room, p.room);
    notify(apvts, ids::wear, p.wear);
    notify(apvts, ids::outputDb, p.outputDb);
    pattern.loadFrom(preset.pattern);
    currentPresetIndex.store(index, std::memory_order_relaxed);
}

void FootboardAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto xml = apvts.copyState().createXml();
    if (xml == nullptr)
        return;

    std::string digits;
    digits.reserve(footboard::kNumVoices * footboard::kMaxSteps);
    for (const auto& voice : pattern.snapshot())
        for (auto cell : voice)
            digits.push_back(static_cast<char>('0' + cell));
    auto* grid = xml->createNewChildElement("Pattern");
    grid->setAttribute("cells", juce::String(digits));
    grid->setAttribute("preset", getCurrentPresetIndex());
    copyXmlToBinary(*xml, destData);
}

void FootboardAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0)
        return;
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType().toString()))
        return;

    if (auto* grid = xml->getChildByName("Pattern")) {
        const auto digits = grid->getStringAttribute("cells");
        if (digits.length() != footboard::kNumVoices * footboard::kMaxSteps
            || !digits.containsOnly("0123"))
            return;

        int pos = 0;
        footboard::PatternMatrix restored {};
        for (auto& voice : restored)
            for (auto& cell : voice)
                cell = static_cast<uint8_t>(digits[pos++] - '0');

        const int index = grid->getIntAttribute("preset", 0);
        if (juce::isPositiveAndBelow(index, getNumPrograms()))
            currentPresetIndex.store(index, std::memory_order_relaxed);
        pattern.loadFrom(restored);
        xml->removeChildElement(grid, true);
    }
    // Never reapply the named factory programme over the user's edits.
    apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

void FootboardAudioProcessor::pushUiTriggerVoice(int voiceIndex, float velocity) noexcept {
    uiCommands.push({ footboard::UiAudioCommand::Type::TriggerVoice, voiceIndex, velocity });
}

void FootboardAudioProcessor::pushUiResetBar() noexcept {
    uiCommands.push({ footboard::UiAudioCommand::Type::ResetBar, 0, 0.0f });
}

void FootboardAudioProcessor::pushUiAllSoundOff() noexcept {
    uiCommands.push({ footboard::UiAudioCommand::Type::AllSoundOff, 0, 0.0f });
}

void FootboardAudioProcessor::registerTapTempoMs(double nowMs) noexcept {
    if (const auto bpm = footboard::tapTempoMs(nowMs, lastTapMs, tapIntervals, tapCount))
        notify(apvts, ids::tempo, *bpm);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new FootboardAudioProcessor();
}
