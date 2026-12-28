#include "Processor.h"

namespace dawn {
using juce::String;
namespace {
juce::StringArray labels(const Control& spec) { return juce::StringArray::fromTokens(spec.labels, "|", ""); }

State::ParameterLayout layout(std::span<const Control> specs, std::span<const float> defaults) {
    State::ParameterLayout result;
    for (size_t i = 0; i < specs.size(); ++i) {
        const auto spec = specs[i];
        const juce::ParameterID id {spec.id, 1};
        if (spec.unit == Unit::choice)
            result.add(std::make_unique<juce::AudioParameterChoice>(id, spec.name, labels(spec), static_cast<int>(defaults[i])));
        else if (spec.unit == Unit::toggle)
            result.add(std::make_unique<juce::AudioParameterBool>(id, spec.name, defaults[i] > .5f));
        else {
            const float interval = spec.unit == Unit::ms ? 1.f : (spec.unit == Unit::db ? .1f : .001f);
            const auto attributes = juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction([spec](float value, int) { return display(spec, value); })
                .withValueFromStringFunction([spec](const String& s) { return parse(spec, s); });
            result.add(std::make_unique<juce::AudioParameterFloat>(id, spec.name,
                juce::NormalisableRange<float>(spec.low, spec.high, interval, spec.skew), defaults[i], attributes));
        }
    }
    return result;
}
} // namespace

String display(const Control& spec, float x) {
    switch (spec.unit) {
        case Unit::percent: return String(juce::roundToInt(x * 100)) + "%";
        case Unit::db: return (x > .05f ? "+" : "") + String(x, 1) + " dB";
        case Unit::ms: return x >= 1000 ? String(x * .001f, 2) + " s" : String(juce::roundToInt(x)) + " ms";
        case Unit::seconds: return String(x, 2) + " s";
        case Unit::hz: return String(x, 2) + " Hz";
        case Unit::factor: return String(x, 2) + "x";
        case Unit::toggle: return x >= .5f ? "On" : "Off";
        case Unit::choice: return labels(spec)[juce::roundToInt(x)];
        case Unit::fine:
            if (x >= 1000) return String(x * .001f, 2) + " s";
            return (x < 1 ? String(x, 2) : x < 10 ? String(x, 1) : String(juce::roundToInt(x))) + " ms";
        case Unit::metres: return String(x, 1) + " m";
        case Unit::number: return String(x, 2);
        case Unit::freq: return x >= 1000 ? String(x * .001f, x >= 10000 ? 1 : 2) + " kHz" : String(juce::roundToInt(x)) + " Hz";
    }
    return {};
}

float parse(const Control& spec, const String& s) {
    const auto text = s.trim().toLowerCase();
    float x = text.getFloatValue();
    if (spec.unit == Unit::percent) x *= .01f;
    if ((spec.unit == Unit::ms || spec.unit == Unit::fine) && text.endsWithChar('s') && !text.endsWith("ms")) x *= 1000.f;
    if (spec.unit == Unit::freq && text.containsChar('k')) x *= 1000.f;
    return spec.clamp(x, spec.low);
}

ProcessorBase::ProcessorBase(bool instrument, const char* product, std::span<const Control> descriptions,
                             std::span<const float> defaults)
    : AudioProcessor(instrument ? BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)
                                : BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                                   .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "Controls", layout(descriptions, defaults)), specs(descriptions),
      productName(product), synth(instrument) {
    for (auto& spec : specs) {
        values.push_back(state.getRawParameterValue(spec.id));
        parameters.push_back(state.getParameter(spec.id));
    }
}

bool ProcessorBase::isBusesLayoutSupported(const BusesLayout& buses) const {
    const auto in = buses.getMainInputChannelSet(), out = buses.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    if (out != mono && out != stereo) return false;
    return synth ? in.isDisabled() : (in == mono || (in == stereo && out == stereo));
}

void ProcessorBase::set(size_t index, float actual, bool gesture) {
    auto& p = parameter(index);
    const auto normal = p.convertTo0to1(actual);
    if (std::abs(normal - p.getValue()) < .0000001f) return;
    if (gesture) p.beginChangeGesture();
    p.setValueNotifyingHost(normal);
    if (gesture) p.endChangeGesture();
}

std::unique_ptr<juce::XmlElement> ProcessorBase::snapshot() const {
    auto root = std::make_unique<juce::XmlElement>(productName);
    root->setAttribute("version", 1);
    root->setAttribute("program", program.load());
    auto* controls = root->createNewChildElement("Controls");
    for (size_t i = 0; i < specs.size(); ++i)
        controls->setAttribute(specs[i].id, static_cast<double>(value(i)));
    writeExtra(*root);
    return root;
}

bool ProcessorBase::restore(const juce::XmlElement& root, bool gesture) {
    if (!root.hasTagName(productName) || root.getIntAttribute("version") != 1) return false;
    auto* controls = root.getChildByName("Controls");
    if (controls == nullptr) return false;
    for (auto& spec : specs) {
        const auto x = controls->getDoubleAttribute(spec.id, std::numeric_limits<double>::quiet_NaN());
        if (!std::isfinite(x) || x < spec.low - .001 || x > spec.high + .001) return false;
    }
    if (!readExtra(root)) return false;
    for (size_t i = 0; i < specs.size(); ++i)
        set(i, static_cast<float>(controls->getDoubleAttribute(specs[i].id)), gesture);
    program.store(std::clamp(root.getIntAttribute("program"), 0, getNumPrograms() - 1));
    ++recallCount;
    return true;
}

void ProcessorBase::getStateInformation(juce::MemoryBlock& block) {
    copyXmlToBinary(*snapshot(), block);
}

void ProcessorBase::setStateInformation(const void* bytes, int size) {
    if (bytes != nullptr && size > 0 && size < 4 * 1024 * 1024)
        if (auto xml = getXmlFromBinary(bytes, size)) restore(*xml, false);
}
} // namespace dawn
