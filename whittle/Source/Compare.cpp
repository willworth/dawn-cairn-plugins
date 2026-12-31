#include "Compare.h"
#include "Whittle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <vector>

namespace whittle {
namespace {

// Probe v1. All times are in sample frames. One common trim is measured
// across the performance, never separately per note, window or velocity.
// Recipe differences operate on the exact steps of the published dials.
constexpr std::equal_to<float> sameStep {};
constexpr int rate=48000;
constexpr int window=2048, hop=960, bands=80;
constexpr double epsilon=1.e-16;
using Stereo=dawn::Frame;
using Audio=std::vector<Stereo>;

struct Point { int at; dawn::Event midi; };
struct Probe {
    std::vector<Point> events;
    int length=0, chord=0, finalOff=0, firstOff=0;
    bool shortTest=false;

    Probe(const Patch& a,const Patch& b,int stage) {
        const auto larger=[&](size_t i) { return std::max(a[i],b[i]); };
        const auto movement=[](const Patch& p) {
            float seconds=0;
            if (audible(p,lfo1Wave))
                seconds=std::max(seconds,p[lfo1Fade]*.001f+(p[lfo1Div]<.5f ? 1/p[lfo1Rate] : .5f*divisionBeats[static_cast<size_t>(p[lfo1Div])]));
            if (audible(p,lfo2Wave))
                seconds=std::max(seconds,p[lfo2Fade]*.001f+(p[lfo2Div]<.5f ? 1/p[lfo2Rate] : .5f*divisionBeats[static_cast<size_t>(p[lfo2Div])]));
            if (p[chorusMix]>0) seconds=std::max(seconds,1/p[chorusRate]);
            return seconds;
        };
        const auto contour=[](const Patch& p) {
            return .001f*std::max(p[ampA]+(audible(p,ampD) ? p[ampD] : 0),
                                  audible(p,filterA) ? p[filterA]+(audible(p,filterD) ? p[filterD] : 0) : 0.f);
        };
        const auto echo=[](const Patch& p) {
            if (p[delayMix]<=0) return 0.f;
            return (p[delayDiv]<.5f ? p[delayTime]*.001f : .5f*divisionBeats[static_cast<size_t>(p[delayDiv])])
                    *(p[delayFeedback]>.02f ? 3 : 1);
        };
        const float held=std::max({.76f,contour(a),contour(b),movement(a),movement(b)});
        const float release=std::max(.32f,.001f*larger(ampR)+std::max(echo(a),echo(b)));
        // Avoid accepting settings whose audible development has not been
        // sampled. Very long studio pads can still be auditioned by hand.
        if (held>12 || release>12) { shortTest=true; return; }
        auto note=[&](int t,int key,int vel) { events.push_back({t,{vel ? 0x90 : 0x80,key,vel}}); };
        firstOff=static_cast<int>(held*rate);
        note(0,45,103); note(firstOff,45,0);
        const int soft=firstOff+14400;
        note(soft,60,37); note(soft+5760,60,0);
        note(soft+12000,60,121); note(soft+30240,60,0);
        note(soft+37440,81,98); note(soft+55680,81,0);
        int next=soft+65280;
        if (stage>=6) {
            note(next,53,88); note(next+9600,65,112);
            note(next+19200,53,0); note(next+32160,65,0);
            next+=38880;
        }
        chord=next;
        note(chord,48,94); note(chord,55,83); note(chord,64,101);
        if (stage>=7) {
            events.push_back({chord+4800,{0xb0,1,112}});
            events.push_back({chord+11520,{0xd0,96,0}});
        }
        finalOff=chord+22080;
        for (int k : {48,55,64}) note(finalOff,k,0);
        length=finalOff+static_cast<int>(release*rate);
    }
};

struct Take {
    Audio samples;
    double power=0;
    bool ok=false;
    Take(Engine& engine,const Probe& test,const Patch& p,uint32_t seed)
        : samples(static_cast<size_t>(test.length)) {
        engine.reset(seed);
        engine.update(p,120);
        size_t pos=0;
        int over=0;
        double energy=0;
        for (int t=0;t<test.length;++t) {
            while (pos<test.events.size() && test.events[pos].at==t)
                engine.event(test.events[pos++].midi);
            const auto x=engine.process();
            samples[static_cast<size_t>(t)]=x;
            energy+=double(x.l)*x.l+double(x.r)*x.r;
            if (engine.rawPeak()>=1) ++over;
        }
        power=energy/(2*test.length);
        ok=std::isfinite(power) && power>1.e-8 && over==0 && !engine.recoveries();
    }
};

// The stereo pair fits in one complex FFT. Sum the positive and negative
// bins for total L+R power so out-of-phase stereo components don't cancel.
struct Spectrum {
    struct Band { size_t index; float blend; };
    struct Pair { float re,im; };
    std::array<Pair,window/2> roots;
    std::array<float,window> hann;
    std::array<size_t,window> reverse;
    std::array<Band,window/2> map;
    Spectrum() {
        for (size_t i=0;i<window;++i) {
            const float a=2*std::numbers::pi_v<float>*static_cast<float>(i)/window;
            hann[i]=.5f-.5f*std::cos(a);
            size_t k=0;
            for (size_t j=1;j<window;j*=2) k=2*k+((i&j)!=0);
            reverse[i]=k;
            if (i<window/2) {
                roots[i]={std::cos(a),-std::sin(a)};
                // Overlapping log bands, with linear spacing at bass frequencies.
                const float f=static_cast<float>(i)*rate/window;
                const float b=(bands-1)*std::log1p(f/220.f)/std::log1p((rate*.5f)/220.f);
                const int lo=std::min(bands-2,static_cast<int>(b));
                map[i]={static_cast<size_t>(lo),b-static_cast<float>(lo)};
            }
        }
    }
    using Profile=std::array<double,bands>;
    Profile analyse(const Stereo* x) const {
        std::array<Pair,window> fft;
        for (size_t i=0;i<window;++i) fft[reverse[i]]={x[i].l*hann[i],x[i].r*hann[i]};
        for (size_t half=1;half<window;half*=2) {
            const size_t step=window/(2*half);
            for (size_t base=0;base<window;base+=half*2) {
                for (size_t j=0;j<half;++j) {
                    const auto w=roots[j*step], u=fft[base+j], v=fft[base+half+j];
                    const float re=w.re*v.re-w.im*v.im, im=w.re*v.im+w.im*v.re;
                    fft[base+j]={u.re+re,u.im+im};
                    fft[base+half+j]={u.re-re,u.im-im};
                }
            }
        }
        Profile profile {};
        const auto mag=[](Pair bin) { return bin.re*bin.re+bin.im*bin.im; };
        double total=0;
        for (size_t i=1;i<window/2;++i) {
            const auto m=map[i];
            const float e=mag(fft[i])+mag(fft[window-i]);
            total+=e;
            profile[m.index]+=e*(1-m.blend);
            profile[m.index+1]+=e*m.blend;
        }
        // Root power distributions compare tone independently of absolute
        // level. Phases of partials, voices and individual noise samples
        // never enter the distance.
        for (auto& f : profile) f=std::sqrt(std::max(0.,f)/(epsilon+total));
        return profile;
    }
};

struct Energy {
    double level=0, side=0, balance=0;
    Energy(const Stereo* x,int n,double average) {
        double left=0,right=0,cross=0;
        for (int i=0;i<n;++i) {
            left+=double(x[i].l)*x[i].l;
            right+=double(x[i].r)*x[i].r;
            cross+=double(x[i].l)*x[i].r;
        }
        const double sum=left+right;
        level=std::sqrt(sum/(2*n*average));
        side=std::sqrt(std::max(0.,.5-cross/(sum+epsilon)));
        balance=(left-right)/(sum+epsilon);
    }
};

struct Mean {
    double error=0, weights=0;
    void add(double d,double w) { error+=d*d*w; weights+=w; }
    double get() const { return std::sqrt(error/(weights+epsilon)); }
};
// During the held low A, measure the local period rather than comparing
// raw waveforms. Restrict lag to a few semitones around the test pitch,
// require strong periodicity and ignore noisy/ambiguous frames.
struct Period {
    double cents=0, confidence=0;
    explicit Period(const Stereo* x) {
        const auto correlation=[&](int lag) {
            double xx=0,yy=0,xy=0;
            for (int j=0;j<1500;j+=4) {
                const double u=x[j].l+x[j].r, v=x[j+lag].l+x[j+lag].r;
                xx+=u*u; yy+=v*v; xy+=u*v;
            }
            return xy/std::sqrt(epsilon+xx*yy);
        };
        int best=436;
        for (int lag=368;lag<=516;lag+=4) {
            const double r=correlation(lag);
            if (r>confidence) { confidence=r; best=lag; }
        }
        if (confidence<.94) { confidence=0; return; }
        const int centre=best;
        for (int lag=centre-3;lag<=centre+3;++lag) {
            const double r=correlation(lag);
            if (r>confidence) { confidence=r; best=lag; }
        }
        const double left=correlation(best-1), right=correlation(best+1);
        const double fraction=.5*(right-left)/std::max(1.e-10,2*confidence-right-left);
        cents=1200*std::log2((rate/110.)/(best+std::clamp(fraction,-.5,.5)));
    }
};

struct Distance {
    double timbre=0, shape=0, movement=0, space=0;
    double signedTone=0, onset=0, tail=0, width=0, periodic=0, colourShift=0;
    double levelDb=0;
    double worst() const { return std::max({timbre,shape,movement,space}); }
};

Distance measure(const Take& a,const Take& b,const Probe& test,const Spectrum& fft) {
    Distance d;
    d.levelDb=10*std::log10(a.power/b.power);
    Mean colour,attack,body,release,image,motion,tuning,variation;
    double previous=0;
    // 2 ms attack bins and 10 ms body bins. Anchor to note-on rather
    // than aligning transients, which would hide an envelope error.
    for (int t=0;t<test.length;) {
        const int n=std::min(t<4800 ? 96 : 480,test.length-t);
        const Energy u(a.samples.data()+t,n,a.power), v(b.samples.data()+t,n,b.power);
        const double weight=std::min(1.,std::max(u.level,v.level)*4);
        const double delta=std::log((.04+u.level)/(.04+v.level));
        if (t<4800) { attack.add(delta,weight); d.onset+=delta*weight; }
        else if (t>test.finalOff || (t>test.firstOff && t<test.firstOff+14400)) {
            release.add(delta,weight);
            d.tail+=delta*weight;
        } else body.add(delta,weight);
        image.add(std::hypot(u.side-v.side,.5*(u.balance-v.balance)),weight);
        d.width+=(u.side-v.side)*weight;
        if (t>4800 && t<test.firstOff) motion.add(delta-previous,weight);
        previous=delta;
        t+=n;
    }
    double lastColour=0;
    // Time-resolved harmonic balance. Give the first 100 ms an audible
    // vote even when a long steady sustain follows it.
    for (int t=0;t+window<=test.length;t+=hop) {
        const auto* x=a.samples.data()+t;
        const auto* y=b.samples.data()+t;
        const double weight=std::min(1.,4*std::min(Energy(x,window,a.power).level,Energy(y,window,b.power).level));
        if (weight<.025) continue;
        const auto left=fft.analyse(x), right=fft.analyse(y);
        double h=0, moment=0, texture=0;
        for (size_t i=0;i<bands;++i) {
            const double diff=left[i]-right[i];
            h+=diff*diff;
            moment+=(left[i]+right[i])*diff*static_cast<double>(i);
            const double level=std::log((.006+left[i])/(.006+right[i]));
            texture+=level*level;
        }
        colour.add(std::sqrt(.5*h+.035*texture/bands),weight*(t<4800 ? 4 : 1));
        if (t>4800 && t+window<test.firstOff) {
            const Period px(x), py(y);
            tuning.add(px.cents-py.cents,weight*px.confidence*py.confidence);
            variation.add(moment-lastColour,weight);
        }
        lastColour=moment;
        d.signedTone+=moment*weight;
    }
    d.timbre=colour.get()/.066;
    d.shape=std::max({attack.get()/.23,body.get()/.17,release.get()/.27});
    d.periodic=tuning.weights>6 ? tuning.get()/9. : 0;
    d.colourShift=variation.get()/.7;
    d.movement=std::max({motion.get()/.12,d.periodic,d.colourShift});
    d.space=image.get()/.085;
    return d;
}

double recipe(const Patch& a,const Patch& b,int stage) {
    double error=0;
    for (size_t i=0;i<paramCount;++i) {
        if (sameStep(a[i],b[i]) || !isOpen(i,stage) || !(audible(a,i) || audible(b,i))) continue;
        // An unplugged matrix row cannot give away a difference.
        bool unused=false;
        for (auto row : routes)
            if ((row.source==i || row.destination==i || row.amount==i) &&
                !routeLive(a,row) && !routeLive(b,row)) unused=true;
        if (unused) continue;
        const double delta=isChoice(i) ? 1. : std::abs(toDial(i,a[i])-toDial(i,b[i]));
        error+=delta*delta;
    }
    return 1/(1+std::sqrt(error));
}

// The audio alone decides whether there is a difference. Use the live
// performance controls to choose a revealing gesture for that difference.
// For instance, an idle wheel and a single note cannot demonstrate a
// wheel-only route or the way overlapping keys behave.
std::string cue(const Distance& d,const Patch& a,const Patch& b) {
    const auto changed=[&](size_t i) { return !sameStep(a[i],b[i]) && (audible(a,i) || audible(b,i)); };
    for (const auto& r : routes) {
        if (!changed(r.source) && !changed(r.destination) && !changed(r.amount)) continue;
        const auto uses=[&](int source) {
            return (routeLive(a,r) && static_cast<int>(a[r.source])==source) ||
                   (routeLive(b,r) && static_cast<int>(b[r.source])==source);
        };
        if (uses(fromWheel)) return "Hold a chord. Sweep the wheel slowly and listen to what comes forward.";
        if (uses(fromPressure)) return "Hold the note and press a little harder. Compare how the sound responds.";
        if (uses(fromVelocity)) return "Play the same note softly and firmly. Compare what changes between strikes.";
        if (uses(fromAmpEnv) || uses(fromFilterEnv))
            return "Strike a key again. Listen for a change that happens just as the sound arrives.";
    }
    if (changed(mode) || changed(glide))
        return "Hold a key and press a higher one. Listen to the journey between the notes.";
    if (changed(velAmp) || changed(velCut))
        return "Play the same note softly and firmly. Compare the contrast between strikes.";
    if ((changed(delayTime) || changed(delayDiv) || changed(delayFeedback) || changed(delayMix)) && d.shape>.8)
        return "Play a short note and lift your hand. Listen to the gaps in what follows.";
    if (changed(ampR) && d.shape>=1 && std::abs(d.tail)>3)
        return d.tail>0 ? "Lift your finger. More of your sound stays behind."
                        : "Lift your finger. More of the target stays behind.";
    if (changed(ampS) && d.shape>=1)
        return "Hold the note right through. Listen to how much sound stays under your finger.";
    if (changed(ampA) && d.shape>=1 && std::abs(d.onset)>2)
        return d.onset>0 ? "Strike the key again. Yours steps forward more at the start."
                         : "Strike the key again. Yours hangs back at the start.";
    if (changed(filterD) && !changed(filterA) && !changed(filterS) && !changed(envAmount) &&
        a[envAmount]>0 && sameStep(a[cutoff],b[cutoff]) && sameStep(a[wave1],b[wave1]))
        return a[filterD]>b[filterD] ? "Listen after the strike. Yours stays bright for longer."
                                     : "Listen after the strike. The target stays bright for longer.";
    if (changed(filterA) || changed(filterD) || changed(envAmount))
        return "Follow the brightness from the strike into the held note. When does it peak?";
    if (d.space>=d.worst())
        return d.width>0 ? "Listen in headphones. Yours spreads further to the sides."
                         : "Listen in headphones. The target spreads further to the sides.";
    if (changed(lfo2Cut) || changed(lfo2Amp))
        return "Hold a note. Follow the brightness, then the loudness. Which one moves?";
    if (changed(lfo1Width))
        return "Hold a low note and listen for the upper harmonics swelling and fading.";
    if (changed(fine2) || changed(detune) || changed(unison))
        return "Hold a note. Listen for a ripple inside the sound and how fast it beats.";
    if (changed(noiseLevel) || changed(noiseColour))
        return "Listen behind the pitched note. How much air can you hear?";
    if (changed(subLevel) || changed(subOct))
        return "Play in the middle of the keyboard. Compare the weight beneath the note.";
    if (d.periodic>1 && d.periodic>=.65*d.worst())
        return "Hold a low key. Listen for the pitch moving against a steady note.";
    if (d.movement>=d.worst() || (d.colourShift>1 && d.colourShift>=.45*d.timbre))
        return "Hold a key down. Listen to the speed and depth of the movement.";
    if (changed(wave1) || changed(width1))
        return "Hold a low note. Listen for the difference between a hollow sound and a full one.";
    if (changed(wave2) || changed(coarse2))
        return "Hold a low note. Can you pick out another pitch above or below it?";
    if (d.timbre>=d.worst()) {
        if (std::abs(d.signedTone)<3) return "Hold a low key. Listen for the upper notes hiding in the sound.";
        return d.signedTone>0 ? "Hold a low key. Yours carries more brightness above the note."
                              : "Hold a low key. The target carries more brightness above the note.";
    }
    if (std::abs(d.tail)>std::abs(d.onset) && std::abs(d.tail)>3)
        return d.tail>0 ? "Lift your finger. More of your sound stays behind."
                        : "Lift your finger. More of the target stays behind.";
    if (std::abs(d.onset)>2)
        return d.onset>0 ? "Strike the key again. Yours steps forward more at the start."
                         : "Strike the key again. Yours hangs back at the start.";
    return "Play softly, then firmly. Listen to how the sound settles as you hold it.";
}
} // namespace

Score compare(const Patch& first,const Patch& second,int stage) {
    Score result;
    result.cue="This pair needs a longer listen or a clearer signal.";
    if (stage<1 || stage>stageCount) return result;
    for (size_t i=0;i<paramCount;++i)
        if (!std::isfinite(first[i]) || !std::isfinite(second[i])) return result;
    auto a=effective(first,stage), b=effective(second,stage);
    a[output]=b[output]=0;
    result.parameters=recipe(a,b,stage);
    const Probe probe(a,b,stage);
    if (probe.shortTest) return result;
    Engine engine;
    engine.prepare(rate);
    const Spectrum fft;
    const auto random=[](const Patch& p) {
        return p[noiseLevel]>0 || isDestination(p,toNoise) ||
               (static_cast<int>(p[lfo1Wave])==lfoHold && audible(p,lfo1Wave)) ||
               (static_cast<int>(p[lfo2Wave])==lfoHold && audible(p,lfo2Wave));
    };
    const size_t trials=random(a) || random(b) ? 3 : 1;
    std::array<Distance,3> data {};
    for (size_t i=0;i<trials;++i) {
        const auto seed=static_cast<uint32_t>(101+571*i);
        const Take x(engine,probe,a,seed),y(engine,probe,b,seed);
        if (!x.ok || !y.ok) return result;
        data[i]=measure(x,y,probe,fft);
    }
    if (trials>1) std::sort(data.begin(),data.end(),[](auto x,auto y){ return x.worst()<y.worst(); });
    const auto& d=data[trials/2];
    const auto similarity=[](double difference) { return 1/(1+.25*difference); };
    result.tone=similarity(d.timbre);
    result.shape=similarity(d.shape);
    result.movement=similarity(d.movement);
    result.space=similarity(d.space);
    result.sound=similarity(d.worst());
    result.levelDb=d.levelDb;
    result.uncertainty=similarity(data.front().worst())-similarity(data[trials-1].worst());
    if (data.front().worst()<=1 && data[trials-1].worst()>1 && result.uncertainty>.05) {
        result.cue="The sound varies between strikes. Listen across several notes.";
        return result;
    }
    result.valid=true;
    result.match=d.worst()<=1;
    result.cue=result.match ? "The sounds agree across the keyboard. Try them in a chord." : cue(d,a,b);
    return result;
}

} // namespace whittle
