// SPOILERS BELOW. This file is the answers. If you're here to learn, close it.

#include "Bank.h"
#include <initializer_list>
#include <utility>

namespace whittle {
namespace {
using Changes = std::initializer_list<std::pair<Param, float>>;

Patch with(Patch p, Changes changes, int stage) {
    for (const auto& [i, v] : changes) p[i] = v;
    return effective(p, stage);
}
Patch block(Changes changes, int stage) { return with(defaults(), changes, stage); }

// A learned MIDI knob can only stop in 128 places. Where the gap between two of
// them is wide enough to hear, the target sits on the nearest one, so a knob can
// land on it exactly. Same sum as Plugin::mapped; effective() does the snapping.
std::pair<Param, float> onKnob(Param i, float v) {
    return {i, toPlain(i, std::round(toDial(i, v) * 127.f) / 127.f)};
}

// The target is written as changes to the starting sound, so the list of
// differences IS the lesson.
Lesson make(int stage, const char* title, const char* prompt, Changes start, Changes target, const char* after) {
    const auto first = block(start, stage);
    return {stage, title, prompt, first, with(first, target, stage), after};
}
Sound play(const char* name, const char* hint, const char* group, int stage, Changes changes) {
    return {name, hint, group, stage, block(changes, stage)};
}
} // namespace

const std::array<Lesson, 40>& lessons() {
    static const std::array<Lesson, 40> all {{
        // ------------------------------------------------------------------
        // 1  Source: a darker wave, or a darker filter?
        // ------------------------------------------------------------------
        make(1, "Blue Door",
             "Hold a low A and flip. Both began as the same block. Turn the big dial until you can't tell which side you're on.",
             {{wave1, saw}, {cutoff, 20000}},
             {{cutoff, 720}},
             "Only the blade moved. A saw has every harmonic, and lowering the cutoff takes them away from the top down. "
             "Most warm basses and pads begin with this one move."),
        make(1, "Empty Bottle",
             "The cutoff already agrees, so leave it alone. One side is full and the other hollow. Which wave does that? Stay low on the keyboard.",
             {{wave1, saw}, {cutoff, 1500}},
             {{wave1, pulse}},
             "A square. Every even-numbered harmonic is missing, and the first one gone is the octave. That gap is the hollowness."),
        make(1, "Paper Boat",
             "The target is softer. Is that a darker wave or a darker filter? Try each in turn, then play high and low to be sure.",
             {{wave1, saw}, {cutoff, 20000}},
             {{wave1, triangle}},
             "A triangle with the filter wide open. It starts out soft, so it stays the same all the way up the keyboard. "
             "A filtered saw gets duller as you climb."),
        make(1, "Far Shore",
             "Two things differ this time. Find the wave first, while it's bright enough to judge. Then bring the blade down.",
             {{wave1, triangle}, {cutoff, 20000}},
             {{wave1, saw}, {cutoff, 430}},
             "A saw, cut low. The octave is still in there. No amount of filtering will put it into a triangle or a square."),
        make(1, "Tall Stairs",
             "On a low note these nearly agree. Climb an octave at a time and listen to what happens to the target.",
             {{wave1, sine}, {cutoff, 20000}},
             {{wave1, saw}, {cutoff, 175}},
             "A saw cut almost down to its fundamental. Low down it passes for a sine. The cutoff stays put as you climb, so the high notes sink beneath it."),

        // ------------------------------------------------------------------
        // 2  Brightness: where it rests, how far it opens, how fast it closes
        // ------------------------------------------------------------------
        make(2, "Tin Cup",
             "Same wave, same cutoff. One has a small voice inside it. Play a slow scale. Does that voice climb with you, or stay where it is?",
             {{cutoff, 800}},
             {{resonance, .66f}},
             "Resonance. It rings the harmonics beside the cutoff, so the voice stays put while your notes move underneath. A wah pedal does the same and moves the cutoff too."),
        make(2, "Loose Shutter",
             "Hold each note for two full seconds. Both start equally bright and end in the same place. Which gets there first?",
             {{cutoff, 330}, {envAmount, 3.f}, {filterD, 2400}},
             {{filterD, 620}},
             "Filter decay, and nothing else. Short, it's a pluck. Long, it's a sigh. You matched the journey, not the start or the end."),
        make(2, "Low Gate",
             "Strike, hold for a second and flip. They rest in the same place. Now strike again on each side and listen only to the first instant.",
             {{cutoff, 300}, {envAmount, 1.f}, {filterD, 900}},
             {{envAmount, 3.6f}},
             "Envelope amount: how far each key throws the filter open. It's measured in octaves, so each one doubles how far up the strike reaches."),
        make(2, "Slow Tide",
             "Work out where the sound rests, then how it gets there. Is the start of this one its brightest moment?",
             {{cutoff, 260}, {envAmount, 3.f}, {filterA, 1}, {filterD, 1600}, {filterS, 0}},
             {{filterA, 850}, {filterS, .45f}},
             "A slow filter attack with a sustain to land on. The note is there at once and the light comes up afterwards. That's a brass swell."),
        make(2, "Back to Front",
             "Compare the first half second with the one after it. Something you're used to hearing is the wrong way round.",
             {{cutoff, 1800}, {envAmount, 0.f}, {filterD, 400}},
             {{envAmount, -3.2f}, {filterD, 1300}},
             "The envelope is upside down. Each strike pushes the filter shut and it opens again as the envelope falls away. Try it on slow chords."),
        make(2, "Rubber Heel",
             "Everything so far in one bass note. Take it in order: the wave, where it rests, how far it opens, how fast it shuts, then the voice inside it.",
             {{wave1, saw}, {cutoff, 700}, {envAmount, 1.f}, {filterD, 1000}},
             {{wave1, pulse}, {cutoff, 210}, {resonance, .55f}, {envAmount, 3.3f}, {filterD, 480}, {filterS, .1f}},
             "A square, cut low, with a quick bright bite and some ring. This is the shape of a great many bass lines, and you built it by ear in the order an engineer would."),

        // ------------------------------------------------------------------
        // 3  Shape: volume apart from brightness, then the width of a pulse
        // ------------------------------------------------------------------
        make(3, "Candle Wick",
             "Hold a note, and keep holding. One side stays with you.",
             {{cutoff, 1600}, {ampD, 1400}, {ampS, 1}, {ampR, 200}},
             {{ampS, 0}},
             "Amp sustain at nothing. The note dies while your finger is still down, as a guitar or piano string does. The brightness never changed, only the level."),
        make(3, "Side Chapel",
             "Play short notes and lift your finger cleanly. The difference is in what comes next.",
             {{cutoff, 1500}, {ampR, 120}},
             {{ampR, 2200}},
             "Release. The sound outlives your finger. Long releases give single notes room and turn quick chords to mud, so it's worth setting by the tempo."),
        make(3, "Pinched Reed",
             "The cutoff and the level agree. One of these has been squeezed. Try it low down, where there's more to hear.",
             {{wave1, pulse}, {width1, .5f}, {cutoff, 3600}},
             {{width1, .15f}},
             "Pulse width. Away from the middle the even harmonics come back and the low end thins, so a clarinet becomes something nearer an oboe. The same distance either side of 50% sounds the same."),
        make(3, "Two Doors",
             "Both arrive slowly, but not in the same way. Does the target get louder, or does it get brighter? Close your eyes for this one.",
             {{cutoff, 280}, {envAmount, 3.f}, {filterA, 900}, {filterS, 1}, {ampA, 3}},
             {{cutoff, 2240}, {envAmount, 0}, {ampA, 900}},
             "Yours was opening a filter. The target was opening the volume, fully bright all along. Slow filter: something being uncovered. Slow amp: something approaching."),
        make(3, "Small Hours",
             "A keyboard sound. Hold a chord and let it die. Match how it fades, then how it darkens. Do the two take the same time?",
             {{wave1, pulse}, {cutoff, 1500}, {ampR, 200}},
             {{width1, .3f}, {cutoff, 520}, {envAmount, 2.4f}, {filterD, 1100}, {ampD, 4200}, {ampS, 0}, {ampR, 420}},
             "The brightness goes first and the note rings on after it. Struck strings and tines behave like this, and it's why the patch feels like something you hit."),
        make(3, "Smoke Signal",
             "Play slow single notes. Settle the wave first, then how the note arrives, then what it leaves behind.",
             {{wave1, saw}, {cutoff, 1200}, {filterD, 1800}},
             {{wave1, pulse}, {width1, .22f}, {cutoff, 480}, {resonance, .3f}, {envAmount, 2.2f}, {filterA, 520},
              {filterS, .55f}, {ampA, 260}, {ampR, 900}},
             "Both envelopes are slow, and the filter arrives after the volume. That small lag is what makes it sound blown instead of faded in."),

        // ------------------------------------------------------------------
        // 4  Layers: beating, an interval, weight and air
        // ------------------------------------------------------------------
        make(4, "Twin Lamps",
             "Hold one low note and count. How often does it throb? Now go up an octave and count again.",
             {{cutoff, 2600}, {level1, .8f}, {level2, .8f}, {fine2, 0}},
             {onKnob(fine2, 8)},
             "Two saws a few cents apart. They drift in and out of step, and the beating doubles in speed with each octave you climb. It's a twelve-string's shimmer."),
        make(4, "Barn Rafters",
             "One key, but is it one note? Sing whatever you hear above it.",
             {{cutoff, 2000}, {level1, .8f}, {level2, .7f}, {fine2, 2}},
             {{coarse2, 7}},
             "Osc 2 is a fifth up. Every key plays a power chord. Try thirds with it and you'll hear why old records kept these to single lines."),
        make(4, "Heavy Boots",
             "Use headphones or your biggest speakers. Something is standing underneath the note.",
             {{cutoff, 900}, {level1, .8f}, {level2, 0}},
             {{subLevel, .85f}},
             "The sub: a square an octave below, following every key. The tune stays where it was and the floor drops."),
        make(4, "Breath on Glass",
             "Not everything in this one has a pitch. Listen to the space between the harmonics.",
             {{wave1, triangle}, {cutoff, 5200}, {ampA, 90}, {ampR, 380}},
             {{noiseLevel, .36f}, {cutoff, 2100}},
             "Noise under a triangle, with the filter lowered to soften the hiss. A little air is often what makes a plain wave sound played."),
        make(4, "Market Organ",
             "Three parts are sounding. Find the lowest, then the highest, then decide how loud each one is.",
             {{wave1, saw}, {cutoff, 3000}},
             {{wave1, triangle}, {wave2, pulse}, {coarse2, 12}, {level1, 1}, {level2, .4f}, {subLevel, .5f}, {cutoff, 1900}},
             "A sub, a triangle and a square an octave up, like three drawbars. The balance does the work here, and the filter hardly matters."),
        make(4, "Winter Coat",
             "A section playing, not one player. Get the layers right while the note is held, then shape the way it arrives.",
             {{cutoff, 1500}, {level1, .8f}, {filterD, 1400}, {filterS, .4f}, {ampR, 300}},
             {{level2, .75f}, {fine2, -9}, {subLevel, .3f}, {cutoff, 560}, {envAmount, 2.4f}, {filterA, 180},
              {ampA, 80}, {ampR, 700}},
             "Two detuned saws for the size, a sub for weight, and a filter that leans in just behind the note."),

        // ------------------------------------------------------------------
        // 5  Motion: which thing is moving, and how fast?
        // ------------------------------------------------------------------
        make(5, "Long Finger",
             "Hold a long note, as a string player would. What's the target doing that a player does without thinking?",
             {{cutoff, 1700}, {ampA, 40}, {ampR, 260}},
             {{lfo1Pitch, .34f}},
             "Vibrato. LFO 1 is moving the pitch by about a third of a semitone. Any wider and it turns into a siren."),
        make(5, "Slow Blind",
             "Both of these breathe at the same speed. Is the target getting darker each time, or only quieter?",
             {{cutoff, 1100}, {lfo2Rate, 3.2f}, {lfo2Cut, 1.6f}},
             {{lfo2Cut, 0}, {lfo2Amp, .75f}},
             "Tremolo. The harmonics kept their balance and only the level moved. Yours was moving the filter, which changes the vowel as well."),
        make(5, "Wet Street",
             "The pitch is steady and so is the cutoff. Hold a low note for a few seconds. What's turning over inside it?",
             {{wave1, pulse}, {cutoff, 3000}, {ampA, 60}, {ampR, 400}},
             {{lfo1Width, .34f}, {lfo1Rate, .7f}},
             "Pulse-width modulation. One oscillator does a fair impression of two, because the harmonics keep swelling and vanishing. It's where the old string machines got their glow."),
        make(5, "Heavy Hand",
             "Play the same note softly, then firmly, on each side. This one listens to how you play.",
             {{cutoff, 2800}, {envAmount, 0}, {ampD, 1800}, {ampS, .3f}, {ampR, 260}},
             {{velCut, 2.6f}, {velAmp, .85f}},
             "Velocity opens the filter as well as raising the level. A soft key is darker as well as quieter, which is what real instruments do."),
        make(5, "Night Bus",
             "Find the pulse first and tap it. Then decide whether each beat opens or shuts.",
             {{wave1, saw}, {cutoff, 900}, {resonance, .3f}, {lfo2Rate, 1.f}, {lfo2Cut, .8f}},
             {{lfo2Wave, lfoSaw}, {lfo2Rate, 2.6f}, {lfo2Cut, -2.f}},
             "A saw-shaped LFO turned upside down. Each beat jumps open and falls shut, so one held chord plays its own rhythm. Turn the amount the other way and it sucks instead of strikes."),
        make(5, "Lantern Strings",
             "Two slow movements at different speeds. Match the held sound first, then hunt for one movement at a time.",
             {{wave1, pulse}, {cutoff, 1900}, {level1, .8f}, {ampA, 200}, {ampR, 700}},
             {{width1, .38f}, {lfo1Width, .22f}, onKnob(lfo1Rate, .85f), {level2, .6f}, onKnob(fine2, 7), {cutoff, 1150},
              {lfo2Cut, .75f}, {lfo2Rate, .2f}, {ampA, 420}, {ampR, 1300}},
             "The pulse width turns over about once a second while the filter drifts beneath it. Because the two never line up, the sound doesn't repeat itself."),

        // ------------------------------------------------------------------
        // 6  Touch: beating against width, a slide against a strike, then grit
        // ------------------------------------------------------------------
        make(6, "Choir Loft",
             "The same tune, but how many are singing it? Hold a note, then try it in headphones.",
             {{cutoff, 2600}, {ampA, 30}, {ampR, 420}, {unison, 1}},
             {{unison, 4}},
             "Four copies of the oscillator, tuned slightly apart and set from left to right. The beating is too uneven to count, which is what separates a crowd from a pair."),
        make(6, "Two Windows",
             "Headphones for this one. The players are the same in number. Are they further apart in pitch, or further apart in the room?",
             {{cutoff, 2400}, {unison, 4}, {detune, 30}, {spread, .1f}, {ampR, 350}},
             {{detune, 11}, {spread, 1}},
             "Less detune and more spread. Detune is how sour, spread is how wide. They're easy to confuse until you've moved one without the other."),
        make(6, "Ice Road",
             "Hold one key and add another before you let go. Listen to how you travel, and to whether the second note is struck.",
             {{cutoff, 330}, {envAmount, 3.6f}, {filterD, 520}, {filterS, 0}, {mode, mono}, {glide, 0}, {ampD, 1500}, {ampS, .45f}, {ampR, 200}},
             {{mode, legato}, {glide, 260}},
             "Legato with glide. The pitch slides and the envelopes carry on, so overlapped notes are one gesture. Lift between keys and each is struck afresh."),
        make(6, "Burnt Toast",
             "Play it low. The note hasn't changed, but something has got under its skin. Compare the body of the sound as well as the top.",
             {{cutoff, 1100}, {envAmount, 1.5f}, {filterD, 1000}, {filterS, .3f}},
             {{drive, 17}, {cutoff, 520}},
             "Drive into a lower cutoff. The drive makes new harmonics and flattens the peaks, and the filter then takes the fizz off. Pushing one while easing the other is most of the art."),
        make(6, "Harbour Lead",
             "A line to play, not a chord. Overlap your notes. Match one held note first, then the way it moves between them.",
             {{level1, .8f}, {cutoff, 2200}, {filterD, 1200}, {filterS, .4f}, {spread, .5f}, {mode, mono}, {ampR, 200}},
             {{level2, .6f}, {coarse2, -12}, {cutoff, 900}, {resonance, .35f}, {envAmount, 1.7f}, {unison, 3}, {detune, 17},
              {mode, legato}, {glide, 110}, {drive, 8}},
             "Three detuned copies, an octave below for body, a short slide and a little dirt. The glide does more for the phrasing than any of the tone controls."),

        // ------------------------------------------------------------------
        // 7  Routes and space: what moves it, what it moves, what stays behind
        // ------------------------------------------------------------------
        make(7, "Wide River",
             "Hold a chord. One is standing still. Listen at the edges, not in the middle.",
             {{cutoff, 1900}, {level1, .8f}, {level2, .6f}, {fine2, 4}, {ampA, 60}, {ampR, 500}},
             {{chorusMix, .8f}},
             "Chorus. Two short echoes drift against the dry sound, a different one on each side. It widens everything at once, where unison widens each note."),
        make(7, "Courtyard",
             "Play one short note and take your hands away. Count what comes back, and tap the gap between.",
             {{cutoff, 1500}, {envAmount, 1.5f}, {filterD, 350}, {ampD, 500}, {ampS, 0}, {ampR, 250}},
             {{delayMix, .45f}, onKnob(delayTime, 430), {delayFeedback, .5f}},
             "A delay with a few repeats. The note itself is as short as it ever was. Most of the size here lives in the gaps you leave."),
        make(7, "Spinning Coin",
             "Headphones again. Something keeps coming and going at the same speed on both sides. Where does it go?",
             {{cutoff, 1500}, {lfo2Rate, 1.6f}, {lfo2Amp, .7f}, {ampR, 400}},
             {{lfo2Amp, 0}, {src1, fromLfo2}, {dst1, toPan}, {amt1, .8f}},
             "It never got quieter. It moved from side to side. The first route takes LFO 2 to pan, so the same movement does a new job."),
        make(7, "Dropped Spoon",
             "Listen to the strike and nothing after it. Something falls into place in the first moment.",
             {{wave2, triangle}, {coarse2, 12}, {level1, .7f}, {level2, .7f}, {cutoff, 2600}, {filterD, 420}, {ampD, 1200}, {ampS, 0}, {ampR, 400}},
             {{src1, fromFilterEnv}, {dst1, toPitch2}, {amt1, .5f}},
             "The filter envelope is bending Osc 2's pitch, a whole octave sharp at the strike and home again within a moment. Drums and dulcimers both do this."),
        make(7, "Thumbprint",
             "Hold a chord and push the mod wheel up slowly on each side. What does your thumb bring in?",
             {{cutoff, 1100}, {level1, .8f}, {level2, .6f}, {fine2, 5}, {ampA, 40}, {ampR, 500}, {src1, fromWheel}, {dst1, toCutoff}, {amt1, 0}},
             {{amt1, .45f}},
             "The mod wheel opens the filter, by a little over two octaves at the top. Now the brightness is something you perform instead of something you set."),
        make(7, "Last Ferry",
             "Take your time over this one. The held sound first, then what drifts, then what follows you up the keyboard, then what's left when you let go.",
             {{level1, .8f}, {subLevel, .25f}, {cutoff, 1400}, {filterA, 700}, {filterD, 2400}, {filterS, .5f}, {unison, 2}, {spread, .8f},
              {ampA, 420}, {ampR, 700}},
             {{wave2, triangle}, {coarse2, 12}, {level2, .5f}, {cutoff, 560}, {envAmount, 1.6f}, {ampR, 1700},
              {src1, fromKey}, {dst1, toCutoff}, {amt1, .5f}, {src2, fromLfo2}, {dst2, toLevel2}, {amt2, .5f}, {lfo2Rate, .35f},
              {chorusMix, .5f}, {delayMix, .34f}, onKnob(delayTime, 560), {delayFeedback, .6f}},
             "The high triangle fades in and out on a route of its own, the filter opens as you play higher, and the echoes fill the space behind. "
             "That was a whole record's worth of decisions, made by listening."),
    }};
    return all;
}

int firstLesson(int stage) {
    int i = 0;
    for (const auto& l : lessons()) {
        if (l.stage >= stage) break;
        ++i;
    }
    return i;
}
int lessonCount(int stage) {
    int n = 0;
    for (const auto& l : lessons()) n += l.stage == stage;
    return n;
}

std::span<const Sound> sounds() {
    static const std::array all {
        play("Fresh Block", "A raw saw with the filter wide open. Start cutting.", "Start", 1, {}),
        play("Half Carved", "Two saws, a touch of envelope. A good place to begin your own.", "Start", 4,
             {{level1, .8f}, {level2, .6f}, {fine2, 6}, {cutoff, 1300}, {resonance, .15f}, {envAmount, 1.5f}, {filterD, 1100}, {filterS, .35f},
              {ampA, 6}, {ampR, 280}}),

        play("Cellar Door", "Round and low. Stays out of the way of a voice.", "Bass", 5,
             {{wave1, triangle}, {level1, 1}, {subLevel, .55f}, {wave2, saw}, {level2, .3f}, {cutoff, 420}, {envAmount, 1.4f}, {filterD, 500},
              {filterS, .2f}, {ampD, 1600}, {ampS, .7f}, {ampR, 140}, {velCut, 1.2f}, {velAmp, .4f}}),
        play("Boot Leather", "Growls when you dig in. Overlap for the slide.", "Bass", 6,
             {{level1, .9f}, {wave2, pulse}, {width2, .35f}, {coarse2, -12}, {level2, .6f}, {fine2, 4}, {cutoff, 260}, {resonance, .35f},
              {envAmount, 2.6f}, {filterD, 520}, {filterS, .2f}, {mode, legato}, {glide, 70}, {drive, 11}, {velCut, 1.5f}, {velAmp, .3f}, {ampR, 110}}),
        play("Wire Fence", "A squelching line. Ride the mod wheel to open it up.", "Bass", 7,
             {{subLevel, .35f}, {cutoff, 230}, {resonance, .82f}, {envAmount, 2.8f}, {filterD, 380}, {filterS, 0}, {drive, 7}, {mode, legato}, {glide, 60},
              {ampD, 900}, {ampS, .5f}, {ampR, 90}, {velCut, 1.4f}, {src1, fromWheel}, {dst1, toCutoff}, {amt1, .5f}}),
        play("Pump House", "A slow, wide drone for the bottom octave.", "Bass", 8,
             {{level1, .7f}, {level2, .7f}, {fine2, 7}, {subLevel, .6f}, {subWave, 1}, {cutoff, 340}, {unison, 2}, {detune, 9}, {spread, .7f},
              {lfo2Rate, .12f}, {lfo2Cut, .9f}, {drive, 6}, {ampA, 180}, {ampR, 900}, {filterModel, svf}, {slope, 1}, {resonance, .2f}}),

        play("Small Upright", "Felt over the strings. Chords from middle C up.", "Keys", 8,
             {{wave1, triangle}, {level1, 1}, {wave2, pulse}, {width2, .3f}, {level2, .22f}, {cutoff, 900}, {keyTrack, .6f}, {envAmount, 1.6f},
              {filterD, 900}, {ampA, 2}, {ampD, 5200}, {ampS, 0}, {ampR, 260}, {velCut, 2.2f}, {velAmp, .75f}}),
        play("Tines at Dusk", "An electric piano with the lamp on low.", "Keys", 8,
             {{wave1, sine}, {level1, 1}, {wave2, sine}, {coarse2, 24}, {level2, .16f}, {ringLevel, .18f}, {cutoff, 2600}, {keyTrack, .4f},
              {ampD, 6000}, {ampS, 0}, {ampR, 380}, {velCut, 2.4f}, {velAmp, .7f}, {chorusMix, .5f}, {chorusRate, .6f},
              {src1, fromFilterEnv}, {dst1, toLevel2}, {amt1, .3f}, {filterD, 500}}),
        play("Chapel Hire", "Three drawbars and a leaky bellows.", "Keys", 7,
             {{wave1, triangle}, {level1, 1}, {wave2, sine}, {coarse2, 19}, {level2, .3f}, {subLevel, .35f}, {noiseLevel, .02f}, {cutoff, 3200},
              {ampA, 14}, {ampR, 130}, {chorusMix, .65f}, {chorusRate, 1.1f}, {chorusDepth, .3f}}),
        play("Clavinet Stairs", "Thin, quick and percussive. Play it like a drum.", "Keys", 8,
             {{wave1, pulse}, {width1, .12f}, {level1, 1}, {wave2, pulse}, {width2, .3f}, {coarse2, 12}, {level2, .25f}, {cutoff, 1500},
              {resonance, .35f}, {envAmount, 1.9f}, {filterD, 260}, {filterS, .25f}, {keyTrack, .5f}, {ampD, 1500}, {ampS, 0}, {ampR, 70},
              {velCut, 1.8f}, {velAmp, .6f}, {drive, 4}}),
        play("Brass Hinge", "Leans in just after the note. Velocity brings the edge.", "Keys", 5,
             {{level1, .8f}, {level2, .75f}, {fine2, -7}, {cutoff, 420}, {resonance, .12f}, {envAmount, 2.6f}, {filterA, 90}, {filterD, 1300},
              {filterS, .55f}, {ampA, 35}, {ampR, 260}, {velCut, 1.6f}, {velAmp, .4f}}),

        play("Kite String", "A clear solo line. Overlap to slide, and hold for the vibrato.", "Lead", 8,
             {{wave1, pulse}, {width1, .42f}, {level1, .9f}, {wave2, saw}, {level2, .4f}, {fine2, 6}, {cutoff, 1900}, {resonance, .25f},
              {envAmount, 1.1f}, {filterD, 900}, {filterS, .4f}, {mode, legato}, {glide, 85}, {ampA, 12}, {ampR, 240}, {lfo1Rate, 5.4f},
              {lfo1Pitch, .16f}, {lfo1Fade, 900}, {src1, fromWheel}, {dst1, toCutoff}, {amt1, .3f}, {delayMix, .22f}, {delayTime, 380}, {delayFeedback, .3f}}),
        play("Torn Banner", "Hard sync. The envelope drags the harmonics down through it.", "Lead", 8,
             {{level1, .25f}, {level2, 1}, {coarse2, 7}, {sync2, 1}, {src1, fromFilterEnv}, {dst1, toPitch2}, {amt1, .75f}, {filterA, 4}, {filterD, 1300},
              {filterS, .2f}, {cutoff, 4200}, {drive, 5}, {mode, legato}, {glide, 60}, {ampR, 220}, {delayMix, .2f}, {delayDiv, 4}, {delayFeedback, .35f},
              {tone, 3200}, {lfo1Pitch, .1f}, {lfo1Fade, 700}}),
        play("Glass Whistle", "The filter singing on its own. It tracks the keys.", "Lead", 8,
             {{level1, .1f}, {noiseLevel, .03f}, {wave1, sine}, {cutoff, 523.25f}, {resonance, .97f}, {keyTrack, 1}, {mode, legato}, {glide, 130},
              {ampA, 60}, {ampR, 420}, {lfo2Rate, 4.6f}, {lfo2Amp, .25f}, {lfo2Fade, 900}, {lfo2Wave, lfoSine},
              {delayMix, .3f}, {delayTime, 460}, {delayFeedback, .45f}, {tone, 4200}}),
        play("Marching Saw", "Wide, bright and rude. Two notes are plenty.", "Lead", 6,
             {{level1, .7f}, {level2, .7f}, {coarse2, 0}, {fine2, 11}, {unison, 4}, {detune, 22}, {spread, .9f}, {cutoff, 5200}, {envAmount, .8f},
              {filterD, 700}, {filterS, .3f}, {drive, 3}, {ampA, 5}, {ampR, 300}}),

        play("Wool Blanket", "Slow, dark and warm. Sit a vocal on top of it.", "Pad", 7,
             {{level1, .7f}, {level2, .7f}, {fine2, -8}, {subLevel, .2f}, {cutoff, 520}, {envAmount, 1.2f}, {filterA, 1400}, {filterD, 3000},
              {filterS, .6f}, {unison, 2}, {detune, 13}, {spread, .8f}, {ampA, 700}, {ampR, 1900}, {lfo2Rate, .16f}, {lfo2Cut, .5f},
              {chorusMix, .4f}, {velCut, 1}}),
        play("String Machine", "A seventies ensemble with its cover off.", "Pad", 7,
             {{wave1, pulse}, {width1, .4f}, {lfo1Width, .25f}, {lfo1Rate, .65f}, {level1, .7f}, {level2, .5f}, {coarse2, 12}, {fine2, 5},
              {cutoff, 3400}, {ampA, 160}, {ampR, 850}, {chorusMix, .9f}, {chorusRate, .75f}, {chorusDepth, .5f}}),
        play("Low Cloud", "Opens on the way in, closes on the way out.", "Pad", 8,
             {{wave1, triangle}, {level1, .8f}, {level2, .5f}, {fine2, 9}, {noiseLevel, .06f}, {noiseColour, 1}, {filterModel, svf}, {slope, 0},
              {cutoff, 480}, {resonance, .3f}, {keyTrack, .3f}, {envAmount, 2}, {filterA, 2200}, {filterD, 4000}, {filterS, .4f}, {filterR, 2600},
              {ampA, 900}, {ampR, 2800}, {unison, 3}, {detune, 12}, {spread, 1}, {delayMix, .25f}, {delayTime, 700}, {delayFeedback, .5f}, {tone, 2400}, {pingPong, 1}}),
        play("Bare Trees", "Hollow and cold, with nothing in the middle.", "Pad", 8,
             {{wave1, pulse}, {level1, .8f}, {wave2, pulse}, {coarse2, 19}, {level2, .3f}, {fine2, 4}, {filterModel, svf}, {response, highPass}, {slope, 0},
              {cutoff, 380}, {resonance, .25f}, {keyTrack, .5f}, {ampA, 500}, {ampR, 1700}, {lfo2Rate, .2f}, {lfo2Cut, .7f}, {chorusMix, .5f},
              {delayMix, .3f}, {delayTime, 520}, {delayFeedback, .45f}, {tone, 3500}}),

        play("Orange Peel", "Short, juicy and bright. Good for a pattern.", "Pluck", 7,
             {{level1, .8f}, {level2, .5f}, {coarse2, 12}, {cutoff, 480}, {resonance, .35f}, {envAmount, 3.2f}, {filterD, 420}, {ampD, 900}, {ampS, 0},
              {ampR, 260}, {velCut, 1.8f}, {velAmp, .5f}, {delayMix, .25f}, {delayTime, 300}, {delayFeedback, .35f}}),
        play("Kalimba Rain", "Wooden drops, falling from side to side in time.", "Pluck", 8,
             {{wave1, sine}, {level1, 1}, {wave2, sine}, {coarse2, 24}, {fine2, 14}, {level2, .1f}, {ringLevel, .22f}, {cutoff, 3800}, {keyTrack, .4f},
              {src1, fromFilterEnv}, {dst1, toLevel2}, {amt1, .35f}, {filterD, 160}, {ampD, 1500}, {ampS, 0}, {ampR, 500}, {velAmp, .6f}, {velCut, 1.4f},
              {delayMix, .32f}, {delayDiv, 4}, {delayFeedback, .45f}, {pingPong, 1}, {tone, 5200}}),
        play("Bell Founder", "Osc 1 multiplied by Osc 2. Let it ring.", "Pluck", 8,
             {{wave1, sine}, {level1, .5f}, {wave2, sine}, {coarse2, 16}, {fine2, 31}, {level2, 0}, {ringLevel, .8f}, {cutoff, 7000}, {envAmount, .8f},
              {filterD, 2200}, {ampD, 7000}, {ampS, 0}, {ampR, 3200}, {velAmp, .6f}, {velCut, 1.5f}, {chorusMix, .3f}, {delayMix, .18f},
              {delayTime, 640}, {delayFeedback, .35f}, {tone, 4000}}),

        play("Shingle", "Waves on small stones. Play one low note and wait.", "Texture", 8,
             {{level1, 0}, {noiseLevel, 1}, {noiseColour, 1}, {filterModel, svf}, {response, bandPass}, {slope, 0}, {cutoff, 620}, {resonance, .2f}, {drive, 9},
              {lfo2Rate, .11f}, {lfo2Cut, 1.6f}, {src1, fromLfo2}, {dst1, toAmp}, {amt1, .5f}, {src2, fromLfo1}, {dst2, toPan}, {amt2, .5f}, {lfo1Rate, .07f},
              {ampA, 1200}, {ampR, 2600}}),
        play("Clockmaker", "One held chord, ticking along with the song.", "Texture", 8,
             {{level1, .7f}, {level2, .6f}, {coarse2, 7}, {wave2, pulse}, {width2, .25f}, {cutoff, 420}, {resonance, .55f}, {lfo2Wave, lfoHold}, {lfo2Div, 1},
              {lfo2Cut, 1.9f}, {src1, fromLfo1}, {dst1, toAmp}, {amt1, -.8f}, {lfo1Wave, lfoSaw}, {lfo1Div, 3}, {ampA, 8}, {ampR, 300}, {delayMix, .28f},
              {delayDiv, 4}, {delayFeedback, .4f}, {pingPong, 1}, {tone, 3600}}),
        play("Shortwave", "A station not quite tuned in.", "Texture", 8,
             {{wave1, saw}, {level1, 1}, {wave2, sine}, {coarse2, 5}, {fine2, -37}, {ringLevel, .6f}, {noiseLevel, .12f}, {filterModel, svf},
              {response, bandPass}, {slope, 0}, {cutoff, 1000}, {resonance, .4f}, {keyTrack, .4f}, {lfo2Wave, lfoHold}, {lfo2Rate, 1.4f}, {lfo2Cut, .5f}, {lfo1Rate, .3f},
              {lfo1Pitch, .16f}, {drive, 14}, {ampA, 80}, {ampR, 700}, {delayMix, .25f}, {delayTime, 210}, {delayFeedback, .55f}, {tone, 1800}}),
    };
    return all;
}
} // namespace whittle
