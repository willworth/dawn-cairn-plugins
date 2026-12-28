#pragma once

#include "Pressglass.h"
#include "Processor.h"

namespace pressglass {
class Plugin final : public dawn::Processor<Pressglass> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
