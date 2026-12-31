#pragma once

#include "Plugin.h"
#include "UIKit.h"
#include <complex>

// The two windows in the walnut. The scope holds the played note's wave still. The spectrum shows
// what went into the filter as faint bars and what survived it as bright ones, with a brass line for
// the filter itself. Both draw finished frames from Plugin::look() and never touch the audio.

namespace whittle::ui {

inline constexpr float lowestHz = View::lowest, highestHz = 21500.f;

// The engine's own filter, as a formula. At high drive the real one bends away from it, which is why
// the bars are measured and this is only a guide.
inline float responseDb(const Patch& p, float centre, float hz) {
    using C = std::complex<float>;
    const C s(0.f, hz / std::max(1.f, centre));
    const auto res = dawn::unit(p[resonance]);
    float gain;
    if (p[filterModel] < .5f) {
        const auto k = std::min(3.93f, res <= .9f ? res * 4.2f : 3.78f + (res - .9f) * 10.2f);
        const auto l = 1.f / (1.f + s), two = l * l, four = two * two;
        gain = std::abs((p[slope] > .5f ? four : two) / (1.f + k * four)) * (1.f + .9f * res);
    } else {
        const auto q = std::max(.03f, res <= .9f ? 1.414214f - res * 1.45f : .109214f - (res - .9f) * 3.1f);
        const auto section = [&](float damping) {
            const auto den = s * s + damping * s + 1.f;
            const auto type = static_cast<int>(p[response]);
            return (type == lowPass ? C(1.f) : type == bandPass ? s : s * s) / den;
        };
        gain = std::abs(section(q)) * (p[slope] > .5f ? std::abs(section(1.414214f)) : 1.f);
    }
    return 20.f * std::log10(std::max(gain, 1.e-6f));
}

// ---------------------------------------------------------------------------
// Glass
// ---------------------------------------------------------------------------
inline String noteName(float hz) {
    if (hz < 8.f) return {};
    const auto note = juce::roundToInt(69.f + 12.f * std::log2(hz / 440.f));
    return juce::MidiMessage::getMidiNoteName(note, true, true, 3);
}

// One pane, bedded into the wood. Subclasses draw what's behind it.
class Pane : public juce::Component {
public:
    Pane() { setOpaque(false); setWantsKeyboardFocus(false); setMouseClickGrabsKeyboardFocus(false); }
    void setBlind(bool b) {
        if (blind == b) return;
        blind = b;
        if (b) name = getTitle();
        setTitle(b ? String("Target, listening") : name); // a screen reader gets the same nothing
        repaint();
    }
    bool isBlind() const { return blind; }

    void paint(Graphics& g) final {
        const auto area = getLocalBounds().toFloat().reduced(2.f);
        still.draw(g, getLocalBounds(), blind ? 1 : 0, [&](Graphics& q) { drawGlass(q, area); });
        if (blind) return;
        Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(area.reduced(1.f).toNearestInt());
        drawPane(g, area);
    }

protected:
    virtual void drawScale(Graphics&, Box) = 0; // etched into the glass, so drawn once
    virtual void drawPane(Graphics&, Box) = 0;
    virtual void drawBlind(Graphics&, Box) = 0;
    bool blind = false;

private:
    void drawGlass(Graphics& g, Box area) {
        constexpr float corner = 7.f;
        g.setColour(juce::Colours::black.withAlpha(.5f));
        g.fillRoundedRectangle(area.expanded(1.6f), corner + 1.5f);
        g.setColour(Colour(0xffa9794c).withAlpha(.45f)); // the cut edge of the board, lit from above
        g.drawRoundedRectangle(area.expanded(1.2f).translated(0, .9f), corner + 1.2f, 1.f);
        Path pane;
        pane.addRoundedRectangle(area, corner);
        {
            Graphics::ScopedSaveState saved(g);
            g.reduceClipRegion(pane);
            if (blind) g.setGradientFill({ glass::floor.darker(.25f), area.getCentreX(), area.getCentreY(), glass::deep, area.getX(), area.getY(), true });
            else g.setGradientFill({ glass::lit, area.getX() + area.getWidth() * .4f, area.getBottom(), glass::floor, area.getRight(), area.getY(), false });
            g.fillRect(area);
            if (blind) drawBlind(g, area); else drawScale(g, area);
            // A shadow under the top edge, then the window's reflection across the glass.
            g.setGradientFill({ juce::Colours::black.withAlpha(.55f), 0, area.getY(), juce::Colours::transparentBlack, 0, area.getY() + 11.f, false });
            g.fillRect(area.withHeight(11.f));
            Path sheen;
            const auto w = area.getWidth(), x = area.getX(), y = area.getY(), h = area.getHeight();
            sheen.addQuadrilateral(x, y, x + w * .36f, y, x + w * .36f - h * .55f, y + h, x, y + h);
            g.setGradientFill({ face::ivory.withAlpha(.045f), x, y, face::ivory.withAlpha(.006f), x + w * .2f, y + h, false });
            g.fillPath(sheen);
        }
        g.setColour(juce::Colours::black.withAlpha(.75f));
        g.drawRoundedRectangle(area, corner, 1.1f);
    }
    Still still;
    String name;
};

class Scope final : public Pane {
public:
    Scope() { setComponentID("scope"); setTitle("Oscilloscope"); setInterceptsMouseClicks(false, false); }

    void show(const View& mine, const View* other, const String& idle) {
        std::rotate(trail.rbegin(), trail.rbegin() + 1, trail.rend());
        for (size_t i = 0; i < trail.front().size(); ++i) // a note that stops settles instead of vanishing
            trail.front()[i] = mine.live ? mine.wave[i] : reading.wave[i] * .7f;
        float peak = 0;
        for (const auto v : trail.front()) peak = std::max(peak, std::abs(v));
        if (!mine.live && quiet > 40 && idle == idleText && other == nullptr && !overlay) return;
        // Only ever zoom out quickly. Coming back slowly keeps a fading note looking like one.
        const auto wanted = 1.f / std::max(.16f, peak * 1.25f);
        zoom = wanted < zoom ? wanted : zoom + (wanted - zoom) * .01f;
        reading = mine;
        reading.wave = trail.front();
        overlay = other != nullptr;
        if (other) reference = *other;
        quiet = mine.live ? 0 : std::min(quiet + 1, 100);
        idleText = idle;
        repaint();
    }

private:
    static Box plotOf(Box area) { return area.reduced(14.f, 13.f).withTrimmedBottom(13.f); }
    void drawScale(Graphics& g, Box area) override {
        const auto plot = plotOf(area);
        const auto mid = plot.getCentreY();
        for (int i = 0; i <= 8; ++i) {
            const auto x = plot.getX() + plot.getWidth() * static_cast<float>(i) / 8.f;
            line(g, { x, plot.getY() }, { x, plot.getBottom() }, glass::etch.withAlpha(i % 4 == 0 ? .13f : .05f), 1.f);
        }
        for (auto v : { -1.f, -.5f, .5f, 1.f })
            line(g, { plot.getX(), mid - v * plot.getHeight() * .5f }, { plot.getRight(), mid - v * plot.getHeight() * .5f }, glass::etch.withAlpha(.05f));
        line(g, { plot.getX(), mid }, { plot.getRight(), mid }, glass::etch.withAlpha(.2f));
    }
    void drawPane(Graphics& g, Box area) override {
        const auto plot = plotOf(area);
        const auto mid = plot.getCentreY();
        const auto path = [&](const std::array<float, View::points>& t) {
            Path p;
            for (int i = 0; i < View::points; ++i) {
                const auto x = plot.getX() + plot.getWidth() * static_cast<float>(i) / (View::points - 1);
                const auto y = mid - juce::jlimit(-1.04f, 1.04f, t[static_cast<size_t>(i)] * zoom) * plot.getHeight() * .5f;
                i == 0 ? p.startNewSubPath(x, y) : p.lineTo(x, y);
            }
            return p;
        };
        const auto live = quiet < 12;
        if (overlay) {
            const auto p = path(reference.wave);
            stroke(g, p, glass::mint.withAlpha(.16f), 5.f);
            Path dashes;
            constexpr float pattern[] { 7.f, 4.5f };
            juce::PathStrokeType(2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke(dashes, p, pattern, 2);
            g.setColour(glass::mint);
            g.fillPath(dashes);
        } else if (live) {
            for (size_t i = trail.size() - 1; i > 0; --i)
                stroke(g, path(trail[i]), glass::coral.withAlpha(.13f / static_cast<float>(i)), 2.6f);
        }
        const auto p = path(reading.wave);
        if (live) {
            stroke(g, p, glass::coral.withAlpha(.10f), 9.f);
            stroke(g, p, glass::coral.withAlpha(.22f), 4.6f);
        }
        stroke(g, p, live ? glass::coral.brighter(.14f) : glass::coral.withAlpha(.5f), 2.1f);

        const auto foot = area.reduced(14.f, 0).withTrimmedTop(area.getHeight() - 23.f).withHeight(18.f);
        if (reading.live && reading.frequency > 8.f) {
            const auto name = noteName(reading.frequency);
            letter(g, foot, name, strongFont(12.f, .03f), glass::etch.withAlpha(.95f), Justification::centredLeft);
            letter(g, foot.withTrimmedLeft(widthOf(strongFont(12.f, .03f), name) + 9.f),
                 (reading.frequency < 200.f ? String(reading.frequency, 1) : String(juce::roundToInt(reading.frequency))) + " Hz", labelFont(11.5f, .02f), glass::etch.withAlpha(.68f), Justification::centredLeft);
            letter(g, foot, "two cycles", noteFont(12.5f), glass::etch.withAlpha(.6f), Justification::centredRight);
        } else if (quiet > 14) {
            letter(g, foot, idleText, noteFont(13.5f), glass::etch.withAlpha(.72f), Justification::centredLeft);
        }
    }

    // Deliberately still. Nothing on this side may move with the sound.
    void drawBlind(Graphics& g, Box area) override {
        const auto c = area.getCentre();
        glow(g, c, area.getHeight() * .6f, glass::mint.withAlpha(.07f));
        Path ear;
        for (int i = 1; i <= 3; ++i) {
            const auto r = 13.f + 9.f * static_cast<float>(i);
            for (auto side : { -1.f, 1.f })
                ear.addCentredArc(c.x, c.y, r, r, 0, side * .95f, side * 2.19f, true);
        }
        stroke(g, ear, glass::mint.withAlpha(.5f), 1.8f);
        disc(g, c, 5.f, glass::mint.withAlpha(.85f));
    }

    std::array<std::array<float, View::points>, 4> trail {};
    View reading, reference;
    float zoom = 1.f / .16f;
    int quiet = 100;
    bool overlay = false;
    String idleText;
};

class Spectrum final : public Pane {
public:
    Spectrum() {
        setComponentID("spectrum");
        setTitle("Harmonic spectrum and filter");
        setDescription("Drag sideways for cutoff and upwards for resonance");
        setMouseCursor(juce::MouseCursor::UpDownLeftRightResizeCursor);
    }
    // A drag reports how far it has moved, as fractions of the dials' travel.
    std::function<void()> onGrab, onRelease, onReset;
    std::function<void(float cutoff, float resonance)> onMove;

    void show(const View& mine, const View* other, const Patch& patch, int openStage) {
        const auto idle = !mine.live && !reading.live && settled == 0 && patch == settings && other == nullptr && !overlay && openStage == stage;
        settled = mine.live ? 24 : std::max(0, settled - 1);
        // Rise at once and fall steadily, so a bar can be read without lagging behind a quick decay.
        for (size_t i = 0; i < before.size(); ++i) {
            before[i] = std::max(mine.live ? mine.before[i] : View::floorDb, before[i] - 5.f);
            after[i] = std::max(mine.live ? mine.after[i] : View::floorDb, after[i] - 5.f);
        }
        reading = mine;
        overlay = other != nullptr;
        if (other) reference = *other;
        settings = patch;
        stage = openStage;
        moving = mine.live ? mine.cutoff : 0.f;
        if (!idle) repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (blind) { if (onGrab) onGrab(); if (onRelease) onRelease(); return; }
        if (e.mods.isPopupMenu()) return;
        grabbed = true;
        last = e.position;
        if (onGrab) onGrab();
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!grabbed) return;
        const auto d = e.position - last;
        last = e.position;
        const auto fine = e.mods.isShiftDown() ? .15f : 1.f;
        if (onMove) onMove(d.x / plotOf(getLocalBounds().toFloat()).getWidth() * fine, stage >= 2 ? -d.y / 170.f * fine : 0.f);
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (!std::exchange(grabbed, false)) return;
        if (onRelease) onRelease();
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { if (!blind && onReset) onReset(); }
    void mouseEnter(const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hover = false; repaint(); }

private:
    using Bars = std::array<float, View::bars>;
    static constexpr float ceilingDb = 6.f, floorDb = -72.f;
    static Box plotOf(Box area) { return area.reduced(16.f, 0).withTrimmedTop(10.f).withTrimmedBottom(26.f); }
    static float proportion(float hz) { return std::log(std::clamp(hz, lowestHz, highestHz) / lowestHz) / std::log(highestHz / lowestHz); }

    void drawScale(Graphics& g, Box area) override {
        const auto plot = plotOf(area);
        const auto xOf = [&](float hz) { return plot.getX() + plot.getWidth() * proportion(hz); };
        const auto yOf = [&](float db) { return plot.getY() + plot.getHeight() * juce::jlimit(0.f, 1.f, (ceilingDb - db) / (ceilingDb - floorDb)); };
        const auto base = plot.getBottom();
        for (int decade : { 10, 100, 1000, 10000 })
            for (int i = 1; i < 10; ++i) {
                const auto hz = static_cast<float>(decade * i);
                if (hz < lowestHz || hz > 20000.f) continue;
                line(g, { xOf(hz), plot.getY() }, { xOf(hz), base }, glass::etch.withAlpha(i == 1 ? .15f : .045f));
            }
        for (int db = 0; db > static_cast<int>(floorDb); db -= 12) line(g, { plot.getX(), yOf(static_cast<float>(db)) }, { plot.getRight(), yOf(static_cast<float>(db)) }, glass::etch.withAlpha(db == 0 ? .10f : .045f));
        line(g, { plot.getX(), base }, { plot.getRight(), base }, glass::etch.withAlpha(.32f));
    }
    void drawPane(Graphics& g, Box area) override {
        const auto plot = plotOf(area);
        const auto xOf = [&](float hz) { return plot.getX() + plot.getWidth() * proportion(hz); };
        const auto yOf = [&](float db) { return plot.getY() + plot.getHeight() * juce::jlimit(0.f, 1.f, (ceilingDb - db) / (ceilingDb - floorDb)); };
        const auto base = plot.getBottom();

        // --- The bars. While one note is clear, its own harmonics are drawn at their exact places and
        // anything between them (noise, other notes, a detuned oscillator) lies behind as mist.
        const auto step = plot.getWidth() * std::log(View::highest / View::lowest) / std::log(highestHz / lowestHz) / View::bars;
        const auto barX = [&](int i) { return xOf(View::barFrequency(i)); };
        const auto mist = [&](const Bars& v, Colour c) {
            Path p;
            p.startNewSubPath(plot.getX(), base);
            for (int i = 0; i < View::bars; ++i) p.lineTo(barX(i), yOf(v[static_cast<size_t>(i)]));
            p.lineTo(barX(View::bars - 1), base);
            p.closeSubPath();
            g.setColour(c);
            g.fillPath(p);
        };
        mist(before, glass::etch.withAlpha(.05f));
        mist(after, glass::coral.withAlpha(.15f));

        const auto bars = [&](float pitch, auto&& draw) {
            // Harmonics stand apart up to about the tenth. Past that the scale's own bars take over.
            int from = 0;
            if (pitch > lowestHz) {
                int n = 1;
                for (; n < 64; ++n) {
                    const auto x = xOf(pitch * static_cast<float>(n)), next = xOf(pitch * static_cast<float>(n + 1));
                    if (next - x < step * 1.75f || pitch * static_cast<float>(n) > View::highest) break;
                    const auto at = static_cast<int>(std::floor(static_cast<float>(View::bars) * std::log(pitch * static_cast<float>(n) / View::lowest)
                                                                / std::log(View::highest / View::lowest)));
                    draw(x, std::min(9.f, (next - x) * .42f), juce::jlimit(0, View::bars - 1, at), 1);
                }
                const auto edge = xOf(pitch * (static_cast<float>(n) - .5f));
                while (from < View::bars && barX(from) < edge) ++from;
            }
            for (int i = from; i < View::bars; ++i) draw(barX(i), step * .62f, i, 0);
        };
        const auto tallest = [](const Bars& v, int at, int reach) {
            auto t = View::floorDb;
            for (int i = std::max(0, at - reach); i <= std::min(View::bars - 1, at + reach); ++i) t = std::max(t, v[static_cast<size_t>(i)]);
            return t;
        };
        const auto pitch = reading.live ? (heldPitch = reading.frequency) : heldPitch;
        bars(pitch, [&](float x, float w, int at, int reach) {
            const auto in = tallest(before, at, reach), out = tallest(after, at, reach);
            if (in > floorDb) {
                const Box bar(x - w * .5f, yOf(in), w, base - yOf(in));
                g.setColour(glass::etch.withAlpha(.16f));
                g.fillRoundedRectangle(bar, 1.4f);
                g.setColour(glass::etch.withAlpha(.44f));
                g.fillRect(bar.withHeight(1.f));
            }
            if (out > floorDb) {
                const Box bar(x - w * .5f, yOf(out), w, base - yOf(out));
                g.setGradientFill({ glass::coral.brighter(.2f), 0, plot.getY() + plot.getHeight() * .2f, glass::coral.darker(.4f), 0, base, false });
                g.fillRoundedRectangle(bar, 1.4f);
            }
        });
        if (overlay && reference.live)
            bars(reference.frequency, [&](float x, float w, int at, int reach) {
                const auto out = tallest(reference.after, at, reach);
                if (out > floorDb) line(g, { x - w * .5f - 1.4f, yOf(out) }, { x + w * .5f + 1.4f, yOf(out) }, glass::mint, 2.2f);
            });

        // --- The blade: where the filter sits now, and the handle that sets where it rests
        const auto resting = std::clamp(settings[cutoff], 20.f, 20000.f);
        const auto curve = [&](float centre) {
            Path p;
            bool inside = false;
            const auto steps = static_cast<int>(plot.getWidth() / 2.5f);
            for (int i = 0; i <= steps; ++i) {
                const auto t = static_cast<float>(i) / static_cast<float>(steps);
                const auto db = responseDb(settings, centre, lowestHz * std::pow(highestHz / lowestHz, t));
                const Point at(plot.getX() + t * plot.getWidth(), yOf(db));
                if (db < floorDb) { // off the bottom of the glass. It may come back, as a band-pass does
                    if (inside) p.lineTo(at);
                    inside = false;
                    continue;
                }
                inside ? p.lineTo(at) : p.startNewSubPath(at);
                inside = true;
            }
            return p;
        };
        const bool moved = moving > 0.f && std::abs(std::log2(moving / resting)) > .04f;
        if (moved) stroke(g, curve(resting), glass::brass.withAlpha(.32f), 1.1f);
        const auto now = curve(moved ? moving : resting);
        stroke(g, now, glass::brass.withAlpha(.13f), 5.5f);
        stroke(g, now, glass::brass, 1.7f);

        const Point handle(xOf(resting), juce::jlimit(plot.getY() + 6.f, base - 5.f, yOf(responseDb(settings, resting, resting))));
        const auto lit = hover || grabbed;
        line(g, { handle.x, handle.y + 8.f }, { handle.x, base }, glass::brass.withAlpha(lit ? .5f : .26f), 1.f);
        if (lit) glow(g, handle, 22.f, glass::brass.withAlpha(.35f));
        disc(g, handle.translated(0, 1.2f), 7.f, juce::Colours::black.withAlpha(.5f));
        disc(g, handle, 6.6f, glass::brass);
        disc(g, handle, 4.4f, glass::brassDark.darker(.5f));
        disc(g, handle, 2.f, glass::brass.brighter(.4f));

        // --- Scale labels, and the first few harmonics numbered for counting along
        const auto foot = area.withTrimmedTop(area.getHeight() - 24.f).withHeight(18.f);
        const auto label = [&](float x, const String& s, Colour c, const juce::Font& f) { letter(g, foot.withX(x - 26.f).withWidth(52.f), s, f, c); };
        if (reading.live && reading.frequency > 8.f) {
            float used = -100.f;
            for (int n = 1; n <= 16 && reading.frequency * static_cast<float>(n) < 18000.f; ++n) {
                const auto x = xOf(reading.frequency * static_cast<float>(n));
                if (x - used < 15.f) break;
                label(x, String(n), glass::etch.withAlpha(n == 1 ? .95f : .72f), n == 1 ? strongFont(11.5f, 0) : labelFont(11.5f, 0));
                used = x;
            }
            if (used < xOf(9000.f) - 40.f) label(xOf(10000.f), "10 kHz", glass::etch.withAlpha(.6f), labelFont(11.f, .02f));
        } else for (auto [hz, s] : { std::pair(100.f, "100 Hz"), { 1000.f, "1 kHz" }, { 10000.f, "10 kHz" } })
            label(xOf(hz), s, glass::etch.withAlpha(.6f), labelFont(11.f, .02f));
    }

    void drawBlind(Graphics& g, Box area) override {
        const auto c = area.getCentre();
        glow(g, c, area.getHeight() * .9f, glass::mint.withAlpha(.05f));
        letter(g, Box(area.getWidth(), 34.f).withCentre(c.translated(0, -11.f)), "Target, listening", noteFont(25.f), glass::mint.withAlpha(.95f));
        letter(g, Box(area.getWidth(), 22.f).withCentre(c.translated(0, 20.f)), "Touch any control to come back to yours", bodyFont(13.f), glass::etch.withAlpha(.72f));
    }

    View reading, reference;
    Bars before = quietBars(), after = quietBars();
    static Bars quietBars() { Bars b; b.fill(View::floorDb); return b; }
    Patch settings = defaults();
    float moving = 0, heldPitch = 0;
    int settled = 0;
    int stage = 1;
    bool overlay = false, grabbed = false, hover = false;
    Point last;
};

} // namespace whittle::ui
