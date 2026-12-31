// Deliberately separate from the plug-in. All I/O is local and offline.
// Never echo a hidden target, source filename, capability or raw request.
#include "Bank.h"
#include "Bridge.h"
#include "Compare.h"
#include "Preset.h"
#include "Whittle.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
using namespace whittle;
using namespace whittle::bridge;
using juce::File;
using juce::Array;
using juce::JSON;
using juce::int64;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void set(var& v, const char* name, var value) { v.getDynamicObject()->setProperty(name, value); }

var result(const char* type) {
    auto o = object();
    set(o, "format", type);
    return o;
}

struct Args {
    String op;
    std::map<String, String> flags;
    Args(int argc, char** argv) : op(argc < 2 ? "help" : String::fromUTF8(argv[1])) {
        for (int i = 2; i < argc; ++i) {
            const auto arg = String::fromUTF8(argv[i]);
            require(arg.startsWith("--") && arg.length() > 2 && !flags.contains(arg), "Unexpected or repeated argument.");
            if (arg == "--metrics") { flags[arg] = "yes"; continue; }
            require(i + 1 < argc && !String(argv[i + 1]).startsWith("--"), "Option needs a value.");
            flags[arg] = String::fromUTF8(argv[++i]);
        }
    }
    void only(std::initializer_list<String> keys) const {
        for (const auto& pair : flags)
            require(std::find(keys.begin(), keys.end(), pair.first) != keys.end(), "Unsupported option. Use whittle help.");
    }
    String get(const String& key, const String& fallback = {}) const {
        auto i = flags.find(key);
        return i == flags.end() ? fallback : i->second;
    }
    int number(const String& key, int fallback, int low, int high) const {
        if (!flags.contains(key)) return fallback;
        const auto text = get(key);
        require(text.isNotEmpty() && text.length() <= 9 && text.containsOnly("0123456789"), "Expected a positive integer.");
        const auto n = text.getIntValue();
        require(n >= low && n <= high, "Numeric option is out of range.");
        return n;
    }
};

String readText(const String& path) {
    require(path.isNotEmpty(), "Missing input file.");
    const auto file = File::getCurrentWorkingDirectory().getChildFile(path);
    juce::FileInputStream input(file);
    require(input.openedOk() && input.getTotalLength() > 0 && input.getTotalLength() <= static_cast<int64>(maxBytes),
            "Input must be a readable file of at most 64 KiB.");
    juce::MemoryBlock bytes;
    const auto n = input.readIntoMemoryBlock(bytes, maxBytes);
    require(n == static_cast<size_t>(input.getTotalLength()) && !std::memchr(bytes.getData(), 0, n)
            && juce::CharPointer_UTF8::isValidString(static_cast<const char*>(bytes.getData()), static_cast<int>(n)),
            "Invalid input text.");
    return String::fromUTF8(static_cast<const char*>(bytes.getData()), static_cast<int>(n));
}
var document(const String& path) {
    const auto o = bridge::parse(readText(path));
    require(o.has_value(), "Expected one JSON object with limited nesting.");
    return *o;
}

struct SoundFile { int stage; Patch patch; };
SoundFile readSound(const String& path) {
    if (path.endsWithIgnoreCase(".whittlepreset")) {
        const auto text = readText(path);
        require(!text.contains("<!"), "Invalid preset markup.");
        const auto xml = juce::parseXML(text);
        const auto preset = xml ? readPreset(*xml) : std::nullopt;
        require(preset.has_value(), "Expected a Whittle preset.");
        return {preset->stage, effective(preset->patch, preset->stage)};
    }
    const auto o = document(path);
    require(o["format"].toString() == "whittle.patch.v1" && integer(o["stage"], 1, 8), "Expected whittle.patch.v1 with a stage from 1 to 8.");
    const auto stage = static_cast<int>(o["stage"]);
    const auto p = readPatch(o["values"], stage, true);
    require(p.has_value(), "Unknown control, invalid value or closed plate.");
    return {stage, *p};
}

var soundJSON(const Patch& p, int stage) {
    auto o = result("whittle.patch.v1");
    set(o, "stage", stage);
    set(o, "values", patchJSON(effective(p, stage), stage, true));
    return o;
}

var controls(int stage) {
    auto o = result("whittle.controls.v1");
    set(o, "stage", stage);
    Array<var> list;
    for (size_t i = 0; i < paramCount; ++i) {
        const auto& s = specs[i];
        if (!isOpen(i, stage) || i == output) continue;
        auto c = object();
        set(c, "id", s.id);
        set(c, "name", s.name);
        set(c, "stage", s.stage);
        set(c, "unit", String(s.unit) == "%" ? "fraction" : s.unit);
        set(c, "min", s.lo);
        set(c, "max", highest(i, stage));
        set(c, "default", s.initial);
        if (isChoice(i)) {
            Array<var> choices;
            for (int k = 0; k < choiceCount(i); ++k) choices.add(String(choice(i, k)));
            set(c, "choices", choices);
        }
        set(c, "hint", s.tip);
        list.add(c);
    }
    set(o, "controls", list);
    return o;
}

var assessment(const Score& s, bool metrics) {
    auto o = result("whittle.comparison.v1");
    set(o, "engine", WHITTLE_VERSION_STRING);
    set(o, "scorer", "whittle.ear.v1");
    set(o, "valid", s.valid);
    set(o, "match", s.valid && s.match);
    set(o, "cue", String(s.cue));
    if (metrics && s.valid) {
        auto m = object();
        set(m, "sound", s.sound);
        set(m, "parameters", s.parameters);
        set(m, "tone", s.tone);
        set(m, "shape", s.shape);
        set(m, "movement", s.movement);
        set(m, "space", s.space);
        set(m, "level_difference_dB", s.levelDb);
        set(m, "uncertainty", s.uncertainty);
        set(o, "diagnostics", m);
    }
    return o;
}

std::vector<State> active(const String& requested) {
    std::vector<State> found;
    if (requested.isNotEmpty()) require(digits(requested, 12), "Use the full ID printed by whittle sessions.");
    for (const auto& id : Mailbox::available()) {
        if (requested.isNotEmpty() && requested != id) continue;
        Mailbox box;
        if (box.connect(id, false))
            if (auto s = box.state()) found.push_back(*s);
    }
    return found;
}

var info(const State& s) {
    auto o = result("whittle.session.v1");
    set(o, "session", s.id);
    set(o, "stage", s.view.stage);
    set(o, "revision", s.revision);
    set(o, "ready", s.view.ready);
    set(o, "remaining_seconds", static_cast<int>((s.until - now()) / 1000));
    return o;
}

var paired(const Args& args) {
    if (args.op == "mystery") args.only({"--session", "--stage", "--revision", "--patch", "--focus"});
    else if (args.op == "check") args.only({"--session", "--metrics"});
    else args.only({"--session"});
    const auto list = active(args.get("--session"));
    require(!list.empty(), "No live pairing. Open Learn, enable Tutor and keep the editor visible.");
    require(list.size() == 1, "Several instruments are paired. Use --session with the desired ID.");
    const auto& s = list.front();
    const auto stage = s.view.stage;
    if (args.op == "status") {
        auto o = info(s);
        set(o, "yours", patchJSON(s.view.a, stage, true));
        return o;
    }
    if (args.op == "yours") return soundJSON(s.view.a, stage);
    if (args.op == "check") {
        auto o = assessment(compare(s.view.a, s.view.b, stage), args.flags.contains("--metrics"));
        set(o, "session", s.id);
        set(o, "revision", s.revision);
        set(o, "stage", stage);
        return o;
    }
    require(args.op == "mystery", "Unknown tutor command.");
    require(args.number("--stage", stage, 1, 7) == stage, "The editor is on another stage.");
    if (args.flags.contains("--revision"))
        require(args.number("--revision", 0, 1, 999999999) == s.revision, "The session has changed. Check status again.");
    Patch b;
    if (args.flags.contains("--patch")) {
        require(!args.flags.contains("--focus"), "Choose a supplied patch or a focus.");
        auto file = readSound(args.get("--patch"));
        require(file.stage == stage && file.patch[output] == defaults()[output], "Expected the current lesson stage and neutral output.");
        b = file.patch;
    } else {
        const auto focus = args.get("--focus");
        const int index = focus.isEmpty() ? -1 : whittle::find(focus.toStdString());
        require(focus.isEmpty() || (index >= 0 && specs[static_cast<size_t>(index)].stage <= stage && index != output),
                "The focus must be an open control ID.");
        std::vector<Patch> choices;
        for (const auto& l : lessons()) {
            if (l.stage != stage || l.target == s.view.a || l.target == s.view.b) continue;
            if (index >= 0 && l.target[static_cast<size_t>(index)] == l.start[static_cast<size_t>(index)]) continue;
            choices.push_back(l.target);
        }
        require(!choices.empty(), "No further exercise fits this focus. Choose another focus.");
        b = choices[arc4random_uniform(static_cast<uint32_t>(choices.size()))];
        b[output] = defaults()[output];
    }
    Mailbox box;
    require(box.connect(s.id, false), "The pairing has closed.");
    const auto nonce = randomHex(8);
    const Request r {b, s.id, s.key, nonce, stage, s.revision, now()};
    require(box.send(Item::request, encode(r)), "A target is already waiting or the pairing has closed.");
    for (int i = 0; i < 30; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const auto fresh = box.state();
        require(fresh && fresh->key == s.key, "Pairing is no longer active.");
        if (fresh->reply != nonce) continue;
        require(fresh->result == "loaded", "The attempt changed or expired. No target was loaded.");
        auto out = info(*fresh);
        set(out, "result", "loaded");
        return out;
    }
    auto out = info(s);
    set(out, "result", "pending");
    set(out, "cue", "Return to YOURS and let the notes die away. This request expires after a minute.");
    return out;
}

struct Event { int frame; dawn::Event midi; };
struct Tempo { int frame; double bpm; };
struct Performance {
    int rate = 48000, frames = 48000, tail = 48000;
    uint32_t seed = 1;
    std::vector<Event> notes {{0, {0x90, 60, 96}}, {36000, {0x80, 60, 0}}};
    std::vector<Tempo> tempos {{0, 120.0}};
};

Performance readPerformance(const String& path) {
    Performance p;
    if (path.isEmpty()) return p;
    const auto o = document(path);
    require(o["format"].toString() == "whittle.performance.v1"
        && integer(o["sample_rate"], 8000, 192000)
        && integer(o["seed"], 1, 0xffffffffLL), "Expected whittle.performance.v1, sample_rate and non-zero seed.");
    p.rate = static_cast<int>(o["sample_rate"]);
    p.seed = static_cast<uint32_t>(static_cast<int64>(o["seed"]));
    require(integer(o["frames"], 1, p.rate * 60) && integer(o["tail_frames"], 0, p.rate * 30),
            "Maximum 60 seconds of events plus 30 seconds for tails.");
    p.frames = static_cast<int>(o["frames"]);
    p.tail = static_cast<int>(o["tail_frames"]);
    p.notes.clear();
    const auto* events = o["events"].getArray();
    require(events && !events->isEmpty(), "Supply at least one sample-timed MIDI event.");
    int last = 0;
    for (const auto& event : *events) {
        const auto* f = event.getArray();
        require(f && f->size() == 4 && integer((*f)[0], last, p.frames - 1)
            && integer((*f)[1], 0x80, 0xef) && integer((*f)[2], 0, 127) && integer((*f)[3], 0, 127),
            "Use sorted MIDI events [sample, status, data1, data2].");
        last = static_cast<int>((*f)[0]);
        p.notes.push_back({last, {static_cast<int>((*f)[1]), static_cast<int>((*f)[2]), static_cast<int>((*f)[3])}});
    }
    const auto* times = o["tempo"].getArray();
    require(times && !times->isEmpty(), "Supply a tempo map starting at sample zero.");
    p.tempos.clear();
    last = -1;
    for (const auto& e : *times) {
        const auto* f = e.getArray();
        require(f && f->size() == 2 && integer((*f)[0], last + 1, last < 0 ? 0 : p.frames - 1)
            && finiteNumber((*f)[1], 30, 300), "Use increasing [sample, bpm] values from 30 to 300 bpm.");
        last = static_cast<int>((*f)[0]);
        p.tempos.push_back({last, static_cast<double>((*f)[1])});
    }
    return p;
}
var examplePerformance() {
    return *bridge::parse(R"({"format":"whittle.performance.v1","sample_rate":48000,"seed":1,"frames":48000,"tail_frames":48000,"tempo":[[0,120]],"events":[[0,144,60,96],[36000,128,60,0]]})");
}

// Standard IEEE-float WAV. Preserve the unnormalised engine output and report
// host latency. Refuse an existing path, including a symlink.
class WaveFile {
public:
    WaveFile(const String& outputFile, int rate, int frames) {
        static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);
        require(outputFile.isNotEmpty(), "Provide --out with a new WAV path.");
        const auto file = File::getCurrentWorkingDirectory().getChildFile(outputFile);
        const auto fd = open(file.getFullPathName().toRawUTF8(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
        require(fd >= 0, "Output exists or cannot be created. Choose an unused WAV path.");
        stream = fdopen(fd, "wb");
        if (!stream) { close(fd); throw std::runtime_error("Cannot open WAV."); }
        const auto bytes = static_cast<uint32_t>(frames * 8);
        const uint32_t header[] {
            0x46464952, bytes + 48u, 0x45564157, 0x20746d66, 16, (2u << 16) | 3u,
            static_cast<uint32_t>(rate), static_cast<uint32_t>(rate * 8), (32u << 16) | 8u,
            0x74636166, 4, static_cast<uint32_t>(frames), 0x61746164, bytes
        };
        write(header, sizeof(header));
    }
    ~WaveFile() { if (stream) std::fclose(stream); }
    void write(const void* ptr, size_t count) {
        if (std::fwrite(ptr, 1, count, stream) != count) failed = true;
    }
    void finish() {
        const bool ok = std::fclose(stream) == 0;
        stream = nullptr;
        require(ok && !failed, "Incomplete output. Check free disk space.");
    }
private:
    std::FILE* stream = nullptr;
    bool failed = false;
};

var render(const Args& args) {
    args.only({"--patch", "--performance", "--out", "--sound"});
    require(args.flags.contains("--patch") != args.flags.contains("--sound"), "Use one of --patch or --sound.");
    const auto instrument = args.flags.contains("--patch")
        ? readSound(args.get("--patch"))
        : SoundFile {8, sounds()[static_cast<size_t>(args.number("--sound", 0, 1, static_cast<int>(sounds().size())) - 1)].patch};
    const auto p = readPerformance(args.get("--performance"));
    Engine engine;
    engine.prepare(p.rate);
    engine.reset(p.seed);
    const int frames = p.frames + p.tail;
    WaveFile file(args.get("--out"), p.rate, frames);
    std::array<float, 4096> buf {};
    size_t pos = 0, note = 0, tempo = 0;
    float peak = 0;
    double power = 0;
    const auto patch = effective(instrument.patch, instrument.stage);
    for (int i = 0; i < frames; ++i) {
        if (tempo < p.tempos.size() && p.tempos[tempo].frame == i)
            engine.update(patch, p.tempos[tempo++].bpm);
        while (note < p.notes.size() && p.notes[note].frame == i) engine.event(p.notes[note++].midi);
        const auto v = engine.process();
        peak = std::max(peak, v.peak());
        power += static_cast<double>(v.l) * v.l + static_cast<double>(v.r) * v.r;
        buf[pos++] = v.l;
        buf[pos++] = v.r;
        if (pos == buf.size() || i + 1 == frames) {
            file.write(buf.data(), pos * sizeof(float));
            pos = 0;
        }
    }
    file.finish();
    auto o = result("whittle.render.v1");
    set(o, "engine", WHITTLE_VERSION_STRING);
    set(o, "stage", instrument.stage);
    set(o, "event_frames", p.frames);
    set(o, "sample_rate", p.rate);
    set(o, "frames", frames);
    set(o, "latency_samples", engine.latencySamples());
    set(o, "seed", static_cast<int64>(p.seed));
    set(o, "channels", 2);
    set(o, "tail_frames", p.tail);
    set(o, "active_at_end", engine.busy());
    set(o, "peak", peak);
    set(o, "rms", std::sqrt(power / (2 * frames)));
    set(o, "valid", peak > 1.e-6f && std::isfinite(power) && peak <= 1.f && engine.recoveries() == 0);
    return o;
}

var selfTest() {
    const auto probe = [](var v) {
        const auto text = JSON::toString(v, true, 16);
        auto copy = bridge::parse(text);
        require(copy.has_value(), "JSON round trip failed.");
        return *copy;
    };
    constexpr int expected[] = {5,6,6,6,6,5,6,0};
    for (int i = 1; i <= 8; ++i)
        require(lessonCount(i) == expected[i-1], "Incorrect exercise count.");
    for (const auto& lesson : lessons()) {
        const auto stage = lesson.stage;
        require(lesson.start != lesson.target, "Exercise starts solved.");
        for (const auto& p : {lesson.start, lesson.target}) {
            const auto o = probe(soundJSON(p, stage));
            require(readPatch(o["values"], stage, true) == p, "Exercise is not reproducible from its open controls.");
        }
    }
    for (const auto& s : sounds()) {
        const auto p = effective(s.patch, 8);
        const auto o = probe(soundJSON(p, 8));
        auto expectedSound = p;
        expectedSound[output] = defaults()[output];
        require(readPatch(o["values"], 8, true) == expectedSound, "Factory sound cannot round-trip.");
    }
    auto invalid = object();
    set(invalid, "noiseLevel", .5);
    require(!readPatch(invalid, 1, true), "Covered control accepted.");
    invalid = object();
    set(invalid, "wave1", 1.2);
    require(!readPatch(invalid, 1, true), "Fractional choice accepted.");
    invalid = object();
    set(invalid, "resonance", .96);
    require(!readPatch(invalid, 2, true), "Unsafe stage accepted.");
    require(!bridge::parse("{}{}") && !bridge::parse(R"({"x":[[[[[[[[[[[[]]]]]]]]]]]]})")
            && !bridge::parse(String::repeatedString("a", static_cast<int>(maxBytes + 1))), "Invalid JSON boundary.");
    const auto id = randomHex(6), key = randomHex(16);
    const auto& l = lessons().front();
    const auto t = now();
    State state {{l.stage, true, l.start, l.target}, id, key, {}, {}, 1, t, t + lifetimeMs};
    const auto encoded = probe(encode(state));
    require(decodeState(encoded, id).has_value() && !decodeState(encoded, "not-a-session"), "Bad session accepted.");
    state.timestamp = t - freshMs - 1;
    require(!decodeState(encode(state), id), "Stale snapshot accepted.");
    auto req = encode(Request {l.target, id, key, randomHex(8), l.stage, 1, t});
    require(decodeRequest(probe(req)).has_value(), "Known good request failed.");
    set(req, "op", "load-a");
    require(!decodeRequest(req), "Write to A accepted.");
    auto o = result("whittle.test.v1");
    set(o, "lessons", static_cast<int>(lessons().size()));
    set(o, "sounds", static_cast<int>(sounds().size()));
    set(o, "ok", true);
    return o;
}

var run(const Args& a) {
    if (a.op == "status" || a.op == "check" || a.op == "mystery" || a.op == "yours") return paired(a);
    if (a.op == "controls") {
        a.only({"--stage"});
        return controls(a.number("--stage", 8, 1, 8));
    }
    if (a.op == "init") {
        a.only({"--stage", "--sound"});
        const int n = a.number("--sound", 1, 1, static_cast<int>(sounds().size()));
        const auto& patch = sounds()[static_cast<size_t>(n - 1)];
        return soundJSON(patch.patch, a.number("--stage", 8, 1, 8));
    }
    if (a.op == "render") return render(a);
    if (a.op == "compare") {
        a.only({"--a", "--b", "--metrics"});
        const auto x = readSound(a.get("--a")), y = readSound(a.get("--b"));
        require(x.stage == y.stage, "Both patches must use the same stage.");
        return assessment(compare(x.patch, y.patch, x.stage), a.flags.contains("--metrics"));
    }
    a.only({});
    if (a.op == "sessions") {
        Array<var> list;
        for (const auto& s : active({})) list.add(info(s));
        auto o = result("whittle.sessions.v1");
        set(o, "sessions", list);
        return o;
    }
    if (a.op == "bank") {
        Array<var> list;
        int n = 0;
        for (const auto& s : sounds()) {
            auto sound = object();
            set(sound, "number", ++n);
            set(sound, "name", s.name);
            set(sound, "group", s.group);
            set(sound, "hint", s.hint);
            set(sound, "stage", s.stage);
            list.add(sound);
        }
        auto o = result("whittle.bank.v1");
        set(o, "sounds", list);
        return o;
    }
    if (a.op == "performance") return examplePerformance();
    if (a.op == "self-test") return selfTest();
    throw std::runtime_error("Unknown command. Use whittle help.");
}

constexpr auto usage = R"(Whittle · Dawn Cairn Studio

In Learn, turn on Tutor to pair this editor for one hour.
  whittle sessions
  whittle status  [--session ID]             Current stage, readiness and YOURS
  whittle mystery [--session ID] [--stage N] [--revision R] [--focus CONTROL | --patch FILE]
  whittle check   [--session ID] [--metrics] One listening cue, with optional diagnostics
  whittle yours   [--session ID]             Export your attempt as a JSON patch

Offline, without a running instrument
  whittle controls [--stage N]               Control IDs, ranges and help
  whittle bank                               Factory sounds, numbered from 1
  whittle init [--stage N] [--sound N]       Print a JSON patch
  whittle performance                        Print an example performance
  whittle render (--sound N | --patch FILE) [--performance FILE] --out NEW.wav
  whittle compare --a FILE --b FILE [--metrics]
  whittle self-test

Patch files can be .whittlepreset or JSON. Performances use versioned JSON.
Rendered WAVs are unnormalised
32-bit stereo floats. Pairing never records audio or writes to YOURS. To see the
target, use Reveal on the instrument. No network service is involved.
)";
} // namespace

int main(int argc, char** argv) {
    try {
        Args args(argc, argv);
        if (args.op == "--help" || args.op == "help" || args.op == "-h") {
            std::cout << usage;
            return 0;
        }
        const auto outputJSON = run(args);
        std::cout << JSON::toString(outputJSON, true, 10) << '\n';
        return 0;
    } catch (const std::exception& e) {
        auto error = result("whittle.error.v1");
        set(error, "error", e.what());
        std::cerr << JSON::toString(error, true) << '\n';
        return 2;
    }
}
