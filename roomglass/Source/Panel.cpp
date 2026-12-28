#include "Plugin.h"
#include "GlassKit.h"

namespace roomglass {
using namespace dawn::ui;
namespace {
using R = Roomglass;
using Settings = Roomglass::Settings;
using glass::words;
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
constexpr auto middle = Justification::centred;

const Theme blueprint {Colour(0xff44698c), Colour(0xff1a2636), Colour(0xff293b50), Colour(0xffc6d5e2), Colour(0xffa9c6df),
                       "a reverb you can see through",
                       "Drag the source, the microphones and the walls. Listen to Direct, Early and Late one at a time."};

// The one colour rule of this face: each layer of the sound has its own light, everywhere.
enum Layer : size_t { directLayer, earlyLayer, lateLayer, layers };
const std::array<Colour, layers> lights {ivory, gold, mint};
constexpr std::array<const char*, layers> layerNames {"Direct", "Early", "Late"};
constexpr std::array<size_t, layers> layerKnobs {R::direct, R::early, R::late};

constexpr std::array<const char*, 4> wallNames {"far wall", "right wall", "near wall", "left wall"};
constexpr std::array<const char*, 4> materialNames {"Velvet", "Cedar", "Plaster", "Stone"};
constexpr std::array<float, 4> materials {R::velvet, R::cedar, R::plaster, R::stone};

constexpr std::array<glass::Lesson, Plugin::lessonCount> lessons {{
    {"Three layers", "Loop a sung line, or a few picked notes.",
     {"Set Listen to Direct. This is the sound with no room at all.",
      "Set Listen to Early. Each gold ray is one bounce off a wall.",
      "Set Listen to Late. The bounces have blurred into a tail.",
      "Go back to All and pick out each layer by ear."},
     "Dry and close, then a short boxy slap, then a wash with no front edge."},
    {"Near and far", "Loop a sung line, not too loud.",
     {"The microphones start inside the dotted ring. The voice is right there.",
      "Drag them slowly away. The room grows up around the voice.",
      "Stop when you cannot say which is louder. Look where the ring is.",
      "Go to the near wall, then set Listen to Direct. That never changed."},
     "A singer walking away from you, though the voice itself never gets any quieter."},
    {"What the walls are made of", "Loop short notes or a snare, with gaps.",
     {"The walls are stone. Wait for one note to die away completely.",
      "Click a wall, then hold Shift and click Velvet to change all four.",
      "Watch the decay graph. Treble falls furthest, bass hangs on.",
      "Do the same with Cedar and Plaster, a phrase on each."},
     "Stone rings on and stays bright. Velvet is short and dull, with a little bass left over."},
    {"One hard wall", "Loop a dry take: speech or picked guitar.",
     {"Set Listen to Early. The one stone wall gives one clear bounce.",
      "Go back to All, then turn Early right down. The take goes flat.",
      "Bring Early back and drag the far wall away. The bounce comes later.",
      "Click the far wall and choose Velvet. The place almost disappears."},
     "One quick copy behind the sound. With it the take is somewhere."},
    {"Small and hard, big and soft", "Loop a snare, a clap or short picked notes.",
     {"A small stone room. Set Listen to Early: the bounces crowd the note.",
      "Drag two walls out to about 20 m. The gold sticks slide right.",
      "Click a wall and Shift-click Velvet. On All, the tail is now shorter.",
      "Turn Decay up until it lasts as long as before. Still a big room."},
     "The wait before the first bounce tells you the size. The length of the tail does not."},
    {"Pre-delay", "Loop a sung line with clear consonants.",
     {"The reverb starts almost with the word and blurs its front.",
      "Turn Pre-delay up to about 60 ms. Watch the gap open in Arrivals.",
      "Set Listen to Late, then All. The room now answers the word.",
      "Go on to 200 ms, then come back until it is one sound again."},
     "Each word clear, then its room. Too far, and the reverb comes loose like an echo."},
    {"The Abbey Road filter", "Loop a voice with plenty of S sounds.",
     {"Set Listen to Late. Every S splashes and the low notes boom.",
      "Press Abbey Road. Now the reverb hears only the middle.",
      "Click it on and off, and watch the shaded ends of the graph.",
      "Go back to All and do it again. The voice itself never changes."},
     "The boom and the hiss leave the reverb. It is just as long, but out of the way."},
    {"Four machines", "Loop one short sound: a snare or a clap.",
     {"Leave the knobs alone. Click through the four Types, a bar on each.",
      "Set Listen to Early. Plate and Spring are silent: they have no walls.",
      "Set Listen to Late and go round again. Compare how each one starts.",
      "Go back to All and pick the one that suits the sound."},
     "Room sits close. Plate is smooth at once. Spring drips. Hall blooms slowly."},
    {"On a send", "Put Roomglass on a bus that several tracks feed.",
     {"Direct is off here. The tracks already carry their own dry sound.",
      "Send it some voice, then a little guitar. More is further back.",
      "Mute the return. The parts come apart. Unmute it to join them.",
      "Turn Direct up: the parts only get louder. Turn it off again."},
     "Two parts standing in one place, each as near or as far as its send."}
}};

// Type, Width, Depth, Source across and back, Mics across and back, Spread, Far, Right, Near and Left walls,
// Decay, Pre-delay, Low cut, High cut, Direct, Early, Late, Listen, Output.
constexpr size_t lessonControls = R::learn;
constexpr float V = R::velvet, C = R::cedar, P = R::plaster, S = R::stone;
constexpr std::array<std::array<float, lessonControls>, Plugin::lessonCount> starts {{
    {R::room, 8, 11, .5f, .74f, .42f, .42f, .4f, P, P, P, P, 1, 0, 20, 20000, 0, -3, -13, R::all, 0},
    {R::room, 7, 10, .5f, .8f, .5f, .715f, .25f, C, C, C, C, .4f, 0, 20, 20000, 0, -3, 0, R::all, 0},
    {R::room, 6, 8, .5f, .75f, .5f, .4f, .4f, S, S, S, S, 1, 0, 20, 20000, 0, -4, -12, R::all, 0},
    {R::room, 10, 10, .5f, .42f, .5f, .72f, .3f, S, V, V, V, .5f, 0, 20, 20000, 0, 0, -30, R::all, 0},
    {R::room, 3, 3.5f, .4f, .66f, .55f, .34f, .4f, S, S, S, S, 1, 0, 20, 20000, 0, 0, -14, R::all, 0},
    {R::hall, 14, 20, .5f, .75f, .5f, .5f, .5f, P, P, P, P, .7f, 0, 20, 20000, 0, -10, -12, R::all, 0},
    {R::plate, 2, 2, .3f, .5f, .7f, .5f, .6f, P, P, P, P, 1, 20, 20, 20000, 0, -40, -5, R::all, 0},
    {R::room, 6, 8, .35f, .7f, .6f, .4f, .4f, P, P, P, P, .7f, 0, 20, 20000, 0, -4, -9, R::all, 0},
    {R::room, 7, 9, .45f, .72f, .52f, .4f, .5f, P, P, P, P, .7f, 20, 200, 10000, -40, -6, -11, R::all, 0}
}};

constexpr float off = -39.95f; // the bottom stop of a layer's knob
String whole(float x) { return words(x < -.5f ? "−" : "") + String(std::abs(juce::roundToInt(x))); }
String metres(float x) { return String(x, std::abs(x - std::round(x)) < .05f ? 0 : 1); }
String seconds(float x) { return String(x, x < .995f ? 2 : 1) + " s"; }
// How bright a layer's light burns for a level in decibels.
float lit(float level) { return dawn::unit((level + 58.f) / 50.f); }
Colour glassColour() { return blueprint.recess.darker(.45f); }
float mean(const R::Bounce& b) { return .5f * (b.left + b.right); }

// What the engine is doing now, shared by the three pictures.
struct Scene {
    Settings now {};
    R::Plan plan;
    std::array<float, layers> level {-72.f, -72.f, -72.f}; // dBFS
    std::array<float, R::bands> energy {};
    int hot = -1; // the bounce under the pointer, in whichever picture

    bool learning() const { return now[R::learn] > .5f; }
    int listening() const { return juce::roundToInt(now[R::listen]); }
    R::Kind kind() const { return static_cast<R::Kind>(juce::roundToInt(now[R::kind])); }
    bool silent(size_t layer) const { return now[layerKnobs[layer]] < off || (layer == earlyLayer && !plan.walls); }
    // Whatever reaches the speakers is the thing that is lit.
    float light(size_t layer) const {
        const int which = listening();
        const float solo = which == R::all || which == static_cast<int>(layer) + 1 ? 1.f : .2f;
        return solo * (silent(layer) ? .3f : 1.f);
    }
    float knob(size_t layer) const { return silent(layer) ? 0.f : dawn::dbGain(now[layerKnobs[layer]]); }
    String name(int bounce) const {
        const auto& b = plan.bounces[static_cast<size_t>(bounce)];
        String s = wallNames[static_cast<size_t>(b.wall[0])];
        if (b.order == 2) s << ", " << wallNames[static_cast<size_t>(b.wall[1])];
        const auto dot = words(" · ");
        s << dot << juce::roundToInt(b.ms + now[R::predelay]) << " ms";
        return silent(earlyLayer) ? s : s + dot + whole(db(mean(b) * knob(earlyLayer))) + " dB";
    }
};

void tag(Graphics& g, Box box, const String& s, Colour colour) {
    g.setColour(blueprint.recess.darker(.7f).withAlpha(.94f));
    g.fillRoundedRectangle(box, 4.f);
    g.setColour(colour.withAlpha(.6f));
    g.drawRoundedRectangle(box.reduced(.4f), 4.f, .8f);
    text(g, box, s, type(11.f, 0, true), colour, middle);
}
float wide(const juce::Font& font, const String& s) { return juce::GlyphArrangement::getStringWidth(font, s); }

// One wall seen from above. `inside` is the side the room is on. Materials between two
// swatches, which only automation can reach, show a mixture of both.
void drawWall(Graphics& g, Box a, int inside, float material) {
    static const std::array<Colour, 4> base {Colour(0xff6a2b4b), Colour(0xffb0693a), Colour(0xffe3ddcf), Colour(0xff8697a6)};
    const float at = dawn::unit(material) * 3.f;
    const auto j = std::min(size_t(2), static_cast<size_t>(at));
    const auto colour = base[j].interpolatedWith(base[j + 1], at - static_cast<float>(j));
    const auto share = [at](float which) { return dawn::unit(1.f - std::abs(at - which)); };
    const bool level = inside % 2 == 0; // far and near walls run across
    const float length = level ? a.getWidth() : a.getHeight(), depth = level ? a.getHeight() : a.getWidth();
    // u runs along the wall, v from its outer face to its inner one.
    const auto cell = [&](float u, float v, float du, float dv) {
        if (inside == R::northWall) return Box(a.getX() + u, a.getY() + v, du, dv);
        if (inside == R::southWall) return Box(a.getX() + u, a.getBottom() - v - dv, du, dv);
        if (inside == R::westWall) return Box(a.getX() + v, a.getY() + u, dv, du);
        return Box(a.getRight() - v - dv, a.getY() + u, dv, du);
    };
    const auto put = [&](Colour c, float u, float v, float du, float dv) {
        g.setColour(c);
        g.fillRect(cell(u, v, std::min(du, length - u), dv));
    };
    const auto black = juce::Colours::black, white = juce::Colours::white;
    if (const float s = share(0); s > 0.f) {
        // Hanging folds, whose rounded fronts swell into the room.
        const float fold = length / std::max(1.f, std::round(length / 8.f));
        put(colour.darker(.5f), 0, 0, length, depth);
        for (float u = 0; u < length - 1.f; u += fold) {
            g.setColour(colour.withAlpha(s));
            g.fillRoundedRectangle(cell(u + .4f, depth * .1f, fold - .8f, depth * .9f + 2.4f), 3.4f);
            g.setColour(white.withAlpha(.2f * s));
            g.fillRoundedRectangle(cell(u + fold * .3f, depth * .3f, 1.5f, depth * .6f), .7f);
        }
    }
    if (share(0) < 1.f) {
        g.setColour(colour.withAlpha(1.f - share(0)));
        g.fillRect(a);
    }
    if (const float s = share(1); s > 0.f) {
        // Boards, with the grain running along them.
        for (int i = 0; i < 4; ++i) {
            const float v = depth * (.16f + .21f * static_cast<float>(i));
            for (float u = -9.f * static_cast<float>(i); u < length; u += 31.f)
                put(Colour(0xff5c2c12).withAlpha(.5f * s), std::max(0.f, u), v, 22.f + std::min(0.f, u), 1.f);
        }
        for (float u = 43.f; u < length - 6.f; u += 43.f) put(Colour(0xff4a220e).withAlpha(.9f * s), u, 0, 1.4f, depth);
        put(white.withAlpha(.24f * s), 0, depth - 1.3f, length, 1.3f);
    }
    if (const float s = share(2); s > 0.f) {
        // Smooth and pale: only a skim coat over a slightly darker backing.
        put(Colour(0xff9d9687).withAlpha(.7f * s), 0, 0, length, depth * .3f);
        put(white.withAlpha(.55f * s), 0, depth - 1.6f, length, 1.6f);
    }
    if (const float s = share(3); s > 0.f) {
        // Two courses of blocks, no two quite the same grey.
        const float block = length / std::max(1.f, std::round(length / 19.f));
        int n = 0;
        for (int course = 0; course < 2; ++course)
            for (float u = course == 0 ? 0.f : -.5f * block; u < length - 1.f; u += block) {
                const float from = std::max(0.f, u), tone = static_cast<float>((n++ * 37) % 11) / 11.f;
                put((tone > .5f ? white : black).withAlpha(std::abs(tone - .5f) * .5f * s), from, .5f * depth * static_cast<float>(course),
                    block - from + u, .5f * depth);
                put(Colour(0xff25313d).withAlpha(.85f * s), from, .5f * depth * static_cast<float>(course), 1.2f, .5f * depth);
            }
        put(Colour(0xff25313d).withAlpha(.85f * s), 0, .5f * depth - .6f, length, 1.2f);
    }
    g.setColour(black.withAlpha(.5f));
    g.drawRect(a, .8f);
}

// Four samples of wall, laid on the glass beside the wall they are for.
class Swatches final : public juce::Component {
public:
    std::function<void(float material, bool everywhere)> onChoose;
    Swatches() {
        setComponentID("swatches");
        setTitle("Wall material");
        for (size_t i = 0; i < keys.size(); ++i) {
            const String name = materialNames[i];
            keys[i] = std::make_unique<glass::Press>(name, name.toLowerCase(), [this, i, name](Graphics& g, Box a, bool over, bool) {
                const auto sample = a.reduced(3.f, 2.f).withHeight(13.f);
                drawWall(g, sample, R::northWall, materials[i]);
                const bool chosen = std::abs(material - materials[i]) < .02f;
                if (chosen || over) {
                    g.setColour(chosen ? ivory : ivory.withAlpha(.5f));
                    g.drawRoundedRectangle(sample.expanded(2.f), 2.5f, 1.4f);
                }
                small(g, a.withTrimmedTop(18.f), name, chosen || over ? ivory : blueprint.light, middle, 8.8f);
            });
            glass::explain(*keys[i], name + ". Hold Shift to change all four walls.");
            keys[i]->onClick = [this, i] {
                if (onChoose) onChoose(materials[i], juce::ModifierKeys::currentModifiers.isShiftDown());
            };
            addAndMakeVisible(*keys[i]);
        }
    }
    static Rect size(bool level) { return level ? Rect(0, 0, 230, 56) : Rect(0, 0, 118, 92); }
    void show(const String& which, float value) {
        material = value;
        title = which;
        repaint();
    }
    void resized() override {
        const bool level = getWidth() > 200;
        const int w = level ? 55 : 55, h = 32;
        for (int i = 0; i < 4; ++i)
            keys[static_cast<size_t>(i)]->setBounds(4 + w * (level ? i : i % 2), 20 + (level ? 0 : (i / 2) * (h + 1)), w, h);
    }
    void paint(Graphics& g) override {
        const auto a = getLocalBounds().toFloat().reduced(.5f);
        g.setColour(blueprint.recess.darker(.6f).withAlpha(.97f));
        g.fillRoundedRectangle(a, 5.f);
        g.setColour(blueprint.signal.withAlpha(.6f));
        g.drawRoundedRectangle(a, 5.f, 1.f);
        small(g, a.withHeight(20.f).reduced(8.f, 0), title, blueprint.signal, left, 9.2f);
        if (getWidth() > 200) text(g, a.withHeight(20.f).reduced(8.f, 0), "Shift: all four", italic(11.6f), blueprint.light, right);
    }
private:
    std::array<std::unique_ptr<glass::Press>, 4> keys;
    String title;
    float material = -1.f;
};

// The room from above, to scale. Everything on it can be taken hold of.
class Floorplan final : public juce::Component {
public:
    Floorplan(Plugin& p, Scene& shared, std::function<void(int)> point) : fx(p), scene(shared), onPoint(std::move(point)) {
        setTitle("Floorplan");
        setComponentID("floorplan");
        setDescription("The room from above. Drag the source, the microphones or a wall. Click a wall to choose its material.");
        getProperties().set("help", resting);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        swatches.onChoose = [this](float material, bool everywhere) {
            for (int i = 0; i < 4; ++i)
                if (everywhere || chosen == allWalls || chosen == i) fx.set(R::north + static_cast<size_t>(i), material, true);
        };
        addChildComponent(swatches);
    }
    ~Floorplan() override { release(); }

    Rect solid() const { return getBounds().withTrimmedTop(juce::roundToInt(headingHeight)).reduced(6, 1); }
    Point sourceAt() const { return place(scene.plan.source); }
    Point micsAt() const { return (place(scene.plan.micLeft) + place(scene.plan.micRight)) * .5f; }
    Box roomArea() const { return view; }

    // Every frame: ease towards the fitted view after a wall is let go.
    void animate(bool moved) {
        const auto goal = grip == Grip::wall ? held() : fitted();
        if (goal != view) {
            const bool jump = grip == Grip::wall || view.isEmpty() || scene.plan.walls != wasWalls;
            const auto step = [jump](float a, float b) { return jump || std::abs(b - a) < .3f ? b : a + .28f * (b - a); };
            view = Box::leftTopRightBottom(step(view.getX(), goal.getX()), step(view.getY(), goal.getY()),
                                           step(view.getRight(), goal.getRight()), step(view.getBottom(), goal.getBottom()));
            wasWalls = scene.plan.walls;
            moved = true;
        }
        if (!scene.plan.walls && chosen >= 0) choose(-1);
        if (chosen >= 0 && moved) offer();
        if (moved) repaint(solid().reduced(1) - getPosition());
    }
    void resized() override { view = {}; choose(-1); }

    void mouseMove(const juce::MouseEvent& e) override {
        const auto hit = find(e.position);
        point(hit.grip == Grip::ray ? hit.index : -1);
        if (hit.grip != hover.grip || hit.index != hover.index) {
            hover = hit;
            setMouseCursor(cursorFor(hit));
            getProperties().set("help", helpFor(hit));
            repaint();
        }
    }
    void mouseExit(const juce::MouseEvent&) override { hover = {}; point(-1); repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        const auto hit = find(e.position);
        point(-1);
        from = view;
        grabbed = hit.grip == Grip::source ? sourceAt() - e.position : micsAt() - e.position;
        start = {scene.now[R::width], scene.now[R::depth]};
        pressed = hit;
        if (hit.grip != Grip::wall) choose(-1);
        if (hit.grip == Grip::source || hit.grip == Grip::mics) take(hit);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (pressed.grip == Grip::wall && grip != Grip::wall) {
            if (e.position.getDistanceFrom(e.mouseDownPosition) < 3.f) return;
            choose(-1);
            take(pressed);
        }
        if (grip == Grip::source || grip == Grip::mics) {
            const auto to = e.position + grabbed;
            const auto across = (to.x - view.getX()) / view.getWidth(), back = (view.getBottom() - to.y) / view.getHeight();
            // The engine keeps both 30 cm off the walls, so the control stops there too.
            const float x = .3f / scene.plan.width, y = .3f / scene.plan.depth;
            fx.set(grip == Grip::source ? R::sourceX : R::micX, std::clamp(across, x, 1.f - x), false);
            fx.set(grip == Grip::source ? R::sourceY : R::micY, std::clamp(back, y, 1.f - y), false);
        } else if (grip == Grip::wall) fx.set(sizeOf(pressed.index), stretched(e.position - e.mouseDownPosition), false);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        const bool click = pressed.grip == Grip::wall && grip != Grip::wall && scene.plan.walls;
        release();
        if (click) choose(e.mods.isShiftDown() ? allWalls : chosen == pressed.index ? -1 : pressed.index);
        pressed = {};
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        const auto hit = find(e.position);
        const auto home = [this](size_t i) { fx.set(i, R::presets[0].values[i], true); };
        if (hit.grip == Grip::source) { home(R::sourceX); home(R::sourceY); }
        if (hit.grip == Grip::mics) { home(R::micX); home(R::micY); }
    }

    void paint(Graphics& g) override {
        if (g.clipRegionIntersects({0, 0, getWidth(), juce::roundToInt(headingHeight)})) heading(g);
        const auto pane = screen();
        g.setColour(glassColour());
        g.fillRoundedRectangle(pane, 5.f);
        if (!view.isEmpty()) {
            backdrop(g);
            const auto& plan = scene.plan;
            wash(g);
            taken.clear();
            const auto source = sourceAt(), mics = micsAt();
            taken.push_back(Box(20, 20).withCentre(source));
            taken.push_back(Box(place(plan.micLeft), place(plan.micRight)).expanded(9.f));
            if (plan.walls) for (const int i : {R::westWall, R::eastWall}) taken.push_back(wallBox(i));
            if (plan.walls && scene.learning()) ring(g, source, mics);
            rays(g, source, mics);
            if (plan.walls && scene.learning()) ringWords(g); // over the rays, so it can be read
            directPath(g, source, mics);
            microphones(g, source, mics);
            singer(g, source, mics);
            notes(g);
            if (plan.walls && scene.hot >= 0 && scene.hot < plan.count) {
                const auto label = scene.name(scene.hot);
                const auto at = place(plan.bounces[static_cast<size_t>(scene.hot)].at[0]);
                const float w = wide(type(11.f, 0, true), label) + 18.f;
                tag(g, spot(at, {w, 19.f}, 16.f), label, gold);
            }
        }
        g.setColour(blueprint.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f), 5.f, 1.f);
    }

private:
    enum class Grip { none, source, mics, wall, ray };
    struct Hit { Grip grip = Grip::none; int index = -1; };
    static constexpr int allWalls = 4;
    static constexpr float headingHeight = 23.f, thick = 11.f, band = 84.f;
    static constexpr const char* resting = "Drag the source, the microphones or a wall. Click a wall to choose what it is made of.";

    Box screen() const { return getLocalBounds().toFloat().withTrimmedTop(headingHeight); }
    // Where the inside of the room may lie: clear of the notes on the left, with room for the walls.
    Box free() const {
        const auto a = screen();
        if (scene.plan.walls) return a.withTrimmedLeft(band).reduced(thick + 6.f);
        return a.withTrimmedLeft(band).withTrimmedBottom(26.f).withTrimmedRight(scene.kind() == R::plate ? 62.f : 12.f).reduced(6.f, 16.f);
    }
    static constexpr float smallest = .76f;
    static float growth(float size) { return smallest + (1.f - smallest) * std::log(size / 2.f) / std::log(20.f); }
    Box centred(float w, float h) const {
        const auto a = free();
        const float x = screen().getCentreX() - .5f * w;
        return {std::clamp(x, a.getX(), a.getRight() - w), a.getCentreY() - .5f * h, w, h};
    }
    Box fitted() const {
        const auto a = free();
        const auto& plan = scene.plan;
        if (plan.walls) {
            const float scale = std::min(a.getWidth() / plan.width, a.getHeight() / plan.depth);
            return centred(scale * plan.width, scale * plan.depth);
        }
        // A device is not drawn to scale, but a bigger one is drawn bigger.
        const float size = growth(plan.width);
        if (scene.kind() == R::plate) {
            const float side = size * std::min(a.getWidth(), a.getHeight());
            return centred(side, side);
        }
        return centred(size * a.getWidth(), std::min(a.getHeight() * .66f, 138.f));
    }
    // While a wall is dragged the opposite one stays put and the scale holds, until the room outgrows the glass.
    Box held() const {
        if (!scene.plan.walls) return fitted();
        const auto a = free();
        const float scale = std::min({from.getWidth() / start.x, a.getWidth() / scene.plan.width, a.getHeight() / scene.plan.depth});
        auto box = from.withSize(scale * scene.plan.width, scale * scene.plan.depth);
        if (pressed.index == R::westWall) box.setX(from.getRight() - box.getWidth());
        if (pressed.index == R::northWall) box.setY(from.getBottom() - box.getHeight());
        return box.constrainedWithin(a);
    }
    static size_t sizeOf(int wall) { return wall % 2 == 0 ? R::depth : R::width; }
    float stretched(Point by) const {
        const int wall = pressed.index;
        const float out = wall == R::northWall ? -by.y : wall == R::southWall ? by.y : wall == R::eastWall ? by.x : -by.x;
        const auto& spec = R::controls[sizeOf(wall)];
        if (!scene.plan.walls) {
            const float span = (1.f - smallest) * (scene.kind() == R::plate ? std::min(free().getWidth(), free().getHeight()) : free().getWidth());
            return std::clamp(start.x * std::exp(2.f * out * std::log(20.f) / span), spec.low, spec.high);
        }
        const float scale = from.getWidth() / start.x, was = wall % 2 == 0 ? start.y : start.x;
        const auto a = free();
        const float reach = wall == R::northWall ? from.getBottom() - a.getY() : wall == R::southWall ? a.getBottom() - from.getY()
                          : wall == R::eastWall ? a.getRight() - from.getX() : from.getRight() - a.getX();
        // Under the pointer as far as the glass goes. Past that each further step adds the same proportion.
        const float limit = std::max(was, reach / scale), straight = was + out / scale;
        return std::clamp(straight > limit ? limit * std::exp((straight - limit) / limit) : straight, spec.low, spec.high);
    }
    Point place(R::Point p) const {
        return {view.getX() + view.getWidth() * p.x / scene.plan.width, view.getBottom() - view.getHeight() * p.y / scene.plan.depth};
    }
    Box wallBox(int wall) const {
        const auto all = view.expanded(thick);
        switch (wall) {
            case R::northWall: return all.withHeight(thick);
            case R::southWall: return all.withTop(view.getBottom());
            case R::westWall: return view.withX(all.getX()).withWidth(thick);
            default: return view.withX(view.getRight()).withWidth(thick);
        }
    }

    Hit find(Point p) const {
        if (view.isEmpty()) return {};
        const auto& plan = scene.plan;
        const juce::Line<float> pair {place(plan.micLeft), place(plan.micRight)};
        Point nearest;
        const float toSource = p.getDistanceFrom(sourceAt()), toMics = pair.getDistanceFromPoint(p, nearest);
        if (std::min(toSource, toMics) < 15.f) return {toSource <= toMics ? Grip::source : Grip::mics, 0};
        for (int i = 0; i < 4; ++i)
            if ((plan.walls || i % 2 == 1) && wallBox(i).expanded(4.f).contains(p)) return {Grip::wall, i};
        Hit best;
        float least = 5.f;
        for (int i = 0; plan.walls && i < plan.count; ++i) {
            const auto& b = plan.bounces[static_cast<size_t>(i)];
            if (b.order == 2 && !scene.learning()) continue;
            Point last = sourceAt();
            // A single bounce wins over a double one lying on top of it.
            const float handicap = b.order == 2 ? 1.f : 0.f;
            for (size_t k = 0; k <= static_cast<size_t>(b.order); ++k) {
                const auto next = k == static_cast<size_t>(b.order) ? micsAt() : place(b.at[k]);
                const float away = juce::Line<float>(last, next).getDistanceFromPoint(p, nearest) + handicap;
                if (away < least) { least = away; best = {Grip::ray, i}; }
                last = next;
            }
        }
        return best;
    }
    static juce::MouseCursor cursorFor(Hit hit) {
        switch (hit.grip) {
            case Grip::source: case Grip::mics: return juce::MouseCursor::DraggingHandCursor;
            case Grip::wall: return hit.index % 2 == 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor;
            case Grip::ray: return juce::MouseCursor::PointingHandCursor;
            case Grip::none: break;
        }
        return juce::MouseCursor::NormalCursor;
    }
    String helpFor(Hit hit) const {
        const bool room = scene.plan.walls;
        switch (hit.grip) {
            case Grip::source: return room ? "The source. Drag it anywhere in the room." : "The driver, which shakes the metal. Drag it.";
            case Grip::mics: return room ? "The microphones. Drag them away from the source to let the room take over. Spread sets the gap between them."
                                         : "The pickups, which hear the metal. Drag them.";
            case Grip::wall: {
                if (!room) return "Drag to make it bigger or smaller. Bigger rings for longer.";
                const auto name = String(wallNames[static_cast<size_t>(hit.index)]);
                const auto at = juce::roundToInt(scene.now[R::north + static_cast<size_t>(hit.index)] * 3.f);
                return name.substring(0, 1).toUpperCase() + name.substring(1) + ", " + String(materialNames[static_cast<size_t>(at)]).toLowerCase() +
                       ". Drag to move it, click to change what it is made of.";
            }
            case Grip::ray: return "One bounce: the sound's path from the source, off the wall, to the microphones.";
            case Grip::none: break;
        }
        return resting;
    }
    void point(int bounce) { if (scene.hot != bounce) onPoint(bounce); }

    void take(Hit hit) {
        grip = hit.grip;
        if (grip == Grip::wall) open = {sizeOf(hit.index)};
        else if (grip == Grip::source) open = {R::sourceX, R::sourceY};
        else open = {R::micX, R::micY};
        for (const auto i : open) fx.parameter(i).beginChangeGesture();
    }
    void release() {
        for (const auto i : open) fx.parameter(i).endChangeGesture();
        open.clear();
        grip = Grip::none;
    }
    void choose(int wall) {
        chosen = wall;
        swatches.setVisible(wall >= 0);
        if (wall >= 0) offer();
        repaint();
    }
    // Beside a side wall if there is glass to spare, otherwise just inside the room, clear of the source and mics.
    void offer() {
        const int wall = chosen == allWalls ? int(R::northWall) : chosen;
        const auto title = chosen == allWalls ? String("All four walls") : String(wallNames[static_cast<size_t>(wall)]);
        swatches.show(title, scene.now[R::north + static_cast<size_t>(wall)]);
        const bool level = wall % 2 == 0;
        const auto card = Swatches::size(level).toFloat();
        const auto pane = screen().reduced(6.f);
        std::vector<Box> choices;
        if (level) {
            const float y = wall == R::northWall ? view.getY() + 6.f : view.getBottom() - 6.f - card.getHeight();
            for (const float x : {view.getCentreX() - .5f * card.getWidth(), view.getRight() - card.getWidth(), view.getX(),
                                  view.getRight() + thick + 6.f, view.getX() - thick - 6.f - card.getWidth()})
                choices.push_back(card.withPosition(x, y));
        } else {
            const float beside = wall == R::eastWall ? view.getRight() + thick + 6.f : view.getX() - thick - 6.f - card.getWidth();
            const float within = wall == R::eastWall ? view.getRight() - 6.f - card.getWidth() : view.getX() + 6.f;
            for (const float x : {beside, within})
                for (const float y : {view.getCentreY() - .5f * card.getHeight(), view.getY() + 6.f, view.getBottom() - 6.f - card.getHeight()})
                    choices.push_back(card.withPosition(x, y));
        }
        Box best;
        float least = 1.e9f;
        for (const auto& choice : choices) {
            const auto box = choice.constrainedWithin(pane);
            float cost = box.getPosition().getDistanceFrom(choice.getPosition());
            for (const auto p : {sourceAt(), micsAt()}) if (box.expanded(8.f).contains(p)) cost += 200.f;
            if (cost < least - .5f) { least = cost; best = box; }
        }
        swatches.setBounds(best.toNearestInt());
    }

    void heading(Graphics& g) const {
        float at = 1.f;
        for (size_t i = 0; i < layers; ++i) {
            const float strength = scene.silent(i) ? 0.f : scene.light(i);
            // The house pilot lamp, with a halo small enough to stay inside the heading.
            const float burn = strength * (.25f + .75f * lit(scene.level[i]));
            const Point lamp {at + 7.f, 9.f};
            glow(g, lamp, 9.f, lights[i].withAlpha(.75f * burn));
            disc(g, lamp, 4.4f, ink.withAlpha(.84f));
            disc(g, lamp, 3.2f, lights[i].darker(1.7f).interpolatedWith(lights[i], burn));
            const String name = layerNames[i];
            const auto w = wide(type(9.6f, .126f, true), name.toUpperCase()) + 4.f;
            small(g, {at + 17.f, 0, w, 18}, name, lights[i].withAlpha(scene.silent(i) ? .34f : .9f), left, 9.6f);
            at += w + 28.f;
        }
        constexpr std::array<const char*, 4> heard {"Hearing all", "Hearing direct", "Hearing early", "Hearing late"};
        const auto which = static_cast<size_t>(scene.listening());
        const auto colour = which == 0 ? blueprint.signal : lights[which - 1];
        const auto edge = static_cast<float>(getWidth());
        small(g, {edge - 154.f, 0, 134.f, 18}, heard[which], which == 0 ? blueprint.light : colour, right, 9.6f);
        glow(g, {edge - 10.f, 9.f}, 9.f, colour.withAlpha(.5f));
        disc(g, {edge - 10.f, 9.f}, 3.6f, colour);
    }

    // The parts that only change when something is moved are kept as a picture between frames.
    void backdrop(Graphics& g) {
        const float pixels = std::max(1.f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const std::array<float, 10> key {view.getX(), view.getY(), view.getWidth(), view.getHeight(), pixels,
                                         scene.now[R::kind], scene.now[R::decay], scene.plan.width, scene.plan.depth, scene.learning() ? 1.f : 0.f};
        const std::array<float, 4> skin {scene.now[R::north], scene.now[R::east], scene.now[R::south], scene.now[R::west]};
        if (still.isNull() || key != stillKey || skin != stillSkin || stillSize != getLocalBounds()) {
            stillKey = key;
            stillSkin = skin;
            stillSize = getLocalBounds();
            still = juce::Image(juce::Image::ARGB, juce::roundToInt(std::ceil(static_cast<float>(getWidth()) * pixels)),
                                juce::roundToInt(std::ceil(static_cast<float>(getHeight()) * pixels)), true);
            Graphics fixed(still);
            fixed.addTransform(juce::AffineTransform::scale(pixels));
            if (scene.plan.walls) building(fixed);
            else if (scene.kind() == R::plate) plateFrame(fixed);
            else springTank(fixed);
        }
        g.setOpacity(1.f);
        g.drawImageTransformed(still, juce::AffineTransform::scale(1.f / pixels));
    }
    void building(Graphics& g) const {
        const auto pane = screen().reduced(5.f, 1.f);
        const float metre = view.getWidth() / scene.plan.width;
        const float step = metre >= 11.f ? 1.f : 5.f;
        const auto ruled = blueprint.signal.withAlpha(.075f);
        for (float x = view.getX() - step * metre * std::ceil((view.getX() - pane.getX()) / (step * metre)); x < pane.getRight(); x += step * metre)
            if (x > pane.getX()) line(g, {x, pane.getY()}, {x, pane.getBottom()}, ruled);
        for (float y = view.getBottom() + step * metre * std::ceil((pane.getBottom() - view.getBottom()) / (step * metre)); y > pane.getY(); y -= step * metre)
            if (y < pane.getBottom()) line(g, {pane.getX(), y}, {pane.getRight(), y}, ruled);
        g.setColour(juce::Colours::black.withAlpha(.35f));
        g.fillRoundedRectangle(view.expanded(thick + 3.f).translated(0, 2.f), 3.f);
        g.setColour(blueprint.recess.brighter(.05f));
        g.fillRect(view);
        for (float x = view.getX() + step * metre; x < view.getRight() - 1.f; x += step * metre)
            line(g, {x, view.getY()}, {x, view.getBottom()}, ruled);
        for (float y = view.getBottom() - step * metre; y > view.getY() + 1.f; y -= step * metre)
            line(g, {view.getX(), y}, {view.getRight(), y}, ruled);
        for (const int i : {R::westWall, R::eastWall, R::northWall, R::southWall})
            drawWall(g, wallBox(i), i, scene.now[R::north + static_cast<size_t>(i)]);
    }
    void plateFrame(Graphics& g) const {
        const auto frame = view.expanded(13.f);
        const auto tube = Colour(0xff4d6277);
        g.setColour(tube);
        g.drawRoundedRectangle(frame, 6.f, 5.f);
        g.setColour(tube.brighter(.5f));
        g.drawRoundedRectangle(frame.expanded(1.2f), 6.f, 1.f);
        // Four clips hold the sheet in tension at its corners.
        for (const auto& corner : {view.getTopLeft(), view.getTopRight(), view.getBottomLeft(), view.getBottomRight()}) {
            const auto out = corner + (corner - view.getCentre()) * (12.f / view.getWidth());
            line(g, corner, out, blueprint.light, 2.f);
        }
        g.setGradientFill({Colour(0xff50667b), view.getX(), view.getY(), Colour(0xff2f4256), view.getRight(), view.getBottom(), false});
        g.fillRect(view);
        for (float y = view.getY() + 3.f; y < view.getBottom(); y += 3.f) // brushed steel
            line(g, {view.getX(), y}, {view.getRight(), y}, juce::Colours::white.withAlpha(static_cast<int>(y) % 2 == 0 ? .035f : .015f));
        g.setColour(blueprint.light.withAlpha(.5f));
        g.drawRect(view, 1.f);

        // Seen edge-on beside it: the sheet, and the felt that closes in on it as Decay falls.
        const float x = frame.getRight() + 16.f;
        line(g, {x, view.getY()}, {x, view.getBottom()}, blueprint.light, 2.f);
        const float gap = 3.f + 20.f * std::sqrt(dawn::unit(std::log(scene.now[R::decay] / .25f) / std::log(16.f)));
        const Box felt {x + gap, view.getY() + 5.f, 8.f, view.getHeight() - 10.f};
        g.setColour(Colour(0xff8d8574));
        g.fillRoundedRectangle(felt, 2.f);
        for (float y = felt.getY() + 5.f; y < felt.getBottom() - 3.f; y += 5.f)
            line(g, {felt.getX() + 2.f, y}, {felt.getRight() - 2.f, y + 1.5f}, juce::Colours::black.withAlpha(.3f));
        text(g, {x - 14.f, view.getBottom() + 3.f, 52.f, 15.f}, "damper", italic(11.6f), blueprint.light, middle);
    }
    void springTank(Graphics& g) const {
        const auto tray = view.expanded(12.f);
        g.setColour(juce::Colours::black.withAlpha(.35f));
        g.fillRoundedRectangle(tray.translated(0, 3.f), 6.f);
        g.setGradientFill({Colour(0xff41566b), tray.getX(), tray.getY(), Colour(0xff2a3b4d), tray.getX(), tray.getBottom(), false});
        g.fillRoundedRectangle(tray, 6.f);
        g.setColour(blueprint.light.withAlpha(.45f));
        g.drawRoundedRectangle(tray.reduced(.5f), 6.f, 1.2f);
        g.setColour(glassColour().withAlpha(.75f));
        g.fillRoundedRectangle(view.expanded(3.f), 4.f);
        for (const auto& c : {tray.getTopLeft().translated(6, 6), tray.getTopRight().translated(-6, 6),
                              tray.getBottomLeft().translated(6, -6), tray.getBottomRight().translated(-6, -6)})
            disc(g, c, 1.7f, blueprint.light.withAlpha(.6f));
    }

    // The tail fills the room as it sounds and drains as it dies.
    void wash(Graphics& g) {
        const float full = lit(scene.level[lateLayer]) * scene.light(lateLayer);
        if (scene.kind() == R::spring) { coils(g, full); return; }
        if (full <= 0.f) return;
        const auto ears = micsAt();
        g.setColour(mint.withAlpha(.17f * full));
        g.fillRect(view);
        const float reach = .75f * std::max(view.getWidth(), view.getHeight());
        g.setGradientFill({mint.withAlpha(.24f * full), ears.x, ears.y, mint.withAlpha(0.f), ears.x + reach, ears.y, true});
        g.fillRect(view);
    }
    void coils(Graphics& g, float full) {
        const auto source = sourceAt(), mics = micsAt();
        const float a = source.x, b = mics.x, length = std::abs(b - a);
        phase = std::fmod(phase + .9f, dawn::tau);
        for (int i = 0; i < 3; ++i) {
            const float y = view.getY() + view.getHeight() * (.2f + .3f * static_cast<float>(i));
            const float turns = std::max(4.f, std::round(length / (6.4f + .5f * static_cast<float>(i))));
            Path wire;
            const int steps = static_cast<int>(turns) * 10;
            for (int k = 0; k <= steps; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(steps);
                const float shake = 3.2f * full * std::sin(dawn::tau * 1.5f * t) * std::sin(phase + 1.9f * static_cast<float>(i));
                const float angle = dawn::tau * turns * t;
                const Point p {dawn::lerp(a, b, t) + 2.6f * std::sin(angle), y + shake + 8.f * std::cos(angle)};
                if (k == 0) wire.startNewSubPath(p);
                else wire.lineTo(p);
            }
            stroke(g, wire, blueprint.light.withAlpha(.6f).interpolatedWith(mint, full), 1.2f);
        }
        for (const float x : {a, b}) {
            g.setColour(Colour(0xff6d8296));
            g.fillRoundedRectangle(Box(7.f, view.getHeight() * .84f).withCentre({x, view.getCentreY()}), 2.f);
        }
    }

    // Inside the ring the direct sound is louder than the tail, outside it the tail wins.
    void ring(Graphics& g, Point source, Point mics) {
        const float radius = scene.plan.critical * view.getWidth() / scene.plan.width;
        const float light = std::max(scene.light(directLayer), scene.light(lateLayer));
        const auto circle = Box(2.f * radius, 2.f * radius).withCentre(source);
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(view.toNearestInt());
            g.setColour(ivory.withAlpha(.07f * light));
            g.fillEllipse(circle);
            const int dots = std::max(14, juce::roundToInt(dawn::tau * radius / 6.f));
            for (int i = 0; i < dots; ++i) {
                const float angle = dawn::tau * static_cast<float>(i) / static_cast<float>(dots);
                disc(g, source.translated(radius * std::sin(angle), radius * std::cos(angle)), 1.15f, ivory.withAlpha(.75f * light));
            }
        }
        // The words stand on the side away from the microphones, outside the room if it is too narrow for them.
        const float w = 78.f, h = 28.f;
        const bool east = mics.x < source.x + 1.f;
        const auto lies = [&](bool toRight) {
            const float edge = source.x + (toRight ? radius : -radius);
            const float wall = toRight ? view.getRight() : view.getX();
            const bool within = std::abs(wall - edge) > w + 12.f;
            const float x = toRight ? (within ? edge + 11.f : view.getRight() + thick + 8.f)
                                    : (within ? edge - 11.f - w : view.getX() - thick - 8.f - w);
            return Box(x, source.y - .5f * h, w, h);
        };
        auto box = lies(east);
        const auto pane = screen().reduced(4.f);
        bool toRight = east;
        const auto pair = taken[1];
        if (!pane.contains(box) || box.intersects(pair)) {
            if (const auto other = lies(!east); pane.contains(other) && !other.intersects(pair)) { box = other; toRight = !east; }
        }
        box = box.constrainedWithin(pane);
        const float rim = source.x + (toRight ? radius : -radius);
        line(g, {rim, source.y}, {toRight ? box.getX() - 3.f : box.getRight() + 3.f, source.y}, ivory.withAlpha(.5f), .9f);
        verdict = box;
        verdictSide = toRight ? left : right;
        taken.push_back(box);
    }
    void ringWords(Graphics& g) const {
        backing(g, verdict);
        text(g, verdict.withHeight(14.f), "past " + String(scene.plan.critical, 1) + " m", type(10.8f, 0, true), ivory.withAlpha(.92f), verdictSide);
        text(g, verdict.withTrimmedTop(13.f), "the room wins", italic(12.2f), blueprint.light, verdictSide);
    }
    static void backing(Graphics& g, Box box) {
        g.setColour(glassColour().withAlpha(.72f));
        g.fillRoundedRectangle(box.expanded(3.f, 0.f), 3.f);
    }

    void rays(Graphics& g, Point source, Point mics) const {
        if (!scene.plan.walls) return;
        const float layer = scene.light(earlyLayer), live = lit(scene.level[earlyLayer]);
        const auto draw = [&](int index, bool hot) {
            const auto& b = scene.plan.bounces[static_cast<size_t>(index)];
            // How loud it arrives, and how much of its top the walls have left it.
            const float loud = dawn::unit((db(mean(b)) + 34.f) / 30.f);
            const float shine = dawn::unit(std::log(b.cutoff / 2000.f) / std::log(10.f));
            const float order = b.order == 2 ? .38f : 1.f;
            const float light = hot ? 1.f : layer * order * (.16f + .84f * shine) * (.35f + .65f * loud) * (.7f + .3f * live);
            const auto colour = hot ? gold.brighter(.3f) : Colour(0xff8c7d66).interpolatedWith(gold, shine);
            Path path;
            path.startNewSubPath(source);
            for (size_t i = 0; i < static_cast<size_t>(b.order); ++i) path.lineTo(place(b.at[i]));
            path.lineTo(mics);
            if (b.order == 1 || hot) stroke(g, path, colour.withAlpha(.16f * light), 5.f);
            stroke(g, path, colour.withAlpha(light), hot ? 2.2f : b.order == 2 ? .8f : .9f + 1.f * loud);
            for (size_t i = 0; i < static_cast<size_t>(b.order); ++i) {
                const auto at = place(b.at[i]);
                if (b.order == 1 && shine > .5f) glow(g, at, 11.f, colour.withAlpha(.5f * light));
                disc(g, at, b.order == 1 || hot ? 2.3f : 1.3f, colour.withAlpha(light));
            }
        };
        for (int order = scene.learning() ? 2 : 1; order > 0; --order)
            for (int i = 0; i < scene.plan.count; ++i)
                if (scene.plan.bounces[static_cast<size_t>(i)].order == order && i != scene.hot) draw(i, false);
        if (scene.hot >= 0 && scene.hot < scene.plan.count) draw(scene.hot, true);
    }
    void directPath(Graphics& g, Point source, Point mics) {
        if (!scene.plan.walls) return;
        const float light = scene.light(directLayer);
        line(g, source, mics, ivory.withAlpha(.18f * light), 6.f);
        line(g, source, mics, ivory.withAlpha((.7f + .3f * lit(scene.level[directLayer])) * light), 2.f);
        if (!scene.learning()) return;
        const auto label = String(scene.plan.distance, 1) + " m" + words(" · ") + String(juce::roundToInt(scene.plan.directMs)) + " ms";
        const auto font = type(11.4f, 0, true);
        const Point size {wide(font, label) + 8.f, 16.f};
        const float length = source.getDistanceFrom(mics);
        const auto centre = length > 70.f ? (source + mics) * .5f : mics;
        const auto box = spot(centre, size, length > 70.f ? 8.f : 14.f);
        backing(g, box);
        text(g, box, label, font, ivory.withAlpha(.4f + .6f * light), middle);
        taken.push_back(box);
    }
    // The first place round a point where words cover nothing that matters.
    Box spot(Point at, Point size, float gap) const {
        const auto pane = screen().reduced(5.f);
        const float x = .5f * size.x + gap, y = .5f * size.y + gap;
        Box best;
        float least = 1.e9f, order = 0;
        for (const auto& by : {Point(x, 0), Point(-x, 0), Point(0, y), Point(0, -y), Point(x, y), Point(-x, y), Point(x, -y), Point(-x, -y),
                               Point(x, 2.f * y), Point(-x, 2.f * y)}) {
            const auto box = Box(size.x, size.y).withCentre(at + by).constrainedWithin(pane);
            float cost = order++ * 4.f;
            for (size_t i = 0; i < taken.size(); ++i) {
                const auto shared = box.getIntersection(taken[i]);
                cost += shared.getWidth() * shared.getHeight() * (i < 2 ? 8.f : 1.f); // never over the source or the pair
            }
            if (cost < least) { least = cost; best = box; }
        }
        return best;
    }

    static Point towards(Point from, Point to) {
        const auto d = to - from;
        const float length = d.getDistanceFromOrigin();
        return length > .01f ? d / length : Point(0, -1);
    }
    bool lively(Grip which) const { return grip == which || (grip == Grip::none && hover.grip == which); }
    // A head from above: nose towards the microphones, and a breath of sound in front of it.
    void singer(Graphics& g, Point at, Point mics) const {
        const auto d = towards(at, mics);
        const Point side {-d.y, d.x};
        const float live = lit(scene.level[directLayer]);
        if (lively(Grip::source)) glow(g, at, 22.f, ivory.withAlpha(.35f));
        if (!scene.plan.walls) { // the driver: a small coil clamped to the metal
            disc(g, at, 9.f, ink.withAlpha(.8f));
            disc(g, at, 7.6f, ivory);
            disc(g, at, 4.6f, Colour(0xff8a6a4a));
            disc(g, at, 2.f, ivory);
            return;
        }
        const float facing = std::atan2(d.x, -d.y);
        for (int i = 0; i < 2; ++i) {
            Path breath;
            const float r = 12.f + 4.f * static_cast<float>(i);
            breath.addCentredArc(at.x, at.y, r, r, facing, -.5f, .5f, true);
            stroke(g, breath, ivory.withAlpha((.28f + .6f * live) * scene.light(directLayer)), 1.3f);
        }
        disc(g, at.translated(0, 1.f), 8.4f, juce::Colours::black.withAlpha(.45f));
        for (const float s : {-1.f, 1.f}) disc(g, at + side * (7.f * s), 2.3f, ivory.darker(.16f));
        Path nose;
        const auto tip = at + d * 10.6f, l = at + d * 5.4f + side * 3.4f, r = at + d * 5.4f - side * 3.4f;
        nose.addTriangle(tip, l, r);
        g.setColour(ivory);
        g.fillPath(nose);
        disc(g, at, 7.4f, ivory);
        disc(g, at - d * 1.6f, 4.6f, blueprint.accent.darker(.25f)); // hair
    }
    void microphones(Graphics& g, Point source, Point mics) const {
        const auto& plan = scene.plan;
        const auto l = place(plan.micLeft), r = place(plan.micRight);
        if (lively(Grip::mics)) glow(g, mics, 26.f, blueprint.signal.withAlpha(.4f));
        const auto metal = Colour(0xffdbe7f0);
        if (!plan.walls) {
            for (const auto& p : {l, r}) {
                disc(g, p, 6.4f, ink.withAlpha(.8f));
                disc(g, p, 5.2f, metal);
                disc(g, p, 2.f, blueprint.accent.darker(.4f));
            }
            return;
        }
        const auto d = towards(mics, source);
        line(g, l - d * 8.f, r - d * 8.f, metal.withAlpha(.65f), 1.6f); // the stereo bar
        for (const auto& p : {l, r}) {
            line(g, p - d * 9.f, p, juce::Colours::black.withAlpha(.5f), 6.4f);
            line(g, p - d * 9.f, p, metal.darker(.35f), 4.6f);
            disc(g, p, 4.4f, juce::Colours::black.withAlpha(.5f));
            disc(g, p, 3.7f, metal);
            const Point side {-d.y, d.x};
            line(g, p + side * 2.7f - d * .5f, p - side * 2.7f - d * .5f, blueprint.accent.darker(.4f), 1.f);
        }
    }

    // The quiet facts in the left margin, and what is special about a device.
    void notes(Graphics& g) const {
        const auto pane = screen();
        const auto& plan = scene.plan;
        const float x = pane.getX() + 9.f;
        const auto fact = [&](float y, const String& s, const juce::Font& font, Colour colour) {
            text(g, {x, y, 74.f, 16.f}, s, font, colour, left);
        };
        const auto cross = words(" × ");
        if (plan.walls) {
            fact(pane.getY() + 7.f, metres(plan.width) + cross + metres(plan.depth) + " m", type(11.6f, 0, true), blueprint.light);
            if (scene.learning()) fact(pane.getY() + 22.f, metres(plan.height) + " m high", italic(12.2f), blueprint.light.withAlpha(.8f));
            const float metre = view.getWidth() / plan.width;
            float length = 1.f;
            for (const float next : {2.f, 5.f, 10.f}) if (next * metre < 66.f) length = next;
            const float y = pane.getBottom() - 11.f, w = length * metre;
            line(g, {x, y}, {x + w, y}, blueprint.light.withAlpha(.8f), 1.2f);
            for (const float end : {x, x + w}) line(g, {end, y - 3.5f}, {end, y + 3.5f}, blueprint.light.withAlpha(.8f), 1.2f);
            fact(y - 20.f, metres(length) + " m", type(10.4f), blueprint.light.withAlpha(.85f));
            return;
        }
        const bool sheet = scene.kind() == R::plate;
        fact(pane.getY() + 7.f, sheet ? "Steel plate" : "Spring tank", type(11.6f, 0, true), blueprint.light);
        fact(pane.getY() + 22.f, "size " + String(plan.width * .5f, 1) + "x", italic(12.2f), blueprint.light.withAlpha(.8f));
        if (scene.learning()) {
            const auto name = [&](Point p, const String& s, float below) {
                const auto box = Box(56.f, 15.f).withCentre(p.translated(0, below));
                backing(g, box.reduced(4.f, 0));
                text(g, box, s, italic(12.f), ivory, middle);
            };
            const auto l = place(plan.micLeft), r = place(plan.micRight);
            if (sheet) {
                name(sourceAt(), "driver", -19.f);
                name({micsAt().x, std::max(l.y, r.y)}, "pickups", 18.f);
            } else {
                name({sourceAt().x, view.getY()}, "driver", -22.f);
                name({micsAt().x, view.getBottom()}, "pickups", 22.f);
            }
        }
        const bool early = scene.listening() == R::earlyOnly;
        const auto note = early ? "Silent: with no walls there is nothing to bounce off."
                       : sheet ? "A plate has no walls, so no early reflections."
                               : "A spring has no walls, so no early reflections.";
        if (early || scene.learning())
            text(g, {pane.getX() + 8.f, pane.getBottom() - 25.f, pane.getWidth() - 16.f, 19.f}, note, italic(13.6f), early ? gold : ivory.withAlpha(.9f), middle);
    }

    Plugin& fx;
    Scene& scene;
    std::function<void(int)> onPoint;
    Swatches swatches;
    Box view, from, verdict;
    Justification verdictSide = left;
    std::vector<Box> taken;
    std::vector<size_t> open;
    Point grabbed, start;
    Hit hover, pressed;
    Grip grip = Grip::none;
    int chosen = -1;
    bool wasWalls = true;
    float phase = 0;
    juce::Image still;
    std::array<float, 10> stillKey {};
    std::array<float, 4> stillSkin {};
    Rect stillSize;
};

// When each part reaches the microphones. The scale never changes, so a bigger room
// visibly pushes everything to the right.
class Arrivals final : public juce::Component {
public:
    Arrivals(Scene& shared, std::function<void(int)> point) : scene(shared), onPoint(std::move(point)) {
        setTitle("Arrivals");
        setComponentID("arrivals");
        setDescription("When the direct sound, the bounces and the tail reach each microphone.");
        getProperties().set("help", "Time runs right from the direct sound. Sticks up are the left microphone, down the right. Point at one to find its ray.");
    }
    float tick(int bounce) const { return x(scene.plan.bounces[static_cast<size_t>(bounce)].ms + scene.now[R::predelay]); }
    void mouseMove(const juce::MouseEvent& e) override {
        int best = -1;
        float least = 6.f;
        for (int i = 0; scene.plan.walls && i < scene.plan.count; ++i)
            if (const float away = std::abs(tick(i) - e.position.x); away < least && plot().contains(e.position)) { least = away; best = i; }
        if (best != scene.hot) onPoint(best);
    }
    void mouseExit(const juce::MouseEvent&) override { if (scene.hot >= 0) onPoint(-1); }
    void paint(Graphics& g) override {
        const auto w = static_cast<float>(getWidth());
        small(g, {0, 0, 90, 18}, "Arrivals", blueprint.light, left, 9.6f);
        const auto pane = screen(), area = plot();
        g.setColour(glassColour());
        g.fillRoundedRectangle(pane, 5.f);
        const auto& plan = scene.plan;
        const float gap = scene.now[R::predelay], mid = area.getCentreY();
        if (scene.hot >= 0 && scene.hot < plan.count) text(g, {82, 0, w - 82, 18}, scene.name(scene.hot), type(11.f, 0, true), gold, right);
        else if (!plan.walls) text(g, {82, 0, w - 82, 18}, "no walls, so nothing early", italic(12.4f), gold.withAlpha(.85f), right);
        else text(g, {82, 0, w - 82, 18}, "left mic up, right mic down", italic(12.4f), blueprint.light.withAlpha(.85f), right);

        for (const int ms : {0, 3, 10, 30, 100, 300, 1000}) {
            const float at = x(static_cast<float>(ms));
            line(g, {at, area.getY()}, {at, area.getBottom()}, blueprint.light.withAlpha(.08f));
            const auto name = ms == 1000 ? String("1 s") : ms == 0 ? String("0") : ms == 300 ? String("300 ms") : String(ms);
            text(g, Box(44.f, 13.f).withCentre({ms == 1000 ? at - 5.f : at, pane.getBottom() - 8.f}), name, type(9.8f), blueprint.light.withAlpha(.75f), middle);
        }
        line(g, {area.getX(), mid}, {area.getRight(), mid}, blueprint.light.withAlpha(.25f));

        // Tail: it falls 60 dB in one decay time, which the stretched time scale bends into a brow.
        const float begins = plan.lateMs + gap, strength = db(plan.lateGain * scene.knob(lateLayer));
        if (!scene.silent(lateLayer)) {
            Path tail, brow;
            const float first = x(begins);
            std::vector<float> heights;
            for (float at = first; at <= area.getRight(); at += 2.f) {
                const float tall = height(strength - 60.f * (.001f * (time(at) - begins)) / plan.rt60[4]);
                heights.push_back(tall * dawn::smooth((at - first + 3.f) / 9.f));
                if (tall <= 0.f) break;
            }
            tail.startNewSubPath(first, mid);
            for (size_t i = 0; i < heights.size(); ++i) tail.lineTo(first + 2.f * static_cast<float>(i), mid - heights[i]);
            for (size_t i = heights.size(); i-- > 0;) tail.lineTo(first + 2.f * static_cast<float>(i), mid + heights[i]);
            tail.closeSubPath();
            for (const float way : {-1.f, 1.f})
                for (size_t i = 0; i < heights.size(); ++i) {
                    const Point p {first + 2.f * static_cast<float>(i), mid + way * heights[i]};
                    if (i == 0) brow.startNewSubPath(p);
                    else brow.lineTo(p);
                }
            const float light = scene.light(lateLayer), live = lit(scene.level[lateLayer]);
            g.setColour(mint.withAlpha(light * (.15f + .33f * live)));
            g.fillPath(tail);
            stroke(g, brow, mint.withAlpha(light * (.6f + .4f * live)), 1.2f);
        }
        if (gap > .5f) {
            const float from = x(0) + 3.f, to = x(gap);
            g.setColour(blueprint.signal.withAlpha(.1f));
            g.fillRect(Box::leftTopRightBottom(from, area.getY(), to, area.getBottom()));
            const float y = area.getBottom() - 7.f;
            line(g, {from + 1.f, y}, {to - 1.f, y}, blueprint.signal, 1.f);
            line(g, {to, area.getY()}, {to, area.getBottom()}, blueprint.signal.withAlpha(.6f));
            if (to - from > 26.f) {
                const Box label {from, y - 28.f, to - from, 27.f};
                if (to - from > 52.f) text(g, label.withHeight(14.f), "pre-delay", italic(12.2f), blueprint.signal, middle);
                text(g, label.withTrimmedTop(13.f), String(juce::roundToInt(gap)) + " ms", type(10.6f, 0, true), blueprint.signal, middle);
            }
        }
        if (plan.walls) {
            const float light = scene.light(earlyLayer), live = lit(scene.level[earlyLayer]);
            for (int pass = 2; pass > 0; --pass)
                for (int i = 0; i < plan.count; ++i) {
                    const auto& b = plan.bounces[static_cast<size_t>(i)];
                    if (b.order != pass) continue;
                    const bool hot = i == scene.hot;
                    const auto colour = hot ? gold.brighter(.35f) : gold.withAlpha(light * (pass == 2 ? .6f : .85f + .15f * live));
                    // Each stick stands where its own capsule hears it.
                    const float level = scene.silent(earlyLayer) ? 1.f : scene.knob(earlyLayer), thick = hot ? 3.f : pass == 2 ? 1.2f : 2.f;
                    line(g, {x(b.leftMs + gap), mid}, {x(b.leftMs + gap), mid - height(db(b.left * level))}, colour, thick);
                    line(g, {x(b.rightMs + gap), mid}, {x(b.rightMs + gap), mid + height(db(b.right * level))}, colour, thick);
                    disc(g, {x(b.leftMs + gap), mid - height(db(b.left * level))}, .5f * thick + .9f, colour);
                    disc(g, {x(b.rightMs + gap), mid + height(db(b.right * level))}, .5f * thick + .9f, colour);
                }
        }
        const float spike = scene.silent(directLayer) ? 3.f : height(scene.now[R::direct]);
        const float light = scene.light(directLayer);
        if (!scene.silent(directLayer)) glow(g, {x(0), mid}, 16.f, ivory.withAlpha(.45f * light * lit(scene.level[directLayer])));
        line(g, {x(0), mid - spike}, {x(0), mid + spike}, ivory.withAlpha(light), 3.f);
        g.setColour(blueprint.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f), 5.f, 1.f);
    }

private:
    Box screen() const { return getLocalBounds().toFloat().withTrimmedTop(23.f); }
    Box plot() const { return screen().withTrimmedLeft(14.f).withTrimmedRight(8.f).withTrimmedTop(5.f).withTrimmedBottom(16.f); }
    // Early milliseconds are given the most room, as the ear does.
    static constexpr float bend = 7.f, longest = 1000.f;
    float x(float ms) const { return plot().getX() + plot().getWidth() * std::log1p(std::max(0.f, ms) / bend) / std::log1p(longest / bend); }
    float time(float at) const { return bend * std::expm1((at - plot().getX()) / plot().getWidth() * std::log1p(longest / bend)); }
    float height(float level) const { return .5f * plot().getHeight() * dawn::unit((level + 48.f) / 54.f); }
    Scene& scene;
    std::function<void(int)> onPoint;
};

// How long each pitch takes to die, and what the reverb is allowed to hear in the first place.
class DecayGraph final : public juce::Component {
public:
    DecayGraph(Plugin& p, Scene& shared) : fx(p), scene(shared) {
        setTitle("Decay by pitch");
        setComponentID("decayGraph");
        setDescription("Decay time from low to high pitch, and the filter in front of the reverb.");
        getProperties().set("help", "The line is how long each pitch takes to die away. The columns are the tail now. Drag the corners to filter what the reverb hears.");
        abbey.setTitle("Abbey Road");
        abbey.setComponentID("abbeyRoad");
        abbey.getProperties().set("dawnStyle", int(Style::key));
        abbey.getProperties().set("dawnDark", true);
        abbey.setWantsKeyboardFocus(false);
        abbey.setMouseClickGrabsKeyboardFocus(false);
        glass::explain(abbey, "The studio trick: the reverb hears nothing below 600 Hz or above 10 kHz. Press again to open it up.");
        abbey.onClick = [this] {
            const bool open = engaged();
            fx.set(R::lowCut, open ? 20.f : 600.f, true);
            fx.set(R::highCut, open ? 20000.f : 10000.f, true);
        };
        addAndMakeVisible(abbey);
    }
    ~DecayGraph() override { release(); }
    void refresh() {
        abbey.setToggleState(engaged(), juce::dontSendNotification);
        repaint();
    }
    Point handle(bool high) const { return {x(scene.now[high ? R::highCut : R::lowCut]), plot().getY() + 4.f}; }

    void resized() override { abbey.setBounds(getWidth() - 100, 0, 100, 24); }
    void mouseMove(const juce::MouseEvent& e) override {
        const int next = find(e.position);
        setMouseCursor(next >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        if (std::exchange(hover, next) != next) repaint();
    }
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        held = find(e.position);
        if (held < 0) return;
        grabbed = handle(held == 1).x - e.position.x;
        fx.parameter(knob()).beginChangeGesture();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (held < 0) return;
        const auto& spec = R::controls[knob()];
        fx.set(knob(), std::clamp(frequency(e.position.x + grabbed), spec.low, spec.high), false);
    }
    void mouseUp(const juce::MouseEvent&) override { release(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (const int which = find(e.position); which >= 0) fx.set(which == 1 ? R::highCut : R::lowCut, which == 1 ? 20000.f : 20.f, true);
    }

    void paint(Graphics& g) override {
        small(g, {0, 0, 60, 20}, "Decay", blueprint.light, left, 9.6f);
        const auto& plan = scene.plan;
        text(g, {52, 0, 110, 20}, seconds(plan.rt60[4]) + " at 1 kHz", type(12.f, 0, true), mint, left);
        const auto pane = screen(), area = plot();
        g.setColour(glassColour());
        g.fillRoundedRectangle(pane, 5.f);
        const float light = scene.light(lateLayer);

        // What dies away: the live tail in each octave, sinking under the line that says how fast it may.
        const float half = .5f * (x(2000.f) - x(1000.f)) - 2.f;
        for (size_t i = 0; i < R::bands; ++i) {
            const float at = x(R::centres[i]), top = y(plan.rt60[i]);
            const Box slot {at - half, top, 2.f * half, area.getBottom() - top};
            g.setColour(mint.withAlpha(.07f * light));
            g.fillRect(slot);
            const float full = dawn::unit((scene.energy[i] + 78.f) / 56.f);
            g.setColour(mint.withAlpha(light * (.25f + .4f * full)));
            g.fillRect(slot.withTop(slot.getBottom() - slot.getHeight() * full));
        }
        for (const float s : {.25f, .5f, 1.f, 2.f, 4.f, 8.f}) {
            const float at = y(s);
            if ((s < .4f && area.getHeight() < 170.f) || (s < .6f && area.getHeight() < 100.f)) continue;
            line(g, {area.getX(), at}, {area.getRight(), at}, blueprint.light.withAlpha(.09f));
            text(g, {pane.getX() + 4.f, at - 7.f, 24.f, 14.f}, s < .4f ? words("¼ s") : s < 1.f ? words("½ s") : whole(s) + " s", type(9.8f),
                 blueprint.light.withAlpha(.8f), right);
        }
        for (const auto& [f, name] : std::array<std::pair<float, const char*>, 3> {{{100.f, "100 Hz"}, {1000.f, "1 kHz"}, {10000.f, "10 kHz"}}}) {
            line(g, {x(f), area.getY()}, {x(f), area.getBottom()}, blueprint.light.withAlpha(.07f));
            text(g, Box(50.f, 13.f).withCentre({x(f), pane.getBottom() - 8.f}), name, type(9.8f), blueprint.light.withAlpha(.75f), middle);
        }
        curve(g, light);
        filter(g, area);
        g.setColour(blueprint.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f), 5.f, 1.f);
        text(g, {0, static_cast<float>(getHeight()) - 17.f, static_cast<float>(getWidth()), 17.f},
             engaged() ? "No mud from below, no sibilance from above." : "Drag the corners to keep out mud and sibilance.", italic(12.6f),
             engaged() ? ivory : blueprint.light, left);
    }

private:
    bool engaged() const { return std::abs(fx.value(R::lowCut) - 600.f) < 1.f && std::abs(fx.value(R::highCut) - 10000.f) < 10.f; }
    Box screen() const { return getLocalBounds().toFloat().withTrimmedTop(27.f).withTrimmedBottom(19.f); }
    Box plot() const { return screen().withTrimmedLeft(39.f).withTrimmedRight(12.f).withTrimmedTop(8.f).withTrimmedBottom(16.f); }
    float x(float f) const { return plot().getX() + plot().getWidth() * std::log(std::clamp(f, 20.f, 20000.f) / 20.f) / std::log(1000.f); }
    float frequency(float at) const { return 20.f * std::exp((at - plot().getX()) / plot().getWidth() * std::log(1000.f)); }
    // A square root keeps a quarter of a second and eight seconds on one unchanging scale.
    float y(float s) const { return plot().getBottom() - plot().getHeight() * std::sqrt(dawn::unit(s / 8.f)) * .86f; }
    size_t knob() const { return held == 1 ? R::highCut : R::lowCut; }
    int find(Point p) const {
        const float low = std::abs(p.x - handle(false).x), high = std::abs(p.x - handle(true).x);
        if (std::min(low, high) > 11.f || !screen().contains(p)) return -1;
        return high < low ? 1 : 0;
    }
    void release() {
        if (held >= 0) fx.parameter(knob()).endChangeGesture();
        held = -1;
    }
    void curve(Graphics& g, float light) const {
        std::array<Point, R::bands> p;
        for (size_t i = 0; i < p.size(); ++i) p[i] = {x(R::centres[i]), y(scene.plan.rt60[i])};
        Path path;
        path.startNewSubPath(p[0]);
        // Level at every peak and dip, so the line never swings past a value the engine did not plan.
        const auto slope = [&p](size_t i) {
            if (i == 0 || i + 1 == p.size()) return 0.f;
            const float rise = p[i].y - p[i - 1].y, next = p[i + 1].y - p[i].y;
            return rise * next <= 0.f ? 0.f : 2.f * rise * next / (rise + next);
        };
        for (size_t i = 0; i + 1 < p.size(); ++i) {
            const float third = (p[i + 1].x - p[i].x) / 3.f;
            path.cubicTo(p[i].translated(third, slope(i) / 3.f), p[i + 1].translated(-third, -slope(i + 1) / 3.f), p[i + 1]);
        }
        const float strength = .35f + .65f * light;
        stroke(g, path, mint.withAlpha(.16f * strength), 6.f);
        stroke(g, path, mint.withAlpha(strength), 2.f);
        for (const auto& at : p) disc(g, at, 2.4f, mint.withAlpha(strength));
    }
    // The sloping sides fall 12 dB an octave, on a scale of 24 dB to the height of the graph.
    void filter(Graphics& g, Box area) const {
        const float octave = x(2000.f) - x(1000.f), top = handle(false).y;
        const auto pane = screen().reduced(2.f);
        Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(pane.toNearestInt());
        const auto colour = blueprint.signal;
        const std::array<float, 2> at {handle(false).x, handle(true).x};
        for (size_t i = 0; i < 2; ++i) {
            const float edge = i == 0 ? pane.getX() : pane.getRight(), foot = at[i] + (i == 0 ? -2.f : 2.f) * octave;
            const bool active = i == 0 ? scene.now[R::lowCut] > 20.5f : scene.now[R::highCut] < 19950.f;
            if (!active) continue;
            Path shade, slope;
            shade.startNewSubPath(edge, pane.getY());
            shade.lineTo(at[i], pane.getY());
            shade.lineTo(at[i], top);
            shade.lineTo(foot, area.getBottom());
            shade.lineTo(edge, area.getBottom());
            shade.closeSubPath();
            g.setColour(blueprint.accent.withAlpha(.42f));
            g.fillPath(shade);
            slope.startNewSubPath(at[i], top);
            slope.lineTo(foot, area.getBottom());
            stroke(g, slope, colour.withAlpha(.85f), 1.3f);
        }
        line(g, {at[0], top}, {at[1], top}, colour.withAlpha(.55f), 1.2f);
        for (int i = 0; i < 2; ++i) {
            const Point p {at[static_cast<size_t>(i)], top};
            const bool lively = hover == i || held == i;
            if (lively) glow(g, p, 14.f, colour.withAlpha(.5f));
            g.setColour(ink.withAlpha(.7f));
            g.fillRoundedRectangle(Box(12.f, 12.f).withCentre(p), 3.f);
            g.setColour(lively ? ivory : colour);
            g.fillRoundedRectangle(Box(9.f, 9.f).withCentre(p), 2.f);
            const auto& spec = R::controls[i == 1 ? R::highCut : R::lowCut];
            const float value = scene.now[i == 1 ? R::highCut : R::lowCut];
            // Outside the handle if there is space, so the two never meet in the middle.
            const bool roomy = i == 0 ? p.x - area.getX() > 48.f : area.getRight() - p.x > 48.f;
            const bool toLeft = (i == 0) == roomy;
            const auto label = dawn::display(spec, value);
            const auto font = type(10.4f, 0, true);
            const float w = wide(font, label) + 2.f;
            const Box box {toLeft ? p.x - 11.f - w : p.x + 11.f, p.y - 7.f, w, 14.f};
            if (!roomy) { // it sits on the line, so clear a gap for it
                g.setColour(glassColour());
                g.fillRect(box.expanded(3.f, 0));
            }
            text(g, box, label, font, lively ? ivory : colour, middle);
        }
    }
    Plugin& fx;
    Scene& scene;
    juce::TextButton abbey {"Abbey Road"};
    int held = -1, hover = -1;
    float grabbed = 0;
};

// A small lamp beside a layer's knob, burning with that layer.
class Lamp final : public juce::Component {
public:
    Lamp() { setInterceptsMouseClicks(false, false); }
    void set(Colour c, float level) {
        level = std::round(level * 24.f) / 24.f;
        if (c == colour && std::abs(level - strength) < .001f) return;
        colour = c;
        strength = level;
        repaint();
    }
    void paint(Graphics& g) override { pilot(g, getLocalBounds().toFloat().getCentre(), colour, strength); }
private:
    Colour colour;
    float strength = -1.f;
};

class RoomFace final : public Face {
public:
    explicit RoomFace(Plugin& owner) : Face(owner, blueprint), fx(owner),
        floorplan(owner, scene, [this](int i) { point(i); }), arrivals(scene, [this](int i) { point(i); }), decay(owner, scene),
        family(owner, R::kind, blueprint,
               {"Room: built from the floorplan. The tail arrives soon after the first bounces.",
                "Plate: a hanging sheet of steel. Smooth and instant, with no walls.",
                "Spring: coils in a tray, as in a guitar amplifier. It drips.",
                "Hall: built from the floorplan, with a tail that takes its time to build."}),
        monitor(owner, R::listen, blueprint,
                {"All: everything together.", "Direct: only the sound that never touched a wall.",
                 "Early: only the first bounces.", "Late: only the tail."}),
        ears(lessons, blueprint) {
        knobs(18, 320, "Space", {R::decay, R::predelay, R::spread});
        knobs(348, 216, "Send filter", {R::lowCut, R::highCut}, true);
        knobs(574, 408, "Layers", {R::direct, R::early, R::late, R::output});
        // The layer colours again, in printing inks that show up on linen.
        const std::array<Colour, layers> inks {Colour(0xffa39677), Colour(0xffcf9433), Colour(0xff4f9e92)};
        for (size_t i = 0; i < layers; ++i) {
            dials[i] = findChildWithID(R::controls[layerKnobs[i]].id);
            // A new colour makes the slider build a new readout. Dress it like its neighbours.
            auto& dial = dynamic_cast<Slider&>(*dials[i]);
            const auto font = readout(dial).getFont();
            dial.setColour(Slider::rotarySliderFillColourId, inks[i]);
            readout(dial).setFont(font);
            const auto spec = R::controls[layerKnobs[i]];
            dial.textFromValueFunction = [spec](double v) { return v < off ? String("off") : dawn::display(spec, static_cast<float>(v)); };
            dial.valueFromTextFunction = [spec](const String& s) {
                return s.trim().equalsIgnoreCase("off") ? spec.low : dawn::parse(spec, s);
            };
            dial.updateText();
            const auto name = String(R::controls[layerKnobs[i]].name).toUpperCase();
            const float half = .5f * juce::GlyphArrangement::getStringWidth(type(10.5f, .126f, true), name);
            lamps[i].setBounds(Rect(32, 32).withCentre({dials[i]->getBounds().getCentreX() - juce::roundToInt(half) - 12, 504}));
        }
        toggle(R::learn, {28, 409, 64, 35});
        family.setBounds(106, 409, 212, 35);
        monitor.setBounds(332, 409, 212, 35);
        monitor.tint({blueprint.signal, lights[0], lights[1], lights[2]});
        ears.onMove = [this] {
            fx.drawerOpen.store(ears.isOpen());
            fx.lesson.store(ears.page());
            arrange();
        };
        ears.onSetUp = [this](int which) { setUp(static_cast<size_t>(which)); };
        for (auto* c : std::initializer_list<juce::Component*> {&floorplan, &arrivals, &decay, &family, &monitor, &ears}) addAndMakeVisible(c);
        for (auto& lamp : lamps) addAndMakeVisible(lamp);
        refresh();
    }

    int framesPerSecond() const override { return 60; }
    Rect covered() const override { return floorplan.solid(); }
    void animate() override {
        const bool changed = sync(), moved = listen();
        dirty = dirty || changed || moved;
        // The coils of a sounding spring never rest.
        const bool shaking = scene.kind() == R::spring && lit(scene.level[lateLayer]) > 0.f;
        floorplan.animate(changed || moved || shaking);
    }

    void refresh() override {
        sync();
        const bool learning = scene.learning();
        if (fx.drawerOpen.load() != ears.isOpen() || fx.lesson.load() != ears.page() || !arranged) {
            ears.show(fx.drawerOpen.load(), fx.lesson.load());
            arrange();
        }
        if (learning != ears.isVisible()) arrange();
        floorplan.animate(false);
        for (size_t i = 0; i < R::bands; ++i) {
            const float next = idle < 12 ? std::max(-120.f, std::round(fx.engine.view.energy[i].load() * 4.f) * .25f)
                                         : std::max(-120.f, scene.energy[i] - 3.f);
            dirty = dirty || std::abs(next - scene.energy[i]) > .1f;
            scene.energy[i] = next;
        }
        for (size_t i = 0; i < layers; ++i) lamps[i].set(lights[i], scene.silent(i) ? 0.f : lit(scene.level[i]));
        monitor.fade(R::earlyOnly, !scene.plan.walls);
        const float quiet = scene.plan.walls ? 1.f : .42f;
        if (std::abs(dials[earlyLayer]->getAlpha() - quiet) > .01f) dials[earlyLayer]->setAlpha(quiet);
        if (!std::exchange(dirty, false)) return;
        floorplan.repaint();
        decay.refresh();
        if (learning) arrivals.repaint();
        else repaint(balance.toNearestInt());
    }

    void draw(Graphics& g) override {
        const auto quiet = blueprint.light.withAlpha(.8f);
        small(g, {108, 391, 200, 15}, "Type", quiet, left, 9.4f);
        small(g, {334, 391, 160, 15}, "Listen", quiet, left, 9.4f);
        if (!scene.learning()) balanceMeter(g);
    }

private:
    static juce::Label& readout(Slider& dial) {
        // The readout is the slider's only child.
        return dynamic_cast<juce::Label&>(*dial.getChildComponent(0));
    }
    // The panel's own copy of the settings, and the blueprint the engine makes of them.
    bool sync() {
        const auto next = fx.settings();
        if (next == scene.now && arranged) return false;
        scene.now = next;
        scene.plan = R::plan(next);
        if (!scene.plan.walls) scene.hot = -1;
        return true;
    }
    bool listen() {
        if (!history.follow(fx.engine.view.trace)) {
            // A host that stops running the plug-in leaves the last sound in the trace. Let the lights go out.
            if (++idle < 12) return false;
            bool falling = false;
            for (auto& level : scene.level) {
                falling = falling || level > -71.f;
                level = std::max(-72.f, level - 1.6f);
            }
            return falling;
        }
        idle = 0;
        const int fresh = std::min(history.size(), 6);
        std::array<float, layers> next {-72.f, -72.f, -72.f};
        for (int i = 0; i < fresh; ++i)
            for (size_t k = 0; k < layers; ++k) next[k] = std::max(next[k], db(history.back(i)[k]));
        bool moved = false;
        for (size_t k = 0; k < layers; ++k) {
            next[k] = std::max(next[k], scene.level[k] - 1.6f);
            moved = moved || std::abs(next[k] - scene.level[k]) > .05f;
        }
        scene.level = next;
        return moved;
    }
    void point(int bounce) {
        scene.hot = bounce;
        floorplan.repaint();
        arrivals.repaint();
    }

    // Learn off puts the lessons away and leaves the plan, the decay graph and a balance meter.
    void arrange() {
        arranged = true;
        const bool learning = scene.learning(), open = learning && ears.isOpen();
        const int edge = 974, drawer = ears.isOpen() ? glass::Drawer::openWidth : glass::Drawer::closedWidth;
        ears.setBounds(edge - drawer, 91, drawer, 360);
        ears.setVisible(learning);
        arrivals.setVisible(learning);
        scene.hot = -1;
        if (open) {
            floorplan.setBounds(28, 91, 384, 294);
            arrivals.setBounds(424, 91, 250, 128);
            decay.setBounds(424, 229, 250, 156);
        } else if (learning) {
            floorplan.setBounds(28, 91, 540, 294);
            arrivals.setBounds(584, 91, 346, 146);
            decay.setBounds(584, 249, 346, 202);
        } else {
            floorplan.setBounds(28, 91, 580, 294);
            decay.setBounds(624, 91, 348, 294);
        }
        dirty = true;
        repaint(stage);
    }
    void setUp(size_t which) {
        for (size_t i = 0; i < lessonControls; ++i)
            unit.set(i, unit.specs[i].clamp(starts[which][i], R::presets[0].values[i]), true);
        status("Room set for this lesson. Start your loop.", 120);
        refresh();
    }
    void balanceMeter(Graphics& g) const {
        constexpr int cells = 44;
        for (size_t i = 0; i < layers; ++i) {
            const auto row = balance.withHeight(18.f).translated(0, 19.f * static_cast<float>(i));
            const bool silent = scene.silent(i);
            small(g, row.withWidth(56.f), layerNames[i], lights[i].withAlpha(silent ? .35f : .9f), left, 9.4f);
            const auto bar = row.withTrimmedLeft(58.f).withTrimmedRight(58.f).reduced(0, 4.f);
            const float each = bar.getWidth() / cells, level = scene.level[i];
            for (int k = 0; k < cells; ++k) {
                const bool on = !silent && level > -60.f + 60.f * (static_cast<float>(k) + .5f) / cells;
                g.setColour(on ? lights[i].withMultipliedAlpha(scene.light(i)) : blueprint.light.withAlpha(.12f));
                g.fillRoundedRectangle(bar.getX() + each * static_cast<float>(k), bar.getY(), each - 1.6f, bar.getHeight(), .8f);
            }
            const auto figure = silent ? String("off") : level < -60.f ? words("–") : whole(level) + " dB";
            text(g, row, figure, silent ? italic(12.6f) : type(11.6f, 0, true), lights[i].withAlpha(silent ? .5f : 1.f), right);
        }
    }

    static inline const Box balance {624, 393, 348, 58};
    Plugin& fx;
    Scene scene;
    glass::History<R::View::lanes, 64> history;
    Floorplan floorplan;
    Arrivals arrivals;
    DecayGraph decay;
    glass::Switch family, monitor;
    glass::Drawer ears;
    std::array<Lamp, layers> lamps;
    std::array<juce::Component*, layers> dials {};
    int idle = 0;
    bool arranged = false, dirty = true;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<RoomFace>(*this));
}
} // namespace roomglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new roomglass::Plugin(); }
#endif
