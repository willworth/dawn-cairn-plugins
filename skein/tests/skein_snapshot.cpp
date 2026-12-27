#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "demos");
    outDir.createDirectory();

    SkeinAudioProcessor processor;
    processor.prepareToPlay(48000.0, 256);

    auto renderSnapshot = [&](int presetIdx, int width, int height, const juce::String& filename) {
        processor.applyPreset(presetIdx);

        // Play a warm chord + strum so the live sympathetic strings & scope glow naturally
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 50, 0.78f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.72f), 20);
        midi.addEvent(juce::MidiMessage::noteOn(1, 66, 0.68f), 60);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 84), 80);
        processor.processBlock(buf, midi);

        midi.clear();
        for (int b = 0; b < 90; ++b)
            processor.processBlock(buf, midi);

        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        editor->setSize(width, height);
        editor->resized();

        // Advance the animation timer so telemetry smoothing & string vibration catch up
        if (auto* skeinEd = dynamic_cast<SkeinAudioProcessorEditor*>(editor.get())) {
            for (int i = 0; i < 18; ++i)
                skeinEd->stepAnimationFrame();
        }

        // Paint at 2x Retina scale into an RGB image
        const float scale = 2.0f;
        juce::Image img(juce::Image::ARGB, static_cast<int>(width * scale), static_cast<int>(height * scale), true);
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

    renderSnapshot(2, 900, 600, "skein-ui-900x600-ghost-open-d.png");
    renderSnapshot(3, 900, 600, "skein-ui-900x600-bowed-wineglass.png");
    renderSnapshot(7, 760, 510, "skein-ui-760x510-midnight-drone.png");
    return 0;
}
