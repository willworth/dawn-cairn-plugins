#pragma once

#include "Roomglass.h"
#include "Processor.h"

namespace roomglass {
class Plugin final : public dawn::Processor<Roomglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
