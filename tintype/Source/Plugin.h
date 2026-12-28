#pragma once

#include "Tintype.h"
#include "Processor.h"

namespace tintype {
class Plugin final : public dawn::Processor<Tintype> {
public:
    juce::AudioProcessorEditor* createEditor() override;
    bool use(const Plate&);
private:
    void writeExtra(juce::XmlElement&) const override;
    bool readExtra(const juce::XmlElement&) override;
};

struct Exposure { Plate plate; juce::String error; };
Exposure readAudio(const juce::File& file);
} // namespace tintype
