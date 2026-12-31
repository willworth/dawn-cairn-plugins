#include "Whittle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <vector>

namespace whittle {
namespace {
using dawn::Frame;
using dawn::lerp;
using dawn::unit;
using dawn::Random;

// These comparisons detect writes to cached settings, including the final
// sample of a ramp. Even a one-step change must invalidate the cache.
constexpr std::equal_to<float> sameValue {};
constexpr int maxKeys = 16;
constexpr int stride = 8;
constexpr float pi = std::numbers::pi_v<float>;
constexpr auto& beats=divisionBeats;

inline Frame scale(Frame f, float a) { return {f.l * a, f.r * a}; }
inline Frame mix(Frame a, Frame b, float t) { return {lerp(a.l,b.l,t), lerp(a.r,b.r,t)}; }
inline float saturate(float x) { return x / std::sqrt(1.f + x*x); }
inline float softDrive(float x, float driveGain) {
    // At unity the signal path is clean. As the input is pushed, the
    // top rounds and the quiet part of a note keeps more of its body.
    const float y = (driveGain - 1.f) * x;
    return x * (.68f*driveGain+.32f) / std::sqrt(1.f + y*y);
}

// Four detuned oscillator pairs in parallel. Apple Clang lowers these
// operations to 128-bit NEON. Empty lanes have zero gain in the mixer.
using V = float __attribute__((ext_vector_type(4)));
inline V vmin(V x, V y) { return __builtin_elementwise_min(x,y); }
inline V vmax(V x, V y) { return __builtin_elementwise_max(x,y); }
inline V abs4(V x) { return __builtin_elementwise_abs(x); }
inline float sum(V x) { return (x[0]+x[2]) + (x[1]+x[3]); }
inline bool any(V x) { return x[0]>=1 || x[1]>=1 || x[2]>=1 || x[3]>=1; }

template<class T> inline T sinus(T p) {
    // Reflect into the central half-turn for the odd Taylor polynomial.
    const T q = (p < .25f) ? p : ((p < .75f) ? (.5f-p) : (p-1.f));
    const T x = q * (2*pi), a = x*x;
    return x * (1.f + a*(-1.f/6 + a*(1.f/120 + a*(-1.f/5040 + a*(1.f/362880 - a/39916800)))));
}

inline float wave(int shape, float p, float w) {
    switch (shape) {
        case 0: return 2*p-1;
        case 1: return 2*((p < w ? 1.f : 0.f) - w);
        case 2: return 1-4*std::abs(p-.5f);
        default: return sinus(p);
    }
}

// One crossing at a fractional sample in [0,1]. The first half corrects
// the current sample, the second is carried to the next tick. A step
// integrates to a quadratic PolyBLEP, a slope break to a cubic PolyBLAMP.
struct Edge {
    float here = 0, next = 0;
    void add(float t, float step, float bend = 0) {
        const float u = 1-t;
        here += u*u*(.5f*step + (bend/6)*u);
        next += t*t*(-.5f*step + (bend/6)*t);
    }

    // Only the lane in which a master wraps needs this split-interval path.
    // Count natural slave crossings on both sides of the reset too.
    void segment(int shape, float start, float stop, float p, float d, float w, float dw) {
        const float end = p + d*(stop-start);
        if (end >= 1) {
            const float t = start+(1-p)/d;
            if (shape == 0) add(t,-2);
            if (shape == 1) add(t, 2);
            if (shape == 2) add(t, 0,8*d);
        }
        if (shape == 1) {
            const float x = p-w-dw*start, y = end-w-dw*stop;
            if (x < 0 && y >= 0) add(start-x/(d-dw),-2);
            if (x >= 0 && y < 0) add(start-x/(d-dw), 2);
            if (y >= 1) add(start+(1-x)/(d-dw),-2);
        }
        if (shape == 2 && p < .5f && end >= .5f) add(start+(.5f-p)/d,0,-8*d);
    }
    void reset(int shape, float t, float p, float d, float w, float dw) {
        segment(shape,0,t,p,d,w,dw);
        const float q = p+t*d, old = q >= 1 ? q-1 : q, width = w+dw*t;
        float bend = 0;
        if (shape == 2 && old >= .5f) bend = 8*d;
        if (shape == 3) bend = 2*pi*d*(1-std::cos(2*pi*old));
        add(t, wave(shape,0,width)-wave(shape,old,width),bend);
        segment(shape,t,1,0,d,w,dw);
    }
};

struct Osc {
    V phase {}, residue {}, rounding {};
    float width = .5f;

    V tick(int shape, V d, float widthEnd, bool synced = false,
           V masterEnd = {}, V masterStep = {}) {
        // Compensated phase addition keeps low, detuned notes in tune at
        // high sample rates without widening four lanes to double precision.
        const V p = phase, inc = d-rounding, end = p+inc, wrapped = end-1.f;
        rounding=(end-p)-inc;
        phase = (end >= 1.f) ? wrapped : end;
        const float dw = widthEnd-width;
        V raw, now {}, after {};
        if (shape == 3) {
            raw = sinus(p);
        } else if (shape == 2) {
            raw = 1.f-4.f*abs4(p-.5f);
            const V half = (p < .5f) ? end-.5f : wrapped;
            const V u = vmax(half/d, 0.f);
            const V t = (half >= 0.f) ? 1.f-u : V{};
            const V c = ((p < .5f) ? -d : d)*(8.f/6);
            now = c*u*u*u;
            after = c*t*t*t;
        } else {
            const V u = vmax(wrapped/d, 0.f);
            const V t = (wrapped >= 0.f) ? 1.f-u : V{};
            if (shape == 0) {
                raw = 2.f*p-1.f;
                now = -u*u;
                after = t*t;
            } else {
                raw = ((p < width) ? V{2,2,2,2} : V{})-2.f*width;
                now = u*u;
                after = -t*t;
                // The trailing edge moves at d - dWidth. A fast sweep may
                // overtake the phasor or intersect just after a wrap.
                const V x = p-width, y = end-widthEnd, speed = d-dw;
                const V sign = (((x < 0.f) & (y >= 0.f)) | (y >= 1.f))
                             ? V{-1,-1,-1,-1} : (((x >= 0.f) & (y < 0.f)) ? V{1,1,1,1} : V{});
                const V z = vmin(abs4((y >= 1.f ? y-1.f : y))/vmax(abs4(speed),1.e-12f),1.f);
                now += sign*z*z;
                after -= sign*(1.f-z)*(1.f-z);
            }
        }
        if (synced && any(masterEnd)) {
            for (int j = 0; j < 4; ++j) if (masterEnd[j] >= 1) {
                const float t = unit(1-(masterEnd[j]-1)/masterStep[j]);
                Edge e;
                e.reset(shape,t,p[j],d[j],width,dw);
                now[j] = e.here;
                after[j] = e.next;
                phase[j] = (1-t)*d[j];
                rounding[j] = 0;
            }
        }
        width = widthEnd;
        const V out = raw+residue+now;
        residue = after;
        return out;
    }
};

// The ladder's four trapezoidal sections reduce to y4 = G^4 u + S.
// Solve y4 + k G^4 sat(y4) = G^4 x + S before committing any states.
// Its derivative is >= 1. Three bounded Newton steps, no delayed feedback.
struct Filter {
    float a=0, b=0, c=0, d=0;
    float ladder(float x, float G, float k, bool steep) {
        const float g2=G*G, g4=g2*g2, h=1-G;
        if (k > 0) {
            const float rhs = g4*x + h*(d+G*(c+G*(b+G*a)));
            const float kg = k*g4;
            float y = rhs/(1+kg);
            for (int i=0; i<3; ++i) {
                const float r = 1/std::sqrt(1+y*y);
                const float delta = (y+kg*y*r-rhs)/(1+kg*r*r*r);
                y -= delta;
                if (std::abs(delta) < .00001f) break;
            }
            x -= k*saturate(y);
        }
        const float y1 = G*x+h*a, y2 = G*y1+h*b, y3 = G*y2+h*c, y4 = G*y3+h*d;
        a = 2*y1-a; b = 2*y2-b; c = 2*y3-c; d = 2*y4-d;
        return steep ? y4 : y2;
    }
    static float section(float x, float g, float damping, int out, float& s, float& t) {
        const float hp = (x-(damping+g)*s-t)/(1+g*(damping+g));
        const float bp = s+g*hp, lp = t+g*bp;
        s = 2*bp-s; t = 2*lp-t;
        return out == 0 ? lp : (out == 1 ? bp : hp);
    }
    float svf(float x, float g, float damping, bool steep, int out) {
        // Nonlinear loss at large integrator energy bounds a small negative
        // damping setting. The second section is passive even at maximum Q.
        const float energy = a*a + b*b;
        const float loss = damping + std::min(.95f, .5f*energy);
        const float y = section(x,g,loss,out,a,b);
        return steep ? section(y,g,1.414214f,out,c,d) : y;
    }
    bool sane() const {
        return std::abs(a)<64 && std::abs(b)<64 && std::abs(c)<64 && std::abs(d)<64;
    }
};

struct Envelope {
    enum Phase { idle, rising, falling, holding, releasing } phase = idle;
    float value = 0, from = 0;
    double pos = 0;
    void gate(Phase next) {
        from = value;
        phase = next;
        pos = 0;
    }
    float tick(const float* times, float ms) {
        switch (phase) {
            case idle: return 0;
            case rising:
                pos += ms/times[0];
                value = lerp(from,1,unit(static_cast<float>(pos)));
                if (pos >= 1) gate(falling);
                break;
            case holding: value = times[2]; break;
            case falling: case releasing: {
                const bool closing = phase == releasing;
                pos += ms/times[closing ? 3 : 1];
                const float u = 1-unit(static_cast<float>(pos));
                const float target = closing ? 0 : times[2];
                value = lerp(target,from,u*u*u);
                if (pos >= 1) gate(closing ? idle : holding);
                break;
            }
        }
        return value;
    }
};

struct Lfo {
    double phase = 0;
    Random rng;
    float sample = 0, smoothed = 0;
    double age = 0;
    void trigger() { phase = age = 0; sample = rng.bipolar(); }
    float tick(int shape, double step, float ms, float fade) {
        const float p = static_cast<float>(phase);
        float y = 0;
        switch (shape) {
            case 0: y = sinus(p); break;
            case 1: y = 1-4*std::abs(p-.5f); break;
            case 2: y = 2*p-1; break;
            case 3: y = p < .5f ? 1 : -1; break;
            default: y = sample; break;
        }
        phase += step;
        if (phase >= 1) { phase -= 1; sample = rng.bipolar(); }
        age = std::min(age+ms, 11000.);
        // Keep square and S&H edges quick without instantaneous gain jumps.
        smoothed += std::min(1.f, ms*2.f)*(y-smoothed);
        return smoothed*(fade > 0 ? unit(static_cast<float>(age)/fade) : 1);
    }
};

// A 65-tap linear-phase halfband. Drop the zero taps and fold symmetry.
// The two phases consume exactly one host frame, with 16 frames of delay.
struct Down {
    std::array<float,16> h {};
    std::array<Frame,64> data {};
    size_t pos = 0;
    void design() {
        float total = 0;
        for (size_t i=0; i<16; ++i) {
            const float m = static_cast<float>(2*i+1);
            const float w = .42f + .5f*std::cos(pi*m/32) + .08f*std::cos(pi*m/16);
            total += h[i] = (i%2 ? -1.f : 1.f)*w/(pi*m);
        }
        for (auto& f : h) f *= .25f/total;
    }
    void push(Frame f) { pos = (pos+1)&63; data[pos] = f; }
    Frame read() const {
        const size_t centre = pos+32;
        Frame result = scale(data[centre&63],.5f);
        for (size_t i=0; i<16; ++i) {
            const auto x=data[(centre-2*i-1)&63], y=data[(centre+2*i+1)&63];
            result.l += (x.l+y.l)*h[i];
            result.r += (x.r+y.r)*h[i];
        }
        return result;
    }
};

struct Line {
    std::vector<Frame> data;
    int pos = 0, filled = 0;
    void clear() { pos = filled = 0; } // no buffer-sized work at reset
    void prepare(int count) { data.resize(static_cast<size_t>(count)+4); clear(); }
    void put(Frame a) {
        data[static_cast<size_t>(pos)] = a;
        const int size = static_cast<int>(data.size());
        if (++pos == size) pos = 0;
        if (filled < size) ++filled;
    }
    Frame tap(float samples) const {
        const int n = static_cast<int>(samples);
        if (n > filled) return {};
        int i = pos-n;
        const int size = static_cast<int>(data.size());
        if (i<0) i+=size;
        const Frame b = n==filled ? Frame{} : data[static_cast<size_t>(i==0 ? size-1 : i-1)];
        return mix(data[static_cast<size_t>(i)],b,samples-static_cast<float>(n));
    }
};

struct Effects {
    Line ensemble, delay;
    int chorusLeft=0, echoLeft=0;
    float rate=48000, head=0, other=0, target=0, blend=1, pole=1;
    float lastTone=0;
    double phase=0;
    Frame colour {};
    void clear() {
        ensemble.clear(); delay.clear();
        chorusLeft=echoLeft=0;
        phase=head=other=target=0;
        blend=1;
        colour={};
    }
    void prepare(float sr) {
        rate=sr;
        ensemble.prepare(static_cast<int>(.04f*sr));
        delay.prepare(static_cast<int>(8*sr));
        lastTone=0;
        clear();
    }
    bool busy() const { return chorusLeft>0 || echoLeft>0; }
    void set(float time, float hz) {
        target=std::clamp(rate*time, 1.f, rate*8);
        if (head <= 0) head=other=target;
        if (!sameValue(hz,lastTone)) {
            pole=dawn::cutoff(rate,std::min(.46f*rate,hz));
            lastTone=hz;
        }
    }
    Frame tick(Frame x, const Patch& p) {
        if (p[chorusMix] > 0) {
            const float t=static_cast<float>(phase);
            const float excursion=.004f*p[chorusDepth];
            const float a=ensemble.tap(rate*(.013f+excursion*sinus(t))).l;
            const float b=ensemble.tap(rate*(.015f+excursion*sinus(t<.75f ? t+.25f : t-.75f))).r;
            phase+=p[chorusRate]/rate;
            if (phase>=1) phase-=1;
            ensemble.put(x);
            if (x.peak()>.00001f) chorusLeft=static_cast<int>(rate*.021f);
            else if (chorusLeft>0) --chorusLeft;
            x=mix(x,{a,b},.5f*p[chorusMix]);
        } else { ensemble.clear(); chorusLeft=0; }
        if (p[delayMix] <= 0) {
            delay.clear(); colour={}; echoLeft=0;
            head=other=target; blend=1;
            return x;
        }
        // Retarget only when the previous pair of read heads has settled.
        if (blend>=1 && std::abs(target-head)>.01f) {
            other=target; blend=0;
        }
        Frame wet=delay.tap(head);
        if (blend<1) {
            wet=mix(wet,delay.tap(other),dawn::smooth(blend));
            blend+=50/rate;
            if (blend>=1) head=other;
        }
        dawn::follow(colour.l,wet.l,pole);
        dawn::follow(colour.r,wet.r,pole);
        const float k=p[delayFeedback];
        const bool ping=p[pingPong]>.5f;
        const Frame feed=ping ? Frame{.5f*(x.l+x.r)+k*colour.r,k*colour.l}
                              : Frame{x.l+k*colour.l,x.r+k*colour.r};
        const Frame stored {saturate(feed.l),saturate(feed.r)};
        delay.put(stored);
        if (stored.peak()*p[delayMix]>.00001f)
            echoLeft=static_cast<int>(std::max(head,other))+3;
        else if (echoLeft>0) --echoLeft;
        return mix(x,colour,p[delayMix]);
    }
};

struct Channel {
    bool pedal = false;
    float bend = 0, wheel = 0, pressure = 0;
};
struct HeldKey {
    uint64_t age = 0;
    float velocity = 0;
};

struct Control {
    V delta1 {}, delta2 {}, left {}, right {}, fade1 {}, fade2 {};
    float widthA=.5f, widthB=.5f, levelB=0, air=0, push=1;
    float g=0, dg=0, q=0, dq=0, gain=1, dgain=0, l=1, r=1, dl=0, dr=0, cut=0, hz=0;
    float dwA=0, dwB=0;
};
struct Voice {
    Osc one, two, sub;
    Random noise;
    Envelope amp, contour;
    Filter filterL, filterR;
    Control ctrl;
    uint64_t age=0;
    int key=-1;
    size_t channel=0;
    bool down=false, sustained=false, fresh=true;
    float vel=0, note=0, target=0, pitchStep=0;
    int remaining=0;
    float pinkA=0,pinkB=0,pinkC=0,cross=0;
    Frame dc {}, last {};
    bool held() const { return down || sustained; }
    float hiss(bool pink) {
        const float w=noise.bipolar();
        if (!pink) return w;
        pinkA=.99765f*pinkA+w*.099046f;
        pinkB=.963f*pinkB+w*.296516f;
        pinkC=.57f*pinkC+w*1.052692f;
        return .34f*(pinkA+pinkB+pinkC+.1848f*w);
    }
    void release() {
        down=sustained=false;
        if (amp.phase!=Envelope::releasing) {
            amp.gate(Envelope::releasing);
            contour.gate(Envelope::releasing);
        }
    }
};

} // namespace

struct Engine::Impl {
    float rate=48000, internal=96000, ms=1000.f/48000, bpm=120;
    float dcPole=0, master=1, bleedStep=0;
    int factor=2, count=0, tail=0;
    bool initial=true, smoothing=false;
    uint64_t serial=0, clock=0, errors=0;
    uint32_t strikes=0;
    uint32_t seed=1;
    Patch p=defaults(), goal=p;
    std::array<Voice,maxKeys> keys {};
    std::array<Channel,16> channels {};
    std::array<HeldKey,128*16> held {};
    Frame bleed {};
    Effects fx;
    Down lowpass, analyser;
    Lfo one, two;
    float pre=0,post=0,pitch=0,cut=0,peak=0;
    float first=0,second=0,logCut=0,lag=0,lagFast=0;
    V offset {}, unisonL {}, unisonR {};
    int routeCount=0;
    Route activeRows[routes.size()] {};

    void prepare(double sr) {
        rate=std::isfinite(sr) ? static_cast<float>(std::clamp(sr,8000.,384000.)) : 48000.f;
        factor=rate<=50000 ? 2 : 1;
        internal=rate*static_cast<float>(factor);
        ms=1000/rate;
        fx.prepare(rate);
        lowpass.design();
        analyser.design();
        dcPole=dawn::cutoff(internal,5);
        lag=dawn::coefficient(rate/stride,.006f);
        lagFast=dawn::coefficient(rate/stride,.002f);
        bleedStep=dawn::coefficient(rate,.0008f);
        clear(1);
    }
    void clear(uint32_t s) {
        keys={}; held={}; channels={};
        seed=s ? s : 1;
        clock=serial=errors=0;
        strikes=0;
        count=tail=0; bleed={};
        pre=post=pitch=cut=peak=0;
        lowpass.data={}; lowpass.pos=0;
        analyser.data={}; analyser.pos=0;
        fx.clear();
        one={}; two={};
        one.rng.seed=seed*0x85ebca6bu;
        two.rng.seed=seed*0x9e3779b9u;
        one.trigger(); two.trigger();
        initial=true;
        smoothing=false;
    }
    void controls() {
        if (smoothing) {
            smoothing=false;
            for (size_t i=0;i<paramCount;++i) {
                if (sameValue(goal[i],p[i])) continue;
                const float speed=i==cutoff ? lagFast : lag;
                if (std::abs(goal[i]-p[i])<.000005f*(specs[i].hi-specs[i].lo)) p[i]=goal[i];
                else { dawn::glide(p[i],goal[i],speed); smoothing=true; }
            }
        }
        const float delaySeconds=p[delayDiv]>0 ? beats[static_cast<size_t>(p[delayDiv])]*60/bpm : p[delayTime]*.001f;
        fx.set(delaySeconds,p[tone]);
        master=dawn::dbGain(p[output]);
        logCut=std::log2(p[cutoff]);
        const int n=static_cast<int>(p[unison]);
        const float norm=1/std::sqrt(static_cast<float>(n));
        for (int i=0;i<4;++i) {
            const float pos=n>1 && i<n ? 2.f*static_cast<float>(i)/static_cast<float>(n-1)-1 : 0;
            offset[i]=pos;
            unisonL[i]=i<n ? norm*std::sqrt(1-pos*p[spread]) : 0;
            unisonR[i]=i<n ? norm*std::sqrt(1+pos*p[spread]) : 0;
        }
        routeCount=0;
        for (auto r : routes) if (routeLive(p,r)) activeRows[routeCount++]=r;
    }
    void update(const Patch& patch,double tempo) {
        bpm=(std::isfinite(tempo) && tempo>0) ? static_cast<float>(std::clamp(tempo,1.,999.)) : 120;
        const auto oldMode=p[mode], oldModel=p[filterModel];
        const auto changed=[&](size_t i) { return !sameValue(p[i],patch[i]); };
        const bool switching=!initial && (changed(filterModel) || changed(slope) || changed(wave1) ||
            changed(wave2) || changed(unison) || changed(response) || changed(octave1));
        for (size_t i=0;i<paramCount;++i) {
            const auto& spec=specs[i];
            const float value=std::clamp(dawn::clean(patch[i],spec.initial),spec.lo,spec.hi);
            const bool choice=isWhole(i);
            goal[i]=choice ? std::round(value) : value;
            if (initial || choice || i==delayTime) p[i]=goal[i];
            if (!sameValue(goal[i],p[i])) smoothing=true;
        }
        if (initial) { initial=false; controls(); }
        // A switch changes topology in one tick. Fade the old contribution
        // down and the replacement up, without resetting note or pedal state.
        if (switching) for (auto& v : keys) if (v.key>=0) {
            bleed.l+=v.last.l*(1-v.cross);
            bleed.r+=v.last.r*(1-v.cross);
            v.cross=1;
        }
        if (!sameValue(p[filterModel],oldModel)) for (auto& v : keys) {
            v.filterL={}; v.filterR={}; v.fresh=true;
        }
        if (!sameValue(p[mode],oldMode) && p[mode]>0) {
            Voice* last=nullptr;
            for (auto& v : keys) if (v.held() && (!last || v.age>last->age)) last=&v;
            if (last && last!=&keys.front()) std::swap(*last,keys.front());
            for (size_t i=1;i<maxKeys;++i) if (keys[i].key>=0) keys[i].release();
        }
    }

    void retire(Voice& v) {
        if (v.key<0) return;
        bleed.l+=v.last.l*(1-v.cross); bleed.r+=v.last.r*(1-v.cross);
        v={};
        --count;
    }
    void strike(size_t ch, int key, float velocity, bool returning=false) {
        if (!returning) ++strikes;
        const bool mono=p[mode]>.5f;
        bool overlap=false;
        float previous=static_cast<float>(key);
        uint64_t latest=0;
        Voice* slot=nullptr;
        for (auto& v : keys) {
            if (v.key<0) { if (!slot) slot=&v; continue; }
            if (v.held()) {
                overlap=true;
                if (v.age>latest) { previous=v.note; latest=v.age; }
                if (!mono && v.key==key && v.channel==ch) v.release();
            }
        }
        if (mono) slot=&keys.front();
        if (!slot) {
            slot=&*std::min_element(keys.begin(),keys.end(),[](const Voice& a,const Voice& b) {
                if (a.held()!=b.held()) return !a.held();
                if (!a.held() && !sameValue(a.amp.value,b.amp.value)) return a.amp.value<b.amp.value;
                return a.age<b.age;
            });
        }
        Voice& v=*slot;
        const bool legato=p[mode]>1.5f && v.held();
        if (!legato) {
            retire(v);
            ++count;
            v.one.width=p[width1]; v.two.width=p[width2];
            // Deliberate phase offsets make unison audible even at a narrow
            // spread. Osc1 and Osc2 share a phase origin for coherent tuning.
            // Start on the nearer edge of a narrow pulse. Complementary duty
            // cycles on their own then differ only by polarity.
            const auto start=[](float shape, float width) {
                const V initialPhase=V{0,.23f,.69f,.83f}+((static_cast<int>(shape)==pulse && width>.5f) ? width : 0.f);
                return initialPhase>=1.f ? initialPhase-1.f : initialPhase;
            };
            v.one.phase=start(p[wave1],p[width1]);
            v.two.phase=start(p[wave2],p[width2]);
            v.noise.seed=seed ^ (strikes*0x9e3779b9u);
            if (!v.noise.seed) v.noise.seed=1;
            v.amp.gate(Envelope::rising); v.contour.gate(Envelope::rising);

        }
        v.age=++serial;
        v.key=key; v.channel=ch; v.vel=velocity;
        v.down=true; v.sustained=false;
        v.target=static_cast<float>(key);
        v.remaining=overlap ? static_cast<int>(p[glide]/ms) : 0;
        v.note=v.remaining ? previous : v.target;
        v.pitchStep=v.remaining ? (v.target-previous)/static_cast<float>(v.remaining) : 0;
        v.fresh=true;
        if (!returning) held[128*ch+static_cast<size_t>(key)]={v.age,velocity};
        if (static_cast<int>(p[lfo1Reset])==eachKey || (static_cast<int>(p[lfo1Reset])==firstKey && !overlap)) one.trigger();
        if (static_cast<int>(p[lfo2Reset])==eachKey || (static_cast<int>(p[lfo2Reset])==firstKey && !overlap)) two.trigger();
    }
    void lift(size_t ch, int key) {
        held[128*ch+static_cast<size_t>(key)]={};
        if (p[mode]>0 && keys[0].channel==ch && keys[0].key==key && keys[0].down) {
            size_t best=0;
            for (size_t i=1;i<held.size();++i)
                if (held[i].age>held[best].age) best=i;
            if (held[best].age) {
                strike(best/128,static_cast<int>(best%128),held[best].velocity,true);
                return;
            }
        }
        for (auto& v : keys) if (v.channel==ch && v.key==key && v.down) {
            v.down=false;
            if (channels[ch].pedal) v.sustained=true;
            else v.release();
        }
    }
    void event(dawn::Event e) {
        const size_t ch=static_cast<size_t>(e.kind&15);
        const int status=e.kind&240;
        const int x=std::clamp(e.a,0,127), y=std::clamp(e.b,0,127);
        auto& m=channels[ch];
        if (status==0x90 && y>0) strike(ch,x,static_cast<float>(y)/127);
        else if (status==0x80 || status==0x90) lift(ch,x);
        else if (status==0xe0) m.bend=static_cast<float>(x+128*y-8192)/8192;
        else if (status==0xd0) m.pressure=static_cast<float>(x)/127;
        else if (status==0xb0) {
            if (x==1) m.wheel=static_cast<float>(y)/127;
            if (x==64 || x==121) {
                if (x==121) m={};
                else m.pedal=y>=64;
                if (!m.pedal) for (auto& v : keys) if (v.channel==ch && v.sustained) v.release();
            }
            if (x==120 || x==123) {
                for (size_t i=0;i<128;++i) held[ch*128+i]={};
                for (auto& v : keys) if (v.key>=0 && v.channel==ch) {
                    if (x==120) retire(v);
                    else v.release();
                }
                if (x==120 && count==0) {
                    bleed={}; fx.clear(); lowpass.data={}; analyser.data={}; tail=0;
                    pre=post=pitch=cut=peak=0;
                }
            }
        }
    }

    void modulate(Voice& v) {
        auto& c=v.ctrl;
        const auto& m=channels[v.channel];
        float add[destinationCount] {};
        if (routeCount) {
            const float sources[]={0,first,second,v.contour.value,v.amp.value,v.vel,
                                   std::clamp((v.note-60)/60,-1.f,1.f),m.wheel,m.pressure};
            for (int i=0;i<routeCount;++i) {
                const auto& r=activeRows[i];
                const auto dest=static_cast<size_t>(p[r.destination]);
                add[dest]+=p[r.amount]*sources[static_cast<size_t>(p[r.source])]*fullScale[dest];
            }
        }
        const float common=v.note+m.bend*p[bendRange]+first*p[lfo1Pitch]+add[toPitch];
        c.hz=dawn::hz(69)*std::exp2((common-69)/12+p[octave1]);
        const float other=440*std::exp2((common-69+p[coarse2]+p[fine2]*.01f)/12+add[toPitch2]/12);
        const float cents=std::clamp(p[detune]+add[toDetune],0.f,50.f);
        const V z=offset*(cents*(.69314718f/1200));
        const V ratio=1.f+z*(1.f+z*(.5f+z*(1.f/6)));
        const V d1=ratio*(c.hz/internal), d2=ratio*(other/internal);
        c.delta1=vmin(vmax(d1,1.e-9f),.49f);
        c.delta2=vmin(vmax(d2,1.e-9f),.49f);
        const float os=static_cast<float>(factor);
        c.fade1=vmax(0.f,vmin(1.f,(.49f-d1*os)*20.f));
        c.fade2=vmax(0.f,vmin(1.f,(.49f-d2*os)*20.f));
        c.left=unisonL; c.right=unisonR;
        const float samples=static_cast<float>(stride*factor);
        const auto ramp=[&](float& x,float& dx,float next) {
            if (v.fresh) x=next;
            dx=(next-x)/samples;
        };
        ramp(c.widthA,c.dwA,std::clamp(p[width1]+first*p[lfo1Width]+add[toWidth1],.05f,.95f));
        ramp(c.widthB,c.dwB,std::clamp(p[width2]+add[toWidth2],.05f,.95f));
        c.levelB=unit(p[level2]+add[toLevel2]);
        c.air=unit(p[noiseLevel]+add[toNoise]);
        c.push=dawn::dbGain(std::clamp(p[drive]+add[toDrive],0.f,24.f));
        const float oct=logCut+(v.note-60)*p[keyTrack]/12 + p[envAmount]*v.contour.value
                      + p[lfo2Cut]*second + p[velCut]*(v.vel-1) + add[toCutoff];
        c.cut=std::clamp(std::exp2(oct),20.f,std::min(20000.f,.45f*rate));
        const float g=std::tan(pi*c.cut/internal);
        const float target=static_cast<int>(p[filterModel])==ladder ? g/(1+g) : g;
        ramp(c.g,c.dg,target);
        const float res=std::clamp(p[resonance]+add[toResonance],0.f,goal[resonance]>resonanceStop ? 1.f : resonanceStop);
        // A mathematically silent filter has no analogue noise to start
        // ringing. Excite only when the calibrated threshold is crossed,
        // including a dial turn on a held note, never below the stage stop.
        const bool ladderModel=static_cast<int>(p[filterModel])==ladder;
        const float q=ladderModel
            ? (res<=.9f ? res*4.2f : 3.78f+(res-.9f)*10.2f)
            : (res<=.9f ? 1.414214f-res*1.45f : .109214f-(res-.9f)*3.1f);
        const auto singing=[ladderModel](float amount){ return ladderModel ? amount>4 : amount<0; };
        if (singing(q) && (v.fresh || !singing(c.q))) {
            v.filterL.a+=.004f; v.filterR.a+=.004f;
            v.filterL.d+=.001f; v.filterR.d+=.001f;
        }
        ramp(c.q,c.dq,q);
        const float trem=1-p[lfo2Amp]*(.5f-.5f*second);
        const float dynamic=lerp(1,v.vel,p[velAmp])*std::clamp(trem+add[toAmp],0.f,2.f);
        const float pan=std::clamp(add[toPan],-1.f,1.f);
        ramp(c.l,c.dl,std::sqrt(1-pan)); ramp(c.r,c.dr,std::sqrt(1+pan));
        ramp(c.gain,c.dgain,dynamic*(static_cast<int>(p[filterModel])==ladder ? (1+.9f*res) : 1));
        v.fresh=false;
    }

    Frame tick(Voice& v,float amp, float& before) {
        auto& c=v.ctrl;
        c.widthA+=c.dwA; c.widthB+=c.dwB;
        c.q+=c.dq; c.gain+=c.dgain; c.l+=c.dl; c.r+=c.dr;
        amp*=c.gain;
        const V masterEnd=v.one.phase+(c.delta1-v.one.rounding);
        V a=v.one.tick(static_cast<int>(p[wave1]),c.delta1,c.widthA)*c.fade1;
        V stereo=a*p[level1];
        if (c.levelB>0 || p[ringLevel]>0) {
            const V b=v.two.tick(static_cast<int>(p[wave2]),c.delta2,c.widthB,p[sync2]>.5f,
                                 masterEnd,c.delta1)*c.fade2;
            stereo+=b*(c.levelB+p[ringLevel]*a);
        }
        float centre=0;
        if (p[subLevel]>0) {
            const float d=c.hz/internal*(static_cast<int>(p[subOct])==-2 ? .25f : .5f);
            centre+=p[subLevel]*v.sub.tick(static_cast<int>(p[subWave])==0 ? 1 : 3,V{}+std::clamp(d,1.e-9f,.49f),.5f)[0]
                   *unit((.49f-d*static_cast<float>(factor))*20);
        }
        if (c.air>0) centre+=v.hiss(p[noiseColour]>0)*c.air;
        Frame x {sum(stereo*c.left)+centre,sum(stereo*c.right)+centre};
        // DC on asymmetric and ring-modulated waveforms must not bias drive.
        x.l-=dawn::follow(v.dc.l,x.l,dcPole);
        x.r-=dawn::follow(v.dc.r,x.r,dcPole);
        before+=(x.l+x.r)*.5f*amp;
        if (c.push>1) {
            x.l=softDrive(x.l,c.push);
            x.r=softDrive(x.r,c.push);
        }
        c.g+=c.dg;
        const bool steep=p[slope]>0;
        if (static_cast<int>(p[filterModel])==ladder) {
            x.l=v.filterL.ladder(x.l,c.g,c.q,steep);
            x.r=v.filterR.ladder(x.r,c.g,c.q,steep);
        } else {
            const int type=static_cast<int>(p[response]);
            x.l=v.filterL.svf(x.l,c.g,c.q,steep,type);
            x.r=v.filterR.svf(x.r,c.g,c.q,steep,type);
        }
        v.last={x.l*c.l*amp,x.r*c.r*amp};
        return v.last;
    }

    Frame process() {
        if (initial) { initial=false; controls(); }
        const bool refresh=(clock++ % stride)==0;
        if (refresh) controls();
        const auto lfoStep=[&](size_t div,size_t speed) {
            return (p[div]>0 ? bpm/(60*beats[static_cast<size_t>(p[div])]) : p[speed])/rate;
        };
        first=one.tick(static_cast<int>(p[lfo1Wave]),lfoStep(lfo1Div,lfo1Rate),ms,p[lfo1Fade]);
        second=two.tick(static_cast<int>(p[lfo2Wave]),lfoStep(lfo2Div,lfo2Rate),ms,p[lfo2Fade]);
        Frame x=bleed, y=bleed;
        bleed=scale(bleed,1-bleedStep);
        if (bleed.peak()<1.e-8f) bleed={};
        uint64_t latest=0;
        float laterPre=0;
        pre=0;
        if (count) for (auto& v : keys) {
            if (v.key<0) continue;
            v.contour.tick(p.data()+filterA,ms);
            const float level=v.amp.tick(p.data()+ampA,ms);
            if (v.amp.phase==Envelope::idle) { v={}; --count; continue; }
            if (v.remaining>0) {
                --v.remaining;
                v.note=v.target-static_cast<float>(v.remaining)*v.pitchStep;
            }
            if (refresh || v.fresh) {
                if (!v.filterL.sane() || !v.filterR.sane()) {
                    v.filterL={}; v.filterR={}; ++errors;
                }
                modulate(v);
            }
            if (v.age>latest) { latest=v.age; pitch=v.ctrl.hz; cut=v.ctrl.cut; }
            const float gain=.114f*level;
            v.cross*=1-bleedStep;
            if (v.cross<1.e-6f) v.cross=0;
            const Frame firstSample=tick(v,gain,pre);
            x.l+=firstSample.l*(1-v.cross); x.r+=firstSample.r*(1-v.cross);
            if (factor==2) {
                const Frame next=tick(v,gain,laterPre);
                y.l+=next.l*(1-v.cross); y.r+=next.r*(1-v.cross);
            }
        }
        if (!latest) pitch=0;
        if (factor==2) {
            // The glass sees the same bandwidth and group delay as audio.
            // Taking alternate raw samples would invent foldback in the bars.
            analyser.push({pre,0});
            pre=analyser.read().l;
            analyser.push({laterPre,0});
            lowpass.push(x);
            x=lowpass.read();
            lowpass.push(y);
            if (latest || bleed.peak()>0) tail=33;
            else if (tail) --tail;
        }
        if (!std::isfinite(x.l) || !std::isfinite(x.r)) { x={}; ++errors; }
        post=.5f*(x.l+x.r);
        x=scale(fx.tick(x,p),master);
        peak=x.peak();
        return {dawn::ceiling(x.l),dawn::ceiling(x.r)};
    }
};

Engine::Engine() : impl(std::make_unique<Impl>()) {}
Engine::~Engine()=default;
void Engine::prepare(double rate) { impl->prepare(rate); }
void Engine::reset(uint32_t seed) noexcept { impl->clear(seed); }
void Engine::update(const Patch& p,double bpm) noexcept { impl->update(p,bpm); }
void Engine::event(dawn::Event e) noexcept { impl->event(e); }
Frame Engine::process() noexcept { return impl->process(); }
float Engine::pre() const noexcept { return impl->pre; }
float Engine::post() const noexcept { return impl->post; }
float Engine::frequency() const noexcept { return impl->pitch; }
float Engine::filterHz() const noexcept { return impl->cut; }
int Engine::voices() const noexcept { return impl->count; }
bool Engine::busy() const noexcept {
    return impl->count || impl->tail || impl->bleed.peak()>0 || impl->fx.busy();
}
int Engine::latencySamples() const noexcept { return impl->factor==2 ? 16 : 0; }
float Engine::rawPeak() const noexcept { return impl->peak; }
uint64_t Engine::recoveries() const noexcept { return impl->errors; }

} // namespace whittle
