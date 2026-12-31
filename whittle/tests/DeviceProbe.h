#pragma once

// Optional, explicitly requested hardware timing probe. Never invoked by CTest.
// Core Audio supplies the clock. The synthetic performance stays in private
// buffers. Every device output is cleared, no input is opened and no device
// property, system volume, sample rate or buffer size is changed.
#if JUCE_MAC
#include "Plugin.h"
#include <AudioToolbox/AudioToolbox.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <iostream>
#include <vector>

namespace whittle::test {
struct DeviceProbe {
    using Clock = std::chrono::steady_clock;
    static constexpr int limit = 8192;
    Plugin synth;
    juce::AudioBuffer<float> data {2,limit};
    juce::MidiBuffer midi;
    std::vector<double> elapsed;
    size_t calls = 0, missed = 0, gaps = 0;
    uint64_t frames = 0, wanted = 0;
    double rate = 0, expected = 0;
    float peak = 0;
    UInt32 shortest = limit, longest = 0;
    std::atomic<bool> done {false};
    bool bad = false;

    void start(double sampleRate, int seconds) {
        rate = sampleRate;
        wanted = static_cast<uint64_t>(rate*seconds);
        elapsed.resize(static_cast<size_t>(wanted/16)+1024);
        midi.ensureSize(4096);
        synth.openLesson(firstLesson(7));
        synth.setStage(8);
        Patch p=defaults();
        p[wave1]=pulse; p[width1]=.33f; p[cutoff]=3200; p[resonance]=.84f;
        p[envAmount]=2; p[ampS]=.78f; p[ampR]=800;
        p[wave2]=pulse; p[coarse2]=19; p[fine2]=7; p[level2]=.46f;
        p[drive]=7; p[unison]=4; p[lfo1Width]=.25f; p[lfo2Cut]=2;
        p[ringLevel]=.25f; p[subLevel]=.46f; p[noiseLevel]=.08f;
        p[chorusMix]=.35f; p[delayMix]=.3f; p[delayFeedback]=.77f; p[sync2]=1;
        size_t index=0;
        for (auto r : routes) {
            p[r.source]=static_cast<float>(index+1);
            p[r.destination]=static_cast<float>((index+3)%destinationCount);
            p[r.amount]=.14f;
            ++index;
        }
        for (size_t i=0; i<paramCount; ++i) synth.edit(i,p[i]);
        p[fine2]=-14; p[cutoff]=1600;
        synth.replaceTarget(p);
        if (!synth.tutored()) throw std::runtime_error("Device probe could not prepare the second side");
        synth.setRateAndBufferSizeDetails(rate,limit);
        synth.prepareToPlay(rate,limit);
    }
    void render(const AudioTimeStamp& when, UInt32 n) noexcept {
        if (done.load(std::memory_order_relaxed) || n==0) return;
        const auto began=Clock::now();
        if (n>limit || calls>=elapsed.size()) { bad=true; done.store(true); return; }
        if (when.mFlags & kAudioTimeStampSampleTimeValid) {
            if (calls && std::abs(when.mSampleTime-expected)>.5) ++gaps;
            expected = when.mSampleTime+n;
        }
        // Keep the host block as supplied. Retrigger one finger at a time
        // and move two controllers, always sending the same events to A/B.
        data.setSize(2,static_cast<int>(n),false,false,true);
        midi.clear();
        const auto send=[this](int x,int y,int z){ midi.addEvent(juce::MidiMessage(x,y,z),0); };
        if (calls==0) for (int i=0;i<16;++i) send(0x90,40+3*i,95);
        if (frames/3904!=(frames+n)/3904) {
            const int tick=static_cast<int>((frames+n)/3904);
            const int key=40+3*(tick%16);
            send(0x80,key,0);
            send(0x90,key,70+tick%57);
            send(0xb0,1,tick%128);
            midi.addEvent(juce::MidiMessage::channelPressureChange(1,(tick*7)%128),1);
        }
        synth.processBlock(data,midi);
        peak=std::max(peak,data.getMagnitude(0,static_cast<int>(n)));
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-began).count();
        if (ms>1000.*n/rate) ++missed;
        elapsed[calls++]=ms;
        shortest=std::min(shortest,n);
        longest=std::max(longest,n);
        frames+=n;
        if (frames>=wanted) done.store(true,std::memory_order_release);
    }
    static OSStatus callback(void* ptr, AudioUnitRenderActionFlags* flags, const AudioTimeStamp* when,
                             UInt32, UInt32 frames, AudioBufferList* output) noexcept {
        for (UInt32 i=0; i<output->mNumberBuffers; ++i) {
            auto& channel=output->mBuffers[i];
            if (channel.mData) std::memset(channel.mData,0,channel.mDataByteSize);
        }
        *flags |= kAudioUnitRenderAction_OutputIsSilence;
        static_cast<DeviceProbe*>(ptr)->render(*when,frames);
        return noErr;
    }
    bool report() {
        if (!done.load(std::memory_order_acquire) || !calls || bad) return false;
        elapsed.resize(calls);
        std::sort(elapsed.begin(),elapsed.end());
        const auto q=[this](double fraction){return elapsed[static_cast<size_t>(fraction*static_cast<double>(calls-1))];};
        std::cout << "Core Audio " << rate << " Hz, " << shortest << "-" << longest << " frames. "
                  << calls << " silent hardware callbacks. Dual 16-key x 4 unison. DSP ms p50 " << q(.5)
                  << ", p99 " << q(.99) << ", p99.9 " << q(.999) << ", max " << elapsed.back()
                  << ", shortest period " << 1000.*shortest/rate << ", over budget " << missed
                  << ", timestamp gaps " << gaps << ", internal peak " << peak << std::endl;
        return frames>=wanted && peak>.01f && peak<=1 && missed==0 && gaps==0;
    }
};

inline bool silentDeviceTrial(int seconds) {
    struct Output {
        AudioUnit au = nullptr;
        bool started = false, initialised = false;
        void stop() {
            if (started) AudioOutputUnitStop(au);
            started = false;
        }
        ~Output() {
            stop();
            if (initialised) AudioUnitUninitialize(au);
            if (au) AudioComponentInstanceDispose(au);
        }
    };
    DeviceProbe test;
    Output output;
    const auto check=[](OSStatus status) {
        if (status!=noErr) throw std::runtime_error("Core Audio failed with OSStatus "+std::to_string(status));
    };
    const AudioComponentDescription desc {kAudioUnitType_Output,kAudioUnitSubType_DefaultOutput,kAudioUnitManufacturer_Apple,0,0};
    AudioComponent component=AudioComponentFindNext(nullptr,&desc);
    if (!component) throw std::runtime_error("No Core Audio default output");
    check(AudioComponentInstanceNew(component,&output.au));
    auto stream=[&](AudioUnitScope scope) {
        AudioStreamBasicDescription fmt {};
        UInt32 size=sizeof(fmt);
        check(AudioUnitGetProperty(output.au,kAudioUnitProperty_StreamFormat,scope,0,&fmt,&size));
        return fmt;
    };
    // DefaultOutput can offer a 44.1 kHz client format on a 48 kHz device.
    // Configure only our private unit's client side. Never set the device rate.
    const auto rate=stream(kAudioUnitScope_Output).mSampleRate;
    if (!std::isfinite(rate) || rate<8000 || rate>192000) throw std::runtime_error("Unsupported device rate");
    auto client=stream(kAudioUnitScope_Input);
    if (std::abs(client.mSampleRate-rate)>.01) {
        client.mSampleRate=rate;
        check(AudioUnitSetProperty(output.au,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Input,0,&client,sizeof(client)));
    }
    const auto aligned=[&] {
        return std::abs(stream(kAudioUnitScope_Input).mSampleRate-rate)<.01 &&
               std::abs(stream(kAudioUnitScope_Output).mSampleRate-rate)<.01;
    };
    test.start(rate,seconds);
    AURenderCallbackStruct cb {DeviceProbe::callback,&test};
    check(AudioUnitSetProperty(output.au,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,&cb,sizeof(cb)));
    check(AudioUnitInitialize(output.au));
    output.initialised=true;
    if (!aligned()) throw std::runtime_error("Client and device sample rates differ");
    check(AudioOutputUnitStart(output.au));
    output.started=true;
    std::cout << "Timing " << seconds << " seconds at " << rate
              << " Hz, client and device aligned. No sound is sent to the output." << std::endl;
    const auto timeout=DeviceProbe::Clock::now()+std::chrono::seconds(seconds+10);
    int tick=0;
    while (!test.done.load(std::memory_order_acquire) && DeviceProbe::Clock::now()<timeout) {
        test.synth.service();
        if ((tick++%27)==0) test.synth.setListening(!test.synth.listening());
        View v;
        test.synth.look(Side::yours,v);
        juce::Thread::sleep(32);
    }
    output.stop();
    if (!aligned()) throw std::runtime_error("Output rate changed during the test");
    const auto ok=test.report();
    test.synth.releaseResources();
    return ok;
}
} // namespace whittle::test
#endif
