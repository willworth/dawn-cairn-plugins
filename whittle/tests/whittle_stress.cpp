#include "Whittle.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

using namespace whittle;
namespace {
constexpr int block=64;
using Clock=std::chrono::steady_clock;

// Keep wall-clock deadlines visible. Thread time helps separate DSP cost
// from process descheduling during an unpaced offline run on a busy Mac.
double cpuTime() {
    timespec stamp {};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID,&stamp);
    return 1000.*static_cast<double>(stamp.tv_sec)+1.e-6*static_cast<double>(stamp.tv_nsec);
}

bool trial(double rate, double seconds, bool loaded) {
    Engine a,b;
    a.prepare(rate);
    if (loaded) b.prepare(rate);
    auto p=defaults();
    p[cutoff]=3200; p[resonance]=.38f; p[envAmount]=2;
    p[wave2]=pulse; p[level2]=.46f; p[fine2]=7; p[drive]=7;
    p[chorusMix]=.35f; p[ampS]=.78f; p[ampR]=loaded ? 800 : 12;
    if (loaded) {
        p[unison]=4; p[wave1]=pulse; p[width1]=.33f;
        p[lfo1Width]=.25f; p[lfo2Cut]=2; p[resonance]=.84f;
        p[ringLevel]=.25f; p[subLevel]=.46f; p[noiseLevel]=.08f;
        p[delayMix]=.3f; p[delayFeedback]=.77f;
        p[coarse2]=19; p[sync2]=1;
        int n=0;
        for (auto r : routes) {
            p[r.source]=static_cast<float>(n+1);
            p[r.destination]=static_cast<float>((n+3)%destinationCount);
            p[r.amount]=.14f;
            ++n;
        }
    }
    const int voicesWanted=loaded ? 16 : 8;
    const auto midi=[&](dawn::Event e) { a.event(e); if (loaded) b.event(e); };
    a.update(p);
    if (loaded) b.update(p);
    for (int i=0;i<voicesWanted;++i) midi({0x90,40+3*i,95});
    const double limit=1000*block/rate;
    const int frames=std::max(1,static_cast<int>(std::ceil(seconds*rate/block)));
    std::vector<double> timings(static_cast<size_t>(frames));
    float peak=0;
    std::vector<double> processing(timings.size());
    int late=0, cpuLate=0;
    const auto start=Clock::now();
    for (int i=-128;i<frames;++i) {
        const auto startCpu=cpuTime();
        const auto begin=Clock::now();
        p[cutoff]=3200+2600*std::sin(static_cast<float>(i)*.023f);
        a.update(p);
        if (loaded) b.update(p);
        if (i>=0 && i%61==0) {
            const int key=40+3*((i/61)%voicesWanted);
            midi({0x80,key,0}); midi({0x90,key,70+i%57});
            midi({0xb0,1,(i/61)%128}); midi({0xd0,(i/5)%128,0});
        }
        for (int j=0;j<block;++j) {
            const auto x=a.process();
            const auto y=loaded ? b.process() : dawn::Frame{};
            peak=std::max(peak,std::max(x.peak(),y.peak()));
        }
        const double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
        const double cpu=cpuTime()-startCpu;
        if (i>=0) {
            processing[static_cast<size_t>(i)]=cpu;
            if (cpu>limit) ++cpuLate;
            timings[static_cast<size_t>(i)]=ms;
            if (ms>limit) ++late;
        }
    }
    const double elapsed=std::chrono::duration<double>(Clock::now()-start).count();
    std::sort(timings.begin(),timings.end());
    std::sort(processing.begin(),processing.end());
    const auto quantile=[&](double q) { return timings[static_cast<size_t>(std::ceil(q*frames))-1]; };
    std::cout << std::fixed << std::setprecision(4) << (loaded ? "A/B 2x16x4" : "Play 1x8x1")
              << " " << rate << " Hz, " << block << " frames, " << seconds << " s audio in " << elapsed
              << " s. Block ms p50 " << quantile(.5) << ", p99 " << quantile(.99)
              << ", p99.9 " << quantile(.999) << ", max " << timings.back()
              << ", deadline " << limit << ", misses " << late << "/" << frames
              << ", thread CPU p99.9 " << processing[static_cast<size_t>(std::ceil(.999*frames))-1]
              << ", CPU misses " << cpuLate
              << ", voices " << a.voices() << ", peak " << peak
              << ", recoveries " << a.recoveries()+b.recoveries() << std::endl;
    // Scheduling outliers are reported, not used as a flaky CTest gate.
    return peak>0 && peak<=1 && a.voices()>=voicesWanted && !a.recoveries() && !b.recoveries()
           && (!loaded || b.voices()==voicesWanted);
}
} // namespace

int main(int argc,char** argv) {
    double seconds=3, rate=48000;
    for (int i=1;i<argc;++i) {
        const std::string_view flag=argv[i];
        if (++i==argc) return 2;
        if (flag=="--rate") rate=std::atof(argv[i]);
        else if (flag=="--seconds") seconds=std::atof(argv[i]);
        else return 2;
    }
    if (!(seconds>0 && seconds<=3600 && rate>=8000 && rate<=192000)) return 2;
    const bool play=trial(rate,seconds,false);
    return trial(rate,seconds,true) && play ? 0 : 1;
}
