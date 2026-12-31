#include "Bank.h"
#include "Check.h"
#include "Compare.h"

#include <utility>

using namespace whittle;
using check::test;
namespace {
// After pickup, Plugin::mapped applies the dial curve, snap and stage stop.
// Search all CCs in dial space. Leave untouched controls exactly as loaded.
Patch midiAttempt(const Lesson& lesson) {
    auto attempt=lesson.start;
    for (size_t i=0;i<paramCount;++i) {
        if (lesson.start[i]==lesson.target[i] || !isOpen(i,lesson.stage)) continue;
        const float target=toDial(i,lesson.target[i]);
        std::pair<float,float> best{2.f,2.f};
        for (int cc=0;cc<=127;++cc) {
            const float x=static_cast<float>(cc)/127.f;
            const float value=std::min(snap(i,toPlain(i,x)),highest(i,lesson.stage));
            const std::pair gap{std::abs(toDial(i,value)-target),std::abs(x-target)};
            if (gap<best) { best=gap; attempt[i]=value; }
        }
    }
    return attempt;
}

void comparisons() {
    auto a=defaults(),b=a;
    auto r=compare(a,a,1);
    test(r.valid && r.match && r.sound==1 && r.parameters==1,"Identity, including phase-independent audio check");
    b[ampA]=7000; b[width1]=.17f; b[output]=-21;
    r=compare(a,b,1);
    test(r.valid && r.match && r.parameters==1 && r.levelDb==0,"Output and covered controls excluded");
    b=a; b[width1]=.18f; b[width2]=.84f; b[wave2]=triangle; b[ampD]=940;
    b[filterR]=3100; b[chorusRate]=4; b[delayTime]=1700; b[detune]=32; b[lfo1Rate]=8;
    b[src1]=fromVelocity; b[dst1]=toPan;
    r=compare(a,b,8);
    test(r.match && r.parameters==1,"Inactive widths, routes, envelopes, voices and effects excluded");
    b=a; b[level1]=0; b[level2]=1;
    r=compare(a,b,4);
    test(r.valid && r.match && r.sound==1 && r.parameters<1,"Different oscillator, same sound");
    a[wave1]=pulse; a[width1]=.25f; b=a; b[width1]=.75f;
    r=compare(a,b,3);
    test(r.valid && r.match && r.parameters<1,"Complementary pulse widths differ only by polarity");
    a=defaults();
    b=a; b[level1]=.5f;
    r=compare(a,b,4);
    test(r.match && std::abs(r.levelDb-6.02)<.05,"One common gain adjustment, level reported separately");
    b=a; b[cutoff]=2500;
    const auto small=compare(a,b,1);
    b[cutoff]=240;
    const auto large=compare(a,b,1);
    test(large.valid && !large.match && large.tone<small.tone && large.parameters<small.parameters,
         "Increasing loss of upper partials moves in the expected direction");
    b=a; b[ampA]=160;
    const auto attack=compare(a,b,3);
    test(attack.valid && !attack.match && attack.shape<attack.tone && attack.cue.find("start")!=std::string::npos,
         "Changing attack cannot be time-aligned away");
    b=a; b[ampR]=820;
    r=compare(a,b,3);
    test(r.valid && !r.match && r.shape<r.tone,"Release included");
    b=a; b[velAmp]=.95f;
    r=compare(a,b,5);
    test(r.valid && !r.match,"Global level adjustment preserves velocity contrast");
    b=a; b[noiseLevel]=.25f;
    r=compare(b,b,4);
    test(r.valid && r.match && r.uncertainty==0,"Seeded noise identical over three trials");
    const auto noise=compare(a,b,4);
    test(noise.valid && !noise.match && noise.sound==compare(a,b,4).sound,"Noise colour and repeatability");
    b=a; b[lfo2Amp]=.61f; b[lfo2Rate]=3;
    r=compare(a,b,5);
    test(r.valid && !r.match,"Tremolo included in rendered motion");
    b=a; b[lfo1Pitch]=.32f;
    r=compare(a,b,5);
    test(r.valid && !r.match && r.movement<.8 && r.cue.find("pitch")!=std::string::npos,
         "Pitch movement measured and distinguished from changes in tone");
    b=a; b[mode]=legato; b[glide]=430;
    r=compare(a,b,6);
    test(r.valid && !r.match,"Overlapping note probe");
    b=a; b[chorusMix]=.87f; b[chorusDepth]=.6f;
    r=compare(a,b,7);
    test(r.valid && !r.match && r.space<.8,"Stereo chorus width");
    b=a; b[delayTime]=811; b[delayMix]=.39f; b[delayFeedback]=.35f;
    r=compare(a,b,7);
    test(r.valid && !r.match,"Late echo included in comparison");
    b=a; b[src1]=fromWheel; b[dst1]=toPan; b[amt1]=.9f;
    r=compare(a,b,7);
    test(r.valid && !r.match && r.cue.find("wheel")!=std::string::npos,
         "Controller probe suggests the gesture needed to hear a wheel-only route");
    b=a; b[cutoff]=320; b[envAmount]=3; b[filterD]=800;
    a=b; a[filterD]=1800;
    r=compare(a,b,2);
    test(!r.match && r.cue.find("Yours stays bright")!=std::string::npos,
         "Matching onset and resting level lead to a listening cue about the transition");
    a=defaults();
    b=a; b[wave1]=pulse; b[wave2]=pulse; b[level2]=1; b[subLevel]=1;
    b[src1]=fromVelocity; b[dst1]=toAmp; b[amt1]=1;
    test(!compare(b,b,7).valid,"Overloaded signal cannot receive a perfect mark");
    b=a; b[level1]=0;
    test(!compare(a,b,4).valid && !compare(b,b,4).valid,"Silence is inconclusive, including two silent inputs");
    b=a; b[ampR]=20000;
    test(!compare(b,b,3).valid,"Probe too short for release is inconclusive");
    b=a; b[cutoff]=std::numeric_limits<float>::quiet_NaN();
    test(!compare(a,b,4).valid && !compare(a,a,0).valid,"Damaged inputs rejected");
}
} // namespace

int main() {
    comparisons();
    size_t index=0;
    for (const auto& lesson : lessons()) {
        const auto label="Lesson "+std::to_string(++index);
        const auto correct=compare(lesson.target,lesson.target,lesson.stage);
        const auto start=compare(lesson.start,lesson.target,lesson.stage);
        if (!correct.match || !start.valid || start.match)
            std::cerr << label << " identity " << correct.match << ", start valid " << start.valid
                      << ", similarity " << start.sound << '\n';
        test(correct.valid && correct.match && correct.sound==1 && correct.parameters==1 &&
             start.valid && !start.match && start.parameters<1 && !start.cue.empty(),
             label+" solved by target, distinguishable from start");
        const auto midi=compare(midiAttempt(lesson),lesson.target,lesson.stage);
        test(midi.valid && midi.match,label+" "+lesson.title+" reachable with 7-bit MIDI");
    }
    return check::result();
}
