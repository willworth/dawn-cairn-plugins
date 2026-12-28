// The real plugin, its real controls and a short loop. No audio device.
#include "GlassLab.h"
#include "Plugin.h"

using namespace lab;
namespace {
using B = burnglass::Burnglass;
using Plugin = burnglass::Plugin;
using Switch = dawn::ui::glass::Switch;
using Point = juce::Point<float>;
using Rect = juce::Rectangle<int>;

float song(float t) {
    // The same band on every pass, including the air above the strings.
    static const auto phrase = [] {
        std::vector<float> x(4*sr);
        Random random;
        for (size_t j = 0; j < x.size(); ++j) {
            const float s = float(j)/sr;
            const auto time = std::fmod(s,.5f);
            const float attack = smooth(190.f*time)*std::exp(-4*time);
            const float pick = .23f*pluck(time,196,3)+.2f*pluck(time-.005f,392,3);
            float y = .4f*loop(s)+pick+.44f*attack*std::sin(tau*98*s);
            const auto env = smooth(3*s)*smooth(4*(4-s));
            for (int h = 1; h <= 23; ++h)
                y += .055f*env*std::sin(tau*220*float(h)*s+.04f*float(h)*std::sin(tau*4*s))/std::sqrt(float(h));
            y += (.009f+.044f*attack)*random.bipolar();
            x[j] = std::clamp(y,-.94f,.94f);
        }
        return x;
    }();
    return phrase[size_t(std::lround(t*sr))%phrase.size()];
}
using Desk = Player<Plugin,song,4>;

bool near(float a, float b) { return std::abs(a-b)<.006f; }

bool equal(const B::Settings& a, const B::Settings& b) {
    return std::equal(a.begin(),a.end(),b.begin(),near);
}

void controls() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    test(w.editor.getWidth()==1000 && w.editor.getHeight()==640,"Default canvas 1000 by 640");
    for (int width : {750,1000,1750}) {
        w.editor.setSize(width,juce::roundToInt(width*.64));
        w.editor.advance();
        const auto image = render(w.editor);
        test(image.getWidth()==width && image.getHeight()==juce::roundToInt(width*.64) &&
             inside(w.face) && apart(w.face),"No control leaves the face or overlaps at "+std::to_string(width)+" wide");
    }
    w.editor.setSize(1000,640);
    test(p.getLatencySamples()==0 && !p.acceptsMidi(),"Audio insert, zero reported latency");
    bool present = true;
    for (const auto& spec : B::controls) present &= Window::find(w.face,spec.id)!=nullptr;
    test(present,"Every parameter has its own control");
    if (!present) return;
    for (size_t i : {B::type,B::listen,B::source}) {
        auto& control = dynamic_cast<Switch&>(w.part(p.specs[i].id));
        const auto labels = juce::StringArray::fromTokens(p.specs[i].labels,"|","");
        bool hand = true, host = true;
        for (int j = 0; j < labels.size(); ++j) {
            const float other = j ? 0.f : 1.f;
            p.set(i,other,false);
            Watch watch(p.parameter(i));
            dynamic_cast<juce::Button&>(*Window::find(control,labels[j])).onClick();
            w.editor.advance();
            hand &= watch.whole(1) && control.selected()==j && near(p.value(i),float(j));
            p.set(i,other,false);
            host &= control.selected()==int(other) && watch.whole(1);
        }
        test(hand && host && apart(control),std::string(p.specs[i].name)+" keys set one gesture each and follow the host");
    }
    for (size_t i : {B::learn,B::match}) {
        auto& key = dynamic_cast<juce::Button&>(w.part(p.specs[i].id));
        p.set(i,1,false);
        Watch watch(p.parameter(i));
        w.press(p.specs[i].id);
        const bool off = !key.getToggleState() && p.value(i)<.5f;
        p.set(i,1,false);
        w.editor.advance();
        test(off && key.getToggleState() && watch.whole(1),std::string(p.specs[i].name)+" is one gesture and follows the host");
    }
    p.set(B::match,0,false);
    p.setCurrentProgram(0);
    w.editor.advance();
    for (size_t i : {B::drive,B::focus,B::bias,B::mix,B::output}) {
        const auto& spec = p.specs[i];
        auto& knob = dynamic_cast<juce::Slider&>(w.part(spec.id));
        bool bound = knob.isEnabled();
        for (float portion : {.3f,.8f}) {
            const auto v = spec.low+portion*(spec.high-spec.low);
            p.set(i,v,false);
            const auto reading = knob.getTextFromValue(knob.getValue());
            bound &= near(float(knob.getValue()),v) && near(float(knob.getValueFromText(reading)),v);
        }
        knob.setValue(knob.getMaximum(),juce::sendNotificationSync);
        test(bound && near(p.value(i),spec.high),std::string(spec.name)+" dial, editable readout and host agree");
    }
    w.press("Tape");
    test(!w.part("bias").isEnabled(),"Tape puts Bias out of reach");
    w.press("Tube");
    test(w.part("bias").isEnabled(),"Tube brings Bias back");
    w.press("Delta");
    w.press("Test tone");
    const auto previous = p.settings();
    bool honours = true;
    for (int which = 0; which < p.getNumPrograms(); ++which) {
        p.setCurrentProgram(which);
        w.editor.advance();
        for (size_t i = 0; i < B::count; ++i)
            honours &= near(p.value(i),i < B::listen ? B::presets[size_t(which)].values[i] : previous[i]);
        honours &= inside(w.face) && apart(w.face);
    }
    test(honours,"Every factory sound leaves the session switches alone");
}

void drag(juce::Component& scope, bool fine) {
    const Point a {95,150};
    scope.mouseDown(mouse(scope,a.x,a.y));
    for (int i = 1; i <= 5; ++i) scope.mouseDrag(pull(scope,a,a.translated(0,-8.f*float(i)),fine));
    scope.mouseUp(pull(scope,a,a.translated(0,-40),fine));
}

void gestures() {
    Plugin p;
    Watch watch(p.parameter(B::drive));
    {
        Window w(p);
        auto& scope = w.part("scope");
        const auto original = p.settings();
        scope.mouseDown(mouse(scope,75,125));
        scope.mouseUp(mouse(scope,75,125));
        scope.mouseDown(mouse(scope,410,125));
        scope.mouseDrag(pull(scope,{410,125},{410,25}));
        scope.mouseUp(mouse(scope,410,25));
        test(watch.whole(0) && watch.changes==0,"A click or a drag on the spectrum writes nothing");
        drag(scope,false);
        const float amount = p.value(B::drive)-original[B::drive];
        auto moved = p.settings();
        moved[B::drive] = original[B::drive];
        test(watch.whole(1) && watch.changes>=3 && amount>5 && equal(moved,original),
             "One drag on the bend changes Drive alone, in one complete gesture");
        const auto at = p.value(B::drive);
        drag(scope,true);
        const auto fine = p.value(B::drive)-at;
        test(watch.whole(2) && fine>0 && fine<amount*.3f,"Shift-drag moves more slowly");
        scope.mouseDoubleClick(mouse(scope,85,135));
        test(watch.whole(3) && p.value(B::drive)==0,"Double-click is a clean wire");
        w.press("spine");
        scope.mouseDown(mouse(scope,60,155));
        scope.mouseDrag(pull(scope,{60,155},{60,105}));
        test(watch.begun==4 && watch.ended==3 && p.value(B::drive)>1,"Bend still takes a drag with the notebook open");
    }
    test(watch.whole(4),"Closing the editor mid-drag ends the gesture");
}

void pictures() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    auto& scope = w.part("scope");
    const auto area = scope.getBounds().withTrimmedTop(23);
    settle(w.editor);
    const auto empty = render(w.editor);
    settle(w.editor);
    test(same(empty,render(w.editor),area),"Still in silence");
    s.play(2.07f);
    for (int j = 0; j < 9; ++j) w.editor.advance();
    const auto a = render(w.editor);
    s.play(.28f);
    for (int j = 0; j < 5; ++j) w.editor.advance();
    const auto b = render(w.editor);
    for (auto part : {Rect(44,150,194,163),Rect(280,150,360,158),Rect(708,150,194,160)})
        test(!same(empty,a,part) && !same(a,b,part),"Live trace moves at x = "+std::to_string(part.getX()));
    auto patch = a.createCopy();
    juce::Graphics g(patch);
    g.reduceClipRegion(w.face.covered());
    w.editor.paintEntireComponent(g,false);
    test(same(patch,b,w.face.covered(),1),"Partial and whole repaints agree");
    for (int i = 0; i < 10; ++i) settle(w.editor);
    test(same(empty,render(w.editor),area,1),"All three traces settle when the host stops");
    std::vector<juce::Image> states;
    for (auto command : {"Output","Dry","Delta","Test tone"}) {
        w.press(command);
        s.play(.7f);
        for (int j = 0; j < 8; ++j) w.editor.advance();
        states.push_back(render(w.editor));
    }
    bool distinct = true;
    for (size_t i = 1; i < states.size(); ++i)
        for (size_t j = 0; j < i; ++j) distinct &= !same(states[i],states[j],area.withTrimmedBottom(38));
    test(distinct && s.sane && s.heard>.05f,"Output, Dry, Delta and Test tone draw distinct live pictures");
    w.press("Input");
    w.press("Output");
    settle(w.editor);
    const auto prior = render(w.editor);
    p.set(B::bias,0,false);
    w.editor.advance();
    test(!same(prior,render(w.editor),{42,150,195,165}),"Host Bias moves the visible bend");
}

void levels() {
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    p.set(B::output,5,false);
    w.editor.advance();
    auto& trim = dynamic_cast<juce::Slider&>(w.part("output"));
    test(!trim.isEnabled() && trim.getTextFromValue(5).isEmpty(),"Match takes over Output and hides its manual reading");
    w.press("match");
    test(near(p.value(B::output),5) && trim.isEnabled(),"Before sound, Match off keeps the manual trim");
    w.press("match");
    p.set(B::type,B::clip,false);
    p.set(B::drive,21,false);
    s.play(9);
    w.editor.advance();
    p.set(B::match,0,false);
    w.editor.advance();
    test(near(p.value(B::output),5) && trim.isEnabled(),"Host Match off never writes into Output");
    p.set(B::match,1,false);
    w.editor.advance();
    const auto found = p.engine.view.matched.load();
    {
        Watch watch(p.parameter(B::output));
        w.press("match");
        test(watch.whole(1) && found>.5f && std::abs(p.value(B::output)-found)<.06f && trim.isEnabled(),
             "Hand Match off keeps the measured gain in one Output gesture");
    }
    p.set(B::match,1,false);
    p.set(B::output,0,false);
    w.editor.advance();
    w.press("learn");
    test(p.value(B::match)<.5f && std::abs(p.value(B::output)-found)<.06f && !w.drawer().isVisible()
         && inside(w.face) && apart(w.face),"Learn off by hand keeps level, puts Match away and hides the drawer");
    w.press("learn");
    test(p.value(B::match)>.5f && w.drawer().isVisible(),"Learn on restores Match and Guided Ears");
    p.set(B::learn,0,false);
    w.editor.advance();
    test(p.value(B::match)>.5f && !w.drawer().isVisible(),"Host Learn leaves Match alone");
}

void lessons() {
    Plugin p;
    Window w(p);
    auto& drawer = w.drawer();
    w.press("spine");
    test(drawer.isOpen() && drawer.page()==-1 && w.part("scope").getWidth()>=640 && inside(w.face) &&
         apart(w.face) && apart(drawer),"Notebook opens to contents with room for the three pictures");
    // Read each promise back through the host, independently of the page's setup table.
    constexpr std::array<B::Settings,10> expected {{
        {B::tube,18,0,.8f,1,0,0,1,0,1}, {B::tube,20,0,.3f,1,0,0,0,0,1},
        {B::tube,21,0,1,1,0,0,1,1,1}, {B::clip,16,0,.8f,1,0,0,1,0,1},
        {B::transformer,21,-2,.8f,.9f,0,0,1,0,1}, {B::tube,15,2,.88f,.55f,0,0,1,0,1},
        {B::clip,16,0,.8f,.62f,0,0,1,0,1}, {B::clip,24,3,.8f,1,0,0,1,0,1},
        {B::tape,18,0,.8f,1,0,0,1,0,1}, {B::clip,18,0,.8f,1,0,0,1,0,1}
    }};
    static_assert(expected.size()==Plugin::lessonCount);
    for (size_t j = 0; j < expected.size(); ++j) {
        w.press(j==0 ? "lesson1" : "forward");
        const auto tag = "Lesson "+std::to_string(j+1);
        for (size_t i = 0; i < B::learn; ++i) p.set(i,p.specs[i].high,false);
        p.set(B::match,0,false);
        const auto mine = p.settings();
        const auto open = drawer.page()==int(j) && drawer.fits() && inside(w.face) && apart(w.face) && apart(drawer);
        Watch watch(p.parameter(B::drive));
        w.press("setUp");
        test(open && drawer.fits() && apart(w.face) && inside(w.face),tag+" fits above its footer");
        test(watch.whole(1) && equal(p.settings(),expected[j]) && w.part("putBack").isVisible(),
             tag+" starts with exactly the promised controls and listening mode");
        w.press("putBack");
        test(equal(mine,p.settings()) && !p.kept && !w.part("putBack").isVisible() && watch.whole(2),tag+" restores the previous sound");
    }
    w.press("contents");
    p.set(B::source,B::input,false);
    p.set(B::drive,4.7f,false);
    const auto mine = p.settings();
    w.press("lesson2");
    w.press("setUp");
    w.press("forward");
    w.press("setUp");
    juce::MemoryBlock state;
    p.getStateInformation(state);
    test(drawer.page()==2 && p.value(B::source)>.5f,"Even and odd starts its tone");
    w.press("putBack");
    test(equal(mine,p.settings()),"Two lessons in a row still return to the original sound");
    w.press("setUp");
    w.press("spine");
    w.press("Input");
    p.setStateInformation(state.getData(),int(state.getSize()));
    w.editor.advance();
    test(drawer.isOpen() && drawer.page()==2 && near(p.value(B::drive),21) && !p.kept && p.value(B::source)==0,
         "Session restores the page, clears stale settings and silences the tone");
    Plugin copy;
    copy.setStateInformation(state.getData(),int(state.getSize()));
    Window again(copy);
    test(again.drawer().page()==2 && again.drawer().isOpen() && copy.value(B::source)==0,"Fresh editor opens on the saved page with Input");
    auto bad = copy.snapshot();
    bad->getChildByName("Controls")->setAttribute("source",1);
    test(!copy.restore(*bad,false) && copy.value(B::source)==0,"Even a hand-edited preset cannot start the tone");
    w.press("back");
    w.press("spine");
    test(!drawer.isOpen() && drawer.page()==1 && inside(w.face) && apart(w.face),"Back and spine keep the bookmark");
}

void album() {
    if (out==File{}) return;
    Desk s;
    auto& p = s.plugin;
    Window w(p);
    const auto photo = [&](const String& name, int width = 1000, float pixels = 1.f) {
        s.at = 0;
        p.reset();
        s.play(5.5f);
        takePhoto(w.editor,"Burnglass"+name,width,pixels,[&] {
            for (int i = 0; i < 40; ++i) { s.play(1.f/60); w.editor.advance(); }
        });
    };
    takePhoto(w.editor,"Burnglass-silent");
    photo("");
    photo("-small",750);
    photo("-large",1400);
    photo("-retina",1000,2);
    p.set(B::drive,20,false);
    for (auto name : B::names) {
        w.press(name);
        photo("-type-"+String(name).toLowerCase());
    }
    w.press("Delta");
    photo("-delta");
    w.press("Dry");
    photo("-dry");
    w.press("Output");
    w.press("Test tone");
    photo("-tone");
    photo("-tone-small",750);
    w.press("Input");
    w.press("learn");
    photo("-plain");
    w.press("learn");
    p.setCurrentProgram(0);
    w.press("spine");
    photo("-lessons");
    photo("-lessons-small",750);
    for (int j = 1; j <= Plugin::lessonCount; ++j) {
        w.press(j == 1 ? "lesson1" : "forward");
        w.press("setUp");
        photo("-lesson-"+String(j).paddedLeft('0',2));
        if (j==3) photo("-lesson-small",750);
    }
    test(s.sane && s.heard>.01f,"Sound stays finite throughout the album");
}
} // namespace

int main(int argc, char** argv) {
    return run(argc,argv,[] {
        Plugin p;
        generic(p);
        controls();
        gestures();
        levels();
        pictures();
        lessons();
        album();
    });
}
