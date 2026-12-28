#pragma once

#include "Burnglass.h"
#include "Processor.h"

namespace burnglass {
class Plugin final : public dawn::Processor<Burnglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
