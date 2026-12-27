#include <juce_gui_basics/juce_gui_basics.h>
#include "ResonatorProcessor.h"
#include "ResonatorEditor.h"
#include <cmath>
#include <numbers>

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;

    const auto outDir = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "demos");
    outDir.createDirectory();

    SkeinResonatorProcessor processor;
    processor.prepareToPlay(48000.0, 256);

    auto renderSnapshot = [&](int presetIdx, int width, int height, const juce::String& filename) {
        processor.applyPreset(presetIdx);

        // Feed a warm guitar/viola-like D3 + A3 harmonic input burst so strings & meters come alive
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        double phase = 0.0;
        for (int b = 0; b < 95; ++b) {
            for (int i = 0; i < 256; ++i) {
                const double t = phase / 48000.0;
                const double env = std::exp(-t * 1.4) * (1.0 - std::exp(-t * 90.0));
                const float sig = static_cast<float>(
                    env * (0.45 * std::sin(2.0 * std::numbers::pi * 146.83 * t)
                         + 0.25 * std::sin(2.0 * std::numbers::pi * 220.00 * t)
                         + 0.18 * std::sin(2.0 * std::numbers::pi * 293.66 * t)
                         + 0.12 * std::sin(2.0 * std::numbers::pi * 369.99 * t)));
                buf.setSample(0, i, sig);
                buf.setSample(1, i, sig);
                phase += 1.0;
            }
            processor.processBlock(buf, midi);
        }

        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        editor->setSize(width, height);
        editor->resized();

        if (auto* resEd = dynamic_cast<SkeinResonatorEditor*>(editor.get())) {
            for (int i = 0; i < 18; ++i)
                resEd->stepAnimationFrame();
        }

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

    renderSnapshot(12, 860, 520, "skein-resonator-860x520-cross-harp.png");
    renderSnapshot(5, 860, 520, "skein-resonator-860x520-shadow-freeze.png");
    renderSnapshot(5, 720, 450, "skein-resonator-720x450-shadow-freeze.png");
    return 0;
}
