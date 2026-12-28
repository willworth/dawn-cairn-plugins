#pragma once

#include "Bandglass.h"
#include "Processor.h"

namespace bandglass {
class Plugin final : public dawn::Processor<Bandglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
