#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <vector>

// Draws the window offscreen, with real tape turning in it, and checks who gets the space bar.
//   spool_snapshot [output folder]
namespace {

constexpr double sampleRate = 48000.0;
constexpr int blockSize = 256;

void setParameter(SpoolAudioProcessor& processor, const char* id, float value) {
    if (auto* parameter = processor.getAPVTS().getParameter(id))
        parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

// Broken plucked chords, enough to put a believable recording on the loops
struct Player {
    double time = 0.0;

    float next() {
        constexpr std::array<double, 8> notes { 146.83, 220.0, 293.66, 369.99, 440.0, 369.99, 293.66, 220.0 };
        const auto beat = time / 0.42;
        const auto index = static_cast<size_t>(beat) % notes.size();
        const auto since = (beat - std::floor(beat)) * 0.42;
        const auto phase = juce::MathConstants<double>::twoPi * notes[index] * time;
        const auto swell = 0.55 + 0.45 * std::sin(time * 0.9);
        time += 1.0 / sampleRate;
        return static_cast<float>(0.30 * swell * std::exp(-4.5 * since) * juce::jmin(1.0, since * 300.0)
                                  * (std::sin(phase) + 0.45 * std::sin(2.0 * phase) + 0.2 * std::sin(3.0 * phase)));
    }
};

void play(SpoolAudioProcessor& processor, double seconds, Player* player) {
    juce::AudioBuffer<float> audio(2, blockSize);
    juce::MidiBuffer midi;
    for (int block = 0; block < static_cast<int>(seconds * sampleRate) / blockSize; ++block) {
        for (int i = 0; i < blockSize; ++i) {
            const auto sample = player != nullptr ? player->next() : 0.0f;
            audio.setSample(0, i, sample);
            audio.setSample(1, i, sample);
        }
        processor.processBlock(audio, midi);
    }
}

TapeDeck* findDeck(juce::Component& parent) {
    for (auto* child : parent.getChildren())
        if (auto* deck = dynamic_cast<TapeDeck*>(child))
            return deck;
    return nullptr;
}

// The space bar belongs to us only in our own app. In a host it has to reach the host's transport.
bool spaceBarBehaves(juce::AudioProcessor::WrapperType wrapper, bool shouldToggle) {
    juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
    SpoolAudioProcessor processor;
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
    SpoolAudioProcessorEditor editor(processor);
    auto* record = processor.getAPVTS().getParameter(spool::ParamID::record);
    const auto before = record->getValue();
    const bool wasTaken = editor.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    const bool behaves = wasTaken == shouldToggle && (std::abs(record->getValue() - before) > 0.5f) == shouldToggle;
    std::cout << (behaves ? "PASS" : "FAIL") << " Space bar " << (shouldToggle ? "toggles Record" : "is left to the host") << " in "
              << juce::AudioProcessor::getWrapperTypeDescription(wrapper) << "\n";
    return behaves;
}

} // namespace

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI init;
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "demos");
    folder.createDirectory();

    const auto draw = [&folder](int preset, int width, int height, const juce::String& name,
                                const std::function<void(SpoolAudioProcessor&, Player&)>& perform) {
        SpoolAudioProcessor processor;
        processor.setPlayConfigDetails(2, 2, sampleRate, blockSize);
        processor.prepareToPlay(sampleRate, blockSize);
        processor.applyPreset(preset);
        Player player;
        perform(processor, player);

        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        editor->setSize(width, height);
        if (auto* ours = dynamic_cast<SpoolAudioProcessorEditor*>(editor.get()))
            for (int i = 0; i < 60; ++i) {
                play(processor, 1.0 / 60.0, &player);
                ours->stepAnimationFrame();
            }

        constexpr float scale = 2.0f;
        juce::Image image(juce::Image::ARGB, juce::roundToInt(width * scale), juce::roundToInt(height * scale), true);
        {
            juce::Graphics g(image);
            g.addTransform(juce::AffineTransform::scale(scale));
            editor->paintEntireComponent(g, false);
        }

        // What one frame of the animation costs, drawn as the window would: only where the reels are
        if (auto* deck = findDeck(*editor)) {
            juce::Image scratch(juce::Image::ARGB, image.getWidth(), image.getHeight(), true);
            std::vector<double> times;
            for (int i = 0; i < 61; ++i) {
                const auto started = juce::Time::getMillisecondCounterHiRes();
                {
                    juce::Graphics g(scratch);
                    g.addTransform(juce::AffineTransform::scale(scale));
                    g.reduceClipRegion(deck->getMovingArea() + deck->getPosition());
                    editor->paintEntireComponent(g, false);
                }
                times.push_back(juce::Time::getMillisecondCounterHiRes() - started);
            }
            std::sort(times.begin(), times.end());
            std::cout << name << ": a frame takes " << times[30] << " ms, " << times.front() << " at best\n";
        }

        const auto file = folder.getChildFile(name);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        if (! stream.openedOk() || ! juce::PNGImageFormat().writeImageToStream(image, stream))
            std::cerr << "Could not write " << file.getFullPathName() << "\n";
    };

    draw(0, 960, 620, "spool-960x620.png", [](auto& processor, auto& player) { play(processor, 22.0, &player); });
    draw(8, 780, 520, "spool-780x520-half-speed.png", [](auto& processor, auto& player) {
        play(processor, 14.0, &player);
        setParameter(processor, spool::ParamID::record, 0.0f);
        setParameter(processor, spool::ParamID::varispeed, -12.0f);
        play(processor, 26.0, nullptr);
    });
    draw(9, 1300, 860, "spool-1300x860-reverse-held.png", [](auto& processor, auto& player) {
        setParameter(processor, spool::ParamID::bleed, 0.6f);
        setParameter(processor, spool::ParamID::dropouts, 0.8f);
        play(processor, 24.0, &player);
        setParameter(processor, spool::ParamID::mute[1], 1.0f);
        setParameter(processor, spool::ParamID::reverse, 1.0f);
        setParameter(processor, spool::ParamID::freeze, 1.0f);
        play(processor, 5.0, &player);
    });
    draw(0, 960, 620, "spool-960x620-blank.png", [](auto& processor, auto&) { play(processor, 1.0, nullptr); });

    using Wrapper = juce::AudioProcessor::WrapperType;
    const bool appPasses = spaceBarBehaves(Wrapper::wrapperType_Standalone, true);
    const bool vst3Passes = spaceBarBehaves(Wrapper::wrapperType_VST3, false);
    const bool auPasses = spaceBarBehaves(Wrapper::wrapperType_AudioUnit, false);
    return appPasses && vst3Passes && auPasses ? 0 : 1;
}
