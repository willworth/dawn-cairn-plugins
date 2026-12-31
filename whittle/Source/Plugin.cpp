#include "Plugin.h"
#include "Preset.h"

#include <complex>
#include <cstring>

namespace whittle {
using juce::String;
using juce::File;
using juce::XmlElement;
using juce::MidiBuffer;
using Audio = juce::AudioBuffer<float>;

namespace {
constexpr int stateVersion = 1;
constexpr int lessonTotal = 40;
constexpr uint32_t seed = 1;              // both sides start from the same one, always
constexpr float flipSeconds = .008f, swapSeconds = .006f;
constexpr int noteBit = 0x80;             // a MIDI key is channel << 8 | (note ? 0x80 : 0) | number
constexpr int spaceEvent = -1;            // panel to audio thread, not MIDI

String utf8(const char* s) { return String::fromUTF8(s); }

// A small in-place FFT for the glass. Message thread only.
struct Fourier {
    using C = std::complex<float>;
    std::vector<C> twiddle, x;
    std::vector<float> window;

    void size(size_t n) {
        if (x.size() == n) return;
        x.resize(n);
        twiddle.resize(n / 2);
        window.resize(n);
        const double w = 2 * std::numbers::pi / static_cast<double>(n);
        for (size_t i = 0; i < n / 2; ++i)
            twiddle[i] = {static_cast<float>(std::cos(w * double(i))), static_cast<float>(-std::sin(w * double(i)))};
        for (size_t i = 0; i < n; ++i) window[i] = static_cast<float>(.5 - .5 * std::cos(w * double(i)));
    }
    void run() {
        const size_t n = x.size();
        for (size_t i = 1, j = 0; i < n; ++i) {
            size_t bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap(x[i], x[j]);
        }
        for (size_t half = 1; half < n; half *= 2) {
            const size_t stride = n / (2 * half);
            for (size_t at = 0; at < n; at += 2 * half)
                for (size_t k = 0; k < half; ++k) {
                    const C p = x[at + k], q = x[at + k + half], t = twiddle[k * stride];
                    const C r {q.real() * t.real() - q.imag() * t.imag(), q.real() * t.imag() + q.imag() * t.real()};
                    x[at + k] = p + r;
                    x[at + k + half] = p - r;
                }
        }
    }
};
} // namespace

// ---------------------------------------------------------------------------
// The host's side of a control. The plain, snapped value is the truth.
// ---------------------------------------------------------------------------
class Plugin::HostControl final : public juce::RangedAudioParameter {
public:
    HostControl(Plugin& p, size_t i)
        : RangedAudioParameter(juce::ParameterID {specs[i].id, 1}, specs[i].name), owner(p), index(i),
          range(specs[i].lo, specs[i].hi,
                [i](float, float, float dial) { return toPlain(i, dial); },
                [i](float, float, float v) { return toDial(i, v); },
                [i](float, float, float v) { return snap(i, v); }),
          plain(specs[i].initial) {}

    float get() const noexcept { return plain.load(std::memory_order_relaxed); }
    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
    float getValue() const override { return toDial(index, get()); }
    void setValue(float dial) override {
        const float v = snap(index, toPlain(index, dial));
        if (!juce::exactlyEqual(plain.exchange(v, std::memory_order_relaxed), v)) owner.touched();
    }
    float getDefaultValue() const override { return toDial(index, specs[index].initial); }
    int getNumSteps() const override {
        return isWhole(index) ? juce::roundToInt(specs[index].hi - specs[index].lo) + 1
                              : juce::AudioProcessor::getDefaultNumParameterSteps();
    }
    bool isDiscrete() const override { return isWhole(index); }
    bool isBoolean() const override { return choiceCount(index) == 2; }
    String getText(float dial, int most) const override {
        const auto s = utf8(display(index, snap(index, toPlain(index, dial))).c_str());
        return most > 0 ? s.substring(0, most) : s;
    }
    float getValueForText(const String& s) const override {
        float v = get();
        parse(index, s.toStdString(), v);
        return toDial(index, v);
    }

private:
    Plugin& owner;
    const size_t index;
    const juce::NormalisableRange<float> range;
    std::atomic<float> plain;
};

// ---------------------------------------------------------------------------
// What belongs to this Mac: progress, where the app left off and the MIDI map.
// Shared by every Whittle in the process, and merged with other processes' files.
// Songs need none of it. WHITTLE_DATA_DIR moves it elsewhere, for tests.
// ---------------------------------------------------------------------------
struct Plugin::Desk {
    struct Mark { bool solved = false, revealed = false; int tries = 0; };
    struct Resume { bool learning = true; int lesson = 0, stage = 1; std::optional<Patch> yours; };

    std::array<Mark, lessonTotal> marks {};
    Resume resume;
    bool dirty = false;

    std::array<std::atomic<int16_t>, 16 * 256> controlFor {}; // read by the audio thread
    std::array<int, paramCount + 1> keyFor {};
    juce::Time midiSeen;

    juce::ThreadPool pool {juce::ThreadPoolOptions {}.withThreadName("Whittle listening").withNumberOfThreads(1)
                               .withDesiredThreadPriority(juce::Thread::Priority::low)};

    Desk() {
        for (auto& c : controlFor) c.store(-1);
        keyFor.fill(-1);
        load();
        readMidi();
    }

    static File folder() {
        const auto other = juce::SystemStats::getEnvironmentVariable("WHITTLE_DATA_DIR", {});
        if (File::isAbsolutePath(other)) return File(other);
        return File::getSpecialLocation(File::userApplicationDataDirectory)
            .getChildFile("Application Support/Dawn Cairn/Whittle");
    }
    static File learningFile() { return folder().getChildFile("Learning.xml"); }
    static File midiFile() { return folder().getChildFile("MIDI.xml"); }

    static std::unique_ptr<XmlElement> read(const File& f, const char* tag) {
        if (!f.existsAsFile() || f.getSize() > 1024 * 1024) return {};
        auto xml = juce::parseXML(f);
        return xml != nullptr && xml->hasTagName(tag) ? std::move(xml) : nullptr;
    }
    static void write(const File& f, const XmlElement& xml) {
        if (folder().createDirectory().wasOk()) xml.writeTo(f, {}); // through a temporary file
    }

    void merge(const XmlElement& xml) {
        for (auto* e : xml.getChildWithTagNameIterator("Lesson")) {
            const int i = e->getIntAttribute("number") - 1;
            if (!juce::isPositiveAndBelow(i, lessonTotal)) continue;
            auto& m = marks[static_cast<size_t>(i)];
            m.solved |= e->getBoolAttribute("solved");
            m.revealed |= e->getBoolAttribute("revealed");
            m.tries = std::max(m.tries, std::clamp(e->getIntAttribute("tries"), 0, 1000000));
        }
    }
    void load() {
        const auto xml = read(learningFile(), "WhittleLearning");
        if (xml == nullptr) return;
        merge(*xml);
        if (auto* r = xml->getChildByName("Resume")) {
            resume.learning = r->getBoolAttribute("learning", true);
            resume.lesson = std::clamp(r->getIntAttribute("lesson", 1) - 1, 0, lessonTotal - 1);
            resume.stage = std::clamp(r->getIntAttribute("stage", 1), 1, stageCount);
            int s = 1;
            String n;
            if (auto* p = r->getChildByName("Whittle")) resume.yours = fromXml(*p, s, n);
        }
    }
    void save(const XmlElement* yours, bool replace = false) {
        XmlElement xml("WhittleLearning");
        xml.setAttribute("version", 1);
        if (!replace)
            if (const auto other = read(learningFile(), "WhittleLearning")) {
                merge(*other);
                // Only the app moves the bookmark, so a DAW must hand it on untouched.
                if (yours == nullptr)
                    if (auto* r = other->getChildByName("Resume")) xml.addChildElement(new XmlElement(*r));
            }
        for (int i = 0; i < lessonTotal; ++i) {
            const auto& m = marks[static_cast<size_t>(i)];
            if (!m.solved && !m.revealed && m.tries == 0) continue;
            auto* e = xml.createNewChildElement("Lesson");
            e->setAttribute("number", i + 1);
            e->setAttribute("solved", m.solved);
            e->setAttribute("revealed", m.revealed);
            e->setAttribute("tries", m.tries);
        }
        if (yours != nullptr) {
            auto* r = xml.createNewChildElement("Resume");
            r->setAttribute("learning", resume.learning);
            r->setAttribute("lesson", resume.lesson + 1);
            r->setAttribute("stage", resume.stage);
            r->addChildElement(new XmlElement(*yours));
        }
        write(learningFile(), xml);
        dirty = false;
    }

    void place(int control, int key) { // one key per control and one control per key
        if (const int old = keyFor[static_cast<size_t>(control)]; old >= 0) controlFor[static_cast<size_t>(old)].store(-1);
        if (key >= 0) {
            if (const int was = controlFor[static_cast<size_t>(key)].load(); was >= 0) keyFor[static_cast<size_t>(was)] = -1;
            controlFor[static_cast<size_t>(key)].store(static_cast<int16_t>(control));
        }
        keyFor[static_cast<size_t>(control)] = key;
    }
    void readMidi() {
        const auto file = midiFile();
        const auto stamp = file.getLastModificationTime();
        if (stamp == midiSeen) return;
        midiSeen = stamp;
        const auto xml = read(file, "WhittleMIDI");
        if (xml == nullptr) return;
        for (int c = 0; c <= paddleControl; ++c) place(c, -1);
        for (auto* e : xml->getChildWithTagNameIterator("Control")) {
            const auto id = e->getStringAttribute("id");
            const int control = id == "paddle" ? paddleControl : find(id.toStdString());
            const int channel = e->getIntAttribute("channel") - 1, number = e->getIntAttribute("number", -1);
            const bool note = e->getStringAttribute("type") == "note";
            if (control < 0 || channel < 0 || channel > 15 || number < 0 || number > 127) continue;
            if (note && control != paddleControl) continue;
            place(control, channel << 8 | (note ? noteBit : 0) | number);
        }
    }
    void writeMidi() {
        XmlElement xml("WhittleMIDI");
        xml.setAttribute("version", 1);
        for (int c = 0; c <= paddleControl; ++c) {
            const int key = keyFor[static_cast<size_t>(c)];
            if (key < 0) continue;
            auto* e = xml.createNewChildElement("Control");
            e->setAttribute("id", c == paddleControl ? "paddle" : specs[static_cast<size_t>(c)].id);
            e->setAttribute("type", (key & noteBit) != 0 ? "note" : "cc");
            e->setAttribute("channel", (key >> 8) + 1);
            e->setAttribute("number", key & 0x7f);
        }
        write(midiFile(), xml);
        midiSeen = midiFile().getLastModificationTime();
    }
};

// A comparison in flight. It owns everything it needs, so the plug-in can go
// away, or change its mind, without waiting for it.
struct Plugin::CheckJob {
    Patch a, b;
    int stage = 1;
    Score score;
    std::atomic<bool> done {false}, unwanted {false};
};

// ---------------------------------------------------------------------------
// Patches and audio crossing between threads
// ---------------------------------------------------------------------------
void Plugin::SharedPatch::write(const Patch& p) noexcept {
    turn.fetch_add(1, std::memory_order_acq_rel);
    std::atomic_thread_fence(std::memory_order_release);
    for (size_t i = 0; i < paramCount; ++i) values[i].store(p[i], std::memory_order_relaxed);
    turn.fetch_add(1, std::memory_order_release);
}
void Plugin::SharedPatch::write(size_t i, float v) noexcept { values[i].store(v, std::memory_order_release); }
bool Plugin::SharedPatch::read(Patch& out) const noexcept {
    const auto before = turn.load(std::memory_order_acquire);
    if ((before & 1u) != 0) return false;
    Patch p;
    for (size_t i = 0; i < paramCount; ++i) p[i] = values[i].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (turn.load(std::memory_order_relaxed) != before) return false;
    out = p;
    return true;
}
Patch Plugin::SharedPatch::get() const noexcept {
    Patch p;
    for (size_t i = 0; i < paramCount; ++i) p[i] = at(i);
    return p;
}

void Plugin::Trace::push(size_t at, float pre, float post, float heard) noexcept {
    at &= size - 1;
    before[at].store(pre, std::memory_order_relaxed);
    after[at].store(post, std::memory_order_relaxed);
    out[at].store(heard, std::memory_order_relaxed);
}
void Plugin::Trace::clear() noexcept {
    for (auto* line : {&before, &after, &out})
        for (auto& x : *line) x.store(0, std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// Life
// ---------------------------------------------------------------------------
Plugin::Plugin()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      standalone(wrapperType == wrapperType_Standalone) {
    for (size_t i = 0; i < paramCount; ++i) {
        controls[i] = new HostControl(*this, i); // the processor takes ownership
        addParameter(controls[i]);
        moves[i].store(-1);
    }
    name = utf8(sounds()[0].name);
    exercise.write(defaults());
    goal.write(defaults());
    start = defaults();

    // A new instrument in a song is ready to play. The app picks up the lesson.
    if (standalone) {
        const auto& r = desk->resume;
        if (r.learning) {
            enter(r.lesson, r.yours.value_or(lessons()[static_cast<size_t>(r.lesson)].start));
            if (r.stage == stageCount) { learnStage = stageCount; publicStage.store(stageCount); }
        } else current = r.lesson;
    }
    savedEdition = changes.load();
    startTimerHz(60);
}

Plugin::~Plugin() {
    stopTimer();
    if (editor != nullptr) editor->removeComponentListener(this);
    if (job != nullptr) job->unwanted.store(true);
    if (desk->dirty || (standalone && savedEdition != changes.load())) saveDesk();
}

juce::AudioProcessorEditor* Plugin::createEditor() {
    desk->readMidi(); // another app may have taught it something
    auto* e = makeEditor(*this);
    if (e != nullptr) {
        editor = e;
        e->addComponentListener(this);
    }
    return e;
}

void Plugin::componentBeingDeleted(juce::Component&) {
    cancelMidiLearn();
    hold(false);
    setListening(false);
    // With no panel there's no paddle to put things right, so a song gets its own sound back.
    if (!standalone && learning()) leave();
}

// ---------------------------------------------------------------------------
// The sound on screen
// ---------------------------------------------------------------------------
int Plugin::stage() const noexcept { return publicStage.load(std::memory_order_acquire); }

float Plugin::value(size_t i) const noexcept {
    if (i >= paramCount) return 0.f;
    return learning() ? exercise.at(i) : controls[i]->get();
}

void Plugin::begin(size_t i) {
    if (i >= paramCount) return;
    if (learning()) { if (i != output) setListening(false); return; }
    if (grips[i]++ == 0) controls[i]->beginChangeGesture();
}
void Plugin::end(size_t i) {
    if (i >= paramCount || grips[i] == 0) return;
    if (--grips[i] == 0) controls[i]->endChangeGesture();
}

void Plugin::set(size_t i, float plain) {
    if (i >= paramCount || !isOpen(i, stage())) return;
    const float v = std::min(snap(i, plain), highest(i, stage()));
    if (learning()) {
        if (i != output) setListening(false);
        if (juce::exactlyEqual(exercise.at(i), v)) return;
        exercise.write(i, v);
        if (i != output) invalidate();
        tried = true;
        touched();
    } else if (!juce::exactlyEqual(controls[i]->get(), v)) {
        controls[i]->setValueNotifyingHost(toDial(i, v));
    }
}

void Plugin::setStage(int s) {
    s = std::clamp(s, 1, stageCount);
    if (s == stage()) return;
    if (!learning()) {
        songStage.store(s);
        publicStage.store(s, std::memory_order_release);
        touched();
        markSongDirty();
        return;
    }
    const int own = lesson().stage;
    if (s == stageCount || s == own) { // lift the plates from this exercise, or put them back
        learnStage = s;
        publicStage.store(s, std::memory_order_release);
        // The target was made at its own stage, so it hasn't moved.
        invalidate();
        touched();
        return;
    }
    const int first = firstLesson(s), count = lessonCount(s);
    int pick = first;
    for (int i = 0; i < count; ++i)
        if (!desk->marks[static_cast<size_t>(first + i)].solved) { pick = first + i; break; }
    openLesson(pick);
}

// ---------------------------------------------------------------------------
// Play
// ---------------------------------------------------------------------------
Patch Plugin::song() const {
    Patch p;
    for (size_t i = 0; i < paramCount; ++i) p[i] = controls[i]->get();
    return p;
}

void Plugin::writeSong(const Patch& p, bool gestures) {
    loading.store(true, std::memory_order_release); // the audio thread keeps the old patch until it's whole
    for (size_t i = 0; i < paramCount; ++i) {
        const float v = snap(i, p[i]);
        if (juce::exactlyEqual(controls[i]->get(), v)) continue;
        if (gestures && grips[i] == 0) controls[i]->beginChangeGesture();
        controls[i]->setValueNotifyingHost(toDial(i, v));
        if (gestures && grips[i] == 0) controls[i]->endChangeGesture();
    }
    loading.store(false, std::memory_order_release);
}

String Plugin::soundName() const { const juce::ScopedLock l(nameLock); return name; }

void Plugin::remember() {
    previous = song();
    previousStage = songStage.load();
    previousSound = sound.load();
    previousName = soundName();
    hasPrevious = true;
}

void Plugin::goBack() {
    if (!hasPrevious || learning()) return;
    const auto p = previous;
    const auto n = previousName;
    const int s = previousStage, i = previousSound;
    remember(); // so a second press comes forward again
    writeSong(p, true);
    songStage.store(s);
    publicStage.store(s, std::memory_order_release);
    sound.store(i);
    { const juce::ScopedLock l(nameLock); name = n; }
    touched();
    markSongDirty();
}

void Plugin::loadSound(int index) {
    if (learning() || !juce::isPositiveAndBelow(index, static_cast<int>(sounds().size()))) return;
    remember();
    const auto& s = sounds()[static_cast<size_t>(index)];
    auto p = effective(s.patch, stageCount);
    p[output] = controls[output]->get(); // your listening level stays put
    writeSong(p, true);
    if (songStage.load() < s.stage) songStage.store(s.stage);
    publicStage.store(songStage.load(), std::memory_order_release);
    sound.store(index);
    { const juce::ScopedLock l(nameLock); name = utf8(s.name); }
    touched();
    markSongDirty();
}

void Plugin::markSongDirty() {
    updateHostDisplay(ChangeDetails {}.withNonParameterStateChanged(true));
}

// One format for sessions, presets and the app's bookmark. Controls are found by
// id, so an older file keeps its sound when a later version adds some.
std::unique_ptr<XmlElement> Plugin::toXml(const Patch& p, int stage, const String& title) const {
    auto xml = std::make_unique<XmlElement>("Whittle");
    xml->setAttribute("version", stateVersion);
    xml->setAttribute("stage", stage);
    xml->setAttribute("name", title);
    for (size_t i = 0; i < paramCount; ++i) {
        auto* e = xml->createNewChildElement("Control");
        e->setAttribute("id", specs[i].id);
        e->setAttribute("value", static_cast<double>(p[i]));
        if (specs[i].unit[0] != 0) e->setAttribute("unit", specs[i].unit);
    }
    return xml;
}

// Damaged files are refused whole: better the sound you have than half of another.
std::optional<Patch> Plugin::fromXml(const XmlElement& xml, int& stage, String& title) {
    const auto stored = readPreset(xml);
    if (!stored) return {};
    stage = stored->stage;
    title = stored->title;
    return stored->patch;
}

File Plugin::presetFolder() const {
    return File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("Audio/Presets/Will Worth/Whittle");
}

juce::Result Plugin::savePreset(const File& chosen) {
    const auto file = chosen.hasFileExtension(presetExtension) ? chosen : chosen.withFileExtension(presetExtension);
    if (const auto made = file.getParentDirectory().createDirectory(); made.failed()) return made;
    const auto title = file.getFileNameWithoutExtension();
    // Saved as heard. Nothing left behind a plate can surprise you later.
    if (!toXml(yours(), stage(), title)->writeTo(file, {}))
        return juce::Result::fail("Couldn't save there. Try another folder.");
    if (!learning()) {
        { const juce::ScopedLock l(nameLock); name = title; }
        sound.store(-1);
        touched();
        markSongDirty();
    }
    return juce::Result::ok();
}

juce::Result Plugin::openPreset(const File& file) {
    const auto unreadable = juce::Result::fail("Couldn't read that preset. Your sound is unchanged.");
    if (!file.existsAsFile() || file.getSize() > 1024 * 1024) return unreadable;
    const auto xml = juce::parseXML(file);
    if (xml == nullptr) return unreadable;
    int s = stageCount;
    String title;
    const auto p = fromXml(*xml, s, title);
    if (!p) return unreadable;
    if (learning()) leave();
    remember();
    auto patch = effective(*p, s);
    patch[output] = (*p)[output];
    writeSong(patch, true);
    if (songStage.load() < s) songStage.store(s);
    publicStage.store(songStage.load(), std::memory_order_release);
    sound.store(-1);
    { const juce::ScopedLock l(nameLock); name = file.getFileNameWithoutExtension(); }
    touched();
    markSongDirty();
    return juce::Result::ok();
}

// ---------------------------------------------------------------------------
// Learn
// ---------------------------------------------------------------------------
void Plugin::restage() noexcept { sceneAsked.fetch_add(1, std::memory_order_acq_rel); }

void Plugin::invalidate() {
    score.reset();
    if (job != nullptr) { job->unwanted.store(true); job.reset(); }
}

void Plugin::forgetHelp() {
    peek = showing = won = false;
    invalidate();
}

const Lesson& Plugin::lesson() const { return lessons()[static_cast<size_t>(current)]; }

void Plugin::enter(int index, const Patch& first) {
    for (size_t i = 0; i < paramCount; ++i) while (grips[i] > 0) end(i); // close any song gesture first
    for (auto& p : pickups) p = {};
    current = std::clamp(index, 0, lessonTotal - 1);
    const auto& l = lesson();
    learnStage = l.stage;
    mystery = false;
    tried = true;
    forgetHelp();
    listen.store(false, std::memory_order_release);
    start = l.start;
    auto mine = first;
    mine[output] = exercise.at(output); // the listening level carries from lesson to lesson
    exercise.write(mine);
    goal.write(l.target);
    publicStage.store(learnStage, std::memory_order_release);
    learn.store(true, std::memory_order_release);
    restage();
    touched();
}

void Plugin::leave() {
    listen.store(false, std::memory_order_release);
    learn.store(false, std::memory_order_release);
    for (auto& p : pickups) p = {};
    peek = false;
    invalidate();
    publicStage.store(songStage.load(), std::memory_order_release);
    // The pair-to-song change is itself a scene boundary. Don't request
    // another reset if recording already returned to the song this block.
    touched();
    wantPlay.store(false, std::memory_order_release);
}

void Plugin::setLearning(bool on) {
    if (on == learning()) return;
    if (!on) { leave(); return; }
    if (!tried) {
        int pick = 0;
        while (pick < lessonTotal - 1 && desk->marks[static_cast<size_t>(pick)].solved) ++pick;
        if (standalone) pick = desk->resume.lesson;
        openLesson(pick);
        return;
    }
    // Back to the exercise exactly as it was left, tutor's target and all.
    for (size_t i = 0; i < paramCount; ++i) while (grips[i] > 0) end(i);
    for (auto& p : pickups) p = {};
    listen.store(false, std::memory_order_release);
    publicStage.store(learnStage, std::memory_order_release);
    learn.store(true, std::memory_order_release);
    restage();
    touched();
}

void Plugin::openLesson(int index) {
    index = std::clamp(index, 0, lessonTotal - 1);
    enter(index, lessons()[static_cast<size_t>(index)].start);
}
void Plugin::nextLesson() { openLesson((current + 1) % lessonTotal); }
void Plugin::previousLesson() { openLesson((current + lessonTotal - 1) % lessonTotal); }

void Plugin::startAgain() {
    if (!learning()) return;
    setListening(false);
    auto p = start;
    p[output] = exercise.at(output);
    exercise.write(p);
    invalidate();
    touched();
}

String Plugin::lessonTitle() const { return mystery ? String("A sealed sound") : utf8(lesson().title); }
String Plugin::lessonPrompt() const {
    return mystery ? String("Your tutor chose this one. Hold a note, flip, and say what you hear before you touch anything.")
                   : utf8(lesson().prompt);
}
String Plugin::afterword() const {
    if (!learning() || blind() || mystery || !(won || showing)) return {};
    return utf8(lesson().after);
}

void Plugin::keepYours() {
    if (!learning()) return;
    auto p = yours();
    p[output] = controls[output]->get();
    const int needed = learnStage;
    const auto title = mystery ? String("Sealed sound, my version") : utf8(lesson().title) + ", my version";
    remember();
    leave();
    writeSong(p, true);
    if (songStage.load() < needed) songStage.store(needed);
    publicStage.store(songStage.load(), std::memory_order_release);
    sound.store(-1);
    { const juce::ScopedLock l(nameLock); name = title; }
    touched();
    markSongDirty();
}

void Plugin::setListening(bool target) {
    if (target && !learning()) return;
    if (listen.exchange(target, std::memory_order_acq_rel) != target) touched();
}

void Plugin::setPeeking(bool on) {
    if (!learning() || peek == on) return;
    peek = on;
    touched();
}

void Plugin::reveal() {
    if (!learning() || showing) return;
    showing = true;
    if (!mystery) {
        desk->marks[static_cast<size_t>(current)].revealed = true;
        desk->dirty = true;
    }
    touched();
}

std::optional<float> Plugin::shownTarget(size_t i) const {
    if (i >= paramCount || !learning() || !showing) return {};
    const auto p = target();
    if (!isOpen(i, stage()) || !audible(p, i)) return {};
    return p[i];
}

void Plugin::check() {
    if (!learning() || job != nullptr) return;
    // A blind target must never display a verdict or hint. Return the
    // paddle to the learner before presenting the listening cue.
    if (blind()) setListening(false);
    score.reset();
    job = std::make_shared<CheckJob>();
    job->a = yours();
    job->b = target();
    job->stage = learnStage;
    if (!mystery) {
        ++desk->marks[static_cast<size_t>(current)].tries;
        desk->dirty = true;
    }
    desk->pool.addJob([work = job] {
        if (!work->unwanted.load()) work->score = compare(work->a, work->b, work->stage);
        work->done.store(true, std::memory_order_release);
    });
    touched();
}

bool Plugin::checking() const noexcept { return job != nullptr; }
std::optional<Score> Plugin::result() const { return blind() || !learning() ? std::optional<Score> {} : score; }
bool Plugin::recipeMatch() const { const auto s = result(); return s && s->valid && s->parameters >= .95; }

bool Plugin::solved(int i) const { return juce::isPositiveAndBelow(i, lessonTotal) && desk->marks[static_cast<size_t>(i)].solved; }
bool Plugin::wasRevealed(int i) const { return juce::isPositiveAndBelow(i, lessonTotal) && desk->marks[static_cast<size_t>(i)].revealed; }
int Plugin::solvedCount() const {
    return static_cast<int>(std::count_if(desk->marks.begin(), desk->marks.end(), [](const auto& m) { return m.solved; }));
}
void Plugin::clearProgress() {
    desk->marks = {};
    if (standalone) {
        const auto mine = toXml(exercise.get(), learnStage, {});
        desk->save(mine.get(), true);
    } else {
        // Keep the app's bookmark: this instance only knows about the marks.
        const auto old = Desk::read(Desk::learningFile(), "WhittleLearning");
        const auto* r = old != nullptr ? old->getChildByName("Resume") : nullptr;
        desk->save(r != nullptr ? r->getChildByName("Whittle") : nullptr, true);
    }
    touched();
}

void Plugin::saveDesk() {
    savedEdition = changes.load();
    if (!standalone) { desk->save(nullptr); return; }
    desk->resume.learning = learning();
    desk->resume.lesson = current;
    desk->resume.stage = mystery ? lesson().stage : learnStage;
    // A sealed target isn't kept, so neither is an attempt at one.
    const auto mine = toXml(mystery ? start : exercise.get(), learnStage, {});
    desk->save(mine.get());
}

// ---------------------------------------------------------------------------
// The tutor's side
// ---------------------------------------------------------------------------
Patch Plugin::yours() const {
    return learning() ? effective(exercise.get(), learnStage) : effective(song(), songStage.load());
}
Patch Plugin::target() const { return learning() ? effective(goal.get(), learnStage) : defaults(); }

bool Plugin::canLoadTarget() const {
    if (!learning() || listening() || wantPlay.load()) return false;
    if (!running.load(std::memory_order_acquire)) return true; // no audio, so nothing can be sounding
    return quiet.load(std::memory_order_acquire) && sceneServed.load(std::memory_order_acquire) == sceneAsked.load();
}

void Plugin::replaceTarget(const Patch& p) {
    if (!canLoadTarget()) return;
    auto sealed = effective(p, learnStage);
    sealed[output] = specs[output].initial;
    goal.write(sealed);
    mystery = true;
    forgetHelp();
    restage(); // both sides are idle. Starting them together keeps them in step
    touched();
}

// ---------------------------------------------------------------------------
// The glass
// ---------------------------------------------------------------------------
bool Plugin::look(Side side, View& v) const {
    v = {};
    v.before.fill(View::floorDb);
    v.after.fill(View::floorDb);
    if (blind()) return false;
    if (side == Side::target && !(learning() && (peek || showing))) return false;
    const auto& t = side == Side::yours ? traceA : traceB;
    const float sampleRate = t.rate.load(std::memory_order_relaxed);
    if (!(sampleRate > 1000.f) || !running.load(std::memory_order_acquire)) return true;
    const uint32_t head = t.head.load(std::memory_order_acquire);
    const auto sample = [head](const auto& line, size_t back) { // back = 1 is the newest
        return line[(head - static_cast<uint32_t>(back)) & (Trace::size - 1)].load(std::memory_order_relaxed);
    };
    v.frequency = t.frequency.load(std::memory_order_relaxed);
    v.cutoff = t.cutoff.load(std::memory_order_relaxed);

    // Energy either side of the filter: two real signals through one complex transform.
    static Fourier fft; // message thread
    const size_t n = sampleRate > 100000.f ? 16384 : (sampleRate > 50000.f ? 8192 : 4096);
    fft.size(n);
    float loudest = 0;
    for (size_t i = 0; i < n; ++i) {
        const float x = sample(t.before, n - i), y = sample(t.after, n - i);
        loudest = std::max({loudest, std::abs(x), std::abs(y)});
        fft.x[i] = {x * fft.window[i], y * fft.window[i]};
    }
    float tail = 0;
    for (size_t i = 1; i <= n / 2; ++i) tail = std::max(tail, std::abs(sample(t.out, i)));
    v.live = loudest > 1.e-5f && tail > 1.e-5f;
    if (!v.live) return true;
    fft.run();
    const auto magnitudes = [&](size_t k) {
        const auto p = fft.x[k], q = std::conj(fft.x[(n - k) & (n - 1)]);
        const float scale = 2.f / static_cast<float>(n); // a full-scale sine reads 0 dB through a Hann window
        return std::array<float, 2> {std::abs(p + q) * scale, std::abs(p - q) * scale};
    };
    const float ratio = std::pow(View::highest / View::lowest, .5f / static_cast<float>(View::bars));
    const float perBin = sampleRate / static_cast<float>(n);
    for (int bar = 0; bar < View::bars; ++bar) {
        const float centre = View::barFrequency(bar);
        if (centre * ratio >= .5f * sampleRate) break;
        const auto first = static_cast<size_t>(std::ceil(centre / ratio / perBin));
        const auto last = static_cast<size_t>(std::floor(centre * ratio / perBin));
        std::array<float, 2> best {};
        if (first <= last) {
            for (size_t k = first; k <= last && k < n / 2; ++k) {
                const auto m = magnitudes(k);
                best = {std::max(best[0], m[0]), std::max(best[1], m[1])};
            }
        } else { // low bars are narrower than a bin
            const float at = centre / perBin;
            const auto k = static_cast<size_t>(at);
            const auto m0 = magnitudes(k), m1 = magnitudes(k + 1);
            for (size_t c = 0; c < 2; ++c) best[c] = dawn::lerp(m0[c], m1[c], at - static_cast<float>(k));
        }
        const auto decibels = [](float m) { return std::max(View::floorDb, 20.f * std::log10(std::max(m, 1.e-7f))); };
        v.before[static_cast<size_t>(bar)] = decibels(best[0]);
        v.after[static_cast<size_t>(bar)] = decibels(best[1]);
    }

    // Two cycles, starting where the fundamental rises through zero.
    if (!(v.frequency > 8.f) || v.frequency > .45f * sampleRate) return true;
    const double period = static_cast<double>(sampleRate) / static_cast<double>(v.frequency);
    const auto span = static_cast<size_t>(std::ceil(3 * period)) + 2;
    if (span + 1 >= Trace::size / 2) return true;
    const double w = 2 * std::numbers::pi / period;
    const auto measured = static_cast<size_t>(std::llround(2 * period));
    double re = 0, im = 0;
    for (size_t i = 0; i < measured; ++i) {
        const double x = static_cast<double>(sample(t.out, span - i)) *
                         (.5 - .5 * std::cos(2 * std::numbers::pi * double(i) / double(measured)));
        re += x * std::cos(w * double(i));
        im -= x * std::sin(w * double(i));
    }
    double offset = (-.5 * std::numbers::pi - std::atan2(im, re)) / w;
    offset -= period * std::floor(offset / period);
    for (size_t i = 0; i < View::points; ++i) {
        const double at = offset + 2 * period * double(i) / double(View::points - 1);
        const auto k = static_cast<size_t>(at);
        const auto y0 = sample(t.out, span - k), y1 = sample(t.out, span - k - 1);
        v.wave[i] = dawn::lerp(y0, y1, static_cast<float>(at - double(k)));
    }
    return true;
}

float Plugin::meter(int channel) noexcept {
    if (!juce::isPositiveAndBelow(channel, 2)) return 0.f;
    const float peak = meters[static_cast<size_t>(channel)].read();
    return blind() ? 0.f : peak;
}

// ---------------------------------------------------------------------------
// Playing from the panel, and MIDI learn
// ---------------------------------------------------------------------------
void Plugin::hold(bool down) { panelKeys.push({spaceEvent, down ? 1 : 0, 0}); }
void Plugin::key(int note, float velocity, bool down) {
    if (!juce::isPositiveAndBelow(note, 128)) return;
    panelKeys.push({down ? 0x90 : 0x80, note, down ? juce::jlimit(1, 127, juce::roundToInt(velocity * 127.f)) : 0});
}
void Plugin::panic() { panicking.store(true, std::memory_order_release); }
bool Plugin::keyDown(int note) const noexcept {
    return juce::isPositiveAndBelow(note, 128) && keysDown[static_cast<size_t>(note)].load(std::memory_order_relaxed) != 0;
}

void Plugin::midiLearn(int control) {
    if (control < 0 || control > paddleControl) return;
    captured.store(-1);
    arming.store(control, std::memory_order_release);
    touched();
}
void Plugin::cancelMidiLearn() { if (arming.exchange(-1) != -1) touched(); }
void Plugin::midiForget(int control) {
    if (control < 0 || control > paddleControl) return;
    desk->place(control, -1);
    desk->writeMidi();
    touched();
}
String Plugin::midiSource(int control) const {
    if (control < 0 || control > paddleControl) return {};
    const int k = desk->keyFor[static_cast<size_t>(control)];
    if (k < 0) return {};
    const int number = k & 0x7f;
    const auto what = (k & noteBit) != 0 ? "Note " + juce::MidiMessage::getMidiNoteName(number, true, true, 3) : "CC " + String(number);
    return what + ", channel " + String((k >> 8) + 1);
}

// A hardware knob rarely agrees with the dial. It takes hold only once it reaches
// or passes the dial's own position, and lets go if anything else moves the dial.
void Plugin::mapped(int control, int midi) {
    const auto i = static_cast<size_t>(control);
    auto& p = pickups[i];
    const float x = static_cast<float>(midi) / 127.f;
    if (!isOpen(i, stage())) { p = {}; return; }
    const float now = toDial(i, value(i));
    const float wanted = std::min(snap(i, toPlain(i, x)), highest(i, stage()));
    if (p.caught && std::abs(now - p.wrote) > .002f) p.caught = false;
    if (!p.caught) {
        const bool close = std::abs(x - now) <= 1.5f / 127.f || juce::exactlyEqual(wanted, value(i));
        const bool passed = p.last >= 0.f && (p.last - now) * (x - now) <= 0.f;
        p.caught = close || passed;
    }
    p.last = x;
    if (!p.caught) return;
    if (!p.held) { begin(i); p.held = true; }
    set(i, wanted);
    p.wrote = toDial(i, value(i));
    p.idle = 0;
}

void Plugin::say(const String& s) { message = s; ++messages; touched(); }

void Plugin::service() {
    if (wantPlay.load(std::memory_order_acquire)) {
        if (learning()) {
            leave();
            say("Back to your song while the host records or bounces. Learn is where you left it.");
        } else wantPlay.store(false);
    }
    if (const int c = captured.exchange(-1); c >= 0) {
        desk->place(c >> 16, c & 0xfff);
        desk->writeMidi();
        if ((c >> 16) < paddleControl) pickups[static_cast<size_t>(c >> 16)] = {};
        say("Learned " + midiSource(c >> 16));
    }
    for (size_t i = 0; i < paramCount; ++i) {
        if (const int v = moves[i].exchange(-1, std::memory_order_acq_rel); v >= 0) mapped(static_cast<int>(i), v);
        auto& p = pickups[i];
        if (p.held && ++p.idle > 20) { end(i); p.held = false; } // a third of a second still
    }
    if (job != nullptr && job->done.load(std::memory_order_acquire)) {
        score = job->score;
        job.reset();
        if (score->valid && score->match) {
            won = true;
            // Matching after Reveal is good practice, but it isn't solving it.
            if (!mystery && !showing && !solved(current)) {
                desk->marks[static_cast<size_t>(current)].solved = true;
                desk->dirty = true;
            }
        }
        touched();
    }
    if (++slowTick >= 120) {
        slowTick = 0;
        if (desk->dirty || (standalone && savedEdition != changes.load())) saveDesk();
    }
}

// ---------------------------------------------------------------------------
// The host's session
// ---------------------------------------------------------------------------
void Plugin::getStateInformation(juce::MemoryBlock& block) {
    copyXmlToBinary(*toXml(song(), songStage.load(), soundName()), block);
}

void Plugin::setStateInformation(const void* bytes, int size) {
    if (bytes == nullptr || size <= 0 || size > 1024 * 1024) return;
    const auto xml = getXmlFromBinary(bytes, size);
    if (xml == nullptr) return;
    int s = stageCount;
    String title;
    const auto p = fromXml(*xml, s, title);
    if (!p) return;
    writeSong(*p, false);
    songStage.store(s);
    int match = -1; // still one of ours, untouched?
    for (size_t i = 0; i < sounds().size(); ++i) {
        auto q = effective(sounds()[i].patch, stageCount);
        q[output] = (*p)[output];
        if (q == *p && title == utf8(sounds()[i].name)) match = static_cast<int>(i);
    }
    sound.store(match);
    { const juce::ScopedLock l(nameLock); name = title.isEmpty() ? String("Untitled") : title; }
    if (!learning()) publicStage.store(s, std::memory_order_release);
    // A song reopens in Play. The app restores its last sound this way at launch,
    // which mustn't pull it out of the lesson it has just resumed.
    else if (!standalone) {
        auto* mm = juce::MessageManager::getInstanceWithoutCreating();
        if (mm != nullptr && mm->currentThreadHasLockedMessageManager()) leave();
        else wantPlay.store(true, std::memory_order_release);
    }
    // Hosts may send state *after* prepareToPlay, even immediately before
    // frame zero. Only the render owner can reset the engine's smoothers.
    recallPending.store(true, std::memory_order_release);
    touched();
}

double Plugin::getTailLengthSeconds() const {
    const auto p = effective(song(), songStage.load());
    double seconds = .05 + 1.2 * static_cast<double>(p[ampR]) * .001;
    if (p[delayMix] > 0.f) {
        const auto d = static_cast<size_t>(p[delayDiv]);
        const double gap = d == 0 ? static_cast<double>(p[delayTime]) * .001
                                  : std::min(8., static_cast<double>(divisionBeats[d]) * 60. / tempo());
        const double repeats = p[delayFeedback] > .01f ? std::log(.001) / std::log(static_cast<double>(p[delayFeedback])) : 1.;
        seconds += gap * (1. + repeats);
    }
    return std::min(seconds, 60.);
}

bool Plugin::isBusesLayoutSupported(const BusesLayout& buses) const {
    const auto out = buses.getMainOutputChannelSet();
    return buses.getMainInputChannelSet().isDisabled() &&
           (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------
void Plugin::prepareToPlay(double newRate, int) {
    ready = false;
    rate = std::isfinite(newRate) && newRate > 1000. ? newRate : 48000.;
    a.prepare(rate);
    b.prepare(rate);
    setLatencySamples(a.latencySamples());
    mixStep = static_cast<float>(1. / (static_cast<double>(flipSeconds) * rate));
    levelStep = static_cast<float>(1. / (static_cast<double>(swapSeconds) * rate));
    ready = true;
    reset();
    for (auto* t : {&traceA, &traceB}) { t->clear(); t->rate.store(static_cast<float>(rate)); }
    running.store(true, std::memory_order_release);
}

void Plugin::releaseResources() {
    ready = false;
    running.store(false, std::memory_order_release);
    silence();
}

void Plugin::silence() noexcept {
    for (auto& k : keysDown) k.store(0, std::memory_order_relaxed);
    pedals = 0;
    spaceDown = false;
    lateCount = 0;
    wheels = {};
    sounding.store(0);
    quiet.store(true, std::memory_order_release);
}

void Plugin::reset() {
    dawn::Event e;
    while (panelKeys.pop(e)) {}
    silence();
    level = 1;
    mix = 0;
    swapping = false;
    pairing = learn.load(std::memory_order_acquire) && !wantPlay.load() && !isNonRealtime();
    if (ready) swapScene();
}

void Plugin::setNonRealtime(bool offline) noexcept {
    AudioProcessor::setNonRealtime(offline);
    // The audio thread switches to the song at once. The panel follows on its own thread.
    if (offline && learning()) wantPlay.store(true, std::memory_order_release);
}

// Bring both sides up to date with the dials.
void Plugin::refresh() noexcept {
    const int now = scene.pair ? publicStage.load(std::memory_order_acquire) : songStage.load(std::memory_order_relaxed);
    const bool restaged = now != scene.stage;
    scene.stage = now;
    Patch p;
    bool fresh = false;
    if (scene.pair) fresh = exercise.read(p);
    else if (!loading.load(std::memory_order_acquire)) {
        for (size_t i = 0; i < paramCount; ++i) p[i] = controls[i]->get();
        fresh = true;
    }
    if (restaged || (fresh && p != rawA)) {
        if (fresh) rawA = p;
        soundA = effective(rawA, scene.stage);
    }
    a.update(soundA, bpm);
    if (!scene.pair) return;
    fresh = goal.read(p);
    if (restaged || (fresh && p != rawB)) {
        if (fresh) rawB = p;
        soundB = effective(rawB, scene.stage);
    }
    soundB[output] = soundA[output]; // one listening level for both
    b.update(soundB, bpm);
}

// Silent here. Start both sides together, from the same seed, on the new patches.
bool Plugin::swapScene() noexcept {
    const auto asked = sceneAsked.load(std::memory_order_acquire);
    Patch p, q;
    if (pairing) {
        if (!exercise.read(p) || !goal.read(q)) return false; // caught mid-write. Next block
        rawB = q;
    } else {
        if (loading.load(std::memory_order_acquire)) return false;
        for (size_t i = 0; i < paramCount; ++i) p[i] = controls[i]->get();
    }
    rawA = p;
    scene.pair = pairing;
    scene.stage = pairing ? publicStage.load(std::memory_order_acquire) : songStage.load();
    soundA = effective(rawA, scene.stage);
    soundB = effective(rawB, scene.stage);
    soundB[output] = soundA[output];
    a.reset(seed);
    a.update(soundA, bpm);
    b.reset(seed);
    if (scene.pair) b.update(soundB, bpm);
    mix = 0;
    swapping = false;
    for (int channel = 0; channel < 16; ++channel)
        if ((pedals >> channel & 1) != 0) play({0xb0 | channel, 64, 127});
    for (const auto& w : wheels) if (w.kind != 0) play(w);
    for (size_t i = 0; i < lateCount; ++i) play(late[i]);
    lateCount = 0;
    sceneServed.store(asked, std::memory_order_release);
    return true;
}

void Plugin::play(const dawn::Event& e) noexcept {
    a.event(e);
    if (scene.pair) b.event(e);
}

void Plugin::send(const dawn::Event& e) noexcept {
    const int status = e.kind & 0xf0, channel = e.kind & 15;
    const auto bit = static_cast<uint16_t>(1u << channel);
    const auto note = static_cast<size_t>(e.a & 127);
    const auto held = keysDown[note].load(std::memory_order_relaxed);
    bool strike = false;
    if (status == 0x90 && e.b > 0) {
        keysDown[note].store(static_cast<uint16_t>(held | bit), std::memory_order_relaxed);
        lastNote = e.a;
        lastVelocity = e.b;
        strike = true;
    } else if (status == 0x80 || status == 0x90) {
        keysDown[note].store(static_cast<uint16_t>(held & ~bit), std::memory_order_relaxed);
        strike = true;
    } else if (status == 0xb0) {
        if (e.a == 64) pedals = static_cast<uint16_t>(e.b >= 64 ? pedals | bit : pedals & ~bit);
        else if (e.a == 1) wheels[1] = e;
        else if (e.a == 121) { pedals = static_cast<uint16_t>(pedals & ~bit); wheels = {}; }
        else if (e.a == 120 || e.a >= 123)
            for (auto& k : keysDown) k.store(static_cast<uint16_t>(k.load(std::memory_order_relaxed) & ~bit), std::memory_order_relaxed);
    } else if (status == 0xe0) wheels[0] = e;
    else if (status == 0xd0) wheels[2] = e;

    if (!swapping) { play(e); return; }
    // The old sound is on its way out. Strike this one on the new sound instead.
    if (strike && lateCount < late.size()) late[lateCount++] = e;
}

void Plugin::space(bool down) noexcept {
    if (down == spaceDown) return;
    spaceDown = down;
    if (down) {
        spaceNote = lastNote;
        send({0x90, spaceNote, lastVelocity});
    } else send({0x80, spaceNote, 0});
}

// Teaching and using the MIDI map. True when Whittle has used the message itself.
bool Plugin::intercept(const dawn::Event& e) noexcept {
    const int status = e.kind & 0xf0, channel = e.kind & 15;
    const bool turn = status == 0xb0, strike = status == 0x90 && e.b > 0, lift = status == 0x80 || (status == 0x90 && e.b == 0);
    if (!turn && !strike && !lift) return false;
    const int at = channel << 8 | (turn ? 0 : noteBit) | (e.a & 127);

    if (const int want = arming.load(std::memory_order_acquire); want >= 0) {
        // Leave the pedal, bank select and the all-off messages to do their own jobs.
        const bool knob = turn && e.a != 0 && e.a != 32 && e.a != 64 && e.a < 120;
        if (want == paddleControl ? (strike || (knob && e.b >= 64)) : knob) {
            int expected = want;
            if (arming.compare_exchange_strong(expected, -1)) captured.store(want << 16 | at, std::memory_order_release);
            if (turn) lastButton[static_cast<size_t>(e.a & 127)] = static_cast<uint8_t>(e.b);
            return true;
        }
    }

    const int control = desk->controlFor[static_cast<size_t>(at)].load(std::memory_order_relaxed);
    if (control < 0) return false;
    if (control < paddleControl) {
        moves[static_cast<size_t>(control)].store(e.b, std::memory_order_release);
        return true;
    }
    if (!scene.pair) return false; // in Play the pad is an ordinary pad
    auto& last = lastButton[static_cast<size_t>(e.a & 127)];
    const bool pressed = turn ? (e.b >= 64 && last < 64) : strike;
    if (turn) last = static_cast<uint8_t>(e.b);
    if (pressed) {
        listen.store(!listen.load(std::memory_order_acquire), std::memory_order_release);
        touched();
    }
    return true;
}

void Plugin::render(float* left, float* right, int from, int to) noexcept {
    const float goalMix = scene.pair && listen.load(std::memory_order_acquire) ? 1.f : 0.f;
    for (int i = from; i < to; ++i) {
        if (swapping) {
            level = std::max(0.f, level - levelStep);
            if (level <= 0.f) swapScene();
        } else if (level < 1.f) level = std::min(1.f, level + levelStep);

        const auto x = a.process();
        auto y = x;
        traceA.push(traceAt, a.pre(), a.post(), .5f * (x.l + x.r));
        if (scene.pair) {
            const auto z = b.process();
            traceB.push(traceAt, b.pre(), b.post(), .5f * (z.l + z.r));
            if (!juce::exactlyEqual(mix, goalMix)) mix = mix < goalMix ? std::min(goalMix, mix + mixStep) : std::max(goalMix, mix - mixStep);
            // Two equal sounds leave this exactly as they came in.
            y = mix >= 1.f ? z : dawn::Frame {x.l + mix * (z.l - x.l), x.r + mix * (z.r - x.r)};
        }
        ++traceAt;
        if (level < 1.f) { y.l *= level; y.r *= level; }
        if (right != nullptr) { left[i] = y.l; right[i] = y.r; }
        else left[i] = .5f * (y.l + y.r);
    }
}

void Plugin::processBlock(Audio& audio, MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;
    const int n = audio.getNumSamples(), channels = audio.getNumChannels();
    if (!ready || channels == 0) { audio.clear(); midi.clear(); return; }

    bpm = 120;
    bool recording = false;
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition()) {
            if (const auto t = position->getBpm(); t && std::isfinite(*t) && *t > 0) bpm = juce::jlimit(10., 1000., *t);
            recording = position->getIsRecording();
        }

    displayTempo.store(static_cast<float>(std::min(bpm, 999.)), std::memory_order_relaxed);
    const bool learnAsked = learn.load(std::memory_order_acquire);
    const bool interrupted = isNonRealtime() || (recording && !standalone);
    if (learnAsked && interrupted) wantPlay.store(true, std::memory_order_release);
    pairing = learnAsked && !interrupted && !wantPlay.load(std::memory_order_acquire);

    if (panicking.exchange(false, std::memory_order_acq_rel)) {
        silence();
        swapping = true;
    }
    const bool recall = recallPending.exchange(false, std::memory_order_acq_rel) && !pairing;
    // Start an idle song at its saved values. A live preset change over a
    // sounding chord still gets the usual continuous parameter smoothing.
    if (recall && !a.busy()) swapping = true;
    if (interrupted && (scene.pair || recall)) {
        // A live audition may contain a latched note, a held pedal, or
        // several seconds of echoes. None of it belongs in the first
        // recorded sample. Only the incoming host MIDI starts this take.
        silence();
        dawn::Event queued;
        while (panelKeys.pop(queued)) {}
        level = 1.f;
        if (!swapScene()) { swapping = true; audio.clear(); midi.clear(); return; }
    }
    if (pairing != scene.pair || (pairing && sceneAsked.load(std::memory_order_acquire) != sceneServed.load(std::memory_order_relaxed)) || bypassed)
        swapping = true;
    if (swapping) {
        const bool idle = !a.busy() && !(scene.pair && b.busy());
        if (idle || isNonRealtime() || bypassed) swapScene();
    }
    bypassed = false;
    if (!swapping) refresh();

    dawn::Event e;
    while (panelKeys.pop(e)) {
        if (e.kind == spaceEvent) space(e.a != 0);
        else if (!intercept(e)) send(e);
    }

    auto* const left = audio.getWritePointer(0);
    auto* const right = channels > 1 ? audio.getWritePointer(1) : nullptr;
    int at = 0;
    for (const auto data : midi) { // raw bytes, so a long message never allocates here
        if (data.numBytes < 2 || data.numBytes > 3 || data.data[0] < 0x80 || data.data[0] >= 0xf0) continue;
        const int next = juce::jlimit(at, n, data.samplePosition);
        render(left, right, at, next);
        at = next;
        e = {data.data[0], data.data[1] & 127, data.numBytes == 3 ? data.data[2] & 127 : 0};
        if (!intercept(e)) send(e);
    }
    render(left, right, at, n);
    for (int c = 2; c < channels; ++c) audio.clear(c, 0, n);
    midi.clear();

    traceA.frequency.store(a.frequency(), std::memory_order_relaxed);
    traceA.cutoff.store(a.filterHz(), std::memory_order_relaxed);
    traceA.head.store(traceAt, std::memory_order_release);
    traceB.frequency.store(b.frequency(), std::memory_order_relaxed);
    traceB.cutoff.store(b.filterHz(), std::memory_order_relaxed);
    traceB.head.store(traceAt, std::memory_order_release);
    for (int c = 0; c < std::min(2, channels); ++c) meters[static_cast<size_t>(c)].push(audio.getMagnitude(c, 0, n));
    if (channels == 1) meters[1].push(audio.getMagnitude(0, 0, n));

    // Voices heard, not voices hidden: the count mustn't hint at the target either.
    sounding.store(a.voices(), std::memory_order_relaxed);
    bool held = pedals != 0 || spaceDown || swapping;
    for (const auto& k : keysDown) held = held || k.load(std::memory_order_relaxed) != 0;
    quiet.store(!held && !a.busy() && !(scene.pair && b.busy()), std::memory_order_release);
}

void Plugin::processBlockBypassed(Audio& audio, MidiBuffer& midi) {
    audio.clear();
    midi.clear();
    if (!bypassed) silence();
    bypassed = true; // notes sounding when it was switched off mustn't return with it
}
} // namespace whittle

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new whittle::Plugin(); }
