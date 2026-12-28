#pragma once

#include "Patter.h"
#include "Processor.h"

namespace patter {
class Plugin final : public dawn::Processor<Patter> {
public:
    juce::AudioProcessorEditor* createEditor() override;
    Grid activeGrid() const { return Patter::grid(settings(), engine.view.host.load()); }
private:
    void writeExtra(juce::XmlElement&) const override;
    bool readExtra(const juce::XmlElement&) override;
};

// Standard MIDI file, single track, channel 10, GM kick/snare/closed hat.
bool writeMidi(const Pattern&, const Grid&, const juce::File&);
}
