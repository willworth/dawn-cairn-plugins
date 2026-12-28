#include "PluginProcessor.h"
#include "SpoolEngine.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace {
namespace ids = spool::ParamID;
constexpr auto presetKey = "factoryPreset";

float readParam(const std::atomic<float>* value) noexcept {
    const auto sample = value->load(std::memory_order_relaxed);
    return std::isfinite(sample) ? sample : 0.0f;
}
} // namespace

SpoolAudioProcessor::SpoolAudioProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "Spool", spool::createParameterLayout()),
      engine(std::make_unique<spool::SpoolEngine>()) {
    pRecord = apvts.getRawParameterValue(ids::record);
    pFreeze = apvts.getRawParameterValue(ids::freeze);
    pReverse = apvts.getRawParameterValue(ids::reverse);
    pMotor = apvts.getRawParameterValue(ids::motor);
    pVarispeed = apvts.getRawParameterValue(ids::varispeed);
    pFeedback = apvts.getRawParameterValue(ids::feedback);
    pWear = apvts.getRawParameterValue(ids::wear);
    pFlutter = apvts.getRawParameterValue(ids::flutter);
    pDropouts = apvts.getRawParameterValue(ids::dropouts);
    pBleed = apvts.getRawParameterValue(ids::bleed);
    pRoom = apvts.getRawParameterValue(ids::room);
    pMix = apvts.getRawParameterValue(ids::mix);
    pOutputDb = apvts.getRawParameterValue(ids::outputDb);
    for (size_t i = 0; i < pLoops.size(); ++i)
        pLoops[i] = { apvts.getRawParameterValue(ids::length[i]), apvts.getRawParameterValue(ids::level[i]),
                      apvts.getRawParameterValue(ids::pan[i]), apvts.getRawParameterValue(ids::arm[i]),
                      apvts.getRawParameterValue(ids::mute[i]) };
    telemetry.reset();
    applyPreset(0);
}

SpoolAudioProcessor::~SpoolAudioProcessor() = default;

void SpoolAudioProcessor::prepareToPlay(double sampleRate, int /*samplesPerBlock*/) {
    releaseResources();
    engine->prepare(sampleRate);
}

void SpoolAudioProcessor::releaseResources() {
    engine->reset();
    telemetry.reset();
    spool::UiAudioCommand discard;
    while (uiCommands.pop(discard)) {}
}

bool SpoolAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& input = layouts.getMainInputChannelSet();
    const auto& output = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono();
    const auto stereo = juce::AudioChannelSet::stereo();
    return (input == mono && (output == mono || output == stereo))
        || (input == stereo && output == stereo);
}

spool::SpoolParamSnapshot SpoolAudioProcessor::readParamSnapshot() const noexcept {
    spool::SpoolParamSnapshot p;
    p.record = readParam(pRecord) >= 0.5f;
    p.freeze = readParam(pFreeze) >= 0.5f;
    p.reverse = readParam(pReverse) >= 0.5f;
    p.motor = readParam(pMotor) >= 0.5f;
    p.varispeed = readParam(pVarispeed);
    p.feedback = readParam(pFeedback);
    p.wear = readParam(pWear);
    p.flutter = readParam(pFlutter);
    p.dropouts = readParam(pDropouts);
    p.bleed = readParam(pBleed);
    p.room = readParam(pRoom);
    p.mix = readParam(pMix);
    p.outputDb = readParam(pOutputDb);
    for (size_t i = 0; i < pLoops.size(); ++i) {
        const auto& ptr = pLoops[i];
        p.loops[i] = { readParam(ptr.length), readParam(ptr.level), readParam(ptr.pan),
                       readParam(ptr.arm) >= 0.5f, readParam(ptr.mute) >= 0.5f };
    }
    return p;
}

void SpoolAudioProcessor::processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) {
    engine->processBlock(audio, getTotalNumInputChannels(), midi, readParamSnapshot(), telemetry, uiCommands);
    midi.clear();
}

juce::AudioProcessorEditor* SpoolAudioProcessor::createEditor() {
    return new SpoolAudioProcessorEditor(*this);
}

int SpoolAudioProcessor::getNumPrograms() { return static_cast<int>(spool::getFactoryPresets().size()); }
int SpoolAudioProcessor::getCurrentProgram() { return getCurrentPresetIndex(); }
void SpoolAudioProcessor::setCurrentProgram(int index) { applyPreset(index); }

const juce::String SpoolAudioProcessor::getProgramName(int index) {
    if (! juce::isPositiveAndBelow(index, getNumPrograms())) return {};
    return juce::String::fromUTF8(spool::getFactoryPresets()[static_cast<size_t>(index)].name.c_str());
}

void SpoolAudioProcessor::changeProgramName(int, const juce::String&) {}

void SpoolAudioProcessor::applyPreset(int index) {
    if (! juce::isPositiveAndBelow(index, getNumPrograms())) return;
    const auto& p = spool::getFactoryPresets()[static_cast<size_t>(index)].params;
    const auto set = [this](const char* key, float value) {
        if (spool::isTransport(key)) return;
        if (auto* param = apvts.getParameter(key))
            param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    set(ids::varispeed, p.varispeed);
    set(ids::feedback, p.feedback);
    set(ids::wear, p.wear);
    set(ids::flutter, p.flutter);
    set(ids::dropouts, p.dropouts);
    set(ids::bleed, p.bleed);
    set(ids::room, p.room);
    set(ids::mix, p.mix);
    set(ids::outputDb, p.outputDb);
    for (size_t i = 0; i < p.loops.size(); ++i) {
        set(ids::length[i], p.loops[i].lengthSeconds);
        set(ids::level[i], p.loops[i].level);
        set(ids::pan[i], p.loops[i].pan);
    }
    currentPresetIndex.store(index, std::memory_order_relaxed);
}

void SpoolAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    state.setProperty(presetKey, getCurrentPresetIndex(), nullptr);
    if (const auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void SpoolAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0) return;
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName(apvts.state.getType().toString())) return;
    auto state = juce::ValueTree::fromXml(*xml);
    if (! state.isValid()) return;
    const int index = state.getProperty(presetKey, 0);
    // The name is a bookmark. All the player's edits live in the tree.
    apvts.replaceState(state);
    currentPresetIndex.store(std::clamp(index, 0, getNumPrograms() - 1), std::memory_order_relaxed);
}

void SpoolAudioProcessor::pushUiClearLoop(int loop) noexcept {
    if (juce::isPositiveAndBelow(loop, spool::kNumLoops))
        uiCommands.push({ spool::UiAudioCommand::Type::ClearLoop, loop });
}

void SpoolAudioProcessor::pushUiClearAll() noexcept {
    uiCommands.push({ spool::UiAudioCommand::Type::ClearAll, 0 });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new SpoolAudioProcessor();
}
