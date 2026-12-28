#include "Plugin.h"
#include "GlassKit.h"

namespace sandglass {
using namespace dawn::ui;
namespace {
using S = Sandglass;
using View = S::View;
using Settings = S::Settings;
using glass::words;
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;

const Theme stone {Colour(0xff9f691b), Colour(0xff272a30), Colour(0xff41464d), Colour(0xffd5dce2), Colour(0xfff0c77c),
                   "a de-esser you can see through",
                   "Drag the gold dot to find the hiss. Pull the white line down to catch more. Click the strip to freeze it."};
const Colour sand = stone.signal, ochre {0xffe6a14e}, chalk {0xffb3c9dc}, marker {0xff9fd8cb};
const Colour glassInk {0xff1a1d22};
const std::array<Colour,4> lamps {chalk, stone.light, ochre, sand};
const std::array<const char*,4> hearing {"Hearing output", "Hearing dry", "Hearing delta", "Hearing detector"};

constexpr std::array<glass::Lesson, Plugin::lessonCount> lessons {{
    {"Hear the hiss on its own", "Loop a line with a long S in it.",
     {"Detector plays the gold band on its own.",
      "Drag the dot slowly from left to right. Listen for the S to come forward.",
      "Narrow Width until you can hardly hear the note underneath.",
      "Switch to Output. Find that same S in the whole word."},
     "A rush of air above the tune. Detector plays that part even when nothing is being cut."},
    {"Where does your S sit?", "Loop a phrase with both S and Sh.",
     {"Start low. Sweep the dot up until Sh stands out, then keep going for S.",
      "Watch for the green mark. Find listens across the top of the voice.",
      "Press Use to try its suggestion. It may fall between the two sounds.",
      "Move the dot back to the one that bothers you. Check on Output."},
     "Sh often sits lower than S. Both move with the singer and the microphone."},
    {"Hear only what you took", "Loop a quiet line and a loud one.",
     {"Delta plays what came out. Start with the white line high.",
      "Drag it down. The gold peaks above it are the strongest hints of hiss.",
      "Keep going until you can follow the words in Delta. Come back up.",
      "Compare Output with Dry at both levels."},
     "Little bursts of air in Delta. If the tune comes through clearly, raise Threshold."},
    {"When S turns to Th", "Loop a line where the S carries the word.",
     {"Start on Output with Range at 4 dB.",
      "Turn Range right up. The wide band now takes a deep bite.",
      "Compare with Dry. Does S sound closer to Th, or almost disappear?",
      "Bring Range back until the word is clear without the sting."},
     "Some of the shape of the word goes with the hiss. A few decibels may be enough."},
    {"Split or Wide", "Loop an S that runs into a sung note.",
     {"On Split, watch the dip over the band.",
      "Press Wide. The whole line drops. Listen for the note dipping with it.",
      "Try both in Delta. Which one takes more of the body of the word?",
      "Return to Output and halve Range. Compare again."},
     "Split leaves more of the note underneath. Wide keeps its tone but turns it all down."},
    {"Fast enough", "Loop a sharp T and a longer S.",
     {"Start on Slow. Listen to the front of the T.",
      "Switch to Fast. Compare the first instant, then the end of the S.",
      "Try Delta. How much of the tick is in there now?",
      "Return to Output. Try Medium if Fast has softened the word too far."},
     "Slow lets the first edge through. Fast takes more of it and lets go sooner."},
    {"Before the room", "Loop a compressed voice with reverb.",
     {"Put Sandglass after the compressor and before the send to the reverb.",
      "A compressor can hold vowels down more than hiss. Listen on Dry.",
      "Switch to Output. Follow the end of the S into the room.",
      "Mute the direct voice if you can. Compare the reverb alone."},
     "Less hiss feeding the room means less splash after the word has ended."},
    {"Strings and cymbals", "Loop a guitar slide or a bright cymbal.",
     {"Use Detector to find the squeak between chords. Start near 3.5 kHz.",
      "For cymbals, go higher and widen the band. Try Slow to keep the stick.",
      "Switch to Delta. Listen for a note or a drum going with the noise.",
      "Raise Threshold if needed. Check on Output."},
     "A quieter slide or a softer wash. A bright pick can trigger the same cut."},
    {"De-ess or equalise?", "Loop a line with bright vowels and an S.",
     {"Compare Output with Dry on a vowel. Watch the curtain stay up.",
      "Now listen across the S. Only then should the curtain fall.",
      "Try a fixed cut at the same frequency in an equaliser on Dry.",
      "Remove that cut. Go back to Output."},
     "A fixed cut takes shine from every word. Here it can stay between the esses."}
}};

// Full starting points, so an experiment on one page cannot leak into the next.
constexpr std::array<Settings, Plugin::lessonCount> starts {{
    {6500, .45f, -9, 5, S::medium, S::split, S::detector, 1},
    {2800, .23f, -9, 5, S::medium, S::split, S::detector, 1},
    {6600, .45f, -3, 7, S::medium, S::split, S::delta, 1},
    {6400, 1, -20, 4, S::fast, S::split, S::output, 1},
    {6600, .45f, -12, 8, S::medium, S::split, S::output, 1},
    {7800, .6f, -11, 8, S::slow, S::split, S::output, 1},
    {6600, .5f, -10, 6, S::medium, S::split, S::output, 1},
    {3500, .22f, -12, 7, S::fast, S::split, S::detector, 1},
    S::presets[0].values
}};

String decibels(float v) { return words(v < -.05f ? "−" : "") + String(std::abs(v), 1) + " dB"; }
String khz(float v) { return String(v*.001f, 1) + " kHz"; }
void key(Graphics& g, float x, const String& title, Colour colour) {
    g.setColour(colour);
    g.fillRoundedRectangle(x, 5, 9, 9, 1.5f);
    small(g, {x+14,0,86,19}, title, stone.light, left, 9.8f);
}

class Strip final : public juce::Component {
public:
    explicit Strip(Plugin& owner) : fx(owner) {
        setTitle("The last four seconds");
        setComponentID("strip");
        setDescription("The gold line shows the band relative to the voice. Drag the white threshold. Click elsewhere to freeze.");
        glass::explain(*this, "The gold line shows how close the band comes to the whole voice. Drag the white line or click elsewhere to freeze.");
        setMouseClickGrabsKeyboardFocus(false);
        setWantsKeyboardFocus(false);
    }
    ~Strip() override { release(); }

    void animate() {
        if (history.follow(fx.engine.view.trace)) repaint();
    }
    void refresh(const Settings& values) {
        if (values != now) { now = values; repaint(); }
    }
    void unfreeze() { history.freeze(false); cursor = -1; repaint(); }
    void mouseMove(const juce::MouseEvent& e) override {
        setMouseCursor(onLine(e) ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        if (!history.frozen()) return;
        const int age = juce::roundToInt((plot().getRight()-e.position.x)/stride());
        cursor = age >= 0 && age < columns() ? age : -1;
        repaint();
    }
    void mouseExit(const juce::MouseEvent&) override { cursor = -1; repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        held = onLine(e);
        offset = e.position.y - thresholdY();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!held) return;
        if (!dragging) {
            fx.parameter(S::threshold).beginChangeGesture();
            dragging = true;
        }
        fx.set(S::threshold, axis().level(e.position.y-offset), false);
        refresh(fx.settings());
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!held && !e.mouseWasDraggedSinceMouseDown()) {
            history.freeze(!history.frozen());
            cursor = -1;
            repaint();
        }
        release();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (onLine(e)) fx.set(S::threshold, S::presets[0].values[S::threshold], true);
    }

    void paint(Graphics& g) override {
        const auto screen = getLocalBounds().toFloat().withTrimmedTop(23);
        const auto area = plot();
        const auto w = screen.getWidth();
        const int listen = juce::roundToInt(now[S::listen]);
        const float strong = listen == S::dry || listen == S::detector ? .35f : 1.f;
        const bool learning = now[S::learn] > .5f;
        key(g, 1, "In", stone.light.withAlpha(.65f));
        key(g, 46, listen == S::delta ? "Delta" : "After", listen == S::delta ? ochre : chalk);
        key(g, 120, "Band", sand);
        if (!history.frozen()) {
            key(g, 193, "Down", ochre);
            float peak = 0;
            for (int i = 0; i < std::min(history.size(),100); ++i) peak = std::min(peak,history.back(i)[View::reduction]);
            text(g, {254,0,65,19}, decibels(peak), type(12,0,true), ochre, left);
            if (w>420 && learning) text(g, {w-158,0,156,19}, "Click to freeze", italic(13), stone.light, right);
        } else small(g, {190,0,w-191,19}, "Frozen   /   click to run", sand, right, 9.6f);

        g.setColour(glassInk);
        g.fillRoundedRectangle(screen,5);
        const auto guide = stone.light.withAlpha(.12f);
        const glass::Axis curtain {24,63,0,-18};
        const auto levels = levelAxis();
        for (int mark : {6,12}) {
            const float y = curtain.y(-float(mark));
            line(g,{area.getX(),y},{area.getRight(),y},guide);
            text(g, {1,y-8,25,16}, String(mark),type(10.3f),ochre,right);
        }
        for (int mark : {0, 6, 12, 18, 24}) {
            const float y = axis().y(-float(mark));
            line(g,{area.getX(),y},{area.getRight(),y},guide);
            if (std::abs(y-thresholdY())>9)
                scaleLabel(g,mark,y);
        }
        for (int mark : {12,24,36,48}) {
            const float y = levels.y(-float(mark));
            line(g,{area.getX(),y},{area.getRight(),y},guide);
            scaleLabel(g,mark,y);
        }
        for (int i = 1; i < 4; ++i) {
            const auto x0 = x(i*200);
            line(g,{x0,area.getY()},{x0,levels.bottom},stone.light.withAlpha(.08f));
        }
        const int n = columns();
        if (n>1) {
            const auto down = [&](int i) { return curtain.y(history.back(i)[View::reduction]); };
            const auto share = [&](int i) { return axis().y(history.back(i)[View::verdict]); };
            drawTrace(g, curtain.top, down, ochre, .73f*strong, strong);
            drawTrace(g, axis().bottom, share, sand, .25f, listen == S::dry ? .5f : 1.f);
            const auto lane = [&](size_t index, Colour tone, float fill, float edge) {
                drawTrace(g, levels.bottom, [&](int i) { return levels.y(history.back(i)[index]); },tone,fill,edge);
            };
            lane(View::input,stone.light,listen==S::dry ? .48f : .22f,listen==S::dry ? 1.f : .53f);
            if (listen==S::delta) lane(View::removed,ochre,.64f,1);
            else {
                if (listen==S::output) lane(View::after,chalk,.5f,.9f);
                if (learning || listen==S::detector)
                    lane(View::band,sand,listen==S::detector ? .63f : .28f,listen==S::dry ? .4f : 1.f);
            }
        } else text(g,{0,levels.top,w,levels.bottom-levels.top},"Play a line with an S",italic(16),stone.light);
        if (learning) {
            g.setColour(stone.recess);
            g.fillRect(Box(1,61,w-2,18));
            small(g,{8,61,210,18},"Band against voice",sand,left,9.5f);
            text(g,{w-131,61,122,18},"relative dB",italic(12.4f),stone.light,right);
        }
        const auto y = thresholdY();
        line(g,{area.getX(),y},{area.getRight(),y},ivory,dragging ? 2.f : 1.3f);
        Path handle;
        handle.addTriangle(w-15,y,w-5,y-6,w-5,y+6);
        g.setColour(ivory);
        g.fillPath(handle);
        const Box tag {area.getX()+5,y<104 ? y+2 : y-19,145,17};
        g.setColour(glassInk.withAlpha(.87f));
        g.fillRoundedRectangle(tag,3);
        small(g,tag.withTrimmedLeft(5),"Threshold",ivory,left,9.5f);
        text(g,tag.withTrimmedRight(5),decibels(now[S::threshold]),type(11.4f,0,true),ivory,right);
        g.setColour(stone.recess);
        g.fillRect(Box(1,166,w-2,20));
        small(g,{8,166,135,20},listen==S::delta ? "Taken away" : "Levels",stone.light,left,9.6f);
        text(g,{w-153,166,144,20},"last four seconds",italic(12.4f),stone.light,right);
        if (cursor>=0 && cursor<n) study(g);
        g.setColour(stone.light.withAlpha(.18f));
        g.drawRoundedRectangle(screen.reduced(.5f),5,1);
    }

private:
    void release() {
        if (dragging) fx.parameter(S::threshold).endChangeGesture();
        dragging = held = false;
    }
    Box plot() const { return getLocalBounds().toFloat().withTrimmedTop(24).withTrimmedLeft(31).withTrimmedRight(15); }
    glass::Axis axis() const { return {85,157,0,-24}; }
    glass::Axis levelAxis() const { return {188,float(getHeight())-4,0,-60}; }
    float thresholdY() const { return axis().y(now[S::threshold]); }
    bool onLine(const juce::MouseEvent& e) const { return std::abs(e.position.y-thresholdY())<7; }
    int columns() const { return std::min(800,history.size()); }
    float stride() const { return plot().getWidth()/800; }
    float x(int i) const { return plot().getRight()-stride()*float(i); }
    void scaleLabel(Graphics& g, int mark, float y) const {
        text(g,{1,y-8,25,16},(mark ? words("−") : String())+String(mark),type(10.3f),stone.light.withAlpha(.84f),right);
    }
    template<class Y> void drawTrace(Graphics& g, float base, Y y, Colour tone, float fill, float edge) const {
        // Fill the stroke as a ribbon. With eight hundred noisy points this
        // is much cheaper than asking a path stroker to join every corner.
        Path path;
        const int n = columns();
        const float end = plot().getRight(), step = stride();
        path.preallocateSpace(6*n+12);
        path.startNewSubPath(end,y(0));
        for (int i = 1; i<n; ++i) path.lineTo(end-step*float(i),y(i));
        auto body = path;
        body.lineTo(x(n-1),base);
        body.lineTo(end,base);
        body.closeSubPath();
        const bool curtain = base<25.f;
        g.setGradientFill({tone.withAlpha(fill),0,curtain ? 24.f : base-76.f,
                           tone.withAlpha(fill*.36f),0,curtain ? 63.f : base,false});
        g.fillPath(body);
        path.clear();
        path.startNewSubPath(end,y(0)-.7f);
        for (int i = 1; i<n; ++i) path.lineTo(end-step*float(i),std::min(y(i),y(i-1))-.7f);
        for (int i = n; --i>=0;) path.lineTo(end-step*float(i),std::max(y(i),y(std::max(i-1,0)))+.7f);
        path.closeSubPath();
        g.setColour(tone.withAlpha(edge));
        g.fillPath(path);
    }
    void study(Graphics& g) const {
        const auto at = x(cursor);
        line(g,{at,24},{at,float(getHeight())-4},ivory.withAlpha(.7f));
        const Box card {at > plot().getCentreX() ? at-132 : at+8,82,124,80};
        g.setColour(glassInk.withAlpha(.96f));
        g.fillRoundedRectangle(card,4);
        g.setColour(sand);
        g.drawRoundedRectangle(card,4,1);
        const auto& c = history.back(cursor);
        int i = 0;
        for (auto [label,lane] : std::array<std::pair<const char*,size_t>,4> {{
                {"In",View::input},{"Band",View::band},{"Over",View::margin},{"Down",View::reduction}}}) {
            const auto row = card.reduced(7,4).withHeight(18).translated(0,18.f*float(i++));
            small(g,row,label,sand,left,9.8f);
            text(g,row,(c[lane]>.05f ? "+" : String()) + decibels(c[lane]),type(11.5f),ivory,right);
        }
    }

    Plugin& fx;
    glass::History<View::lanes> history;
    Settings now {};
    bool held = false, dragging = false;
    int cursor = -1;
    float offset = 0;
};

class Band final : public juce::Component {
public:
    explicit Band(Plugin& owner) : fx(owner) {
        setTitle("Detector band");
        setComponentID("band");
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        setDescription("Drag the dot sideways for Frequency. Turn the wheel for Width. The green mark is Find's suggestion.");
        glass::explain(*this, "Drag sideways for Frequency. Wheel up to widen the band. The green mark shows where the strongest hiss sits.");
        before.fill(-120);
        after.fill(-120);
    }
    ~Band() override { release(); }

    void animate() {
        const auto& view = fx.engine.view;
        const auto tick = view.frames.load();
        if (tick != frames) { idle = 0; frames = tick; }
        else if (idle<20) ++idle;
        bool moved = false;
        const auto ease = [&](float& v, float target) {
            if (idle>=20) target = -120;
            const float next = dawn::lerp(v,target,target>v ? .36f : .085f);
            if (std::abs(next-v)>.02f && std::max(next,v)>-88) moved = true;
            v = std::abs(next-target)<.02f ? target : next;
        };
        for (size_t i = 0; i<View::points; ++i) {
            ease(before[i],view.in[i].load(std::memory_order_relaxed));
            ease(after[i],view.out[i].load(std::memory_order_relaxed));
        }
        if (moved) repaint();
    }

    void refresh(const Settings& values, float suggestion) {
        const float fs = fx.engine.view.rate.load();
        if (values != now || std::abs(rate-fs)>.1f) {
            rate = fs;
            now = values;
            trace();
            repaint();
        }
        if (std::abs(found-suggestion)>.1f) { found = suggestion; repaint(); }
    }
    void resized() override { trace(); }

    void mouseMove(const juce::MouseEvent& e) override {
        setMouseCursor(plot().contains(e.position) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (!plot().contains(e.position) || e.mods.isPopupMenu()) return;
        held = true;
        last = e.position.x;
        at = x(centre());
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!held) return;
        const float shift = e.position.x-last;
        if (!dragging && std::abs(shift)<2) return;
        if (!dragging) fx.parameter(S::frequency).beginChangeGesture();
        dragging = true;
        at = std::clamp(at+shift*(e.mods.isShiftDown() ? .2f : 1.f), x(2000), x(S::centre(12000,rate)));
        last = e.position.x;
        fx.set(S::frequency, S::centre(frequency(at),rate), false);
        refresh(fx.settings(),found);
    }
    void mouseUp(const juce::MouseEvent&) override { release(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (held || !plot().contains(e.position)) return;
        const float d = std::clamp(wheel.deltaY,-.5f,.5f)*(wheel.isReversed ? -1.f : 1.f);
        fx.set(S::width,dawn::unit(fx.value(S::width)+d*(e.mods.isShiftDown() ? .08f : .4f)),true);
        refresh(fx.settings(),found);
    }

    void paint(Graphics& g) override {
        const auto listen = static_cast<size_t>(juce::roundToInt(now[S::listen]));
        const auto area = plot();
        const auto pane = getLocalBounds().toFloat().withTrimmedTop(23);
        const auto w = pane.getWidth();
        const auto lamp = lamps[listen];
        const bool dry = listen==S::dry, delta = listen==S::delta, solo = listen==S::detector;
        key(g,1,"Max cut",ochre);
        if (w>325) text(g,{88,0,92,19},decibels(-now[S::range]),type(12,0,true),ochre,left);
        small(g,{w-186,0,166,19},hearing[listen],lamp,right,9.8f);
        glow(g,{w-8,9},9,lamp.withAlpha(.42f));
        disc(g,{w-8,9},3.5f,lamp);
        g.setColour(glassInk);
        g.fillRoundedRectangle(pane,5);
        const auto grid = stone.light.withAlpha(.12f);
        for (float f : {1000.f,2000.f,4000.f,8000.f,16000.f}) {
            if (f>upper()) break;
            const float atHz = x(f);
            line(g,{atHz,area.getY()},{atHz,area.getBottom()},grid);
            text(g,Box(38,16).withCentre({atHz,pane.getBottom()-11}),String(int(f/1000))+"k",type(10.8f),stone.light);
        }
        for (int d : {0,6,12,18}) {
            const float y = dipAxis().y(-float(d));
            line(g,{area.getX(),y},{area.getRight(),y},grid);
            scale(g,d,y,stone.light);
        }
        const float bright = dry || solo ? .35f : 1.f;
        g.setColour(ochre.withAlpha(.29f*bright));
        g.fillPath(shade);
        stroke(g,dip,ochre.withAlpha(bright),1.9f);
        const float boundary = dipAxis().bottom+7;
        line(g,{1,boundary},{w-1,boundary},stone.light.withAlpha(.22f));
        const auto level = spectrumAxis();
        for (int d : {24,48,72}) {
            const float y = level.y(-float(d));
            line(g,{area.getX(),y},{area.getRight(),y},grid);
            scale(g,d,y,chalk);
        }
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(area.withTop(boundary+1).toNearestInt());
            const auto a = spectrum(before), b = spectrum(after);
            drawSpectrum(g,a,stone.light,dry ? .56f : .21f,dry ? 1.f : .53f);
            if (!dry && !solo) drawSpectrum(g,b,chalk,delta ? .09f : .42f,delta ? .22f : .96f);
            if (delta) {
                // Mark the measured gap. The time strip shows the actual
                // difference signal, which also includes phase changes.
                auto gap = a;
                follow(gap,after,true);
                gap.closeSubPath();
                g.setColour(ochre);
                g.fillPath(gap);
            }
            g.setColour(sand.withAlpha(solo ? .32f : dry ? .05f : .13f));
            g.fillPath(region);
            stroke(g,band,sand.withAlpha(dry ? .45f : 1.f),solo ? 2.7f : 1.7f);
            if (found>0) {
                const auto mark = x(found);
                line(g,{mark,level.top+20},{mark,level.bottom-4},marker.withAlpha(.84f),1.4f);
                Path arrow;
                arrow.addTriangle(mark,level.bottom-12,mark-5,level.bottom-3,mark+5,level.bottom-3);
                g.setColour(marker);
                g.fillPath(arrow);
            }
        }
        if (now[S::learn]>.5f) {
            const bool high = x(centre())>area.getCentreX();
            const auto card = Box(high ? area.getX()+3 : area.getRight()-81,98,78,18);
            g.setColour(glassInk.withAlpha(.86f));
            g.fillRoundedRectangle(card,3);
            text(g,card,khz(centre()),type(12.4f,0,true),sand);
        }
        const Point dot {x(centre()),detectorAxis().top};
        if (dragging || solo) glow(g,dot,20,sand.withAlpha(.58f));
        disc(g,dot,9,ivory);
        disc(g,dot,8,glassInk);
        disc(g,dot,6.6f,sand);
        for (float by : {-2.f, 2.f}) line(g,dot.translated(by,-2.5f),dot.translated(by,2.5f),stone.recess,1.3f);

        if (now[S::learn]>.5f) {
            for (auto [f,name] : std::array<std::pair<float,const char*>,4> {{{3400,"sh"},{6200,"s"},{9400,"t"},{14500,"air"}}})
                if (f<upper()) text(g,Box(36,16).withCentre({x(f),pane.getBottom()-28}),name,italic(13.2f),sand);
        }
        g.setColour(stone.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f),5,1);
    }

private:
    using Levels = std::array<float,View::points>;
    void release() {
        if (dragging) fx.parameter(S::frequency).endChangeGesture();
        dragging = held = false;
        repaint();
    }
    float upper() const { return std::min(rate*.5f,20000.f); }
    float centre() const { return S::centre(now[S::frequency],rate); }
    Box plot() const {
        return getLocalBounds().toFloat().withTrimmedTop(31).withTrimmedLeft(32).withTrimmedRight(16)
            .withTrimmedBottom(now[S::learn]>.5f ? 38.f : 21.f);
    }
    glass::Axis dipAxis() const { return {32,85,0,-18}; }
    glass::Axis detectorAxis() const { return {106,plot().getBottom(),0,-24}; }
    glass::Axis spectrumAxis() const { return {98,plot().getBottom(),-12,-84}; }
    float x(float hz) const { return plot().getX()+plot().getWidth()*std::log2(hz/500.f)/std::log2(upper()/500.f); }
    float frequency(float pixel) const { return 500.f*std::pow(upper()/500.f,(pixel-plot().getX())/plot().getWidth()); }
    void scale(Graphics& g, int d, float y, Colour colour) const {
        text(g,{1,y-7,25,14},(d ? words("−") : String())+String(d),type(10.4f),colour.withAlpha(.92f),right);
    }
    void trace() {
        if (getWidth()<100 || now[S::frequency]<1) return;
        band.clear();
        dip.clear();
        const auto a = plot();
        for (int i = 0; i<=240; ++i) {
            const float pos = a.getX()+a.getWidth()*float(i)/240;
            const auto curve = S::response(now,frequency(pos),rate);
            const auto add = [&](Path& path, float y) {
                if (i==0) path.startNewSubPath(pos,y);
                else path.lineTo(pos,y);
            };
            add(dip,dipAxis().y(curve.reductionDb));
            add(band,detectorAxis().y(curve.detectorDb));
        }
        const auto filled = [&](Path path, float base) {
            path.lineTo(a.getRight(),base);
            path.lineTo(a.getX(),base);
            path.closeSubPath();
            return path;
        };
        region = filled(band,a.getBottom());
        shade = filled(dip,dipAxis().top);
    }
    void follow(Path& path, const Levels& data, bool reverse) const {
        const auto scale = spectrumAxis();
        const auto point = [&](size_t i) {
            const auto k = reverse ? View::points-1-i : i;
            return Point {x(View::frequency(k)),scale.y(data[k])};
        };
        if (path.isEmpty()) path.startNewSubPath(point(0));
        else path.lineTo(point(0));
        for (size_t i = 0; i+1<View::points; ++i) {
            const auto a = point(i), b = point(i+1);
            path.quadraticTo(a,(a+b)*.5f);
        }
        path.lineTo(point(View::points-1));
    }
    Path spectrum(const Levels& levels) const {
        Path p;
        follow(p,levels,false);
        return p;
    }
    void drawSpectrum(Graphics& g, const Path& p, Colour colour, float fill, float edge) const {
        auto body = p;
        const auto scale = spectrumAxis();
        body.lineTo(x(View::frequency(View::points-1)),scale.bottom);
        body.lineTo(x(View::frequency(0)),scale.bottom);
        body.closeSubPath();
        g.setGradientFill({colour.withAlpha(fill),0,scale.top,colour.withAlpha(fill*.48f),0,scale.bottom,false});
        g.fillPath(body);
        stroke(g,p,colour.withAlpha(edge),1.25f);
    }

    Plugin& fx;
    Settings now {};
    float rate = 48000, found = 0, last = 0, at = 0;
    bool held = false, dragging = false;
    int idle = 0;
    uint32_t frames = 0;
    Levels before {}, after {};
    Path band, region, dip, shade;
};

// The timing figures live on the linen below the glass, beside the knobs.
class Timing final : public juce::Component {
public:
    explicit Timing(Plugin& owner) : fx(owner) { setInterceptsMouseClicks(false,false); }
    void paint(Graphics& g) override {
        const auto t = S::times[static_cast<size_t>(juce::roundToInt(fx.value(S::speed)))];
        small(g,{0,0,120,18},"Attack",pencil);
        small(g,{130,0,120,18},"Release",pencil);
        text(g,{0,18,120,22},String(t.attackMs,t.attackMs<1 ? 2 : 0)+" ms",type(13.1f,0,true),ink);
        text(g,{130,18,120,22},String(int(t.releaseMs))+" ms",type(13.1f,0,true),ink);
    }
private:
    Plugin& fx;
};

class SandFace final : public Face {
public:
    explicit SandFace(Plugin& owner) : Face(owner,stone), fx(owner), strip(owner), band(owner), timing(owner),
        speed(owner,S::speed,stone,{"Fast catches a short tick and lets go quickly.",
            "Medium is a starting point for a sung line.","Slow keeps the leading edge and softens the wash behind it."}),
        mode(owner,S::mode,stone,{"Split turns down just the gold band.","Wide turns down the whole voice when the band triggers a cut."}),
        monitor(owner,S::listen,stone,{"Output plays the finished sound.","Dry plays the untouched input.",
            "Delta plays only what was taken away. Listen for hiss and very little tune.",
            "Detector plays the gold band all the time. Move it to find the hiss."}),
        ears(lessons,stone) {
        knobs(18,325,"The band",{S::frequency,S::width});
        knobs(353,325,"Reduction",{S::threshold,S::range});
        knobs(688,294,"Speed",{});
        auto& range = dynamic_cast<Slider&>(*findChildWithID("range"));
        range.textFromValueFunction = [](double v) { return String(v,1)+" dB"; };
        range.updateText();
        speed.setBounds(710,508,250,35);
        timing.setBounds(710,555,250,40);
        mode.setBounds(108,409,133,35);
        monitor.setBounds(256,409,265,35);
        monitor.tint({chalk,stone.light,ochre,sand});
        const auto& spec = S::controls[S::learn];
        learn = &button(spec.id,spec.name,{28,409,65,35},Style::key,spec.tip,[this] {
            unit.set(S::learn,unit.value(S::learn)>.5f ? 0.f : 1.f,true);
            refresh();
        });
        reset = &button("reset","Reset",{},Style::key,"Start the count and Find again. The sound stays as it is.",[this] {
            unit.post({S::clear});
            status("Counting afresh from the next block of sound.");
        });
        find = &button("find","Use",{},Style::key,"Move Frequency to the green mark. Width and Threshold stay where they are.",[this] {
            if (suggestion<=0) return;
            unit.set(S::frequency,suggestion,true);
            status("Band centred at "+khz(suggestion)+". Try Detector, then check on Output.");
            refresh();
        });
        back = &button("putBack","My settings back",{},Style::key,"Return to the settings you had before the first lesson.",[this] {
            if (fx.stale.exchange(false)) fx.kept.reset();
            if (!fx.kept) return;
            apply(*std::exchange(fx.kept,std::nullopt));
            status("Your settings are back.");
        });
        ears.onMove = [this] {
            fx.drawerOpen.store(ears.isOpen());
            fx.lesson.store(ears.page());
            arrange();
        };
        ears.onSetUp = [this](int which) {
            if (fx.stale.exchange(false)) fx.kept.reset();
            if (!fx.kept) fx.kept = fx.settings();
            apply(starts[static_cast<size_t>(which)]);
            status("Set for this lesson. Press My settings back to undo it.",160);
        };
        for (auto* c : std::initializer_list<juce::Component*> {&strip,&band,&speed,&timing,&mode,&monitor,&ears}) addAndMakeVisible(c);
        refresh();
    }
    int framesPerSecond() const override { return 60; }
    void animate() override { strip.animate(); band.animate(); }
    void refresh() override {
        const auto settings = fx.settings();
        const bool teaching = settings[S::learn]>.5f;
        learn->setToggleState(teaching,juce::dontSendNotification);
        if (!arranged || teaching != ears.isVisible() || fx.drawerOpen.load()!=ears.isOpen() || fx.lesson.load()!=ears.page()) {
            ears.show(fx.drawerOpen.load(),fx.lesson.load());
            arrange();
        }
        if (fx.stale.exchange(false)) fx.kept.reset();
        back->setVisible(fx.kept.has_value());
        const int chosen = juce::roundToInt(settings[S::speed]);
        if (std::exchange(seen,chosen)!=chosen) timing.repaint();
        const auto& v = fx.engine.view;
        const float confidence = v.confidence.load();
        // Do not flick between adjacent tenths of a kHz while a hand
        // is moving towards Use. A new measurement still follows the singer.
        const float estimate = v.foundHz.load();
        const float hz = confidence<.38f ? 0.f : std::abs(estimate-suggestion)<80.f ? suggestion
            : S::centre(100.f*std::round(estimate*.01f),v.rate.load());
        const auto count = v.caught.load();
        const auto next = std::array<float,3> {std::round(v.deepest.load()*10),std::round(v.typical.load()*10),hz};
        if (count!=caught || next!=figures) {
            caught = count;
            figures = next;
            suggestion = hz;
            find->setVisible(hz>0);
            repaint(28,341,944,48);
        }
        strip.refresh(settings);
        band.refresh(settings,suggestion);
        const float hold = std::min(v.reductionNow.load(),meter+.48f);
        if (std::abs(hold-meter)>.005f) {
            meter = hold;
            repaint(540,390,432,60);
        }
    }

    void draw(Graphics& g) override {
        const bool narrow = strip.getWidth()<400;
        const float start = float(band.getX());
        small(g,{110,391,125,16},"Mode",stone.light,left,9.7f);
        small(g,{258,391,155,16},"Listen",stone.light,left,9.7f);
        const auto size = narrow ? 11.6f : 13.2f;
        const String count = String(static_cast<juce::int64>(caught))+(caught==1 ? " ess" : " esses");
        const auto mean = decibels(figures[1]*.1f), peak = decibels(figures[0]*.1f);
        const auto readout = count+(narrow ? ", " : " caught,   ")+"deepest "+peak+(narrow ? ", " : ",   ")+"typical "+mean;
        const Box tally {30,350,float(reset->getX()-34),32};
        text(g,tally,readout,type(size),ivory,left);
        const float wide = float(band.getWidth());
        if (suggestion>0) {
            disc(g,{start+6,366},3.6f,marker);
            small(g,{start+17,350,48,32},"Find",marker,left,9.8f);
            text(g,{start+60,350,wide-126,32},"Your S sits near "+khz(suggestion),italic(narrow ? 13.1f : 15.f),marker,left);
        } else text(g,{start+1,350,wide-2,32},"Find is listening for an S",italic(14),stone.light,left);

        if (!narrow) {
            const float edge = back->isVisible() ? float(back->getX()-16) : start+wide;
            const Box bar {550,415,edge-550,11};
            small(g,{550,391,112,16},"Reduction",stone.light,left,9.7f);
            text(g,{edge-78,390,78,18},decibels(meter),type(12.4f,0,true),ochre,right);
            const float step = bar.getWidth()/36;
            for (int i = 0; i<36; ++i) {
                g.setColour(float(i)*.5f+.05f < -meter ? ochre : stone.light.withAlpha(.15f));
                g.fillRoundedRectangle(bar.getX()+step*float(i),bar.getY(),step-1.6f,bar.getHeight(),1);
            }
            for (int d : {0,3,6,9,12,15,18}) {
                const auto x0 = bar.getX()+bar.getWidth()*float(d)/18;
                text(g,Box(28,14).withCentre({x0,437}),String(d),type(10.3f),stone.light);
            }
        }
    }
private:
    void apply(const Settings& values) {
        for (size_t i = 0; i<S::learn; ++i) unit.set(i,values[i],true);
        strip.unfreeze();
        refresh();
    }
    void arrange() {
        arranged = true;
        const bool learning = unit.value(S::learn)>.5f, open = learning && ears.isOpen();
        const int edge = open ? 674 : learning ? 932 : 972;
        const int span = ears.isOpen() ? glass::Drawer::openWidth : glass::Drawer::closedWidth;
        ears.setBounds(974-span,91,span,360);
        ears.setVisible(learning);
        strip.setBounds(28,91,open ? 352 : learning ? 510 : 532,256);
        const int x = strip.getRight()+13;
        band.setBounds(x,91,edge-x,256);
        reset->setBounds(strip.getRight()-61,351,61,31);
        find->setBounds(edge-61,351,61,31);
        find->setVisible(suggestion>0);
        back->setBounds(edge-142,409,142,35);
        repaint(stage);
    }

    Plugin& fx;
    Strip strip;
    Band band;
    Timing timing;
    glass::Switch speed, mode, monitor;
    glass::Drawer ears;
    Button *learn = nullptr, *reset = nullptr, *find = nullptr, *back = nullptr;
    std::array<float,3> figures {};
    uint32_t caught = 0;
    float suggestion = 0, meter = 0;
    int seen = -1;
    bool arranged = false;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this,std::make_unique<SandFace>(*this));
}
} // namespace sandglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new sandglass::Plugin(); }
#endif
