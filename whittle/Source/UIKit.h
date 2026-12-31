#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>
#include <map>

// Whittle's materials: Footboard's linen, ink and turned slate, a length of walnut with glass let
// into it, and the warm pewter plates that cover whatever hasn't been opened yet.

namespace whittle::ui {

using juce::Colour;
using juce::Graphics;
using juce::Justification;
using juce::Path;
using juce::String;
using Area = juce::Rectangle<int>;
using Box = juce::Rectangle<float>;
using Point = juce::Point<float>;

// ---------------------------------------------------------------------------
// Palette
// ---------------------------------------------------------------------------
namespace face {
    inline const Colour linen { 0xffefe9dc }, bay { 0xffe5ddcc }, paper { 0xfff9f5eb }, putty { 0xffd3c9b6 };
    inline const Colour rule { 0xffc8bea8 }, ruleDeep { 0xffa3967e }, shade { 0xff40331f };
    inline const Colour ink { 0xff1c1a17 }, label { 0xff5b5348 }, slate { 0xff282725 }, ivory { 0xfff3ede0 };
    inline const Colour coral { 0xffc84e29 }, teal { 0xff2c6b74 }, ochre { 0xffd99b38 };
}
namespace glass {
    inline const Colour floor { 0xff121817 }, lit { 0xff1d2625 }, deep { 0xff090d0c };
    inline const Colour etch { 0xffdcd3c1 }, brass { 0xffe3ae55 }, brassDark { 0xff7d5c28 };
    inline const Colour coral { 0xffec7147 }, mint { 0xff8fd0c5 };
}
namespace pewter {
    inline const Colour light { 0xffcfc7b7 }, base { 0xffbdb4a2 }, dark { 0xff9c927f }, stamp { 0xff423b31 };
}

inline juce::Colour yoursColour() { return glass::coral; }
inline juce::Colour targetColour() { return glass::mint; }

// ---------------------------------------------------------------------------
// Type. Sized by point height, because JUCE's own height counts the leading.
// ---------------------------------------------------------------------------
inline juce::Font makeFont(const char* family, const char* style, float size, float tracking) {
    return juce::Font(juce::FontOptions(family, style, size).withPointHeight(size).withKerningFactor(tracking));
}
inline juce::Font labelFont(float size = 11.f, float tracking = .085f) { return makeFont("Avenir Next", "Medium", size, tracking); }
inline juce::Font strongFont(float size = 11.f, float tracking = .13f) { return makeFont("Avenir Next", "Demi Bold", size, tracking); }
inline juce::Font readoutFont(float size = 13.5f) { return makeFont("Avenir Next", "Medium", size, .01f); }
inline juce::Font bodyFont(float size = 14.f) { return makeFont("Avenir Next", "Regular", size, .0f); }
inline juce::Font noteFont(float size = 15.f) { return makeFont("Iowan Old Style", "Italic", size, 0.f); }
inline juce::Font romanFont(float size = 17.f) { return makeFont("Iowan Old Style", "Roman", size, 0.f); }
inline juce::Font wordmarkFont(float size) { return makeFont("Futura", "Medium", size, 0.f); }
inline float widthOf(const juce::Font& f, const String& s) { return juce::GlyphArrangement::getStringWidth(f, s); }

inline void letter(Graphics& g, Box area, const String& s, const juce::Font& font, Colour colour,
                 Justification where = Justification::centred, float squeeze = .82f) {
    g.setColour(colour);
    g.setFont(font);
    const auto natural = widthOf(font, s);
    if (natural > area.getWidth() && natural > 0.f)
        g.setFont(font.withHorizontalScale(std::max(squeeze, area.getWidth() / natural)));
    g.drawText(s, area, where, true);
}

// ---------------------------------------------------------------------------
// Marks
// ---------------------------------------------------------------------------
inline juce::PathStrokeType roundStroke(float w) {
    return juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
}
inline Box squareAt(Point c, float size) { return Box(size, size).withCentre(c); }
inline void stroke(Graphics& g, const Path& p, Colour c, float w = 1.4f) { g.setColour(c); g.strokePath(p, roundStroke(w)); }
inline void line(Graphics& g, Point a, Point b, Colour c, float w = 1.f) { g.setColour(c); g.drawLine({ a, b }, w); }
inline void disc(Graphics& g, Point c, float r, Colour colour) { g.setColour(colour); g.fillEllipse(squareAt(c, r * 2.f)); }
inline void glow(Graphics& g, Point c, float r, Colour colour) {
    g.setGradientFill({ colour, c.x, c.y, colour.withAlpha(0.f), c.x + r, c.y, true });
    g.fillEllipse(squareAt(c, r * 2.f));
}
inline void chevron(Graphics& g, Point c, float rotation, float size, Colour colour, float w = 1.5f) {
    Path p;
    p.startNewSubPath(-size * .5f, -size);
    p.lineTo(size * .5f, 0);
    p.lineTo(-size * .5f, size);
    g.setColour(colour);
    g.strokePath(p, roundStroke(w), juce::AffineTransform::rotation(rotation).translated(c));
}

// A small lamp with a real off state, so on and off differ in more than colour.
inline void lamp(Graphics& g, Point c, Colour colour, float strength, float r = 3.2f) {
    const auto t = juce::jlimit(0.f, 1.f, strength);
    if (t > .02f) glow(g, c, r * 4.2f, colour.withAlpha(.42f * t));
    disc(g, c, r + 1.3f, face::ink.withAlpha(.8f));
    disc(g, c, r, colour.darker(1.6f).interpolatedWith(colour, t));
    disc(g, c.translated(-r * .28f, -r * .34f), r * .36f, juce::Colours::white.withAlpha(.12f + .5f * t));
}

// Slotted screw. The slot angle varies so that a row of them looks turned by hand.
inline void screw(Graphics& g, Point c, float r, float angle, bool brass) {
    const auto light = brass ? Colour(0xffe8c583) : Colour(0xffe2dccf), dark = brass ? Colour(0xff8a6327) : Colour(0xff847b6b);
    disc(g, c.translated(0, r * .22f), r * 1.12f, face::shade.withAlpha(.42f));
    g.setGradientFill({ light, c.x - r * .5f, c.y - r, dark, c.x + r * .4f, c.y + r, false });
    g.fillEllipse(squareAt(c, r * 2.f));
    g.setColour(dark.darker(.55f).withAlpha(.75f));
    g.drawEllipse(squareAt(c, r * 2.f), .7f);
    const Point d(std::sin(angle) * r * .72f, -std::cos(angle) * r * .72f);
    line(g, c - d + Point(0, .7f), c + d + Point(0, .7f), light.withAlpha(.65f), 1.1f);
    line(g, c - d, c + d, Colour(0xff2a231a), std::max(1.f, r * .3f));
}

// ---------------------------------------------------------------------------
// Waveforms, drawn from their formulas so that an icon can't drift from the sound it names
// ---------------------------------------------------------------------------
enum class Shape { saw, square, triangle, sine, random, falling };
inline float waveAt(Shape w, float t, float width = .5f) {
    t -= std::floor(t);
    switch (w) {
        case Shape::saw: return 2.f * t - 1.f;
        case Shape::falling: return 1.f - 2.f * t;
        case Shape::square: return t < width ? 1.f : -1.f;
        case Shape::triangle: return t < .25f ? 4.f * t : t < .75f ? 2.f - 4.f * t : 4.f * t - 4.f;
        case Shape::sine: return std::sin(t * juce::MathConstants<float>::twoPi);
        case Shape::random: {
            constexpr float steps[] { .35f, -.75f, .9f, -.2f, .55f };
            return steps[static_cast<size_t>(std::min(4.f, t * 5.f))];
        }
    }
    return 0.f;
}
inline Path wavePath(Shape w, Box area, float width = .5f) {
    Path p;
    const auto at = [&](float t, float v) { return Point(area.getX() + t * area.getWidth(), area.getCentreY() - v * area.getHeight() * .5f); };
    const auto start = [&](Point q) { p.startNewSubPath(q); };
    switch (w) {
        case Shape::saw:
            start(at(0, 0)); p.lineTo(at(.25f, 1)); p.lineTo(at(.25f, -1)); p.lineTo(at(.75f, 1)); p.lineTo(at(.75f, -1)); p.lineTo(at(1, 0));
            break;
        case Shape::falling:
            start(at(0, 0)); p.lineTo(at(.25f, -1)); p.lineTo(at(.25f, 1)); p.lineTo(at(.75f, -1)); p.lineTo(at(.75f, 1)); p.lineTo(at(1, 0));
            break;
        case Shape::square: {
            start(at(0, -1)); p.lineTo(at(.12f, -1)); p.lineTo(at(.12f, 1));
            const auto edge = .12f + .76f * juce::jlimit(.03f, .97f, width);
            p.lineTo(at(edge, 1)); p.lineTo(at(edge, -1)); p.lineTo(at(.88f, -1)); p.lineTo(at(.88f, 1)); p.lineTo(at(1, 1));
            break;
        }
        case Shape::triangle:
            start(at(0, 0)); p.lineTo(at(.25f, 1)); p.lineTo(at(.75f, -1)); p.lineTo(at(1, 0));
            break;
        case Shape::sine:
            for (int i = 0; i <= 32; ++i) {
                const auto t = static_cast<float>(i) / 32.f;
                i == 0 ? start(at(t, waveAt(w, t))) : p.lineTo(at(t, waveAt(w, t)));
            }
            break;
        case Shape::random:
            for (int i = 0; i < 5; ++i) {
                const auto t = static_cast<float>(i) / 5.f, v = waveAt(w, t + .01f);
                i == 0 ? start(at(t, v)) : p.lineTo(at(t, v));
                p.lineTo(at(t + .2f, v));
            }
            break;
    }
    return p;
}

// ---------------------------------------------------------------------------
// Materials, made once and shared by every open window
// ---------------------------------------------------------------------------
// Drawn once at the screen's own resolution, then copied in. The wood and the glass never change, and
// drawing them again behind every frame of the trace would take most of a host's time.
class Still {
public:
    template <class Draw> void draw(Graphics& g, Area area, int version, Draw&& paint) {
        const auto scale = juce::jlimit(.25f, 8.f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto w = juce::roundToInt(std::ceil(static_cast<float>(area.getWidth()) * scale)), h = juce::roundToInt(std::ceil(static_cast<float>(area.getHeight()) * scale));
        if (image.getWidth() != w || image.getHeight() != h || version != drawnVersion || std::abs(scale - drawnScale) > 1.e-4f) {
            image = juce::Image(juce::Image::ARGB, w, h, true);
            Graphics fresh(image);
            fresh.addTransform(juce::AffineTransform::translation(static_cast<float>(-area.getX()), static_cast<float>(-area.getY())).scaled(scale));
            paint(fresh);
            drawnVersion = version;
            drawnScale = scale;
        }
        Graphics::ScopedSaveState hold(g);
        g.setImageResamplingQuality(Graphics::lowResamplingQuality); // pixel for pixel, so nothing to smooth
        g.setOpacity(1.f);
        g.drawImageTransformed(image, juce::AffineTransform::scale(1.f / scale).translated(area.getPosition().toFloat()));
    }
private:
    juce::Image image;
    int drawnVersion = -1;
    float drawnScale = 0;
};

class Materials {
public:
    Materials() {
        linen = juce::Image(juce::Image::ARGB, 256, 256, true);
        {
            juce::Image::BitmapData px(linen, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < 256; ++y)
                for (int x = 0; x < 256; ++x) {
                    // A plain weave: threads both ways, each a slightly different weight.
                    const auto warp = hash(x / 2, 7) - .5f, weft = hash(11, y / 2) - .5f, speck = hash(x, y) - .5f;
                    const auto v = .5f * warp + .5f * weft + .55f * speck;
                    px.setPixelColour(x, y, (v > 0 ? juce::Colours::white : face::shade).withAlpha(std::abs(v) * (v > 0 ? .15f : .062f)));
                }
        }
        plate = juce::Image(juce::Image::ARGB, 512, 256, true);
        {
            juce::Image::BitmapData px(plate, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < 256; ++y)
                for (int x = 0; x < 512; ++x) {
                    // Brushed end to end: long scratches, wrapped so that the tile has no seam.
                    const auto t = static_cast<float>(x) / 512.f;
                    const auto row = [&](int seed, int cells) {
                        const auto p = t * static_cast<float>(cells);
                        const auto i = static_cast<int>(p);
                        const auto f = p - static_cast<float>(i);
                        return juce::jmap(f * f * (3.f - 2.f * f), hash(i % cells + seed, y), hash((i + 1) % cells + seed, y));
                    };
                    const auto v = .62f * row(100, 5) + .38f * row(900, 23) - .5f;
                    px.setPixelColour(x, y, (v > 0 ? juce::Colours::white : face::shade).withAlpha(std::abs(v) * (v > 0 ? .34f : .20f)));
                }
        }
    }

    // A single board, cut to size. Growth rings run along it and bend round one knot.
    const juce::Image& walnut(int w, int h) {
        auto& board = boards[{ w, h }]; // Play and Learn each keep theirs
        if (board.isValid()) return board;
        board = juce::Image(juce::Image::ARGB, w * 2, h * 2, true);
        juce::Image::BitmapData px(board, juce::Image::BitmapData::writeOnly);
        const Colour dark(0xff2f1c11), mid(0xff56351f), light(0xff7d5030);
        for (int y = 0; y < h * 2; ++y)
            for (int x = 0; x < w * 2; ++x) {
                const auto fx = static_cast<float>(x) * .5f, fy = static_cast<float>(y) * .5f;
                const auto drift = noise(fx * .0042f, fy * .012f) * 34.f + noise(fx * .017f + 40.f, fy * .05f) * 5.f;
                const auto ring = .5f + .5f * std::sin((fy + drift) * .33f);
                const auto broad = noise(fx * .0028f + 9.f, (fy + drift) * .035f);
                const auto fibre = noise(fx * .035f, fy * 1.9f + 70.f);
                const auto pore = std::max(0.f, noise(fx * .06f + 13.f, fy * 1.35f) - .73f) * 3.2f;
                const auto t = juce::jlimit(0.f, 1.f, .16f + .30f * ring * ring + .40f * broad + .22f * (fibre - .5f));
                auto c = t < .5f ? dark.interpolatedWith(mid, t * 2.f) : mid.interpolatedWith(light, t * 2.f - 1.f);
                px.setPixelColour(x, y, c.interpolatedWith(Colour(0xff1d110a), juce::jlimit(0.f, .72f, pore)));
            }
        return board;
    }

    void fillLinen(Graphics& g, Area area) const {
        g.setColour(face::linen);
        g.fillRect(area);
        g.setFillType(juce::FillType(linen, juce::AffineTransform::scale(.5f)));
        g.fillRect(area);
    }
    void brush(Graphics& g, Box area, int offset) const {
        g.setFillType(juce::FillType(plate, juce::AffineTransform::scale(.62f).translated(static_cast<float>(offset % 311), static_cast<float>(offset % 97))));
        g.fillRect(area);
    }

private:
    static float hash(int x, int y) {
        auto h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16)) & 0xffffffu) / 16777215.f;
    }
    static float noise(float x, float y) {
        const auto ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
        auto fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
        fx = fx * fx * (3.f - 2.f * fx);
        fy = fy * fy * (3.f - 2.f * fy);
        const auto a = hash(ix, iy), b = hash(ix + 1, iy), c = hash(ix, iy + 1), d = hash(ix + 1, iy + 1);
        return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
    }
    juce::Image linen, plate;
    std::map<std::pair<int, int>, juce::Image> boards;
};

// ---------------------------------------------------------------------------
// Surfaces
// ---------------------------------------------------------------------------
// Something pressed into the linen: shaded along its top edge, catching light along its bottom one.
inline void recess(Graphics& g, Box area, float corner, Colour floor) {
    g.setColour(face::paper.withAlpha(.9f));
    g.drawRoundedRectangle(area.translated(0, 1.1f), corner, 1.f);
    g.setColour(floor);
    g.fillRoundedRectangle(area, corner);
    {
        Graphics::ScopedSaveState saved(g);
        Path inside;
        inside.addRoundedRectangle(area, corner);
        g.reduceClipRegion(inside);
        g.setGradientFill({ face::shade.withAlpha(.15f), 0, area.getY(), face::shade.withAlpha(0.f), 0, area.getY() + 6.f, false });
        g.fillRect(area.withHeight(6.f));
    }
    g.setColour(face::rule);
    g.drawRoundedRectangle(area, corner, 1.f);
}

// Group heading with its rule, as on Footboard's bays.
inline void heading(Graphics& g, Box area, const String& s, Colour ink = face::ink, Colour rule = face::rule) {
    const auto font = strongFont(10.8f, .17f);
    const auto main = s.upToFirstOccurrenceOf("  ", false, false).toUpperCase(), rest = s.fromFirstOccurrenceOf("  ", false, false);
    letter(g, area, main, font, ink, Justification::centredLeft);
    auto from = area.getX() + widthOf(font, main) + 9.f;
    if (rest.isNotEmpty()) { // what it's for, in the smaller voice
        letter(g, area.withLeft(from).translated(0, -.5f), rest, noteFont(14.f), face::label, Justification::centredLeft);
        from += widthOf(noteFont(14.f), rest) + 9.f;
    }
    if (from < area.getRight() - 8.f) line(g, { from, area.getCentreY() }, { area.getRight(), area.getCentreY() }, rule);
}

// Lettering struck into metal: a dark cut with light caught on its lower edge.
inline void stamped(Graphics& g, Box area, const String& s, const juce::Font& font, Justification where, float strength = 1.f) {
    letter(g, area.translated(0, 1.f), s, font, juce::Colours::white.withAlpha(.5f * strength), where);
    letter(g, area, s, font, pewter::stamp.withMultipliedAlpha(strength), where);
}

// A cover plate. The screws sit well in from the edge, where a hand would put them.
inline void coverPlate(Graphics& g, Box area, const Materials& m, int seed, bool hot, float corner = 5.f) {
    g.setColour(face::shade.withAlpha(.26f));
    g.fillRoundedRectangle(area.translated(0, 2.2f), corner);
    Path shape;
    shape.addRoundedRectangle(area, corner);
    {
        Graphics::ScopedSaveState saved(g);
        g.reduceClipRegion(shape);
        const auto lift = hot ? .07f : 0.f;
        g.setGradientFill({ pewter::light.brighter(lift), area.getX(), area.getY(), pewter::base.brighter(lift), area.getX() + area.getWidth() * .25f, area.getBottom(), false });
        g.fillRect(area);
        m.brush(g, area, seed * 53);
    }
    g.setColour(juce::Colours::white.withAlpha(.6f));
    g.drawRoundedRectangle(area.reduced(1.2f).translated(0, .3f), corner - 1.f, .9f);
    g.setColour(pewter::dark.darker(.35f).withAlpha(.85f));
    g.drawRoundedRectangle(area.reduced(.4f), corner, .9f);
}

// ---------------------------------------------------------------------------
// The turned slate knob, with an optional second mark for a revealed target
// ---------------------------------------------------------------------------
struct KnobLook {
    float value = 0;         // 0..1
    float origin = 0;        // where the arc grows from
    float ghost = -1;        // a revealed target, or negative
    Colour accent = face::coral;
    bool hot = false, live = true;
    float modulation = -1;   // where the sound is right now, or negative
};
constexpr float knobStart = juce::MathConstants<float>::pi * 1.22f, knobEnd = juce::MathConstants<float>::pi * 2.78f;
inline float knobAngle(float t) { return knobStart + (knobEnd - knobStart) * juce::jlimit(0.f, 1.f, t); }

inline void knob(Graphics& g, Point c, float outer, const KnobLook& k) {
    const auto big = outer > 50.f;
    const auto trackWidth = big ? 7.f : 4.4f, track = outer - trackWidth * .5f - .5f;
    const auto body = track - trackWidth * .5f - (big ? 5.f : 3.f);
    const auto arc = [&](float a, float b, float r, Colour colour, float w) {
        Path p;
        p.addCentredArc(c.x, c.y, r, r, 0, std::min(a, b), std::max(a, b), true);
        stroke(g, p, colour, w);
    };
    const auto fade = k.live ? 1.f : .4f;

    arc(knobStart, knobEnd, track, face::ruleDeep.withAlpha(.7f), trackWidth + 1.1f);
    arc(knobStart, knobEnd, track, face::putty, trackWidth);
    if (std::abs(k.value - k.origin) > .004f)
        arc(knobAngle(k.origin), knobAngle(k.value), track, (k.hot ? k.accent.brighter(.12f) : k.accent).withMultipliedAlpha(fade), trackWidth * .86f);
    if (k.origin > .01f) disc(g, c.getPointOnCircumference(track, knobAngle(k.origin)), trackWidth * .5f, k.accent.withMultipliedAlpha(fade));
    if (k.modulation >= 0.f) {
        const auto at = c.getPointOnCircumference(track, knobAngle(k.modulation));
        disc(g, at, trackWidth * .74f, face::ochre.darker(.3f));
        disc(g, at, trackWidth * .46f, face::paper);
    }

    // Contact shadow, matte skirt with a machined edge, then the turned cap.
    disc(g, c.translated(0, big ? 5.f : 2.8f), body + .6f, face::shade.withAlpha(.17f));
    disc(g, c.translated(0, big ? 2.2f : 1.3f), body, face::shade.withAlpha(.3f));
    disc(g, c, body, face::slate.darker(.35f));
    g.setGradientFill({ face::ivory.withAlpha(.45f), c.x, c.y - body, face::ivory.withAlpha(.03f), c.x, c.y, false });
    g.drawEllipse(squareAt(c, body * 2.f - 1.2f), big ? 1.2f : .9f);

    if (big) { // The large dial has a fluted grip, so that its size reads as something to hold.
        for (int i = 0; i < 60; ++i) {
            const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(i) / 60.f + knobAngle(k.value);
            const auto lit = .5f + .5f * std::cos(a - .5f);
            line(g, c.getPointOnCircumference(body * .885f, a), c.getPointOnCircumference(body * .975f, a),
                 face::ivory.withAlpha(.05f + .17f * lit), 1.5f);
        }
    }
    const auto cap = squareAt(c, body * (big ? 1.7f : 1.74f));
    g.setGradientFill({ face::slate.brighter(.17f), c.x, cap.getY(), face::slate.darker(.05f), c.x, cap.getBottom(), false });
    g.fillEllipse(cap);
    juce::ColourGradient brushed(face::ivory.withAlpha(.16f), cap.getTopLeft(), face::ivory.withAlpha(.10f), cap.getBottomRight(), false);
    brushed.addColour(.36, face::ivory.withAlpha(.014f));
    brushed.addColour(.64, face::ivory.withAlpha(.014f));
    g.setGradientFill(brushed);
    const int rings = big ? 11 : 5;
    for (int i = 0; i < rings; ++i)
        g.drawEllipse(squareAt(c, cap.getWidth() * (.16f + .82f * static_cast<float>(i) / static_cast<float>(rings - 1))), .7f);

    // A revealed target is a separate mint pointer outside the track, so its shape says so too.
    if (k.ghost >= 0.f) {
        const auto a = knobAngle(k.ghost);
        Path tick;
        const auto size = big ? 7.f : 4.6f;
        tick.addTriangle(0, size * .72f, -size * .72f, -size * .72f, size * .72f, -size * .72f);
        const auto at = juce::AffineTransform::rotation(a).translated(c.getPointOnCircumference(outer + size * .42f, a));
        g.setColour(face::teal);
        g.fillPath(tick, at);
        arc(a - .001f, a + .001f, track, face::teal, trackWidth * .8f);
    }

    Path pointer;
    const auto a = knobAngle(k.value);
    pointer.startNewSubPath(c.getPointOnCircumference(body * (big ? .42f : .36f), a));
    pointer.lineTo(c.getPointOnCircumference(body * (big ? .82f : .84f), a));
    stroke(g, pointer, (k.hot ? juce::Colours::white : face::ivory).withMultipliedAlpha(k.live ? 1.f : .5f), big ? 3.8f : 2.1f);
}

// ---------------------------------------------------------------------------
// Stock widgets: buttons, menus, tooltips and the window corner
// ---------------------------------------------------------------------------
namespace property {
    inline const juce::Identifier dark { "whittleDark" };    // bool: set into the walnut or the glass
    inline const juce::Identifier lampOn { "whittleLamp" };  // bool: draw a lamp that follows the toggle
    inline const juce::Identifier strong { "whittleStrong" };// bool: the one filled action in a group
    inline const juce::Identifier glyph { "whittleGlyph" };  // int: 1 left, 2 right, 3 dots
    inline const juce::Identifier help { "whittleHelp" };
}

class Fittings final : public juce::LookAndFeel_V4 {
public:
    Fittings() {
        const auto clear = juce::Colours::transparentBlack;
        setColour(juce::PopupMenu::backgroundColourId, face::paper);
        setColour(juce::PopupMenu::textColourId, face::ink);
        setColour(juce::PopupMenu::headerTextColourId, face::label);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, face::slate);
        setColour(juce::PopupMenu::highlightedTextColourId, face::ivory);
        setColour(juce::Label::textColourId, face::ink);
        setColour(juce::Label::textWhenEditingColourId, face::ink);
        setColour(juce::Label::backgroundWhenEditingColourId, face::paper);
        setColour(juce::Label::outlineWhenEditingColourId, face::coral);
        setColour(juce::TextEditor::backgroundColourId, face::paper);
        setColour(juce::TextEditor::textColourId, face::ink);
        setColour(juce::TextEditor::highlightColourId, face::ochre.withAlpha(.45f));
        setColour(juce::TextEditor::highlightedTextColourId, face::ink);
        setColour(juce::TextEditor::outlineColourId, face::coral);
        setColour(juce::TextEditor::focusedOutlineColourId, face::coral);
        setColour(juce::CaretComponent::caretColourId, face::coral);
        setColour(juce::ComboBox::textColourId, face::ink);
        setColour(juce::ComboBox::backgroundColourId, face::paper);
        setColour(juce::ComboBox::outlineColourId, face::rule);
        setColour(juce::ComboBox::buttonColourId, clear);
        setColour(juce::TooltipWindow::backgroundColourId, face::slate);
        setColour(juce::TooltipWindow::textColourId, face::ivory);
        setColour(juce::TooltipWindow::outlineColourId, face::ink);
        setColour(juce::ResizableWindow::backgroundColourId, face::linen);
    }

    static bool isDark(const juce::Component& c) { return bool(c.getProperties()[property::dark]); }

    void drawButtonBackground(Graphics& g, juce::Button& b, const Colour&, bool over, bool down) override {
        const auto area = b.getLocalBounds().toFloat().reduced(2.f);
        const bool dark = isDark(b), lamped = b.getProperties()[property::lampOn], on = b.getToggleState() && !lamped, strong = b.getProperties()[property::strong];
        const bool lit = lamped && b.getToggleState();
        const auto alpha = b.isEnabled() ? 1.f : .5f;
        if (!down && !lit) {
            g.setColour((dark ? juce::Colours::black.withAlpha(.4f) : face::shade.withAlpha(.22f)).withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(area.translated(0, 1.4f), 4.5f);
        }
        auto base = dark ? glass::lit.brighter(.10f) : face::paper;
        if (strong || on) base = dark ? glass::coral : face::coral;
        if (lit) base = face::bay;
        if (down) base = base.darker(.13f); else if (over && b.isEnabled()) base = base.brighter(strong || on ? .08f : .04f);
        g.setGradientFill({ base.brighter(.03f).withMultipliedAlpha(alpha), 0, area.getY(), base.darker(.03f).withMultipliedAlpha(alpha), 0, area.getBottom(), false });
        g.fillRoundedRectangle(area, 4.5f);
        const auto edge = lit ? face::teal : strong || on ? base.darker(.32f) : dark ? glass::etch.withAlpha(.3f) : over && b.isEnabled() ? face::ruleDeep : face::rule;
        g.setColour(edge.withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(area.reduced(.5f), 4.5f, lit ? 1.5f : 1.f);
        if (b.hasKeyboardFocus(false)) { g.setColour(face::teal); g.drawRoundedRectangle(area.expanded(1.f), 5.5f, 1.4f); }
    }

    void drawButtonText(Graphics& g, juce::TextButton& b, bool over, bool down) override {
        auto area = b.getLocalBounds().toFloat().translated(0, down ? .8f : 0.f);
        const bool lamped = b.getProperties()[property::lampOn];
        const bool filled = (b.getToggleState() && !lamped) || bool(b.getProperties()[property::strong]);
        auto colour = filled ? face::paper : isDark(b) ? glass::etch : face::ink;
        if (!b.isEnabled()) colour = colour.withMultipliedAlpha(.45f);
        const int glyph = b.getProperties()[property::glyph];
        if (glyph == 1 || glyph == 2) {
            chevron(g, area.getCentre(), glyph == 1 ? juce::MathConstants<float>::pi : 0.f, 4.2f, over && b.isEnabled() ? face::coral : colour, 1.7f);
            return;
        }
        if (glyph == 3) {
            for (auto dx : { -6.f, 0.f, 6.f }) disc(g, area.getCentre().translated(dx, 0), 1.7f, over ? face::coral : colour);
            return;
        }
        const auto font = strongFont(area.getHeight() > 38.f ? 11.8f : 10.8f, .12f);
        const auto word = b.getButtonText().toUpperCase();
        if (lamped) { // lamp and word are centred together
            const Point at(area.getCentreX() - widthOf(font, word) * .5f - 6.f, area.getCentreY());
            if (b.getToggleState()) glow(g, at, 11.f, face::teal.withAlpha(.35f));
            disc(g, at, 3.4f, b.getToggleState() ? face::teal : face::putty);
            g.setColour(b.getToggleState() ? face::teal.darker(.4f) : face::ruleDeep);
            g.drawEllipse(squareAt(at, 6.8f), .9f);
            area = area.translated(8.f, 0);
        }
        letter(g, area.reduced(5, 0), word, font, colour);
    }

    juce::Font getComboBoxFont(juce::ComboBox& b) override { return readoutFont(b.getHeight() > 34 ? 16.f : 13.5f); }
    void drawComboBox(Graphics& g, int w, int h, bool down, int, int, int, int, juce::ComboBox& b) override {
        const auto area = Area(w, h).toFloat().reduced(1.f, 2.f);
        const bool active = down || b.isMouseOver(true) || b.isPopupActive();
        const auto alpha = b.isEnabled() ? 1.f : .5f;
        g.setColour(face::shade.withAlpha(.18f * alpha));
        g.fillRoundedRectangle(area.translated(0, 1.3f), 4.5f);
        g.setColour(face::paper.withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(area, 4.5f);
        g.setColour((active && b.isEnabled() ? face::ruleDeep : face::rule).withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(area.reduced(.5f), 4.5f, 1.f);
        if (b.hasKeyboardFocus(true)) { g.setColour(face::teal); g.drawRoundedRectangle(area, 5.f, 1.4f); }
        chevron(g, { area.getRight() - 13.f, area.getCentreY() }, juce::MathConstants<float>::halfPi, h > 34 ? 4.f : 3.3f,
                (active ? face::coral : face::label).withMultipliedAlpha(alpha));
    }
    void positionComboBoxText(juce::ComboBox& b, juce::Label& l) override {
        l.setBounds(b.getHeight() > 34 ? 9 : 5, 1, std::max(0, b.getWidth() - (b.getHeight() > 34 ? 36 : 27)), b.getHeight() - 2);
        l.setFont(getComboBoxFont(b));
        l.setColour(juce::Label::textColourId, face::ink);
        l.setMinimumHorizontalScale(.78f);
    }
    void drawComboBoxTextWhenNothingSelected(Graphics& g, juce::ComboBox& b, juce::Label& l) override {
        letter(g, l.getBounds().toFloat().withTrimmedLeft(5.f), b.getTextWhenNothingSelected(), getComboBoxFont(b), face::ink, Justification::centredLeft);
    }

    juce::Font getPopupMenuFont() override { return readoutFont(14.f); }
    int getPopupMenuBorderSize() override { return 6; }
    void drawPopupMenuBackground(Graphics& g, int w, int h) override {
        g.fillAll(face::paper);
        g.setColour(face::ruleDeep);
        g.drawRect(0, 0, w, h, 1);
    }
    void drawPopupMenuSectionHeader(Graphics& g, const Area& area, const String& s) override {
        letter(g, area.toFloat().reduced(14, 0).withTrimmedBottom(3), s.toUpperCase(), strongFont(9.8f, .16f), face::label, Justification::bottomLeft);
    }
    int getPopupMenuColumnSeparatorWidthWithOptions(const juce::PopupMenu::Options&) override { return 9; }
    void drawPopupMenuColumnSeparatorWithOptions(Graphics& g, const Area& area, const juce::PopupMenu::Options&) override {
        g.setColour(face::rule);
        g.fillRect(area.withSizeKeepingCentre(1, std::max(0, area.getHeight() - 16)));
    }
    void drawPopupMenuItem(Graphics& g, const Area& area, bool separator, bool active, bool highlighted, bool ticked, bool,
                           const String& s, const String& shortcut, const juce::Drawable*, const Colour*) override {
        if (separator) {
            g.setColour(face::rule);
            g.fillRect(area.withSizeKeepingCentre(area.getWidth() - 22, 1));
            return;
        }
        const bool chosen = highlighted && active;
        if (chosen) { g.setColour(face::slate); g.fillRoundedRectangle(area.toFloat().reduced(5, 1), 3.5f); }
        if (ticked) disc(g, { static_cast<float>(area.getX()) + 15.f, area.toFloat().getCentreY() }, 2.6f, face::coral);
        const auto colour = (chosen ? face::ivory : face::ink).withMultipliedAlpha(active ? 1.f : .45f);
        letter(g, area.toFloat().withTrimmedLeft(26).withTrimmedRight(12), s, getPopupMenuFont(), colour, Justification::centredLeft);
        if (shortcut.isNotEmpty())
            letter(g, area.toFloat().withTrimmedRight(14), shortcut, labelFont(11.5f, 0), colour.withMultipliedAlpha(.7f), Justification::centredRight);
    }
    void getIdealPopupMenuItemSize(const String& s, bool separator, int, int& w, int& h) override {
        h = separator ? 9 : 26;
        w = separator ? 50 : static_cast<int>(widthOf(getPopupMenuFont(), s)) + 54;
    }

    juce::Rectangle<int> getTooltipBounds(const String& s, juce::Point<int> at, Area parent) override {
        juce::TextLayout layout;
        juce::AttributedString a;
        a.append(s, bodyFont(13.f), face::ivory);
        layout.createLayout(a, 290.f);
        const int w = static_cast<int>(std::ceil(layout.getWidth())) + 22, h = static_cast<int>(std::ceil(layout.getHeight())) + 14;
        return Area(at.x > parent.getCentreX() ? at.x - w - 12 : at.x + 18, at.y > parent.getCentreY() ? at.y - h - 8 : at.y + 18, w, h).constrainedWithin(parent);
    }
    void drawTooltip(Graphics& g, const String& s, int w, int h) override {
        g.fillAll(face::slate);
        juce::AttributedString a;
        a.append(s, bodyFont(13.f), face::ivory);
        a.setJustification(Justification::centredLeft);
        a.draw(g, Box(static_cast<float>(w), static_cast<float>(h)).reduced(11, 5));
    }
    void drawCornerResizer(Graphics& g, int w, int h, bool over, bool dragging) override {
        const auto right = static_cast<float>(w) - 3.f, bottom = static_cast<float>(h) - 3.f;
        for (auto d : { 4.f, 8.f, 12.f })
            line(g, { right - d, bottom }, { right, bottom - d }, over || dragging ? face::label : face::ruleDeep, 1.1f);
    }
};

} // namespace whittle::ui
