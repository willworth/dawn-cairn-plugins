#include "Plugin.h"
#include "GlassKit.h"

namespace burnglass {
using namespace dawn::ui;
namespace {
using B = Burnglass;
using View = B::View;
using Settings = B::Settings;
using glass::words;
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;

const Theme ember {Colour(0xff933831), Colour(0xff2a2221), Colour(0xff44302c), Colour(0xffe6d7cd), Colour(0xffffad64),
                   "saturation you can see through",
                   "Drag the bend up for more Drive. Choose Delta to hear what changed."};
const Colour coals {0xff1e1919}, ash {0xffc9bfb7}, fire {0xffffad64}, rose {0xffff8284};
const auto lines = ember.light.withAlpha(.11f);

constexpr std::array<glass::Lesson,Plugin::lessonCount> lessons {{
    {"Hear what changed", "Loop a picked guitar or a sung line.",
     {"Press Delta. Listen for the starts of notes.",
      "Drag the bend up to add more Drive.",
      "Pull it all the way down. Delta goes quiet.",
      "Go back to Output and bring Drive up from zero."},
     "The change comes in bursts. A loud pick leaves more behind than a fading string."},
    {"Louder is not better", "Loop a guitar with a steady strum.",
     {"Match starts off. Compare Output and Dry.",
      "Check both readings. Peaks can fall while loudness rises.",
      "Turn Match on. Give it a few seconds.",
      "Compare again at the same loudness. Follow the ring after the pick."},
     "Part of the lift was volume. Listen for what stays when the extra level goes."},
    {"Even and odd", "Turn the volume down first. This plays a tone.",
     {"The note is 110 Hz. Bar 2 is twice that, an octave up.",
      "On Tube, turn Bias down to zero. Watch 2 fall.",
      "Choose Clip. Listen for the sound of 3 and 5.",
      "Press Input to bring your track back."},
     "Tube adds a note that fits closely. Clip puts a buzz above the same low note."},
    {"Quiet parts stay clean", "Play a loud chord and let it die away.",
     {"Watch the dots reach out on the bend.",
      "Follow them back towards the straight middle.",
      "Choose Delta and play the chord again.",
      "Turn up Drive. Hear how much longer the change lasts."},
     "The pick catches first. Near the end of the chord there is very little left in Delta."},
    {"Bass on a small speaker", "Loop a low bass line with little top.",
     {"Play it quietly on the smallest speaker you have.",
      "On Dry, follow the notes that drop away.",
      "Try Output. Listen above the bottom note.",
      "Back off Drive until you can just follow the tune."},
     "The speaker can miss the bottom note and still play enough of its overtones to tell you the pitch."},
    {"Bring the voice forward", "Loop a vocal with the backing playing.",
     {"Compare Output with Dry at the end of a word.",
      "On Delta, listen for a higher voice on the vowels.",
      "Try Bias at zero, then bring it back up.",
      "On Output, use Mix to stop short of a rasp."},
     "The held vowels gain a little edge. A quiet breath changes less than a strong note."},
    {"Round the drum peaks", "Loop a drum bus with a strong backbeat.",
     {"Watch the peak change below the wave.",
      "Adjust Drive for about 2 dB off the tallest hits.",
      "In Delta, listen for the crack of the snare.",
      "Compare Output with Dry at the same loudness."},
     "Less point on the loudest hits, with the quieter playing still there."},
    {"Blend it in", "Loop a picked steel-string guitar.",
     {"The whole sound goes through Clip.",
      "Take Mix to zero, then ease it up to 25%.",
      "Listen for a rough edge under the clean pick.",
      "Try Delta. Turn Mix up and down again."},
     "Mix changes how much grit comes through. Drive changes the grit itself."},
    {"Which end bends first", "Loop a kick and a bright snare together.",
     {"On Delta, take Focus all the way left.",
      "Listen for the low hit. Turn Focus slowly right.",
      "Find where the bright crack takes over.",
      "Try again on Output, then lower Drive."},
     "Focus chooses what hits the bend hardest. At zero Drive the tilt cancels."},
    {"Where it starts to hurt", "Loop a chord with two close notes.",
     {"Drag the bend up until the notes smear.",
      "Hear how the two strings roughen each other.",
      "Take a third off the Drive reading.",
      "Compare with Dry. Stop where you hear two notes again."},
     "A buzz between the notes can outlast the first hard strike. It clears as you come back."}
}};

// Every page writes the whole sound, including the audition switches. The
// previous lesson's Delta, test tone or manual trim can never leak through.
constexpr Settings start(B::Type family, float drive, float focus = 0, float mix = 1,
                         float bias = .8f, bool match = true, bool tone = false) {
    return {static_cast<float>(family),drive,focus,bias,mix,0,B::hearOutput,
            match ? 1.f : 0.f,tone ? 1.f : 0.f,1};
}
constexpr std::array<Settings,Plugin::lessonCount> starts {{
    start(B::tube,18), start(B::tube,20,0,1,.3f,false),
    start(B::tube,21,0,1,1,true,true), start(B::clip,16),
    B::presets[3].values, B::presets[1].values, B::presets[4].values,
    start(B::clip,24,3), start(B::tape,18), start(B::clip,18)
}};

String signedDb(float x) {
    return (x < -.05f ? words("−") : x > .05f ? String("+") : String()) + String(std::abs(x),1) + " dB";
}
String change(float x, const char* unit) {
    if (std::abs(x) < .05f) return "steady";
    return (x < 0 ? String("down ") : String("up ")) + String(std::abs(x),1) + unit;
}

// One glass, in three views. The scales of the left and right pictures are
// independent. The wave always uses the same scale for both of its traces.
class Scope final : public juce::Component {
public:
    explicit Scope(Plugin& owner) : fx(owner) {
        setComponentID("scope");
        setTitle("X-ray");
        setDescription("Drag the bend vertically for Drive. The spectrum and wave compare the track before and after the bend.");
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        before.fill(floor);
        after.fill(floor);
        difference.fill(floor);
        bars.fill(floor);
        putBack.setComponentID("putBack");
        putBack.setTitle("My settings back");
        putBack.getProperties().set("dawnDark", true);
        putBack.setWantsKeyboardFocus(false);
        putBack.setMouseClickGrabsKeyboardFocus(false);
        glass::explain(putBack,"Bring back the settings you had before the first lesson.");
        addChildComponent(putBack);
        glass::explain(*this,"Drag the bend up for more Drive. Hold Shift for a finer move. Double-click for zero.");
    }
    ~Scope() override { release(); }

    juce::TextButton putBack {"My settings back"};
    void resized() override {
        putBack.setBounds(getWidth()-300,0,144,20);
        drawCurve();
    }
    void refresh(const Settings& settings) {
        if (settings == now) return;
        if (settings[B::source] > .5f && !tone()) { thd = 0; bars.fill(floor); }
        now = settings;
        drawCurve();
        repaint();
    }
    Rect solid() const { return getBounds().withTrimmedTop(23).reduced(6,1); }
    void animate() {
        const auto& view = fx.engine.view;
        const auto frames = view.frames.load();
        const bool fresh = frames != std::exchange(lastFrame,frames);
        idle = fresh ? 0 : std::min(idle+1,60);
        const bool stopped = idle > 14;
        bool moved = false;
        const auto ease = [&](float& v, float goal, float tolerance, float attack, float decay) {
            const float previous = v;
            v += (goal-v)*(goal > v ? attack : decay);
            if (std::abs(goal-v) < tolerance) v = goal;
            moved |= std::abs(previous-v) > 0;
        };
        for (size_t i = 0; i < before.size(); ++i) {
            const auto follow = [&](float& v, const auto& from) {
                ease(v,stopped ? floor : from[i].load(std::memory_order_relaxed),.04f,.33f,.08f);
            };
            follow(before[i],view.in);
            follow(after[i],view.out);
            follow(difference[i],view.delta);
        }
        ease(reach,stopped ? 0 : view.reach.load(),.0005f,.56f,.065f);
        ease(typical,stopped ? 0 : view.typical.load(),.0005f,.32f,.09f);
        const auto written = view.wave.written();
        if (stopped) {
            if (waveLevel > 0) { wave = {}; waveLevel = 0; moved = true; }
        } else if (written > 0 && written != waveNumber) {
            waveNumber = written;
            const auto next = view.wave.read(written-1);
            moved |= next != wave;
            wave = next;
            waveLevel = 0;
            for (float v : wave) waveLevel = std::max(waveLevel,std::abs(v));
        }
        if (tone() && !stopped) {
            for (size_t i = 0; i < bars.size(); ++i)
                ease(bars[i],view.harmonics[i].load(),.05f,.63f,.41f);
            thd = view.thd.load();
        }
        const float in = view.peakIn.load(), out = view.peakOut.load();
        const bool audible = !stopped && in > .0001f;
        const std::array<float,3> reading {
            audible ? 1.f : 0.f, std::round(10*(db(out)-db(in))),
            std::round(10*(view.loudnessWet.load()-view.loudnessIn.load()))
        };
        moved |= figures != reading;
        figures = reading;
        if (moved || (fresh && tone())) repaint();
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const bool on = bendBox().contains(e.position);
        setMouseCursor(on ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
        if (on != std::exchange(hover,on)) repaint();
        if (!on) glass::explain(*this,e.position.x > waveBox().getX() ?
            "The same 18 milliseconds before and after. Both lines use the same scale." :
            tone() ? "Each bar is a multiple of 110 Hz. Its level is measured against that first note. THD counts all the overtones together." :
                     "Bass is on the left, treble on the right. The two traces are measured before Match and Output.");
        else glass::explain(*this,"Drag up for more Drive, down for less. Shift moves more slowly. Double-click for zero.");
    }
    void mouseExit(const juce::MouseEvent&) override { if (std::exchange(hover,false)) repaint(); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || !bendBox().contains(e.position)) return;
        origin = e.position.y;
        target = fx.value(B::drive);
        held = true;
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        const float offset = origin-e.position.y;
        if (!held || (!dragging && std::abs(offset)<2)) return;
        if (!dragging) { dragging = true; fx.parameter(B::drive).beginChangeGesture(); }
        origin = e.position.y;
        target = std::clamp(target+offset*(e.mods.isShiftDown() ? .04f : .2f),0.f,30.f);
        fx.set(B::drive,target,false);
        refresh(fx.settings());
    }
    void mouseUp(const juce::MouseEvent&) override { release(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu() && bendBox().contains(e.position)) {
            release();
            fx.set(B::drive,0,true);
            refresh(fx.settings());
        }
    }

    void paint(Graphics& g) override {
        heading(g);
        const Box pane = getLocalBounds().toFloat().withTrimmedTop(23);
        g.setColour(coals);
        g.fillRoundedRectangle(pane,5);
        const auto a = bendBox(), b = waveBox();
        const Box middle = Box::leftTopRightBottom(a.getRight(),a.getY(),b.getX(),b.getBottom());
        for (float x : {a.getRight(),b.getX()}) line(g,{x,33},{x,247},lines);
        bend(g,a);
        if (tone()) harmonics(g,middle);
        else spectrum(g,middle);
        waves(g,b);
        summary(g);
        g.setColour(ember.light.withAlpha(.18f));
        g.drawRoundedRectangle(pane.reduced(.5f),5,1);
    }

private:
    using Levels = std::array<float,View::points>;
    static constexpr float floor = -120;
    bool tone() const { return now[B::source] > .5f; }
    bool dry() const { return juce::roundToInt(now[B::listen]) == B::hearDry; }
    bool delta() const { return juce::roundToInt(now[B::listen]) == B::hearDelta; }
    bool learning() const { return now[B::learn] > .5f; }
    bool narrow() const { return getWidth() < 800; }
    float width() const { return static_cast<float>(getWidth()); }
    Colour lit() const { return dry() ? ivory : delta() ? rose : fire; }
    Box bendBox() const { return {0,23,narrow() ? 174.f : 230.f,233}; }
    Box waveBox() const {
        const float span = narrow() ? 167.f : 239.f;
        return {width()-span,23,span,233};
    }
    void release() {
        held = false;
        if (std::exchange(dragging,false)) fx.parameter(B::drive).endChangeGesture();
    }
    void heading(Graphics& g) const {
        const auto key = [&](float x, Colour c, const String& s) {
            g.setColour(c);
            g.fillRoundedRectangle(Box(x,5,10,9),1.6f);
            small(g,{x+15,0,61,19},s,ember.light,left,10);
        };
        key(1,ash,"In");
        key(48,delta() ? rose : fire,delta() ? "Delta" : "After");
        if (tone()) {
            g.setColour(fire);
            g.fillRoundedRectangle(Box(120,0,165,20),4);
            text(g,{120,0,165,20},"Test tone is playing",type(12,0,true),coals);
        }
        const auto hearing = dry() ? "Hearing Dry" : delta() ? "Hearing Delta" : "Hearing Output";
        small(g,{width()-153,0,133,19},hearing,lit(),right,10);
        glow(g,{width()-9,9.5f},9,lit().withAlpha(.45f));
        disc(g,{width()-9,9.5f},3.5f,lit());
    }
    static void caption(Graphics& g, Box a, const String& title, const String& value) {
        const auto row = a.reduced(11,5).withHeight(20);
        small(g,row,title,ember.light,left,10.1f);
        text(g,row,value,type(12,0,true),ivory,right);
    }

    Box graph() const { return bendBox().reduced(15,0).withTop(56).withBottom(226); }
    float halfHeight() const { return graph().getHeight()*.5f/range; }
    Point coordinate(float v) const {
        const auto a = graph();
        return a.getCentre().translated(v*a.getWidth()*.5f,-B::curve(now,v)*halfHeight());
    }
    void drawCurve() {
        // An uneven valve can lift the positive crest above full scale.
        // Leave headroom for it and move the clean diagonal with the scale.
        range = std::max({1.f,B::curve(now,1),-B::curve(now,-1)});
        outline.clear();
        for (int i = 0; i <= 256; ++i) {
            const auto v = coordinate(static_cast<float>(i)/128.f-1.f);
            if (!i) outline.startNewSubPath(v);
            else outline.lineTo(v);
        }
    }
    void bend(Graphics& g, Box area) const {
        caption(g,area,"The bend",signedDb(now[B::drive]));
        const auto a = graph();
        const auto c = a.getCentre();
        for (float f : {-.5f,0.f,.5f}) {
            const float x = c.x+f*.5f*a.getWidth(), y = c.y+f*.5f*a.getHeight();
            const auto colour = std::abs(f) < .01f ? ash.withAlpha(.28f) : lines;
            line(g,{x,a.getY()},{x,a.getBottom()},colour);
            line(g,{a.getX(),y},{a.getRight(),y},colour);
        }
        cornerMarks(g,a,ash.withAlpha(hover ? .8f : .35f));
        line(g,{a.getX(),c.y+halfHeight()},{a.getRight(),c.y-halfHeight()},ash.withAlpha(dry() ? .95f : .38f),1.4f);
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(a.expanded(5).toNearestInt());
            stroke(g,outline,fire.withAlpha(dry() ? .25f : .74f),2);
            const float end = std::min(1.f,reach);
            if (end > .001f) {
                const auto point = [&](float x) {
                    auto p = coordinate(x);
                    if (dry()) p.y = c.y-x*halfHeight();
                    return p;
                };
                Path used;
                used.startNewSubPath(point(-end));
                for (int i = 1; i <= 96; ++i)
                    used.lineTo(point(end*(static_cast<float>(i)/48.f-1.f)));
                stroke(g,used,lit().withAlpha(.17f),9);
                stroke(g,used,lit(),2.6f);
                for (float sign : {-1.f,1.f}) {
                    const auto p = point(sign*end);
                    glow(g,point(sign*std::min(end,typical)),15,lit().withAlpha(.45f));
                    glow(g,p,13,lit().withAlpha(.55f));
                    disc(g,p,4.6f,coals);
                    disc(g,p,3.4f,ivory);
                }
            }
        }
        text(g,{a.getX()+3,56,60,17},"out",italic(12),ash,left);
        text(g,{a.getRight()-52,209,50,17},"in",italic(12),ash,right);
        if (learning() || hover)
            text(g,area.withTop(230),"Drag up for more Drive",italic(12.4f),hover ? fire : ash);
    }
    void spectrum(Graphics& g, Box area) const {
        caption(g,area,"Spectrum","dBFS");
        const auto a = area.reduced(15,0).withTop(56).withBottom(226).withTrimmedRight(18);
        const glass::Axis axis {a.getY(),a.getBottom(),0,-84};
        const auto x = [&](float f) { return a.getX()+a.getWidth()*std::log10(f*.05f)/3.f; };
        for (const int hz : {20,50,100,200,500,1000,2000,5000,10000,20000}) {
            const float px = x(static_cast<float>(hz));
            line(g,{px,a.getY()},{px,a.getBottom()},lines);
            if (narrow() && (hz == 50 || hz == 200 || hz == 2000 || hz == 10000)) continue;
            const auto label = hz < 1000 ? String(hz) : String(hz/1000)+"k";
            text(g,{px-15,230,30,22},label,type(10.6f),ash);
        }
        for (int level : {-12,-36,-60,-84}) {
            const float y = axis.y(static_cast<float>(level));
            line(g,{a.getX(),y},{a.getRight(),y},lines);
            text(g,{a.getRight()+2,y-8,24,16},words("−")+String(-level),type(10),ash,left);
        }
        const auto trace = [&](const Levels& levels, Colour colour, float light) {
            if (*std::max_element(levels.begin(),levels.end()) <= axis.low) return;
            Path path;
            Point last;
            for (size_t i = 0; i < levels.size(); ++i) {
                const Point p {x(View::frequency(i)),axis.y(levels[i])};
                if (i) path.quadraticTo(last,(p+last)*.5f);
                else path.startNewSubPath(p);
                last = p;
            }
            path.lineTo(last);
            auto fill = path;
            fill.lineTo(last.x,a.getBottom());
            fill.lineTo(a.getBottomLeft());
            fill.closeSubPath();
            g.setGradientFill({colour.withAlpha(light*.55f),0,a.getY(),colour.withAlpha(light*.13f),0,a.getBottom(),false});
            g.fillPath(fill);
            stroke(g,path,colour.withAlpha(light),1.45f);
        };
        trace(before,ash,dry() ? 1.f : .53f);
        if (!dry()) trace(delta() ? difference : after,lit(),.97f);
        if (*std::max_element(before.begin(),before.end()) < -84.f)
            text(g,a,"Play a track or choose Test tone",italic(14),ash);
    }
    void harmonics(Graphics& g, Box area) const {
        caption(g,area,"Harmonics","110 Hz");
        const auto key = [&](float offset, const String& label, Colour c) {
            const float x = area.getCentreX()+offset;
            disc(g,{x,38},3,c);
            text(g,{x+7,28,40,20},label,type(11.5f,0,true),c,left);
        };
        key(-32,"even",fire);
        key(18,"odd",rose);
        const auto a = area.reduced(10,0).withTop(72).withBottom(205);
        const glass::Axis axis {a.getY(),a.getBottom(),0,-80};
        for (float db0 : {0.f,-20.f,-40.f,-60.f,-80.f})
            line(g,{a.getX(),axis.y(db0)},{a.getRight(),axis.y(db0)},lines);
        const float span = a.getWidth()/7.f;
        size_t strongest = 0;
        for (size_t i = 0; i < bars.size(); ++i) {
            const auto h = static_cast<int>(i)+2;
            const auto colour = (h%2 ? rose : fire).withAlpha(dry() ? .4f : 1.f);
            const float x = a.getX()+span*static_cast<float>(i);
            const float y = axis.y(bars[i]);
            const auto level = bars[i] <= -80.f ? words("–") : words("−")+String(juce::roundToInt(-bars[i]));
            text(g,{x,48,span,20},level,type(11.6f,0,true),colour);
            const auto bar = Box(x,y,span,a.getBottom()-y).reduced(span*.21f,0);
            if (bar.getHeight() > 0) {
                g.setGradientFill({colour,x,y,colour.withAlpha(dry() ? .1f : .45f),x,a.getBottom(),false});
                g.fillRoundedRectangle(bar,2.2f);
            }
            line(g,bar.getTopLeft(),bar.getTopRight(),colour,2);
            text(g,{x,208,span,20},String(h),type(13.5f,0,true),colour);
            if (bars[i] > bars[strongest]) strongest = i;
        }
        const String note = bars[strongest] < -79 ? "clean" : strongest == 0 ? "mostly 2nd, warm" :
                            strongest == 1 ? "mostly 3rd, bright" : "higher notes";
        const String summaryText = "THD "+String(thd,1)+"%"+words("  ·  ")+note;
        text(g,area.withTop(229),summaryText,type(12.1f,0,true),ivory);
    }
    void waves(Graphics& g, Box area) const {
        caption(g,area,"The wave","18 ms");
        const auto a = area.reduced(12,0).withTop(56).withBottom(226);
        for (int i = 0; i <= 8; ++i) {
            const float x = a.getX()+static_cast<float>(i)*a.getWidth()/8.f;
            line(g,{x,a.getY()},{x,a.getBottom()},lines);
        }
        for (float y : {a.getY(),a.getCentreY(),a.getBottom()})
            line(g,{a.getX(),y},{a.getRight(),y},ash.withAlpha(.2f));
        const auto trace = [&](bool original, Colour colour, float weight) {
            Path path;
            const auto factor = .46f*a.getHeight()/std::max(.025f,waveLevel);
            for (size_t i = 0; i < View::samples; ++i) {
                const auto v = original ? wave[2*i] : wave[2*i+1]-(delta() ? wave[2*i] : 0);
                const Point p {a.getX()+static_cast<float>(i)*a.getWidth()/(View::samples-1),
                               a.getCentreY()-v*factor};
                if (i) path.lineTo(p);
                else path.startNewSubPath(p);
            }
            stroke(g,path,colour,weight);
        };
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(a.expanded(1).toNearestInt());
            trace(true,ash.withAlpha(dry() ? 1.f : .65f),dry() ? 2.f : 1.4f);
            if (!dry()) trace(false,lit(),1.85f);
        }
        if (learning())
            text(g,area.withTop(230),dry() ? "Original alone" : delta() ? "Change against original" : "Both at the same scale",italic(12.4f),ash);
    }
    void summary(Graphics& g) const {
        const Box a {1,256,width()-2,37};
        line(g,a.getTopLeft(),a.getTopRight(),lines);
        g.setColour(ember.middle.withAlpha(.52f));
        g.fillRoundedRectangle(a,4);
        const String label = figures[0] > .5f ?
            "Peaks "+change(figures[1]*.1f," dB")+words("    ·    ")+"Loudness "+change(figures[2]*.1f," LU") :
            "Waiting for sound";
        text(g,a.reduced(12,0).withWidth(348),label,type(12.7f,0,true),ivory,left);
        const auto detail = dry() ? String("Dry plays the original alone") :
            delta() ? String("Delta plays only the change") :
            tone() ? String("Bars in dB below the first note") : String("Before Match and Output level");
        text(g,a.reduced(12,0).withTrimmedLeft(350),detail,italic(13.1f),lit(),right);
    }

    Plugin& fx;
    Settings now {};
    Path outline;
    float range = 1;
    bool held = false, dragging = false, hover = false;
    float target = 0, origin = 0, reach = 0, typical = 0, waveLevel = 0, thd = 0;
    uint32_t lastFrame = 0;
    uint64_t waveNumber = 0;
    int idle = 0;
    Levels before {}, after {}, difference {};
    std::array<float,3> figures {};
    std::array<float,7> bars {};
    decltype(View::wave)::Column wave {};
};

// Labels printed over the lower trays. Neither can take a click.
class Print final : public juce::Component {
public:
    explicit Print(std::function<void(Graphics&,Box)> paintIt) : draw(std::move(paintIt)) { setInterceptsMouseClicks(false,false); }
    void paint(Graphics& g) override { draw(g,getLocalBounds().toFloat()); }
private:
    std::function<void(Graphics&,Box)> draw;
};

class BurnFace final : public Face {
public:
    explicit BurnFace(Plugin& owner) : Face(owner,ember), fx(owner), scope(owner),
        family(owner,B::type,ember,{B::description[0],B::description[1],B::description[2],B::description[3]}),
        monitor(owner,B::listen,ember,{"The result, including Match or Output level.","The clean input alone.",
                                      "Only the change, before Match and Output level."}),
        source(owner,B::source,ember,{"Hear your track.","Replace the track with a pure A at 110 Hz."}),
        ears(lessons,ember),
        note([](Graphics& g, Box a) { text(g,a,"Match sets this",italic(13.4f),ember.accent); }),
        tubeOnly([](Graphics& g, Box a) { text(g,a,"Tube only",italic(13.4f),pencil); }),
        character([this](Graphics& g, Box a) {
            const auto which = static_cast<size_t>(unit.value(B::type));
            const auto s = which == B::tube && unit.value(B::bias) < .005f ?
                "Bias is at zero. Both halves bend alike and the octave drops away." : B::description[which];
            glass::paragraph(&g,a,words(s),italic(14.1f),ink);
        }) {
        knobs(18,320,"Type",{});
        knobs(348,374,"Saturation",{B::drive,B::focus,B::bias});
        knobs(732,250,"Blend & level",{B::mix,B::output});
        family.setBounds(31,502,294,35);
        character.setBounds(34,548,289,54);
        outputDial = dynamic_cast<Slider*>(findChildWithID("output"));
        biasDial = dynamic_cast<Slider*>(findChildWithID("bias"));
        outputDial->textFromValueFunction = [this](double x) {
            return matching() ? String() : dawn::display(B::controls[B::output],static_cast<float>(x));
        };
        biasDial->textFromValueFunction = [this](double x) {
            return valve() ? dawn::display(B::controls[B::bias],static_cast<float>(x)) : String();
        };
        auto& focus = dynamic_cast<Slider&>(*findChildWithID("focus"));
        focus.textFromValueFunction = [](double x) {
            if (std::abs(x)<.05) return String("Even");
            return String(std::abs(x),1)+(x < 0 ? " dB low" : " dB high");
        };
        focus.valueFromTextFunction = [](const String& s) {
            const auto v = s.getDoubleValue();
            return s.containsIgnoreCase("low") ? -std::abs(v) : v;
        };
        focus.updateText();
        tubeOnly.setBounds(biasDial->getX(),biasDial->getBottom()-20,biasDial->getWidth(),20);
        note.setBounds(outputDial->getX(),outputDial->getBottom()-20,outputDial->getWidth(),20);
        const auto& studySpec = B::controls[B::learn];
        learn = &button(studySpec.id,studySpec.name,{28,409,66,35},Style::key,studySpec.tip,[this] {
            const bool on = !learning();
            if (!on && matching()) keepLevel();
            unit.set(B::learn,on ? 1.f : 0.f,true);
            unit.set(B::match,on ? 1.f : 0.f,true);
            refresh();
        });
        monitor.setBounds(109,409,200,35);
        source.setBounds(324,409,173,35);
        const auto& matchSpec = B::controls[B::match];
        match = &button(matchSpec.id,matchSpec.name,{512,409,69,35},Style::key,matchSpec.tip,[this] {
            const bool on = !matching();
            if (!on) keepLevel();
            unit.set(B::match,on ? 1.f : 0.f,true);
            refresh();
        });
        ears.onMove = [this] {
            fx.drawerOpen.store(ears.isOpen());
            fx.lesson.store(ears.page());
            arrange();
        };
        ears.onSetUp = [this](int which) {
            if (!fx.kept) fx.kept = fx.settings();
            apply(starts[static_cast<size_t>(which)]);
            status(which == 2 ? "Test tone is playing. Press Input to return to the track." :
                                "Set for this lesson. My settings back restores your sound.",180);
        };
        scope.putBack.onClick = [this] {
            if (!fx.kept) return;
            const auto saved = *std::exchange(fx.kept,std::nullopt);
            apply(saved);
            status("Your settings are back.");
        };
        for (auto* c : std::initializer_list<juce::Component*> {&scope,&family,&monitor,&source,&character,&ears}) addAndMakeVisible(c);
        addChildComponent(note);
        addChildComponent(tubeOnly);
        refresh();
    }
    int framesPerSecond() const override { return 60; }
    void animate() override { scope.animate(); }
    Rect covered() const override { return scope.solid(); }
    void refresh() override {
        if (fx.stale.exchange(false)) fx.kept.reset();
        if (!arranged || fx.drawerOpen.load() != ears.isOpen() || fx.lesson.load() != ears.page() || learning() != ears.isVisible()) {
            ears.show(fx.drawerOpen.load(),fx.lesson.load());
            arrange();
        }
        scope.putBack.setVisible(learning() && fx.kept.has_value());
        const auto p = fx.settings();
        scope.refresh(p);
        learn->setToggleState(learning(),juce::dontSendNotification);
        match->setToggleState(matching(),juce::dontSendNotification);
        const auto enable = [](Slider& dial, bool on) {
            if (dial.isEnabled() == on) return;
            dial.setEnabled(on);
            dial.setAlpha(on ? 1.f : .44f);
            dial.updateText();
        };
        note.setVisible(matching());
        tubeOnly.setVisible(!valve());
        enable(*outputDial,!matching());
        enable(*biasDial,valve());
        const auto& view = fx.engine.view;
        const std::array<float,4> levels {std::round(view.matched.load()*10),std::round(view.loudnessIn.load()*10),
                                          std::round(view.loudnessOut.load()*10),p[B::match]};
        if (shown != levels) { shown = levels; repaint(strip); }
        const std::array<float,2> detail {p[B::type],p[B::bias]};
        if (previous != detail) { previous = detail; character.repaint(); }
    }

    void draw(Graphics& g) override {
        if (!g.clipRegionIntersects(strip)) return;
        const auto quiet = ember.light.withAlpha(.87f);
        small(g,{111,391,164,15},"Listen",quiet,left,9.7f);
        small(g,{326,391,164,15},"Source",quiet,left,9.7f);
        const auto figure = [](float t) { return t <= -690.f ? words("–") :
            (t < 0 ? words("−") : String())+String(std::abs(t*.1f),1); };
        const bool open = learning() && ears.isOpen();
        if (open) text(g,{514,389,162,20},"in "+figure(shown[1])+"  out "+figure(shown[2])+" LUFS",italic(12.1f),ember.light,left);
        else small(g,{514,391,152,15},"Level",quiet,left,9.7f);
        if (matching()) text(g,{590,409,84,35},signedDb(shown[0]*.1f),type(14,0,true),fire,left);
        else text(g,{590,409,84,35},"by hand",italic(14),ember.light,left);
        if (open) return;
        small(g,{684,391,224,15},"Loudness",quiet,left,9.7f);
        for (size_t i = 0; i < 2; ++i) {
            const Box row {684,409.f+17.f*static_cast<float>(i),246,18};
            const auto colour = i ? fire : ash;
            small(g,row,i ? "Out" : "In",colour,left,9.6f);
            drawMeter(g,row.withTrimmedLeft(34).withTrimmedRight(73).reduced(0,5),shown[i+1]*.1f,lines,colour);
            text(g,row,figure(shown[i+1])+" LUFS",type(11.6f,0,true),colour,right);
        }
    }

private:
    bool learning() const { return unit.value(B::learn) > .5f; }
    bool matching() const { return unit.value(B::match) > .5f; }
    bool valve() const { return unit.value(B::type) < .5f; }
    void keepLevel() {
        if (fx.engine.view.loudnessIn.load() <= -69.f) return;
        const float found = std::clamp(fx.engine.view.matched.load(),-24.f,24.f);
        unit.set(B::output,found,true);
        status("Output now holds the level Match found, "+signedDb(found)+".",180);
    }
    void arrange() {
        arranged = true;
        const int drawer = ears.isOpen() ? glass::Drawer::openWidth : glass::Drawer::closedWidth;
        ears.setBounds(974-drawer,91,drawer,360);
        ears.setVisible(learning());
        scope.setBounds(28,91,learning() ? (ears.isOpen() ? 646 : 902) : 944,294);
        repaint(stage);
    }
    void apply(const Settings& p) {
        for (size_t i = 0; i < B::count; ++i) unit.set(i,p[i],true);
        refresh();
    }

    static inline const Rect strip {18,387,964,71};
    Plugin& fx;
    Scope scope;
    glass::Switch family, monitor, source;
    glass::Drawer ears;
    Print note, tubeOnly, character;
    Slider *outputDial = nullptr, *biasDial = nullptr;
    Button *learn = nullptr, *match = nullptr;
    std::array<float,4> shown {};
    std::array<float,2> previous {-1,-1};
    bool arranged = false;
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this,std::make_unique<BurnFace>(*this));
}
} // namespace burnglass

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new burnglass::Plugin(); }
#endif
