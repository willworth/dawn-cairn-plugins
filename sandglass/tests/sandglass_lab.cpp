// The actual editor, with sound but no audio device or host window.
#include "GlassLab.h"
#include "Plugin.h"
#include "Voice.h"

using namespace lab;

namespace {
using S = sandglass::Sandglass;
using Plugin = sandglass::Plugin;
using Point = juce::Point<float>;
bool muted = false;
float singer(float t) {
    static const auto phrase = voice::sing();
    return muted ? 0.f : phrase[size_t(std::lround(t*sr))%phrase.size()].l;
}
using Session = Player<Plugin,singer,8>;

void controls() {
    Session s;
    auto& p = s.plugin;
    Window w(p);
    test(w.editor.getWidth()==1000 && w.editor.getHeight()==640 && w.face.framesPerSecond()==60,"Default canvas and 60 fps");
    const auto* limits = w.editor.getConstrainer();
    test(limits && limits->getMinimumWidth()==750 && limits->getMinimumHeight()==480 &&
         limits->getMaximumWidth()==1750 && limits->getMaximumHeight()==1120,"Editor size limits");
    for (int width : {750,1750,1000}) {
        w.editor.setSize(width,int(.64*width));
        const auto image = render(w.editor);
        const auto bounds = w.face.getBoundsInParent();
        test(image.getWidth()==width && image.getHeight()==int(width*.64) && bounds==w.editor.getLocalBounds()
            && inside(w.face) && apart(w.face),"Scaled face fits without overlap at "+std::to_string(width));
    }
    for (size_t i = 0; i<S::count; ++i) {
        const auto& spec = p.specs[i];
        const std::string tag = spec.name;
        auto* c = Window::find(w.face,spec.id);
        test(c && c->isVisible() && c->getTitle()==spec.name,tag+" present and named");
        if (!c) continue;
        if (spec.unit == Unit::choice) {
            auto& keys = dynamic_cast<dawn::ui::glass::Switch&>(*c);
            const auto names = juce::StringArray::fromTokens(spec.labels,"|","");
            for (int j = 0; j<names.size(); ++j) {
                p.set(i,j==0 ? 1.f : 0.f,false);
                Watch watch(p.parameter(i));
                w.press(names[j]);
                const bool click = watch.whole(1) && watch.changes==1 && juce::roundToInt(p.value(i))==j;
                p.set(i,j==0 ? 1.f : 0.f,false);
                p.set(i,float(j),false);
                const auto& b = dynamic_cast<juce::Button&>(w.part(names[j]));
                test(click && keys.selected()==j && b.getToggleState() && !b.getWantsKeyboardFocus()
                    && b.getTitle()==String(tag)+": "+names[j],names[j].toStdString()+" sets one gesture and follows the host");
            }
        } else if (spec.unit != Unit::toggle) {
            auto& dial = dynamic_cast<juce::Slider&>(*c);
            bool bound = true;
            for (float portion : {.35f,.7f}) {
                const auto v = lerp(spec.low,spec.high,portion);
                p.set(i,v,false);
                bound &= std::abs(dial.getValue()-v)<.06;
            }
            dial.setValue(spec.high,juce::sendNotificationSync);
            test(bound && std::abs(p.value(i)-spec.high)<.01,tag+" bound both ways");
        }
    }
    Watch study(p.parameter(S::learn));
    w.press("learn");
    test(study.whole(1) && p.value(S::learn)<.5f && !w.drawer().isVisible() && inside(w.face) && apart(w.face),
         "Learn off puts the drawer away");
    p.set(S::learn,1,false);
    w.editor.advance();
    test(w.drawer().isVisible() && dynamic_cast<juce::Button&>(w.part("learn")).getToggleState(),
         "The Learn key and drawer follow the host");
    p.set(S::learn,0,false);
    p.set(S::listen,S::detector,false);
    p.setCurrentProgram(3);
    test(p.value(S::learn)<.5f && juce::roundToInt(p.value(S::listen))==S::detector,"Factory presets leave Listen and Learn alone");
}

float threshold(juce::Component& strip) {
    float sum = 0, n = 0;
    for (int y = 0; y<strip.getHeight(); ++y) {
        strip.mouseMove(mouse(strip,180,float(y)));
        if (strip.getMouseCursor()==juce::MouseCursor(juce::MouseCursor::UpDownResizeCursor)) {
            sum += float(y);
            ++n;
        }
    }
    return n ? sum/n : -1;
}

void click(juce::Component& c, Point pos) {
    c.mouseDown(mouse(c,pos.x,pos.y));
    c.mouseUp(mouse(c,pos.x,pos.y));
}

Point dot(Window& w) {
    auto& band = w.part("band");
    const auto image = render(w.editor);
    // Find the dense disc of gold rather than the lettering of the same colour.
    // Its position is read back from pixels, independent of the panel's log scale.
    Point centre;
    int best = 0;
    for (int x = 35; x < band.getWidth()-5; ++x) {
        int n = 0;
        Point sum;
        for (int y = 98; y < 114; ++y)
            for (int i = x-6; i<=x+6; ++i) {
                const auto c = image.getPixelAt(i+band.getX(),y+band.getY());
                if (c.getRed()>228 && c.getGreen()>178 && c.getGreen()<214 && c.getBlue()<152) {
                    sum += Point(float(i)+.5f,float(y)+.5f);
                    ++n;
                }
            }
        if (n>best) { best = n; centre = sum/float(n); }
    }
    return best>65 ? centre : Point(-1,-1);
}

void gestures() {
    Session s;
    auto& p = s.plugin;
    Window w(p);
    auto& strip = w.part("strip");
    auto& band = w.part("band");
    const auto drag = [&](juce::Component& c, size_t index, Point from, Point by) {
        const auto before = p.settings();
        Watch watch(p.parameter(index));
        c.mouseDown(mouse(c,from.x,from.y));
        for (int i = 1; i<=4; ++i) c.mouseDrag(pull(c,from,from+by*(float(i)/4)));
        const bool held = watch.begun==1 && watch.ended==0;
        c.mouseUp(pull(c,from,from+by));
        w.editor.advance();
        bool alone = true;
        for (size_t i = 0; i<S::count; ++i) if (i!=index) alone &= p.value(i)==before[i];
        test(held && alone && watch.whole(1) && watch.changes==4,std::string(p.specs[index].name)+" drag is one gesture on one control");
    };
    const auto y = threshold(strip);
    drag(strip,S::threshold,{180,y},{0,24});
    test(y>0 && p.value(S::threshold)<-15 && std::abs(threshold(strip)-y-24)<1.1f,"White line stays under the hand, down lowers Threshold");
    const auto centre = dot(w);
    drag(band,S::frequency,centre,{32,0});
    test(centre.x>0 && p.value(S::frequency)>7000 && std::abs(dot(w).x-centre.x-32)<1.5f,"Gold dot goes right for a higher Frequency");
    {
        const auto before = p.value(S::width);
        Watch width(p.parameter(S::width)), frequency(p.parameter(S::frequency));
        band.mouseWheelMove(mouse(band,centre.x,centre.y),{0,.2f,false,false,false});
        test(width.whole(1) && frequency.whole(0) && p.value(S::width)>before,"Wheel up widens the band in one gesture");
    }
    {
        Watch watch(p.parameter(S::frequency));
        click(band,dot(w));
        test(watch.changes==0 && watch.whole(0),"A plain click on the dot writes nothing");
    }
    p.setCurrentProgram(0);
    p.set(S::frequency,4200,false);
    test(!w.part("find").isVisible(),"Find waits for evidence");
    s.play(2.15f);
    settle(w.editor);
    const auto& v = p.engine.view;
    test(v.caught>=3 && v.deepest<-.5f && v.typical<0 && s.sane && s.heard>.05f,"Live esses update the count, deepest and typical cuts");
    const auto hz = v.foundHz.load();
    test(w.part("find").isVisible() && hz>4600 && std::abs(p.value(S::frequency)-4200)<.1,
         "Find offers a move without touching Frequency");
    const auto frame = render(w.editor);
    int green = 0;
    for (int i = band.getX(); i<band.getRight(); ++i)
        for (int j = band.getY()+115; j<band.getBottom()-38; ++j) {
            const auto pixel = frame.getPixelAt(i,j);
            if (pixel.getGreen()-pixel.getRed()>31 && pixel.getGreen()>168 && pixel.getGreen()>pixel.getBlue()) ++green;
        }
    test(green>10,"Find draws its green marker inside the spectrum");
    {
        Watch use(p.parameter(S::frequency)), width(p.parameter(S::width));
        w.press("find");
        test(use.whole(1) && width.whole(0) && std::abs(p.value(S::frequency)-hz)<51,"Use centres the band in one gesture");
    }
    w.press("reset");
    s.play(.02f);
    w.editor.advance();
    test(v.caught==0 && v.deepest==0 && v.typical==0 && !w.part("find").isVisible(),"Reset clears the tally and the suggestion");
}

void pictures() {
    Session s;
    Window w(s.plugin);
    auto& strip = w.part("strip");
    const auto a = strip.getBounds().withTrimmedTop(23);
    const auto b = w.part("band").getBounds().withTrimmedTop(23);
    settle(w.editor);
    const auto empty = render(w.editor);
    settle(w.editor);
    const auto still = render(w.editor);
    test(same(still,empty,a) && same(still,empty,b),"Both pictures hold still with no audio");
    s.play(4.1f);
    for (int j=0; j<12; ++j) w.editor.advance();
    const auto first = render(w.editor);
    s.play(.29f);
    for (int j=0; j<9; ++j) w.editor.advance();
    const auto second = render(w.editor);
    test(!same(first,second,a) && !same(first,second,b),"The strip and spectrum follow the sound");
    click(strip,{185,210});
    const auto frozen = render(w.editor);
    s.play(21.3f);
    settle(w.editor);
    test(same(frozen,render(w.editor),a),"Click freezes the strip beyond the end of the engine ring");
    strip.mouseMove(mouse(strip,170,210));
    test(!same(frozen,render(w.editor),a),"A frozen syllable can be inspected with the pointer");
    click(strip,{185,210});
    settle(w.editor);
    test(!same(frozen,render(w.editor),a),"A second click releases the strip");
    std::vector<juce::Image> images;
    bool different = true;
    for (const auto* key : {"Output","Dry","Delta","Detector"}) {
        w.press(key);
        const auto image = render(w.editor);
        for (const auto& earlier : images) different &= !same(earlier,image,a) && !same(earlier,image,b);
        images.push_back(image);
    }
    test(different,"Output, Dry, Delta and Detector each light both pictures differently");
    w.press("Output");
    const auto split = render(w.editor);
    w.press("Wide");
    test(!same(split,render(w.editor),b.withHeight(66)),"Wide drops the whole line in place of a dip");
    muted = true;
    s.play(10);
    for (int i=0; i<10; ++i) settle(w.editor);
    const auto quiet = render(w.editor);
    s.play(.5f);
    settle(w.editor);
    const auto later = render(w.editor);
    test(same(quiet,later,a) && same(quiet,later,b),"Both pictures settle while the host continues sending silence");
    muted = false;
}

bool equivalent(const S::Settings& a, const S::Settings& b) {
    for (size_t i = 0; i<S::count; ++i)
        if (std::abs(a[i]-b[i])>.002f) return false;
    return true;
}

void learning() {
    Session s;
    auto& p = s.plugin;
    Window w(p);
    auto& book = w.drawer();
    w.press("spine");
    test(book.isOpen() && book.page()==-1 && inside(w.face) && apart(w.face),"The open notebook leaves both pictures in view");
    for (int i = 0; i<Plugin::lessonCount; ++i) {
        w.press(i==0 ? "lesson1" : "forward");
        const auto page = "Lesson "+std::to_string(i+1);
        for (size_t j=0; j<S::learn; ++j) p.set(j,p.specs[j].high,false);
        const auto mine = p.settings();
        Watch watch(p.parameter(S::frequency));
        w.press("setUp");
        const auto now = p.settings();
        const int listen = juce::roundToInt(now[S::listen]);
        bool promises = now[S::learn]>.5f && now[S::mode]<.5f && watch.whole(1);
        switch (i) {
            case 0: promises &= listen==S::detector && now[S::frequency]>6000; break;
            case 1: promises &= listen==S::detector && now[S::frequency]<3000 && now[S::width]<.3f; break;
            case 2: promises &= listen==S::delta && now[S::threshold]>-4; break;
            case 3: promises &= listen==S::output && now[S::range]==4 && now[S::threshold]<=-18 && now[S::width]>.9; break;
            case 4: promises &= listen==S::output && now[S::range]==8; break;
            case 5: promises &= listen==S::output && juce::roundToInt(now[S::speed])==S::slow && now[S::frequency]>7000; break;
            case 6: promises &= listen==S::output && now[S::range]==6; break;
            case 7: promises &= listen==S::detector && std::abs(now[S::frequency]-3500)<1 && now[S::width]<.3; break;
            case 8: promises &= equivalent(now,S::presets[0].values); break;
        }
        s.at = 0;
        s.play(1.47f);
        w.editor.advance();
        test(book.page()==i && book.fits() && inside(w.face) && apart(w.face) && w.part("putBack").isVisible(),page+" fits with the way back in view");
        test(promises && s.sane && p.engine.view.caught>0,page+" sets the promised starting point with gestures");
        w.press("putBack");
        test(equivalent(p.settings(),mine) && !w.part("putBack").isVisible(),page+" can be undone");
    }
    w.press("contents");
    p.setCurrentProgram(5);
    p.set(S::frequency,5100,false);
    p.set(S::listen,S::dry,false);
    const auto mine = p.settings();
    w.press("lesson3");
    w.press("setUp");
    w.press("forward");
    w.press("setUp");
    w.press("back");
    w.press("putBack");
    test(equivalent(mine,p.settings()) && book.page()==2,"My settings back undoes several lessons together");
    w.press("setUp");
    juce::MemoryBlock state;
    p.getStateInformation(state);
    Plugin copy;
    copy.setStateInformation(state.getData(),int(state.getSize()));
    Window again(copy);
    test(again.drawer().page()==2 && again.drawer().isOpen() && copy.value(S::listen)==0 && !again.part("putBack").isVisible(),
         "The session keeps the bookmark and opens on Output");
    p.setStateInformation(state.getData(),int(state.getSize()));
    w.editor.advance();
    test(!p.kept && !w.part("putBack").isVisible(),"Restoring a session invalidates old lesson settings");
    auto old = p.snapshot();
    old->removeChildElement(old->getChildByName("GuidedEars"),true);
    test(copy.restore(*old,false),"Older state without a bookmark still loads");
    w.press("contents");
    w.press("spine");
    test(!book.isOpen() && inside(w.face) && apart(w.face),"Back to the list and close");
}

void album() {
    if (out==File{}) return;
    Session s;
    Window w(s.plugin);
    takePhoto(w.editor,"Sandglass-silent");
    const auto photo = [&](const String& name, int width=1000, float pixels=1) {
        // Rewind the same phrase. Run audio between frames so both the
        // spectra and the time strip are caught during the last S.
        s.plugin.reset();
        s.at = 0;
        s.play(6.36f);
        takePhoto(w.editor,"Sandglass"+name,width,pixels,[&] {
            for (int i=0; i<30; ++i) { s.play(1.f/60.f); w.editor.advance(); }
        });
    };
    photo("");
    photo("-small",750);
    photo("-large",1400);
    photo("-retina",1000,2);
    photo("-split");
    w.press("Wide");
    photo("-wide");
    w.press("Split");
    for (const auto* listen : {"Delta","Dry","Detector"}) {
        w.press(listen);
        photo("-"+String(listen).toLowerCase());
    }
    w.press("Output");
    auto& strip = w.part("strip");
    click(strip,{250,208});
    strip.mouseMove(mouse(strip,206,127));
    photo("-frozen");
    click(strip,{250,208});
    w.press("learn");
    photo("-plain");
    w.press("learn");
    w.press("spine");
    photo("-lessons");
    photo("-lessons-small",750);
    for (int j=1; j<=Plugin::lessonCount; ++j) {
        w.press(j==1 ? "lesson1" : "forward");
        w.press("setUp");
        photo("-lesson-"+String(j).paddedLeft('0',2));
        if (j==3) photo("-lesson-small",750);
    }
}
} // namespace

int main(int argc, char** argv) {
    return run(argc,argv,[] {
        Plugin plugin;
        generic(plugin);
        controls();
        gestures();
        pictures();
        learning();
        album();
    });
}
