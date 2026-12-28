#pragma once

#include "Afterword.h"
#include "Processor.h"

namespace afterword {
class Plugin final : public dawn::Processor<Afterword> {
public:
    juce::AudioProcessorEditor* createEditor() override;
};
}
