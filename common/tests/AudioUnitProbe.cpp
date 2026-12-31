// Render a built AUv2 at the supplied path. AudioComponentRegister is scoped to
// this process. No bundle installation, registry rescan, hardware or microphone.
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) throw std::runtime_error(what);
}
void check(OSStatus result, const char* operation) {
    require(result == noErr, std::string(operation) + " failed " + std::to_string(result));
}
constexpr UInt32 capacity = 1024;
struct Stereo {
    UInt32 count = 2;
    AudioBuffer data[2] {};
    float left[capacity] {}, right[capacity] {};
    AudioBufferList* buffers(UInt32 frames) {
        data[0] = {1, frames * static_cast<UInt32>(sizeof(float)), left};
        data[1] = {1, frames * static_cast<UInt32>(sizeof(float)), right};
        return reinterpret_cast<AudioBufferList*>(this);
    }
};
static_assert(offsetof(Stereo, data) == offsetof(AudioBufferList, mBuffers));
struct Source {
    double rate = 48000;
    bool shortHit = false;
    Stereo backing;
    static OSStatus read(void* context, AudioUnitRenderActionFlags*, const AudioTimeStamp* t,
                         UInt32, UInt32 frames, AudioBufferList* bus) {
        auto& self = *static_cast<Source*>(context);
        if (bus->mNumberBuffers != self.backing.count || frames > capacity) return kAudio_ParamError;
        auto* own = self.backing.buffers(frames);
        for (UInt32 ch = 0; ch < bus->mNumberBuffers; ++ch) {
            if (bus->mBuffers[ch].mData == nullptr) bus->mBuffers[ch] = own->mBuffers[ch];
            auto* x = static_cast<float*>(bus->mBuffers[ch].mData);
            for (UInt32 i = 0; i < frames; ++i) {
                const auto time = (t->mSampleTime + i) / self.rate;
                x[i] = time < (self.shortHit ? .016 : .48) ? static_cast<float>(.2 * std::sin(1174.6 * time)) : 0;
            }
        }
        return noErr;
    }
};
CFTypeRef item(CFDictionaryRef d, CFStringRef field) {
    auto* value = CFDictionaryGetValue(d, field);
    require(value != nullptr, "Missing component field");
    return value;
}
UInt32 code(CFDictionaryRef d, CFStringRef field) {
    char text[5] {};
    require(CFStringGetCString(static_cast<CFStringRef>(item(d, field)), text, 5, kCFStringEncodingASCII) &&
            std::strlen(text) == 4, "Not a four-character code");
    UInt32 value = 0;
    for (int i = 0; i < 4; ++i) value = value * 256u + static_cast<unsigned char>(text[i]);
    return value;
}

void render(AudioComponent component, const std::string& product, bool synth, double rate, UInt32 frames,
            UInt32 inputs = 2, UInt32 outputs = 2) {
    AudioUnit unit = nullptr;
    check(AudioComponentInstanceNew(component, &unit), "instantiate");
    const auto global = kAudioUnitScope_Global;
    AudioStreamBasicDescription fmt {};
    fmt.mSampleRate = rate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = static_cast<UInt32>(kAudioFormatFlagsNativeFloatPacked) |
                       static_cast<UInt32>(kAudioFormatFlagIsNonInterleaved);
    fmt.mBytesPerPacket = fmt.mBytesPerFrame = sizeof(float);
    fmt.mFramesPerPacket = 1;
    fmt.mChannelsPerFrame = outputs;
    fmt.mBitsPerChannel = 32;
    check(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &fmt, sizeof(fmt)), "output format");
    Source source;
    source.rate = rate;
    source.shortHit = product == "Patter";
    source.backing.count = inputs;
    if (!synth) {
        fmt.mChannelsPerFrame = inputs;
        check(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof(fmt)), "input format");
        AURenderCallbackStruct cb {Source::read, &source};
        check(AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb)), "callback");
    }
    check(AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, global, 0, &frames, sizeof(frames)), "block size");
    check(AudioUnitInitialize(unit), "initialise");
    UInt32 bytes = 0;
    check(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_ParameterList, global, 0, &bytes, nullptr), "parameter list");
    require(bytes >= sizeof(AudioUnitParameterID), "AU parameters missing"); // Sandglass has eight
    CFPropertyListRef state = nullptr;
    UInt32 size = sizeof(state);
    check(AudioUnitGetProperty(unit, kAudioUnitProperty_ClassInfo, global, 0, &state, &size), "save state");
    require(state != nullptr, "empty state");
    check(AudioUnitSetProperty(unit, kAudioUnitProperty_ClassInfo, global, 0, &state, size), "load state");
    CFRelease(state);
    check(AudioUnitReset(unit, global, 0), "reset");

    float peak = 0, tail = 0;
    Stereo result;
    result.count = outputs;
    for (UInt32 start = 0; start < 2 * rate; start += frames) {
        if (synth && start == 0) check(MusicDeviceMIDIEvent(unit, 0x90, 60, 106, 8), "note on");
        if (synth && start < .49 * rate && start + frames >= .49 * rate)
            check(MusicDeviceMIDIEvent(unit, 0x80, 60, 0, 0), "note off");
        AudioTimeStamp t {};
        t.mFlags = kAudioTimeStampSampleTimeValid;
        t.mSampleTime = start;
        AudioUnitRenderActionFlags flags = 0;
        auto* buffers = result.buffers(frames);
        check(AudioUnitRender(unit, &flags, &t, 0, frames, buffers), "render");
        for (UInt32 ch = 0; ch < buffers->mNumberBuffers; ++ch) {
            const auto* x = static_cast<const float*>(buffers->mBuffers[ch].mData);
            for (UInt32 i = 0; i < frames; ++i) {
                const float amplitude = std::abs(x[i]);
                require(std::isfinite(amplitude) && amplitude <= 1.f, "bad output");
                peak = std::max(peak, amplitude);
                if (start + i > (product == "Afterword" ? .70 : .024) * rate) tail = std::max(tail, amplitude);
            }
        }
    }
    require(peak > .01f && tail > .001f, "no processed audio");
    check(AudioUnitUninitialize(unit), "uninitialise");
    check(AudioComponentInstanceDispose(unit), "dispose");
    std::cout << "PASS  AU " << product << "  " << rate << " Hz / " << frames
              << " samples  " << (synth ? 0 : inputs) << " in / " << outputs
              << " out  peak " << peak << "  return " << tail << '\n';
}

void test(const std::filesystem::path& path) {
    const auto resolved = std::filesystem::canonical(path);
    auto* url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(resolved.c_str()),
                                                         static_cast<CFIndex>(resolved.string().size()), true);
    auto* bundle = CFBundleCreate(nullptr, url);
    CFRelease(url);
    require(bundle != nullptr && CFBundleLoadExecutable(bundle), "cannot open AU");
    const auto* components = static_cast<CFArrayRef>(CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("AudioComponents")));
    require(components != nullptr && CFArrayGetCount(components) == 1, "bad component manifest");
    const auto* d = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(components, 0));
    AudioComponentDescription desc {code(d, CFSTR("type")), code(d, CFSTR("subtype")), code(d, CFSTR("manufacturer")), 0, 0};
    const auto* symbol = static_cast<CFStringRef>(item(d, CFSTR("factoryFunction")));
    auto factory = reinterpret_cast<AudioComponentFactoryFunction>(CFBundleGetFunctionPointerForName(bundle, symbol));
    require(factory != nullptr, "missing factory");
    auto* component = AudioComponentRegister(&desc, static_cast<CFStringRef>(item(d, CFSTR("name"))), 0x100, factory);
    require(component != nullptr, "process-local AU registration failed");
    const bool synth = desc.componentType == kAudioUnitType_MusicDevice;
    render(component, resolved.stem(), synth, 44100, 64);
    render(component, resolved.stem(), synth, 48000, 257);
    render(component, resolved.stem(), synth, 96000, 1024);
    render(component, resolved.stem(), synth, 48000, 64, 1, 1);
    if (!synth) render(component, resolved.stem(), false, 48000, 128, 1, 2);
    // Keep the factory code mapped for the lifetime of the process registration.
    CFRelease(bundle);
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: dawn_au /path/to/Name.component [...]\n"; return 2; }
    try {
        for (int i = 1; i < argc; ++i) test(argv[i]);
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
    return 0;
}
