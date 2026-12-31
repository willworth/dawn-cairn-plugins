#pragma once

#include "Bank.h"
#include "Compare.h"
#include "Params.h"
#include "Whittle.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <memory>
#include <optional>

namespace whittle {

// ---------------------------------------------------------------------------
// GUIDE FOR THE PANEL
//
// There are two places a sound can live, and value()/set() always mean the one
// on screen:
//   Play   the song's patch. These are the host's parameters.
//   Learn  YOURS, a private exercise patch. The host never hears about it, and
//          the song's patch waits untouched until Learn ends.
//
// So don't use JUCE parameter attachments. For a dial:
//   onDragStart  plugin.begin(i);
//   onChange     plugin.set(i, toPlain(i, dial));
//   onDragEnd    plugin.end(i);
// and on your timer, when edition() has moved, redraw from value(i) and stage().
// begin() and set() return the paddle to YOURS by themselves. A click on a choice
// can call edit(i, value), which wraps all three.
//
// Everything here is for the message thread unless it says otherwise, and nothing
// here waits for the audio thread.
//
// BLIND LISTENING. While blind() is true draw no trace, meter, value of B, score
// or changed name, and give the accessible title "Target, listening". look() and
// meter() already return nothing then. target() and lesson().target are for the
// tutor and tests. For Reveal use shownTarget(), which answers only once
// revealed() is true. lesson().after gives the answer away: use afterword().
// ---------------------------------------------------------------------------

enum class Side { yours, target };

// One frame of the glass, ready to draw.
struct View {
    static constexpr int points = 512, bars = 120;
    static constexpr float lowest = 20.f, highest = 20000.f, floorDb = -90.f;
    bool live = false;                 // false: nothing is sounding, the rest is flat
    std::array<float, points> wave {}; // two cycles of the last key, held still by its fundamental
    std::array<float, bars> before {}, after {}; // dB entering and leaving the filter, low to high, log spaced
    float frequency = 0, cutoff = 0;   // Hz. cutoff includes everything moving it
    static float barFrequency(int bar) noexcept {
        return lowest * std::pow(highest / lowest, (static_cast<float>(bar) + .5f) / static_cast<float>(bars));
    }
};

// Controls a MIDI knob, fader or pad can be taught, besides the 88 dials.
inline constexpr int paddleControl = static_cast<int>(paramCount);

class Plugin final : public juce::AudioProcessor, private juce::Timer, private juce::ComponentListener {
public:
    Plugin();
    ~Plugin() override;

    // --- The sound on screen -------------------------------------------------
    float value(size_t i) const noexcept;  // what the dial shows, including parked values under a plate
    void begin(size_t i);                  // start of a drag
    void set(size_t i, float plain);       // snaps. Ignored if the plate is on
    void end(size_t i);
    void edit(size_t i, float plain) { begin(i); set(i, plain); end(i); }
    uint32_t edition() const noexcept { return changes.load(std::memory_order_acquire); } // moves on any change worth a redraw

    // 1..8. In Play, the plates on the song. In Learn, choosing 1..7 opens that
    // stage's next unsolved lesson. 8 lifts every plate from the current exercise.
    int stage() const noexcept;
    void setStage(int);

    // --- Play ------------------------------------------------------------------
    juce::String soundName() const;
    int soundIndex() const noexcept { return sound.load(); } // in sounds(), or -1 for your own
    void loadSound(int index);                                // Play only
    juce::File presetFolder() const;                          // made when first saved to
    static constexpr const char* presetExtension = ".whittlepreset";
    juce::Result savePreset(const juce::File&);               // in Learn, saves YOURS
    juce::Result openPreset(const juce::File&);               // in Learn, returns to Play first
    bool canGoBack() const noexcept { return hasPrevious; }   // one step: after Keep Yours or loading a sound
    void goBack();

    // --- Learn -----------------------------------------------------------------
    bool learning() const noexcept { return learn.load(std::memory_order_acquire); }
    void setLearning(bool);           // on resumes the last exercise. Off returns the song exactly
    void openLesson(int index);       // 0..39, from its starting sound. Enters Learn if needed
    void nextLesson();
    void previousLesson();
    void startAgain();                // YOURS back to the lesson's starting sound
    int lessonIndex() const noexcept { return current; }
    const Lesson& lesson() const;     // the current one. Use the calls below for text
    juce::String lessonTitle() const; // "A sealed sound" while the tutor's target is in
    juce::String lessonPrompt() const;
    juce::String afterword() const;   // empty until solved or revealed
    bool tutored() const noexcept { return mystery; }
    void keepYours();                 // the only way out of Learn that changes the song. Ends in Play

    bool listening() const noexcept { return listen.load(std::memory_order_acquire); } // the paddle is on TARGET
    void setListening(bool target);   // an 8 ms crossfade, never a new strike. Ignored in Play
    bool blind() const noexcept { return listening() && !peek && !showing; }

    void setPeeking(bool);            // both traces on the glass until switched off or the lesson changes
    bool peeking() const noexcept { return peek; }
    void reveal();                    // stays revealed until the lesson changes, and counts as revealed
    bool revealed() const noexcept { return showing; }
    std::optional<float> shownTarget(size_t i) const; // ghost pointer. Empty unless revealed and the control matters

    void check();                     // starts the comparison on a worker
    bool checking() const noexcept;
    // The last result for the sound as it stands. Emptied by the next edit.
    // `match` is the ear's verdict. recipeMatch() is the stricter, optional one.
    std::optional<Score> result() const;
    bool recipeMatch() const;
    bool solved(int lessonIndex) const;
    bool wasRevealed(int lessonIndex) const;
    int solvedCount() const;
    void clearProgress();             // ask first

    // --- For the tutor ----------------------------------------------------------
    Patch yours() const;              // effective A
    Patch target() const;             // effective B. Neutral defaults in Play
    bool canLoadTarget() const;       // Learn, on YOURS, no keys, pedal or tails, and nothing loading
    void replaceTarget(const Patch&); // does nothing unless canLoadTarget(). YOURS and the song are untouched

    // --- The glass -----------------------------------------------------------------
    // Fills a frame from the latest audio. Call at 30 Hz. Returns false and leaves a
    // blank frame when that side may not be seen: TARGET without Peek or Reveal, and
    // either side while blind().
    bool look(Side, View&) const;
    float meter(int channel) noexcept; // peak since last asked, linear. 0 while blind()
    int voices() const noexcept { return sounding.load(std::memory_order_relaxed); }
    bool keyDown(int note) const noexcept; // for lighting an on-screen key
    // One line for the status strip when Whittle did something by itself, such as
    // "Back to your song while the host records". noticeCount() moves with each.
    juce::String notice() const { return message; }
    int noticeCount() const noexcept { return messages; }

    // --- Playing from the panel -------------------------------------------------------
    // Standalone Space: down on key press, up on release or loss of focus. Plays the
    // last key, or middle C at first.
    void hold(bool down);
    void key(int note, float velocity, bool down); // an on-screen key
    void panic();
    bool isStandalone() const noexcept { return standalone; } // only the app may take the keyboard
    // Display state stays out of the song and its automation. An instance
    // remembers its editor size between opens, independently of other tracks.
    int lastEditorWidth() const noexcept { return editorWidth; }
    void rememberEditorWidth(int width) noexcept { editorWidth = width; }
    float tempo() const noexcept { return displayTempo.load(std::memory_order_relaxed); }

    // --- MIDI learn -----------------------------------------------------------------------
    // control is a Param or paddleControl. A dial takes a knob or fader, with pickup:
    // nothing moves until the knob passes the dial's position. The paddle takes a pad
    // (note or button). The mapping belongs to this Mac, not the song.
    void midiLearn(int control);
    void cancelMidiLearn();
    int midiLearning() const noexcept { return arming.load(); } // -1 when not waiting
    juce::String midiSource(int control) const; // "CC 74, channel 1", or empty
    void midiForget(int control);

    // Runs from a timer. Tests without a message loop can call it themselves.
    void service();

    // --- juce::AudioProcessor -----------------------------------------------------------------
    using juce::AudioProcessor::processBlock;
    const juce::String getName() const override { return "Whittle"; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;
    // One program on purpose. Some hosts reselect a program after restoring a
    // session, which would replace the song's sound. The bank lives in the panel.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Whittle"; }
    void changeProgramName(int, const juce::String&) override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void prepareToPlay(double rate, int maximumBlock) override;
    void releaseResources() override;
    void reset() override;
    void setNonRealtime(bool) noexcept override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void getStateInformation(juce::MemoryBlock&) override; // the song only. Never the lesson, the target or the paddle
    void setStateInformation(const void*, int) override;

private:
    class HostControl;
    struct Desk;
    struct CheckJob;

    // A whole patch handed to the audio thread. A reader that catches a write half
    // done keeps what it had and tries again on the next block.
    class SharedPatch {
    public:
        void write(const Patch&) noexcept;
        void write(size_t i, float) noexcept;
        bool read(Patch&) const noexcept; // any thread, never waits
        Patch get() const noexcept;       // message thread
        float at(size_t i) const noexcept { return values[i].load(std::memory_order_relaxed); }
    private:
        std::array<std::atomic<float>, paramCount> values {};
        std::atomic<uint32_t> turn {0}; // odd while a whole patch is being written
    };

    // The last moment of audio, before and after the filter and at the output.
    struct Trace {
        static constexpr size_t size = 1u << 15;
        std::array<std::atomic<float>, size> before {}, after {}, out {};
        std::atomic<uint32_t> head {0};
        std::atomic<float> frequency {0}, cutoff {0}, rate {0};
        void push(size_t at, float pre, float post, float heard) noexcept;
        void clear() noexcept;
    };

    // What the audio thread is playing, as opposed to what it has been asked for.
    struct Scene { bool pair = false; int stage = stageCount; };

    void timerCallback() override { service(); }
    void componentBeingDeleted(juce::Component&) override;
    void touched() noexcept { changes.fetch_add(1, std::memory_order_acq_rel); }
    void invalidate();                    // the last check no longer describes what's here
    void restage() noexcept;              // ask the audio thread to swap scenes cleanly
    void enter(int lesson, const Patch& yours);
    void leave();                         // back to the song
    void forgetHelp();
    Patch song() const;
    void writeSong(const Patch&, bool gestures);
    void remember();
    void say(const juce::String&);
    void markSongDirty();
    void saveDesk();
    void mapped(int control, int value);  // one MIDI move, on the message thread
    std::unique_ptr<juce::XmlElement> toXml(const Patch&, int stage, const juce::String& name) const;
    static std::optional<Patch> fromXml(const juce::XmlElement&, int& stage, juce::String& name);

    // Audio thread
    void refresh() noexcept;
    bool swapScene() noexcept;
    void silence() noexcept;
    void send(const dawn::Event&) noexcept;
    void play(const dawn::Event&) noexcept;
    void space(bool down) noexcept;
    bool intercept(const dawn::Event&) noexcept;
    void render(float* left, float* right, int from, int to) noexcept;

    const bool standalone;
    std::array<HostControl*, paramCount> controls {};
    juce::SharedResourcePointer<Desk> desk;

    // Message side
    juce::CriticalSection nameLock;       // hosts may save from another thread
    juce::String name;
    std::atomic<int> sound {0}, songStage {stageCount};
    int current = 0;
    int learnStage = 1;
    Patch start {};
    std::atomic<int> publicStage {stageCount};
    bool mystery = false, peek = false, showing = false, won = false, hasPrevious = false, tried = false;
    Patch previous {};
    int previousStage = stageCount, previousSound = 0;
    juce::String previousName;
    std::shared_ptr<CheckJob> job;
    std::optional<Score> score;
    juce::Component::SafePointer<juce::Component> editor;
    int editorWidth = 0;
    std::atomic<float> displayTempo {120.f};
    std::atomic<uint32_t> changes {1};
    struct Pickup { float last = -1, wrote = -1; bool caught = false, held = false; int idle = 0; };
    std::array<Pickup, paramCount> pickups {};
    std::array<uint8_t, paramCount> grips {};
    juce::String message;
    int messages = 0, slowTick = 0;
    uint32_t savedEdition = 0;

    // Crossing between threads
    std::atomic<bool> learn {false}, listen {false}, loading {false}, wantPlay {false}, running {false};
    std::atomic<bool> recallPending {false};
    std::atomic<uint32_t> sceneAsked {0}, sceneServed {0};
    std::atomic<int> arming {-1}, captured {-1}, sounding {0};
    std::atomic<bool> quiet {true};
    std::array<std::atomic<int>, paramCount> moves {}; // latest MIDI value for a mapped dial, or -1
    dawn::Queue<dawn::Event, 256> panelKeys;
    std::atomic<bool> panicking {false};
    std::array<std::atomic<uint16_t>, 128> keysDown {}; // one bit per MIDI channel
    std::array<dawn::Meter, 2> meters;
    SharedPatch exercise, goal;
    Trace traceA, traceB;

    // Audio thread only
    Engine a, b;
    Scene scene;
    Patch rawA {}, rawB {}, soundA {}, soundB {}; // as stored, then as heard at this stage
    double rate = 48000, bpm = 120;
    bool ready = false, spaceDown = false, bypassed = false, swapping = false, pairing = false;
    float mix = 0, mixStep = 0, level = 1, levelStep = 0;
    uint16_t pedals = 0;
    int spaceNote = 60, lastNote = 60, lastVelocity = 96;
    std::array<uint8_t, 128> lastButton {};
    std::array<dawn::Event, 3> wheels {};      // bend, mod wheel, pressure, to put back after a reset
    std::array<dawn::Event, 32> late {};       // keys struck during a swap
    size_t lateCount = 0;
    uint32_t traceAt = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Plugin)
};

// Panel.cpp
juce::AudioProcessorEditor* makeEditor(Plugin&);
} // namespace whittle
