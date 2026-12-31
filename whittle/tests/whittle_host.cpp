// Optional post-installation check. Save the actual wrapper state to a fresh
// folder. Reopen it in a second process. No sound device, song or DAW is used.
#include "Bank.h"
#include "Whittle.h"
#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace whittle;
using juce::File;
using juce::String;
using Instance = juce::AudioPluginInstance;
using Controls = std::array<juce::AudioProcessorParameter*,paramCount>;

void require(bool ok, const String& why) {
    if (!ok) throw std::runtime_error(why.toStdString());
}

Controls controls(Instance& p) {
    Controls knobs {};
    for (auto* param : p.getParameters()) {
        const auto name = param->getName(256);
        for (size_t i=0; i<paramCount; ++i)
            if (name == String::fromUTF8(specs[i].name)) {
                require(knobs[i]==nullptr && param->isAutomatable(), "Duplicate or fixed parameter " + name);
                knobs[i] = param;
            }
    }
    for (size_t i=0; i<paramCount; ++i)
        require(knobs[i]!=nullptr, "Missing control " + String::fromUTF8(specs[i].name));
    return knobs;
}

void applyPatch(const Controls& knobs, const Patch& patch) {
    for (size_t i=0; i<paramCount; ++i) {
        auto& control=*knobs[i];
        control.beginChangeGesture();
        control.setValueNotifyingHost(toDial(i,patch[i]));
        control.endChangeGesture();
    }
}

struct Note { int sample, status, key, strength; };
struct Result {
    float maxError=0, peak=0;
    double sum=0;
    uint64_t frames=0;
    void add(float left, float right, dawn::Frame expected) {
        require(std::isfinite(left) && std::isfinite(right) && std::isfinite(expected.l) && std::isfinite(expected.r),
                "Non-finite samples");
        const auto a=left-expected.l, b=right-expected.r;
        maxError=std::max({maxError,std::abs(a),std::abs(b)});
        peak=std::max({peak,std::abs(left),std::abs(right)});
        sum+=static_cast<double>(a)*a + static_cast<double>(b)*b;
        ++frames;
    }
    double rms() const { return std::sqrt(sum / (2.*static_cast<double>(frames))); }
};

Result bounce(Instance& plugin, const Patch& patch, int rate, int block) {
    // All times are absolute sample offsets. Two different host block sizes
    // straddle the held keys, their releases, and the damper pedal differently.
    const std::array<Note,8> events {{
        {53,0x90,48,75},{rate/5+9,0x90,64,115},
        {rate/3+33,0xb0,64,127},{rate/2,0x80,48,0},
        {rate/2+12,0x80,64,0},{rate*3/5+7,0xb0,64,0},
        {rate*2/3+27,0x90,57,99},{rate*5/6+3,0x80,57,0}
    }};
    Engine engine;
    engine.prepare(rate);
    engine.reset(1);
    engine.update(patch,120.);
    require(plugin.getLatencySamples()==engine.latencySamples(),
            "Host latency " + String(plugin.getLatencySamples())+" instead of "+String(engine.latencySamples()));
    Result result;
    juce::ScopedNoDenormals noDenormals;
    juce::AudioBuffer<float> data(2,block);
    juce::MidiBuffer midi;
    const int duration=rate*3/2;
    size_t index=0;
    for (int pos=0;pos<duration;pos+=block) {
        const auto n=std::min(block,duration-pos);
        data.setSize(2,n,false,false,true);
        data.clear();
        midi.clear();
        for (auto e:events)
            if (e.sample>=pos && e.sample<pos+n)
                midi.addEvent(juce::MidiMessage(e.status,e.key,e.strength),e.sample-pos);
        plugin.processBlock(data,midi);
        for (int i=0;i<n;++i) {
            while (index<events.size() && events[index].sample==pos+i) {
                const auto e=events[index++];
                engine.event({e.status,e.key,e.strength});
            }
            result.add(data.getSample(0,i),data.getSample(1,i),engine.process());
        }
    }
    require(!engine.recoveries() && result.peak>.0001f && result.peak<=1.f,"Silent or overloaded render");
    return result;
}

void exercise(juce::AudioPluginFormat& format, const String& id, const File& folder, bool save) {
    const auto name=format.getName();
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile(types,id);
    require(types.size()==1 && types[0]->isInstrument && types[0]->name.contains("Whittle"),
            "Whittle instrument discovery failed in "+name);
    const int block=save?257:64;
    std::cout << name << " " << types[0]->version << ", " << (save?"save":"reload") << ", "
              << block << " frames per block" << std::endl;
    for (int rate : {44100,48000,96000}) {
        int count=0;
        float maxError=0;
        double maxRms=0;
        uint64_t frames=0;
        for (const auto& sound : sounds()) {
            const auto context=name+" "+String(rate)+" "+String::fromUTF8(sound.name);
            auto patch=effective(sound.patch,stageCount);
            patch[output]=snap(output,-1.7f);
            String error;
            auto p=format.createInstanceFromDescription(*types[0],rate,block,error);
            require(p!=nullptr,context+" load "+error);
            require(p->getTotalNumInputChannels()==0 && p->getTotalNumOutputChannels()==2 && p->acceptsMidi(),
                    context+" MIDI and stereo output");
            p->setNonRealtime(true);
            p->prepareToPlay(rate,block);
            auto knobs=controls(*p);
            const auto file=folder.getChildFile(name+"-"+String(rate)+"-"+String(count)+".bin");
            juce::MemoryBlock state;
            if (save) {
                require(!file.exists(), "Use a fresh save directory");
                applyPatch(knobs,patch);
                // Commit incoming automation, then begin a fresh render.
                // The AU host's generic reset() does not reset the Audio Unit.
                juce::AudioBuffer<float> silent(2,block);
                silent.clear();
                juce::MidiBuffer empty;
                p->processBlock(silent,empty);
                p->getStateInformation(state);
                require(state.getSize()>0 && file.appendData(state.getData(),state.getSize()),context+" failed to save");
                p->releaseResources();
                p->prepareToPlay(rate,block);
            } else {
                require(file.getSize()>0 && file.getSize()<=1024*1024 && file.loadFileAsData(state),context+" missing session");
                // Recall is deliberately at the last possible moment. The
                // first note must sound right even without any pre-roll.
                p->setStateInformation(state.getData(),static_cast<int>(state.getSize()));
            }
            for (size_t i=0;i<paramCount;++i) {
                const float expected=toDial(i,patch[i]);
                require(std::abs(knobs[i]->getValue()-expected)<.00001f,context+" "+specs[i].id+
                        " expected "+String(expected,7)+" got "+String(knobs[i]->getValue(),7));
            }
            const auto result=bounce(*p,patch,rate,block);
            require(result.maxError<.00002f && result.rms()<.000002,
                    context+" bounce vs offline engine, max "+String(result.maxError,8)+", RMS "+String(result.rms(),8));
            maxError=std::max(maxError,result.maxError);
            maxRms=std::max(maxRms,result.rms());
            frames+=result.frames;
            p->releaseResources();
            ++count;
        }
        std::cout << "PASS  " << rate << " Hz, " << count << " sounds, " << paramCount
                  << " parameters, " << frames << " stereo frames. Maximum difference " << maxError
                  << ", worst RMS " << maxRms << std::endl;
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        juce::ScopedJuceInitialiser_GUI init;
        require(argc==3 && (String(argv[1])=="--save" || String(argv[1])=="--recall"),
                "Expected --save <new folder> or --recall <saved folder>");
        const auto folder=File::getCurrentWorkingDirectory().getChildFile(String::fromUTF8(argv[2]));
        const bool save=String(argv[1])=="--save";
        if (save) require(!folder.exists() && folder.createDirectory().wasOk(),"Use a new folder for the test sessions");
        require(folder.isDirectory() && setenv("WHITTLE_DATA_DIR",folder.getFullPathName().toRawUTF8(),1)==0,
                "No private test folder");
        juce::VST3PluginFormatHeadless vst;
        juce::AudioUnitPluginFormatHeadless au;
        const auto path=File::getSpecialLocation(File::userHomeDirectory)
            .getChildFile("Library/Audio/Plug-Ins/VST3/Whittle.vst3");
        exercise(vst,path.getFullPathName(),folder,save);
        exercise(au,"AudioUnit:Synths/aumu,Whtl,WWrt",folder,save);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << std::endl;
        return 1;
    }
}
