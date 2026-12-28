#include "Spyglass.h"
#include "Convert.h"
#include "Spectrum.h"
#include "Window.h"

namespace spyglass {
using namespace dawn;
using namespace detail;

namespace {
using S = Spyglass;

Frame sample(const S::Clip& c, size_t i) noexcept { return {c.left[i],c.right[i]}; }

// Only the monitoring and measuring copies pass through here. Leave
// ample headroom for floating-point masters and for inter-sample peaks.
Frame checked(Frame x) noexcept {
    const auto sane = [](float v) { return std::abs(v) >= 1.e-19f && std::abs(v) <= 1.e12f ? v : 0.f; };
    return {sane(x.l),sane(x.r)};
}

bool usable(const S::Clip& c) noexcept {
    return c.rate >= 8000 && c.rate <= 384000 && c.size() && c.size() == c.right.size();
}

S::Analysis measure(const S::Clip& clip, size_t from, size_t to, std::vector<double>* cache) {
    S::Analysis out;
    out.spectrum.fill(-120);
    to = std::min(to,clip.size());
    if (!usable(clip) || from >= to) return out;
    Statistics stats;
    stats.prepare(clip.rate);
    Spectrum graph;
    graph.prepare(clip.rate);
    const auto hop = static_cast<size_t>(std::lround(clip.rate*.1));
    std::vector<double> blocks;
    blocks.reserve((to-from)/hop);
    std::array<double,4> energy {};
    double bucket = 0, sum = 0;
    size_t cursor = 0, clock = 0;
    if (cache) { cache->reserve(2+10*(to-from)/hop); cache->push_back(0); }
    // Ten equal subdivisions of a gate hop, even at rates such as 22050.
    size_t next = 1;
    for (size_t i = from; i < to; ++i) {
        const Frame x = checked(sample(clip,i));
        bucket += stats.tick(x);
        graph.feed(x,true);
        ++clock;
        if (cache && clock >= (next*hop+5)/10) {
            cache->push_back(sum+bucket);
            ++next;
        }
        if (clock < hop) {
            if (!(clock & 255)) stats.flush();
            continue;
        }
        stats.flush();
        clock = 0;
        next = 1;
        energy[cursor++%4] = bucket;
        sum += bucket;
        bucket = 0;
        if (cursor >= 4) blocks.push_back((energy[0]+energy[1]+energy[2]+energy[3])/(4.*static_cast<double>(hop)));
    }
    const auto power = blocks.empty() ? (sum+bucket)/static_cast<double>(to-from)
                                     : gated(blocks.size(),[&](size_t i) { return blocks[i]; });
    if (stats.peak <= 0 || !std::isfinite(power)) return out;
    out.valid = true;
    stats.read(out);
    out.loudness = lufs(power);
    out.crest = out.peak-out.loudness;
    graph.average(out.spectrum);
    return out;
}

void blank(std::array<std::atomic<float>,S::points>& curve) noexcept {
    for (auto& x : curve) x.store(-120,std::memory_order_relaxed);
}

struct Deck {
    const S::Clip* clip = nullptr;
    size_t from = 0, to = 0, first = 0, end = 0, head = 0;
    bool join = false;
    void constrain() noexcept {
        const auto n = clip ? clip->size() : 0;
        first = std::min(from,n);
        end = std::min(to,n);
        if (end <= first) { first = 0; end = n; }
        if (head < first || head >= end) head = first;
        join = false;
        if (end-first < 2) return;
        // A loop already continuous to within its neighbours' natural
        // slope should play unmodified, even if cut far from zero.
        const auto jumps = [&](const auto& channel) {
            const double before = std::abs(channel[end-1]-channel[end-2]);
            const double after = std::abs(channel[first+1]-channel[first]);
            return std::abs(channel[first]-channel[end-1]) > 1.e-6+.6*(before+after);
        };
        join = jumps(clip->left) || jumps(clip->right);
    }
};
} // namespace

std::shared_ptr<const S::Clip> S::make(std::span<const float> left, std::span<const float> right,
                                       double fileRate, float sessionRate) {
    if (!(fileRate >= 8000 && fileRate <= 384000 && sessionRate >= 8000 && sessionRate <= 384000)) return {};
    if (right.empty()) right = left;
    const auto n = std::min({left.size(),right.size(),static_cast<size_t>(Clip::longest*fileRate)});
    if (!n) return {};
    left = left.first(n);
    right = right.first(n);
    const auto bad = [](float x) { return !std::isfinite(x) || std::abs(x) > 1.e12f; };
    if (std::any_of(left.begin(),left.end(),bad) ||
        (left.data() != right.data() && std::any_of(right.begin(),right.end(),bad))) return {};
    auto clip = std::make_shared<Clip>();
    clip->rate = sessionRate;
    if (std::abs(sessionRate-fileRate) <= 0) {
        clip->left.assign(left.begin(),left.end());
        clip->right.assign(right.begin(),right.end());
    } else {
        const auto countOut = std::max<size_t>(1,static_cast<size_t>(std::llround(static_cast<double>(n)*sessionRate/fileRate)));
        clip->left.resize(countOut);
        clip->right.resize(countOut);
        Converter(fileRate,sessionRate).render(left,right,*clip);
    }
    clip->whole = measure(*clip,0,clip->size(),&clip->energy);
    return clip;
}

S::Analysis S::analyse(const Clip& clip, size_t from, size_t to) { return measure(clip,from,to,nullptr); }

struct S::State {
    Clip noOffer; // a private mailbox sentinel, distinct from an offer to unload
    std::array<Deck,slots> decks {};
    size_t chosen = 0;
    bool initial = true, playing = false, moving = false, offline = false, altered = false;
    bool replaced = false, restart = false, switching = false;
    double rate = 48000;
    int fade = 480, stride = 20, period = 960, clock = 0, remaining = 0;
    Ramp source, middle, difference, manual, automatic, compensation;
    Stereo anchor, last;
    detail::window::Edge high, low;
    detail::Meter desk, record;
    Spectrum live, disc;
    double referenceDb = -70;
    int locks = 0;
    uint64_t averaged = 0;
    bool mixSound = false, refSound = false;

    void clearMix(View& v) noexcept {
        live.clear();
        desk.prepare(rate,v.mixMeter);
        blank(v.mix);
        blank(v.mixAverage);
        averaged = 0;
        mixSound = false;
        v.averaged.store(0);
    }
    void clearDisc(View& v) noexcept {
        disc.clear();
        record.prepare(rate,v.referenceMeter);
        blank(v.reference);
        blank(v.referenceAverage);
        refSound = restart = false;
    }
    void splice() noexcept {
        anchor = last;
        remaining = fade/2;
    }
    void select(View& v) noexcept {
        clearDisc(v);
        const auto& d = decks[chosen];
        referenceDb = -70;
        if (d.clip) {
            if (d.end-d.first == d.clip->size() && d.clip->whole.valid) referenceDb = d.clip->whole.loudness;
            else referenceDb = lufs(loopPower(*d.clip,d.first,d.end));
        }
        locks = 0;
        const double mixPower = desk.rolling();
        compensation.set(mixPower > gate && referenceDb > -70 ?
                         std::clamp(lufs(mixPower)-referenceDb,-24.,24.) : 0.,0);
        splice();
    }
    void status(View& v) noexcept {
        altered = !offline && (source.active() || middle.active() || difference.active()
                            || high.wet.active() || low.wet.active());
        v.altered.store(altered,std::memory_order_relaxed);
        switching = source.left || middle.left || difference.left || high.wet.left || low.wet.left;
    }

    // Only the first three seconds acquire rapidly. Then let a whole verse
    // and chorus vote together, with another five seconds of smoothing.
    void matchLevel() noexcept {
        const double mixPower = desk.rolling();
        const double raw = referenceDb > -70 ? referenceDb : lufs(record.integrated);
        if (!playing || mixPower <= gate || raw <= -70 || desk.last <= gate || record.last <= gate) return;
        const double desired = std::clamp(lufs(mixPower)-raw,-24.,24.);
        const auto old = compensation.value;
        const double move = desired-old;
        const double next = locks < 26 ? desired : old+std::clamp(move*.02,-.1,.1);
        compensation.set(next,desk.hop);
        if (locks < 26) ++locks;
    }

    void publish(View& v, float db) noexcept {
        live.snapshot(v.mix,0);
        disc.average(v.referenceAverage,db);
        if (moving) {
            disc.snapshot(v.reference,db);
            live.average(v.mixAverage);
            if (mixSound) desk.publish(v.mixMeter);
            if (refSound) record.publish(v.referenceMeter);
            if (mixSound) averaged += static_cast<uint64_t>(period);
            v.averaged.store(static_cast<float>(static_cast<double>(averaged)/rate),std::memory_order_relaxed);
        }
        mixSound = refSound = false;
        v.frames.fetch_add(1,std::memory_order_release);
    }
};

S::State* S::create() { return new State; }
void S::Destroy::operator()(State* ptr) const noexcept { delete ptr; }

void S::offer(size_t index, const Clip* clip) noexcept {
    if (index < slots) offered[index].store(clip,std::memory_order_release);
}

void S::takeOffers() noexcept {
    auto& s = *state;
    for (size_t i = 0; i < slots; ++i) {
        auto& deck = s.decks[i];
        auto* next = offered[i].exchange(&s.noOffer,std::memory_order_acquire);
        if (next == &s.noOffer) next = deck.clip;
        if (next && (!usable(*next) || std::abs(next->rate-s.rate) > 0)) next = nullptr;
        if (next == deck.clip) continue;
        deck.clip = next;
        deck.head = 0;
        deck.constrain();
        if (i == s.chosen) s.replaced = true;
        view.position[i].store(static_cast<int>(deck.head));
        // No old pointer survives this store, even in a crossfade. The
        // declicker carries only the last *sample* of the previous deck.
        view.held[i].store(next,std::memory_order_release);
    }
}

void S::prepare(float sampleRate) {
    auto& s = *state;
    s.rate = std::clamp(clean(sampleRate,48000.f),8000.f,384000.f);
    s.fade = static_cast<int>(std::lround(.01*s.rate));
    s.stride = static_cast<int>(std::lround(s.rate/2400));
    s.period = static_cast<int>(std::lround(.02*s.rate));
    s.live.prepare(s.rate);
    s.disc.prepare(s.rate);
    reset();
}

void S::reset() noexcept {
    auto& s = *state;
    takeOffers();
    for (size_t i = 0; i < slots; ++i) {
        auto& d = s.decks[i];
        d.head = d.first;
        view.position[i].store(static_cast<int>(d.head));
    }
    s.initial = true;
    s.replaced = s.moving = s.altered = s.switching = s.offline = false;
    s.source = s.middle = s.difference = s.manual = s.automatic = s.compensation = {};
    s.high = s.low = {};
    s.anchor = s.last = {};
    s.clearMix(view);
    s.clearDisc(view);
    s.clock = s.remaining = s.locks = 0;
    view.frames.store(0);
    view.matched.store(0);
    view.moving.store(false);
    view.altered.store(false);
    view.guarded.store(false);
}

void S::update(const Settings& values, Transport transport) noexcept {
    auto& s = *state;
    takeOffers();
    const auto read = [&](Parameter i) { return controls[i].clamp(values[i],presets.front().values[i]); };
    const auto index = static_cast<size_t>(read(slot));
    s.playing = transport.playing;
    if (s.offline && !transport.offline) {
        // A return from a bounce starts at the wire. Neither an old
        // filter tail nor a Listen choice made offline may leak into Mix.
        s.source = s.middle = s.difference = {};
        s.high = s.low = {};
        s.anchor = s.last = {};
    }
    s.offline = transport.offline;
    const bool running = !s.offline && (s.playing || read(run) > 0) && s.decks[index].clip;
    if (s.initial || s.replaced || index != s.chosen) {
        s.chosen = index;
        s.select(view);
        s.replaced = false;
    } else if (running != s.moving) s.splice();
    if (s.moving && !running) blank(view.reference);
    if (!s.moving && running) s.live.restart();
    s.moving = running;
    const int ramp = s.initial ? 0 : s.fade;
    s.source.set(read(listen),ramp);
    s.automatic.set(read(match),ramp);
    s.manual.set(read(trim),ramp);
    const int mode = static_cast<int>(read(image));
    s.middle.set(mode == mono ? 1 : 0,ramp);
    s.difference.set(mode == side ? 1 : 0,ramp);
    double bottom = read(windowLow), top = read(windowHigh);
    if (top <= bottom) {
        // Project crossed handles to a twelfth of an octave around
        // their logarithmic midpoint. Never open the whole bus by mistake.
        const double centre = std::sqrt(bottom*top);
        bottom = std::max(20.,centre*.97153194115);
        top = std::min(20000.,centre*1.02930223664);
    }
    const bool on = read(window) > 0;
    s.high.request(bottom,true,on && bottom > 20,ramp);
    s.low.request(top,false,on && top < 20000,ramp);
    s.initial = false;
    view.moving.store(running);
    view.guarded.store(s.offline);
    s.status(view);
}

void S::event(Event action) noexcept {
    auto& s = *state;
    if (action.kind == forget) {
        s.clearMix(view);
        s.clearDisc(view);
        s.clock = 0;
        return;
    }
    const auto index = static_cast<size_t>(action.a);
    if (index >= slots) return;
    auto& d = s.decks[index];
    const auto point = static_cast<size_t>(std::max(0,action.b));
    if (action.kind == seek) {
        if (!d.clip) return;
        d.head = std::clamp(point,d.first,d.end-1);
        if (index == s.chosen) { s.splice(); s.disc.restart(); }
    } else {
        if (action.kind == loopFrom) d.from = point;
        else if (action.kind == loopTo) d.to = point;
        else return;
        const auto first = d.first, end = d.end;
        d.constrain();
        if (index == s.chosen && (first != d.first || end != d.end)) s.select(view);
    }
    view.position[index].store(static_cast<int>(d.head));
}

Frame S::process(Frame in) noexcept {
    auto& s = *state;
    if (s.offline) return in;
    auto& d = s.decks[s.chosen];
    const auto dry = checked(in);
    Frame raw;
    bool wrap = false;
    if (s.moving) {
        if (s.restart) { s.disc.restart(); s.restart = false; }
        raw = checked(sample(*d.clip,d.head++));
        if (d.head == d.end) { d.head = d.first; wrap = true; }
        view.position[s.chosen].store(static_cast<int>(d.head),std::memory_order_relaxed);
        s.mixSound |= dry.peak() > 0;
        s.refSound |= raw.peak() > 0;
        s.record.tick(raw);
        if (s.desk.tick(dry)) s.matchLevel();
        if (s.playing && dry.peak() > 0 && raw.peak() > 0) s.compensation.tick();
    }
    const auto db = static_cast<float>(std::clamp(s.manual.tick()+s.automatic.tick()*s.compensation.value,-24.,24.));
    view.matched.store(db,std::memory_order_relaxed);
    s.live.feed(dry,s.moving);
    if (s.moving) s.disc.feed(raw,true);
    if (++s.clock >= s.period) {
        s.clock = 0;
        s.publish(view,db);
    }
    if (wrap && d.end-d.first >= static_cast<size_t>(s.period)) {
        s.restart = true;
        // A complete pass is useful even if the host stops between frames.
        if (s.clock) s.disc.average(view.referenceAverage,db);
    }
    Stereo heard = Stereo{raw.l,raw.r}*gain(db);
    if (s.remaining) {
        const auto a = smooth(static_cast<float>(--s.remaining)/static_cast<float>(s.fade/2));
        heard = heard+(s.anchor-heard)*a;
    }
    s.last = heard;
    if (wrap && d.join) s.splice();
    if (!s.altered) return in;
    const double listenTo = s.source.tick();
    Stereo x {dry.l,dry.r};
    x = listenTo >= 1 ? heard : x+(heard-x)*listenTo;
    if (!(s.clock & 63)) { s.high.flush(); s.low.flush(); }
    x = s.high.tick(x,s.rate,s.stride);
    x = s.low.tick(x,s.rate,s.stride);
    const auto m = s.middle.tick(), b = s.difference.tick();
    if (s.switching) {
        s.status(view);
        if (!s.altered) return in;
    }
    const double centre = (x.l+x.r)*.5, sides = (x.l-x.r)*.5;
    if (m >= 1) return Stereo{centre,centre}.frame();
    if (b >= 1) return Stereo{sides,sides}.frame();
    if (m+b > 0) {
        const double y = m*centre+b*sides;
        x = x*(1-m-b)+Stereo{y,y};
    }
    return x.frame();
}
} // namespace spyglass
