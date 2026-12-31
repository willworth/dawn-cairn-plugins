#include "Bank.h"
#include "Check.h"
#include "Whittle.h"

#include <complex>

using namespace whittle;
using check::Samples;
using check::test;
using check::region;
using check::rms;
using check::at;
using check::sr;

namespace {
struct Run {
    Engine engine;
    Samples audio;
    float raw=0;
    template<class Events>
    void render(const Patch& p,double fs,int frames,Events events,int block=37,uint32_t seed=1) {
        engine.prepare(fs); engine.reset(seed);
        audio.resize(static_cast<size_t>(frames));
        raw=0;
        for (int i=0;i<frames;++i) {
            if (i%block==0) engine.update(p);
            events(i,engine);
            audio[static_cast<size_t>(i)]=engine.process();
            raw=std::max(raw,engine.rawPeak());
        }
    }
    void note(const Patch& p,int number,int frames=sr,double fs=sr) {
        render(p,fs,frames,[&](int i,Engine& e) { if (!i) e.event({0x90,number,115}); });
    }
    bool sane() const { return check::peak(audio)<=1 && !engine.recoveries(); }
};

double pitchOf(std::span<const dawn::Frame> region,double fs=sr) {
    double first=0,last=0;
    int count=0;
    for (size_t i=1;i<region.size();++i) if (region[i-1].l<=0 && region[i].l>0) {
        last=double(i)-region[i].l/(region[i].l-region[i-1].l);
        if (!count++) first=last;
    }
    return count>1 ? fs*(count-1)/(last-first) : 0;
}

// Independent FFT on coherent, Hann-windowed captures. The 4x reference
// has the same physical time span and therefore exactly the same bin grid.
// Reject harmonic bins and their main lobes. Compare the remaining energy
// against the fundamental, including any foldback below the played note.
std::vector<double> spectrum(const Samples& audio,int size) {
    using C=std::complex<double>;
    std::vector<C> buf(static_cast<size_t>(size));
    for (int i=0;i<size;++i) {
        int k=0;
        for (int j=1;j<size;j*=2) k=2*k+((i&j)!=0);
        const auto f=audio[audio.size()-static_cast<size_t>(size-i)];
        buf[k]=f.l*(.5-.5*std::cos(2*std::numbers::pi*i/size));
    }
    for (int h=1;h<size;h*=2) {
        for (int j=0;j<h;++j) {
            const C turn=std::polar(1.,-std::numbers::pi*j/h);
            for (int i=j;i<size;i+=h*2) {
                const C y=turn*buf[i+h];
                buf[i+h]=buf[i]-y; buf[i]+=y;
            }
        }
    }
    std::vector<double> out(static_cast<size_t>(size/2));
    for (int i=0;i<size/2;++i) out[i]=std::abs(buf[i])/size;
    return out;
}

void aliasGate(const Patch& p,int note,int cycles,double limit,const std::string& name) {
    constexpr int n=8192;
    const double fs=double(dawn::hz(note))*n/cycles;
    Run run;
    run.note(p,note,3*n,fs);
    const auto x=spectrum(run.audio,n);
    run.note(p,note,12*n,fs*4);
    const auto reference=spectrum(run.audio,n*4);
    double folded=0,above=0;
    for (int i=4;i<n/2;++i) {
        if (std::min(i%cycles,cycles-i%cycles)<=2) continue;
        folded+=x[i]*x[i];
        above+=reference[i]*reference[i];
    }
    const auto db=[&](double power){ return 10*std::log10(1.e-20+power/(1.5*x[cycles]*x[cycles])); };
    std::cout << "      " << name << " key " << note << " fold " << db(folded)
              << " dBc, 4x " << db(above) << " dBc\n";
    test(x[cycles]>.0001 && db(folded)<limit && db(above)<limit && run.sane(),
         name+" alias budget at MIDI "+std::to_string(note));
}

void sourceChecks() {
    Run run;
    auto p=defaults();
    for (int shape=0;shape<4;++shape) {
        p[wave1]=static_cast<float>(shape);
        run.note(p,69);
        const auto x=region(run.audio,.3,.95);
        double dc=0;
        for (auto v : x) dc+=v.l;
        const double f=at(x,440), h2=at(x,880)/f,h3=at(x,1320)/f;
        const bool right=shape==saw ? h2>.46 && h2<.52 :
                         shape==pulse ? h2<.002 && h3>.30 && h3<.35 :
                         shape==triangle ? h2<.002 && h3>.10 && h3<.12 : h2<.002 && h3<.002;
        test(f>.05 && right && std::abs(dc/x.size())<.0001 && run.sane(),
             "Wave "+std::to_string(shape)+" harmonic series and DC");
        aliasGate(p,69,75,-50,"Wave "+std::to_string(shape));
        aliasGate(p,108,715,-35,"Wave "+std::to_string(shape));
    }
    for (int key : {21,45,69,99,117}) {
        run.note(p,key);
        const auto cents=1200*std::log2(pitchOf(region(run.audio,.2,.96))/dawn::hz(key));
        test(std::abs(cents)<.6,"Sine pitch within 0.6 cents at MIDI "+std::to_string(key));
    }
    p[wave1]=pulse; p[width1]=.20f;
    run.note(p,69);
    test(at(region(run.audio,.2,.9),880)>.03,"Narrow pulse restores even harmonics");
    p[width1]=.5f; p[lfo1Width]=.34f; p[lfo1Rate]=5;
    run.note(p,69);
    test(at(region(run.audio,.2,1),885)>.004,"Moving PWM produces sidebands");
    p=defaults(); p[wave1]=p[wave2]=sine; p[level1]=0; p[ringLevel]=1; p[coarse2]=12;
    run.note(p,69);
    const auto ring=region(run.audio,.25,.95);
    test(at(ring,440)>.04 && at(ring,1320)>.04 && at(ring,880)<.001,"Ring product has sum and difference");
    aliasGate(p,93,301,-42,"Ring");
    p[ringLevel]=0; p[subLevel]=1; p[subWave]=1; p[subOct]=-2;
    run.note(p,69);
    test(at(region(run.audio,.2,.95),110)>.1,"Two-octave sub");
    p=defaults(); p[wave2]=saw; p[level1]=0; p[level2]=1; p[coarse2]=7; p[sync2]=1;
    run.note(p,69);
    const auto sync=region(run.audio,.2,.95);
    test(at(sync,440)>.01 && at(sync,659.255)<.001,"Hard sync locks a non-integer slave to the master");
    aliasGate(p,93,301,-36,"Hard sync");
    p=defaults(); p[wave1]=sine; p[drive]=16;
    run.note(p,69);
    test(at(region(run.audio,.2,.95),1320)>.005 && run.raw<.7,"Drive creates controlled odd harmonics");
    aliasGate(p,93,301,-38,"Drive");
}

void timing() {
    auto p=defaults();
    p[noiseLevel]=.25f; p[unison]=4; p[wave2]=pulse; p[level2]=.44f;
    p[lfo2Cut]=2; p[lfo2Wave]=lfoHold; p[cutoff]=3200;
    p[chorusMix]=.35f; p[delayMix]=.28f; p[delayDiv]=1;
    const auto sequence=[](int t,Engine& e) {
        if (t==23) e.event({0x90,55,110});
        if (t==1091) e.event({0x90,62,94});
        if (t==3007) e.event({0xb0,64,127});
        if (t==4001) e.event({0x90,55,0});
        if (t==4101) e.event({0x80,62,0});
        if (t==6500) e.event({0xe0,113,80});
        if (t==7999) e.event({0xb0,64,0});
    };
    Run run;
    run.render(p,sr,24000,sequence,1);
    const auto reference=run.audio;
    Engine dry;
    dry.prepare(sr);
    dry.update(defaults());
    dry.event({0x90,93,115});
    bool aligned=true;
    for (int i=0;i<2400;++i) {
        const auto frame=dry.process();
        aligned &= dry.post()==frame.l && frame.l==frame.r;
    }
    test(aligned,"Dry analyser tap follows the audible decimator and latency");
    test(check::peak(std::span(reference).first(23))==0 &&
         check::peak(std::span(reference).subspan(23+run.engine.latencySamples(),96))>.0005,
         "Sample offset including reported filter latency");
    for (int block : {37,64,257,512,2048}) {
        run.render(p,sr,24000,sequence,block);
        test(check::difference(run.audio,reference)==0,"Bit-identical blocks of "+std::to_string(block));
    }
    run.render(p,sr,24000,sequence,64,2);
    test(check::difference(run.audio,reference)>.005,"Different seeds change noise");
    run.engine.reset();
    bool quiet=true;
    for (int t=0;t<14400;++t) quiet&=run.engine.process().peak()==0;
    test(quiet && !run.engine.busy(),"Reset clears pending delay and chorus without scanning the buffers");

    p=defaults(); p[wave1]=sine;
    run.render(p,sr,sr,[](int t,Engine& e) {
        if (t==0 || t==1200) e.event({0x91,69,127});
        if (t==1400) e.event({0xb1,64,127});
        if (t==1600) e.event({0x91,69,0});
        if (t==3200) e.event({0xe1,127,127});
        if (t==5600) e.event({0xb0,64,0});
        if (t==28000) e.event({0xb1,64,0});
    });
    test(at(region(run.audio,.22,.52),493.88)>.1 && check::peak(region(run.audio,.75,.98))==0 && !run.engine.busy(),
         "Retrigger, channel pedal, full bend, velocity-zero off and release");
    p[mode]=legato; p[glide]=200;
    run.render(p,sr,sr,[](int t,Engine& e) {
        if (!t) e.event({0x90,57,99});
        if (t==4800) e.event({0x90,69,99});
        if (t==24000) e.event({0x80,69,0});
    });
    test(at(region(run.audio,.34,.48),440)>.1 && at(region(run.audio,.75,.99),220)>.1 &&
         std::abs(pitchOf(region(run.audio,.19,.21))-311)<5 && run.engine.voices()==1,
         "Legato glides in semitones and returns to a held key");
    // A one-semitone glide can be smaller than one float ULP per tick.
    p[glide]=2000;
    run.render(p,192000,192000+200,[](int t,Engine& e) {
        if (!t) e.event({0x90,69,100});
        if (t==200) e.event({0x90,70,100});
    });
    test(std::abs(run.engine.frequency()-440*std::exp2(.5/12))<.05,
         "Long one-semitone glide moves continuously at 192 kHz");
    p=defaults();
    run.render(p,sr,17000,[](int t,Engine& e){ if (t<16000 && t%80==0) e.event({0x90,24+(t/80)%72,120}); });
    test(run.sane() && run.engine.voices()==16,"Stealing keeps a bounded voice pool");
    run.engine.event({0xb0,120,0});
    test(!run.engine.busy() && run.engine.process().peak()==0,"All sound off");
}


void filters() {
    Run run;
    for (int model : {0,1}) {
        const std::string name=model==0 ? "Ladder" : "SVF";
        auto p=defaults(); p[filterModel]=static_cast<float>(model); p[cutoff]=320; p[wave1]=sine;
        p[slope]=0;
        run.note(p,93);
        const double shallow=rms(region(run.audio,.2,.9));
        p[slope]=1;
        run.note(p,93);
        const double deep=rms(region(run.audio,.2,.9));
        test(shallow>0 && deep>0 && deep<.1*shallow,name+" second and fourth pole taps");
        p[cutoff]=440; p[resonance]=.98f; p[level1]=0; p[keyTrack]=1;
        for (int key : {60,72}) {
            run.note(p,key);
            const auto steady=region(run.audio,.6,.98);
            const double expected=key==60 ? 440 : 880;
            const double hz=pitchOf(steady);
            std::cout << "      " << name << " ringing " << hz << " Hz, rms " << rms(steady)
                      << ", raw peak " << run.raw << '\n';
            test(run.sane() && rms(steady)>.005 && run.raw<.5f && std::abs(hz/expected-1)<.01,
                 name+" self-excitation, tracking, bounded internal amplitude at MIDI "+std::to_string(key));
        }
        auto quiet=p; quiet[resonance]=.7f;
        run.render(quiet,sr,sr,[&](int t,Engine& e) {
            if (!t) e.event({0x90,60,117});
            if (t==4800) quiet[resonance]=.98f;
        });
        test(check::peak(region(run.audio,0,.09))==0 && rms(region(run.audio,.74,.98))>.005,
             name+" can be brought into oscillation mid-note");
        p[resonance]=.9f; p[src1]=fromVelocity; p[dst1]=toResonance; p[amt1]=1;
        run.note(p,60);
        test(check::peak(run.audio)==0,name+" resonance stop holds even with maximum routing");
        p[level1]=1; p[resonance]=1; p[drive]=24;
        run.render(p,sr,sr,[](int t,Engine& e) {
            if (t==0) e.event({0x90,60,117});
            if (t==24000) e.event({0x80,60,0});
        });
        test(run.sane() && run.raw<1 && check::peak(region(run.audio,.75,.98))==0 && !run.engine.busy(),
             name+" driven resonator stops on release");
    }
    auto p=defaults(); p[filterModel]=svf; p[cutoff]=440; p[wave1]=sine;
    for (int type=0; type<3; ++type) {
        p[response]=static_cast<float>(type);
        run.note(p,33); const double low=rms(region(run.audio,.2,.9));
        run.note(p,69); const double middle=rms(region(run.audio,.2,.9));
        run.note(p,105); const double high=rms(region(run.audio,.2,.9));
        test((type==0 && low>middle && middle>high*5) ||
             (type==1 && middle>low*5 && middle>high*5) ||
             (type==2 && low*5<middle && middle<high),"SVF response "+std::to_string(type));
    }
}

void motion() {
    Run run;
    auto p=defaults(); p[wave1]=sine; p[ampA]=100; p[ampD]=50; p[ampS]=.5f;
    p[ampR]=200; p[filterA]=100; p[filterS]=1; p[cutoff]=800; p[envAmount]=2;
    float first=0, full=0;
    run.render(p,sr,sr, [&](int t,Engine& e) {
        if (t==0) e.event({0x90,69,96});
        if (t==2400) first=e.filterHz();
        if (t==9600) full=e.filterHz();
        if (t==24000) e.event({0x80,69,0});
    });
    test(std::abs(first-1600)<12 && std::abs(full-3200)<5,"Signed filter envelope measured in octaves");
    const auto peak=check::peak(region(run.audio,.08,.105));
    test(peak>.10 && check::peak(region(run.audio,.01,.03))<peak*.34 &&
         std::abs(check::peak(region(run.audio,.2,.45))/peak-.5)<.05 &&
         check::peak(region(run.audio,.72,.95))==0,"Amp times and sustain");
    p=defaults(); p[wave1]=sine; p[src8]=fromPressure; p[dst8]=toPitch; p[amt8]=1;
    run.render(p,sr,sr,[](int t,Engine& e){
        if (t==0) e.event({0x90,69,110});
        if (t==12000) e.event({0xd0,127,0});
    });
    test(at(region(run.audio,.07,.24),440)>.1 && at(region(run.audio,.35,.92),880)>.1,
         "Eighth route follows channel pressure");
    p=defaults(); p[wave1]=sine; p[lfo1Div]=5; p[lfo1Pitch]=1;
    run.note(p,69);
    test(at(region(run.audio,.05,.95),464)>.001 && std::abs(run.engine.frequency()-440)<.8,
         "Tempo division returns to centre after two cycles");
    p=defaults(); p[delayMix]=.45f; p[delayFeedback]=.5f; p[delayDiv]=5; p[pingPong]=1;
    p[ampR]=5;
    bool between=false;
    run.render(p,sr,2*sr,[&](int t,Engine& e) {
        if (!t) e.event({0x90,60,120});
        if (t==2400) e.event({0x80,60,0});
        if (t==12000) between=e.busy();
    });
    test(between && check::peak(region(run.audio,.2,.48))==0 && check::peak(region(run.audio,.51,.55))>.01 &&
        std::abs(run.audio[24560].r)<1.e-6f && std::abs(run.audio[48560].l)<1.e-6f &&
        check::peak(region(run.audio,1.01,1.05))>.005,"Delay waits through silent gap, repeats alternate");
    p[delayFeedback]=.95f; p[delayDiv]=0; p[delayTime]=12; p[delayMix]=.9f;
    run.render(p,sr,4*sr,[](int t,Engine& e) {
        if (!t) e.event({0x90,64,120});
        if (t==2400) e.event({0x80,64,0});
    });
    test(run.sane() && !run.engine.busy() && check::peak(region(run.audio,3.8,4))<.00001f,
         "Maximum feedback decays and clears the idle guard");
}

void torture() {
    Engine engine;
    for (int rate : {8000,32000,44100,48000,88200,96000,192000}) {
        engine.prepare(rate);
        dawn::Random random;
        bool sane=true;
        float maximum=0;
        auto p=defaults();
        for (int i=0;i<32000;++i) {
            if (i%127==0) {
                for (size_t j=0;j<paramCount;++j) {
                    const float x=random.bipolar();
                    p[j]=dawn::lerp(specs[j].lo,specs[j].hi,.5f+.8f*x);
                }
                p[mode]=poly; p[unison]=4; p[drive]=24;
                p[ampA]=3; p[ampS]=.9f; p[delayMix]=.17f;
                p[resonance]=(i/127)%2 ? 1.f : .9f;
                p[cutoff]=(i/127)%3 ? 20000.f : 20.f;
                p[delayFeedback]=.95f; p[output]=6;
                p[(i/127)%paramCount]=(i%2 ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity());
                engine.update(p,i%2 ? 0 : std::numeric_limits<double>::quiet_NaN());
                engine.event({0x90|(i&15),i%128,127});
                engine.event({0xe0|(i&15),i%128,127});
            }
            const auto x=engine.process();
            maximum=std::max(maximum,engine.rawPeak());
            sane&=std::isfinite(x.l) && std::isfinite(x.r) && x.peak()<=1 && std::isfinite(engine.rawPeak())
                  && std::isfinite(engine.pre()) && std::isfinite(engine.post()) && engine.voices()<=16;
        }
        std::cout << "      raw peak " << maximum << " recoveries " << engine.recoveries() << '\n';
        test(sane && !engine.recoveries() && maximum<12 && maximum>.005f,
             "Adversarial modulation, routing, non-finite automation and drive at "+std::to_string(rate));
        engine.reset();
        engine.update(defaults());
        test(!engine.busy() && engine.process().peak()==0,"Reset to silence at "+std::to_string(rate));
    }
}


void bank() {
    Run run;
    std::array<int,8> counts {};
    size_t number=0;
    for (const auto& lesson : lessons()) {
        const auto label="Lesson "+std::to_string(++number);
        const int stage=lesson.stage;
        if (stage<1 || stage>7) { test(false,label+" stage"); continue; }
        ++counts[static_cast<size_t>(stage-1)];
        bool reachable=true;
        for (const auto& p : {lesson.start,lesson.target}) {
            if (effective(p,stage)!=p || p[output]!=0) reachable=false;
            auto rebuilt=defaults();
            for (size_t i=0;i<paramCount;++i)
                if (isOpen(i,stage)) rebuilt[i]=snap(i,toPlain(i,toDial(i,p[i])));
            for (size_t i=0;i<paramCount;++i) {
                if (!std::isfinite(p[i]) || p[i]<specs[i].lo-.00001f || p[i]>highest(i,stage)+.00001f ||
                    std::abs(rebuilt[i]-p[i])>.00001f*(specs[i].hi-specs[i].lo)) reachable=false;
            }
            run.note(p,57,sr/2);
            if (!run.sane() || run.raw>=.78f || rms(run.audio)<.0001) reachable=false;
        }
        test(reachable && lesson.start!=lesson.target,label+" audible and reproducible through the open controls");
    }
    test(counts==std::array<int,8>{5,6,6,6,6,5,6,0},"All forty lessons in their stages");
    for (const auto& sound : sounds()) {
        run.render(sound.patch,sr,sr,[](int t,Engine& e) {
            if (!t) for (int k : {48,55,60,64}) e.event({0x90,k,100});
            if (t==36000) e.event({0xb0,123,0});
        });
        const double level=20*std::log10(rms(region(run.audio,.05,.75)));
        std::cout << "      " << sound.name << " sustained dBFS " << level << ", raw peak " << run.raw << '\n';
        test(run.sane() && run.raw<.78f && level>-65 && level<-8,"Factory chord, "+std::string(sound.name));
    }
}

} // namespace

int main(int argc,char** argv) {
    if (!check::options(argc,argv)) return 2;
    sourceChecks();
    timing();
    filters();
    motion();
    torture();
    bank();
    if (!check::destination.empty()) {
        Run run;
        auto p=defaults(); p[cutoff]=540; p[envAmount]=3; p[filterD]=800; p[resonance]=.5f;
        run.render(p,sr,2*sr,[](int t,Engine& e) {
            if (!t) e.event({0x90,45,95});
            if (t==sr) e.event({0x80,45,0});
        });
        check::wav("Whittle - filter contour.wav",run.audio);
    }
    return check::result();
}
