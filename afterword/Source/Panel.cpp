#include "Plugin.h"
#include "Panel.h"

namespace afterword {
using namespace dawn::ui;
namespace {
const Theme printing {Colour(0xffa64633), Colour(0xff201c2b), Colour(0xff392d39),
                      Colour(0xffe6bcc3), Colour(0xfff6af75),
                      "a backwards answering machine",
                      "Leave a gap for one reply. Press Reply or step on CC64 to choose your own moment."};
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
const Rect field {36, 98, 680, 278};
const Rect gate {747, 162, 193, 139};

// Two swifts, drawn as swept wings in opposite directions above the time traces.
void swift(Graphics& g, Point p, float scale, float tilt, Colour c) {
    Path bird;
    bird.startNewSubPath(-49, -10);
    bird.cubicTo(-24, -12, -16, -9, -5, -2);
    bird.quadraticTo(3, -17, 25, -31);
    bird.cubicTo(18, -20, 10, -13, 7, -4);
    bird.lineTo(15, -3);
    bird.lineTo(7, 0);
    bird.quadraticTo(0, 3, -5, 5);
    bird.lineTo(-16, 13);
    bird.lineTo(-11, 5);
    bird.lineTo(-23, 8);
    bird.lineTo(-12, 1);
    bird.quadraticTo(-21, -6, -49, -10);
    bird.closeSubPath();
    bird.applyTransform(juce::AffineTransform::scale(scale, std::abs(scale)).rotated(tilt).translated(p.x, p.y));
    g.setColour(c);
    g.fillPath(bird);
}

class ReturnFace final : public Face {
public:
    explicit ReturnFace(Plugin& owner) : Face(owner, printing), fx(owner.engine) {
        button("reply", "Reply", {42, 396, 108, 42}, Style::beacon, "Answer now, even while the note is ringing. CC64 also works.",
               [this] { unit.post({Afterword::reply}); });
        button("cut", "Cut", {158, 396, 78, 42}, Style::key, "Fade the current answer and cancel the pending one.",
               [this] { unit.post({Afterword::cut}); });
        toggle(Afterword::manual, {250, 396, 84, 42});
        toggle(Afterword::wetOnly, {343, 396, 110, 42});
        button("testNote", "Test note", {477, 396, 127, 42}, Style::key,
               "Play one short string sound through the effect without opening a microphone.",
               [this] { unit.post({Afterword::testNote}); });
        selector(Afterword::pitch, {818, 397, 131, 40});
        knobs(18, 351, "Find the ending", {Afterword::pause, Afterword::reach, Afterword::length});
        knobs(379, 351, "Turn it around", {Afterword::swell, Afterword::scatter, Afterword::shade}, true);
        knobs(740, 242, "Return", {Afterword::send, Afterword::output});
    }

    ~ReturnFace() override { if (dragging) end(Afterword::floorDb); }
    void refresh() override {
        const auto& v = fx.view;
        const auto lastLevel = input;
        input = std::max(db(v.input.load()), input - 1.8f);
        const auto lastState = state;
        state = v.state.load();
        const int cursor = v.head.load();
        const float floor = unit.value(Afterword::floorDb);
        const float pause = unit.value(Afterword::pause);
        if (cursor != head || lastState != state || state == Afterword::answering || std::abs(pause - shownPause) > .5f ||
            std::abs(lastLevel - input) > .02f || std::abs(floor - shownFloor) > .001f || dragging) {
            head = cursor;
            shownFloor = floor;
            shownPause = pause;
            repaint(stage);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override {
        setMouseCursor(gate.contains(e.getPosition()) ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!gate.contains(e.getPosition())) return;
        dragging = true;
        begin(Afterword::floorDb);
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging) return;
        move(Afterword::floorDb, std::clamp(-72.f + (288.f - e.position.y) * 72.f / 124.f, -72.f, -10.f));
        status("Set the floor above the background noise, below the quietest note you want to catch.", 60);
        repaint(stage);
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (dragging) end(Afterword::floorDb);
        dragging = false;
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (gate.contains(e.getPosition())) unit.set(Afterword::floorDb, Afterword::presets[0].values[Afterword::floorDb], true);
    }
    void draw(Graphics& g) override {
        const auto wash = theme.light.withAlpha(.17f);
        line(g, {731, 103}, {731, 364}, wash);
        line(g, {40, 379}, {960, 379}, wash);
        const auto& v = fx.view;
        const auto area = field.toFloat();
        const auto axis = 237.f;
        const Colour outgoing {0xfff3b27e}, returning {0xffc7b2e2};
        const auto lit = state == Afterword::answering ? returning : outgoing;
        glow(g, {554, 198}, 195, Colour(0xffdd8d73).withAlpha(.092f));
        for (int i = 0; i < 6; ++i) {
            const float size = 123.f + 19.f * static_cast<float>(i);
            g.setColour(theme.light.withAlpha(.093f - .011f * static_cast<float>(i)));
            g.drawEllipse(Box(0, 0, size, size).withCentre({550, 232}), 1.f);
        }
        // A crescent, printed with lines like the plate in an old field guide.
        for (int i = -29; i <= 29; i += 2) {
            const auto y = static_cast<float>(i);
            const auto rad = std::sqrt(900.f - y*y);
            const float inner = std::max(-rad, std::min(rad, std::sqrt(std::max(0.f, 900.f - (y + 6.f) * (y + 6.f))) - 14.f));
            line(g, {550 + inner, 185 + y}, {550 + rad, 185 + y}, outgoing.withAlpha(.56f), 1.3f);
        }
        for (int i = 0; i < 65; ++i) {
            const float x = 50.f + static_cast<float>(i) * 10.1f;
            const auto h = i % 16 == 0 ? 8.f : (i % 4 == 0 ? 4.5f : 2.f);
            line(g, {x, axis - h}, {x, axis + h}, theme.light.withAlpha(.27f));
        }
        for (int i = 1; i < 4; ++i) {
            const float x = 50.f + 161.6f * static_cast<float>(i);
            for (float j = 154; j < 325; j += 5) line(g, {x, j}, {x, j + 1}, wash);
        }
        line(g, {48, axis}, {698, axis}, theme.light.withAlpha(.34f));

        const float play = v.progress.load();
        const auto f = static_cast<float>(v.replies.load() > 0);
        const auto drift = 11.f * std::sin(play * std::numbers::pi_v<float>);
        swift(g, {349, 180.f - drift}, .98f, -.16f, ivory.withAlpha(.63f));
        swift(g, {421, 156.f - .55f * drift}, .51f, .22f, ivory.withAlpha(.46f));
        swift(g, {472.f - 90.f * play, 313.f - drift}, -.78f, .18f, returning.withAlpha(.32f + .3f * f));
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(field);
            constexpr auto n = Afterword::View::width;
            for (size_t i = 0; i < n; ++i) {
                const auto j = (i + static_cast<size_t>(head)) % n;
                const float x = 50.f + static_cast<float>(i) * 646.f / static_cast<float>(n - 1);
                const auto vertical = [&](float gain, float sign, Colour colour) {
                    const float h = 92.f * dawn::unit((db(gain) + 60.f) / 55.f);
                    if (h > 1.f) line(g, {x, axis + 1.7f * sign}, {x, axis + (h + 1.7f) * sign}, colour, 1.7f);
                };
                vertical(v.direct[j].load(), -1.f, outgoing);
                vertical(v.backwards[j].load(), 1.f, returning);
            }
        }
        const auto current = std::clamp(state, 0, 4);
        constexpr std::array<const char*, 5> statusText {"Listening", "Hearing you", "In the gap", "Answering", "Making way"};
        small(g, {51, 108, 168, 19}, "What you play", outgoing, left, 11.f);
        small(g, {51, 342, 188, 19}, "What comes back", returning, left, 11.f);
        small(g, {530, 106, 145, 22}, statusText[static_cast<size_t>(current)], ivory, right);
        pilot(g, {691, 116}, lit, current == 0 ? .08f : 1.f);
        const auto span = v.captured.load();
        const String captured = span > 0 ? String("Last ending    ") + String(span, 2) + " s" : String("4 s of history");
        text(g, {470, 340, 226, 23}, captured, italic(14.f), theme.light, right);
        cornerMarks(g, area, wash);

        small(g, {758, 104, 189, 26}, "Input level", theme.light, left, 11.f);
        text(g, {759, 126, 181, 24}, input > -71.f ? String(input, 1) + " dB" : String::fromUTF8("−∞ dB"),
             type(17, 0, true), ivory, left);
        const auto yOf = [](float level) { return 288.f - (level + 72.f) * (124.f / 72.f); };
        const float at = yOf(unit.value(Afterword::floorDb));
        for (int i = 0; i <= 36; ++i) {
            const auto level = -2.f * static_cast<float>(i), y = yOf(level);
            const auto colour = level > input ? theme.light.withAlpha(.18f) : (y > at ? theme.light : theme.signal);
            line(g, {766, y}, {832.f, y}, colour, 2.25f);
            if (i % 6 == 0)
                text(g, {850, y - 10.f, 61, 20}, String(i * -2), type(10.5f, .03f), theme.light.withAlpha(.82f), left);
        }
        line(g, {759, at}, {839, at}, theme.signal, 2);
        Path arrow;
        arrow.addTriangle(841, at, 849, at - 5, 849, at + 5);
        g.setColour(theme.signal); g.fillPath(arrow);
        small(g, {894, 154, 57, 20}, "Wait", theme.light, right, 9.5f);
        text(g, {884, 180, 67, 25}, String(juce::roundToInt(unit.value(Afterword::pause))) + " ms", type(13), ivory, right);
        small(g, {759, 307, 74, 25}, "Floor", theme.signal, left, 11.f);
        text(g, {829, 306, 118, 25}, display(unit.specs[Afterword::floorDb], unit.value(Afterword::floorDb)), type(15, 0, true), ivory, right);
        text(g, {759, 334, 185, 26}, "Drag the line to set", italic(14), theme.light, left);
        small(g, {702, 394, 103, 45}, "Register", theme.light, right);
        if (play > 0.f) {
            const auto x = 696.f - 645.f * play;
            line(g, {x, 328}, {696, 328}, returning.withAlpha(.47f), 1.4f);
            disc(g, {x, 328}, 2.8f, returning);
        }
    }
private:
    Afterword& fx;
    int state = 0, head = 0;
    float input = -72.f, shownFloor = 0, shownPause = 0;
    bool dragging = false;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<ReturnFace>(*this));
}
} // namespace afterword

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new afterword::Plugin(); }
#endif
