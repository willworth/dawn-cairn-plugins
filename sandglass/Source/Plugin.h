#pragma once

#include "Sandglass.h"
#include "Processor.h"

namespace sandglass {
class Plugin final : public dawn::Processor<Sandglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
