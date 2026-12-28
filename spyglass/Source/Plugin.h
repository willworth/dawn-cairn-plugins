#pragma once

#include "Spyglass.h"
#include "Processor.h"

namespace spyglass {
class Plugin final : public dawn::Processor<Spyglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
