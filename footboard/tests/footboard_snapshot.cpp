#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "demos");
    outDir.createDirectory();

    FootboardAudioProcessor processor;
    processor.prepareToPlay(48000.0, 256);

    auto renderSnapshot = [&](int presetIdx, int width, int height, const juce::String& filename) {
        processor.applyPreset(presetIdx);
        // Enable internal playback with hostSync off so pendulum & step playhead are alive
        if (auto* p = processor.getAPVTS().getParameter(footboard::ParamID::hostSync))
            p->setValueNotifyingHost(0.0f);
        if (auto* p = processor.getAPVTS().getParameter(footboard::ParamID::playing))
            p->setValueNotifyingHost(1.0f);

        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        for (int b = 0; b < 75; ++b)
            processor.processBlock(buf, midi);

        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        editor->setSize(width, height);
        editor->resized();

        if (auto* ed = dynamic_cast<FootboardAudioProcessorEditor*>(editor.get())) {
            for (int i = 0; i < 16; ++i)
                ed->stepAnimationFrame();
        }

        const float scale = 2.0f;
        juce::Image img(juce::Image::ARGB, static_cast<int>(static_cast<float>(width) * scale),
                        static_cast<int>(static_cast<float>(height) * scale), true);
        {
            juce::Graphics g(img);
            g.addTransform(juce::AffineTransform::scale(scale));
            editor->paintEntireComponent(g, false);
        }

        const auto file = outDir.getChildFile(filename);
        file.deleteFile();
        juce::FileOutputStream fos(file);
        if (fos.openedOk()) {
            juce::PNGImageFormat png;
            png.writeImageToStream(img, fos);
        }
    };

    renderSnapshot(0, 920, 620, "footboard-920x620-4-4-folk.png");
    renderSnapshot(7, 920, 620, "footboard-920x620-6-8-sway.png");
    renderSnapshot(4, 760, 520, "footboard-760x520-3-4-waltz.png");
    return 0;
}
