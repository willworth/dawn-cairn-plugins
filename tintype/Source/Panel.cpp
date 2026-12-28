#include "Plugin.h"
#include "Panel.h"

#include <future>

namespace tintype {
using namespace dawn::ui;
namespace {
const Theme printing {Colour(0xffad4828), Colour(0xff10232c), Colour(0xff1e353c),
                      Colour(0xffabd1ce), Colour(0xfff1b361), "a photographic keyboard",
                      "Drop a sound, then play the keys. Drag up through the print to hear its attack. The mod wheel winds it back."};
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
const Rect field {38, 101, 650, 191};
const Rect fileArea {717, 101, 245, 110};
const Rect keys {37, 354, 926, 88};
constexpr int keyCount = 37;
constexpr float firstRow = 173, step = 9.5f;
constexpr std::array<int, 7> whites {0, 2, 4, 5, 7, 9, 11};

bool darkKey(int offset) {
    return std::find(whites.begin(), whites.end(), offset % 12) == whites.end();
}
Box keyBounds(int offset) {
    const auto oct = offset / 12;
    const auto note = offset % 12;
    const auto column = static_cast<float>(std::lower_bound(whites.begin(), whites.end(), note) - whites.begin() + 7 * oct);
    const auto w = static_cast<float>(keys.getWidth()) / 22.f;
    const auto x = static_cast<float>(keys.getX()) + column * w;
    const auto top = static_cast<float>(keys.getY());
    return darkKey(offset) ? Box(x - .296f * w, top, .592f * w, 52.f) : Box(x, top, w, 88.f);
}

class PrintFace final : public Face, public juce::FileDragAndDropTarget {
public:
    explicit PrintFace(Plugin& owner) : Face(owner, printing), proc(owner) {
        source = &selector(Tintype::subject, {717, 248, 132, 38});
        mine = &toggle(Tintype::usePrint, {855, 248, 107, 38});
        toggle(Tintype::fixed, {37, 304, 70, 38});
        toggle(Tintype::latch, {116, 304, 86, 38});
        button("hush", "Hush", {211, 304, 82, 38}, Style::key, "Silence all keys, including latched notes.",
               [this] { unit.post({Tintype::hush}); });
        octaveDown = &button("down", "Oct -", {789, 304, 83, 38}, Style::key, "Show one octave lower.", [this] { octave(-1); });
        octaveUp = &button("up", "Oct +", {879, 304, 83, 38}, Style::key, "Show one octave higher.", [this] { octave(1); });
        knobs(18, 386, "Exposure", {Tintype::develop, Tintype::fade, Tintype::focus, Tintype::brightness});
        knobs(414, 284, "Shutter", {Tintype::grain, Tintype::attack, Tintype::release}, true);
        knobs(708, 274, "Room", {Tintype::width, Tintype::halo, Tintype::output});
    }
    ~PrintFace() override {
        if (scrubbing) end(Tintype::position);
        if (held >= 0) unit.post({Tintype::releaseManual});
    }
    bool isInterestedInFileDrag(const juce::StringArray& files) override {
        return files.size() == 1 && juce::File(files[0]).hasFileExtension("wav;aiff;aif;flac");
    }
    void fileDragEnter(const juce::StringArray&, int, int) override { over = true; repaint(fileArea); }
    void fileDragExit(const juce::StringArray&) override { over = false; repaint(fileArea); }
    void filesDropped(const juce::StringArray& files, int, int) override {
        over = false;
        if (isInterestedInFileDrag(files)) load(juce::File(files[0]));
        else status("Drop one WAV, AIFF or FLAC recording.");
        repaint(fileArea);
    }

    void refresh() override {
        using namespace std::chrono_literals;
        if (job.valid() && job.wait_for(0s) == std::future_status::ready) {
            const auto result = job.get();
            if (result.error.isNotEmpty()) status(result.error, 170);
            else if (proc.use(result.plate))
                status("Print taken. The measurements travel with this session. The source audio stays where it is.", 160);
            repaint(stage);
        }
        const auto revision = proc.engine.album.revision();
        if (known != revision) {
            known = revision;
            print = proc.engine.album.read();
            valid = print.valid();
            mine->setEnabled(valid);
            lastStock = -1;
        }
        const bool imported = valid && unit.value(Tintype::usePrint) > .5f;
        const int chosen = imported ? static_cast<int>(subjectCount) : juce::roundToInt(unit.value(Tintype::subject));
        const bool changed = chosen != lastStock;
        if (changed) {
            lastStock = chosen;
            source->setEnabled(!imported);
            makePlate(imported ? print : stock()[static_cast<size_t>(chosen)]);
        }
        const auto& view = proc.engine.view;
        const auto previousLevels = levels;
        const int previousVoices = voices;
        const float previousFrame = frame;
        voices = view.voices.load();
        const auto target = voices == 0 ? unit.value(Tintype::position) : view.frame.load();
        frame = dawn::unit(dawn::clean(target));
        for (size_t j = 0; j < levels.size(); ++j)
            levels[j] = view.keys[j].load(std::memory_order_relaxed);
        octaveDown->setEnabled(first > 24);
        octaveUp->setEnabled(first < 84);
        if (changed || previousLevels != levels || previousVoices != voices || std::abs(previousFrame - frame) > 0.f) repaint(stage);
    }

    void mouseMove(const juce::MouseEvent& e) override {
        const auto p = e.getPosition();
        const auto h = hit(p.toFloat());
        if (h != hovering) { hovering = h; repaint(keys); }
        setMouseCursor(field.contains(p) ? juce::MouseCursor::UpDownResizeCursor :
            (fileArea.contains(p) || h >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor));
    }
    void mouseExit(const juce::MouseEvent&) override { hovering = -1; repaint(keys); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (fileArea.contains(e.getPosition())) { browse(); return; }
        if (field.contains(e.getPosition())) {
            scrubbing = true;
            begin(Tintype::position);
        }
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (scrubbing) {
            move(Tintype::position, dawn::unit((e.position.y - firstRow) / (step * (Plate::frames - 1))));
            status("Set the last frame of the sweep. Fix stays on just this part of the sound.", 48);
            return;
        }
        const int target = hit(e.position);
        if (target == held) return;
        release();
        if (target >= 0) {
            const auto b = keyBounds(target);
            const auto velocity = 42 + juce::roundToInt(85.f * dawn::unit((e.position.y - b.getY()) / b.getHeight()));
            unit.post({Tintype::keyDown, first + target, velocity});
            held = target;
        }
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (scrubbing) end(Tintype::position);
        scrubbing = false;
        release();
    }

    void draw(Graphics& g) override {
        const auto faded = theme.light.withAlpha(.19f);
        line(g, {702, 103}, {702, 289}, faded);
        line(g, {38, 297}, {962, 297}, faded);
        const auto plateIndex = static_cast<size_t>(std::max(0, lastStock));
        const auto custom = plateIndex == subjectCount;
        const auto caption = custom ? String("Your print") : String(names[plateIndex]);
        {
            Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(field);
            g.setOpacity(1.f);
            g.drawImageAt(landscape, field.getX(), field.getY());
            const float y = firstRow + frame * (Plate::frames - 1) * step;
            const auto t = static_cast<size_t>(juce::roundToInt(frame * (Plate::frames - 1)));
            glow(g, {91, y}, 19, theme.signal.withAlpha(.32f));
            line(g, {57, y}, {86, y}, theme.signal, 1.8f);
            Path arrow;
            arrow.addTriangle(92.f, y, 85.f, y - 4.5f, 85.f, y + 4.5f);
            g.setColour(theme.signal); g.fillPath(arrow);
            stroke(g, profiles[t], theme.signal.withAlpha(.25f), 3.8f);
            stroke(g, profiles[t], theme.signal, 1.5f);
            for (size_t i = 0; i < Plate::frames; ++i) {
                const auto yi = firstRow + step * static_cast<float>(i);
                line(g, {56, yi}, {i % 3 == 0 ? 70.f : 64.f, yi}, theme.light.withAlpha(.39f));
            }
        }
        cornerMarks(g, field.toFloat(), theme.light.withAlpha(.45f));
        small(g, {55, 107, 240, 24}, caption + "  /  " + (custom ? "Imported" : "Stock"), ivory, left);
        text(g, {390, 105, 276, 27}, "Frame    " + String(juce::roundToInt(frame * 100)) + "%", type(13, .02f), theme.signal, right);
        drawFileArea(g, custom);
        small(g, {718, 217, 180, 25}, "Source", theme.light, left);
        const String range = juce::MidiMessage::getMidiNoteName(first, true, true, 4) + "  -  " +
                             juce::MidiMessage::getMidiNoteName(first + 36, true, true, 4);
        small(g, {666, 305, 104, 35}, range, ivory, right);
        text(g, {309, 305, 337, 35}, voices > 0 ? String(voices) + (voices == 1 ? " voice sounding" : " voices sounding") :
             String("Play here or on your MIDI keyboard"), italic(14.5f), theme.light, left);
        for (bool black : {false, true})
            for (int i = 0; i < keyCount; ++i)
                if (darkKey(i) == black) drawKey(g, i, black);
    }

private:
    Plugin& proc;
    std::future<Exposure> job;
    Menu* source = nullptr;
    Button *mine = nullptr, *octaveDown = nullptr, *octaveUp = nullptr;
    std::array<Path, Plate::frames> profiles;
    juce::Image landscape;
    uint64_t known = std::numeric_limits<uint64_t>::max();
    int held = -1, hovering = -1, first = 48, voices = 0, lastStock = -1;
    std::array<float, 128> levels {};
    float frame = 0;
    Plate print;
    bool valid = false, scrubbing = false, over = false;

    void release() {
        if (held >= 0) unit.post({Tintype::keyUp, first + held});
        held = -1;
    }
    void octave(int d) { release(); first = std::clamp(first + 12 * d, 24, 84); repaint(stage); }
    int hit(Point p) const {
        if (!keys.toFloat().contains(p)) return -1;
        for (bool black : {true, false})
            for (int i = 0; i < keyCount; ++i)
                if (darkKey(i) == black && keyBounds(i).contains(p)) return i;
        return -1;
    }
    void browse() {
        if (job.valid()) return;
        filePicker = std::make_unique<juce::FileChooser>("Choose a sound to photograph",
            juce::File::getSpecialLocation(juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac");
        SafePointer<PrintFace> self(this);
        filePicker->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [self](const juce::FileChooser& f) {
                if (self && f.getResult() != juce::File()) self->load(f.getResult());
            });
    }
    void load(const juce::File& file) {
        if (job.valid()) return;
        job = std::async(std::launch::async, [file] { return readAudio(file); });
        repaint(fileArea);
    }
    void drawFileArea(Graphics& g, bool custom) const {
        const auto rect = fileArea.toFloat().reduced(1);
        g.setColour(theme.light.withAlpha(over ? .16f : .042f)); g.fillRoundedRectangle(rect, 5.f);
        Path edge, dotted;
        edge.addRoundedRectangle(rect, 5);
        const float pattern[] {5, 4};
        juce::PathStrokeType(1.f).createDashedStroke(dotted, edge, pattern, 2);
        g.setColour(over ? theme.signal : theme.light.withAlpha(.58f)); g.fillPath(dotted);
        const auto c = Point(840.f, 131.f);
        g.setColour(theme.signal);
        g.drawEllipse(Box(0, 0, 32, 32).withCentre(c), 1.4f);
        for (int i = 0; i < 6; ++i) {
            const auto a = static_cast<float>(i) * dawn::tau / 6;
            line(g, c.translated(std::sin(a) * 16, -std::cos(a) * 16),
                  c.translated(std::sin(a + 1.28f) * 6.3f, -std::cos(a + 1.28f) * 6.3f), theme.signal, 1.35f);
        }
        const auto info = job.valid() ? "Taking a print..." : (custom ? "Replace sound" : "Drop audio or browse");
        text(g, {720, 151, 238, 24}, info, type(14.7f, 0, true), ivory);
        const String details = custom ? String(print.root, 1) + " Hz   /   " + String(print.seconds, 2) + " s"
                                      : String("WAV    AIFF    FLAC");
        small(g, {720, 177, 238, 21}, details, theme.light, Justification::centred, 10.1f);
    }

    void drawKey(Graphics& g, int index, bool black) const {
        const auto box = keyBounds(index).reduced(.75f, 0);
        const auto strength = std::max(levels[static_cast<size_t>(first + index)], held == index ? 1.f : 0.f);
        const auto fill = black ? Colour(0xff2e2e2c) : Colour(0xfff7f0df);
        const auto tone = fill.interpolatedWith(theme.signal, strength * .76f + (hovering == index ? .15f : 0.f));
        const float edge = black ? 5.f : 4.f;
        g.setColour(black ? Colour(0xff0a1316) : Colour(0xffb3a995));
        g.fillRoundedRectangle(box.translated(0, 1), 3);
        g.setGradientFill({tone.darker(black ? .8f : .14f), box.getX(), box.getY(),
                           tone, box.getX(), box.getY() + box.getHeight() * .74f, false});
        g.fillRoundedRectangle(box.withTrimmedBottom(edge * (1.f - strength)), 3.f);
        if (black)
            line(g, {box.getX() + 2, box.getBottom() - 6}, {box.getRight() - 2, box.getBottom() - 6}, ivory.withAlpha(.21f));
        if (index % 12 == 0)
            text(g, box.withTrimmedTop(58).withHeight(23), juce::MidiMessage::getMidiNoteName(first + index, true, true, 4),
                 type(11.5f, .05f, true), pencil);
        else if (strength > .04f)
            disc(g, {box.getCentreX(), box.getBottom() - 14}, 2.8f, theme.recess.withAlpha(strength));
    }

    void makePlate(const Plate& plate) {
        // A topographic contact sheet. One ridge per measured frame, logarithmic
        // frequency across it. The highlighted ridge follows the newest key.
        landscape = juce::Image(juce::Image::ARGB, field.getWidth(), field.getHeight(), true);
        Graphics g(landscape);
        g.setOrigin(-field.getPosition());
        const auto centre = Point(510, 160);
        glow(g, centre, 121, theme.signal.withAlpha(.16f));
        for (int i = -36; i <= 36; i += 2) {
            const auto y = static_cast<float>(i);
            const auto half = std::sqrt(1369.f - y*y);
            line(g, centre.translated(-half, y), centre.translated(half, y), theme.signal.withAlpha(.83f), 1.4f);
        }
        dawn::Random noise;
        for (int i = 0; i < 110; ++i)
            disc(g, {381.f + 284.f * noise.bipolar(), 171.f + 56.f * noise.bipolar()}, .63f, ivory.withAlpha(.21f));
        for (size_t j = 0; j < Plate::frames; ++j) {
            auto& profile = profiles[j];
            profile.clear();
            const auto progress = static_cast<float>(j) / static_cast<float>(Plate::frames - 1);
            const float base = firstRow + step * static_cast<float>(j);
            for (int k = 0; k <= 350; ++k) {
                const float f = static_cast<float>(k) / 350.f;
                const float axis = f * 5.65f - 1.17f - progress * .08f;
                const float x = 95.f + 576.f * f;
                float shape = 0;
                for (size_t i = 0; i < Plate::partials; ++i) {
                    const auto a = plate.amplitude[j][i];
                    if (a < .001f) continue;
                    const float offset = (axis - std::log2(plate.ratio[i])) * (2.31f + .18f * static_cast<float>(i));
                    shape += std::sqrt(a) * std::exp(-offset * offset);
                }
                const float ripple = std::sin(35.f * f - 5.f * progress) * 1.4f + std::sin(81.f * f + 12.f * progress);
                const auto y = base - std::min(1.11f, shape) * 36.f - ripple * (1.f + plate.noise[j]) * std::sin(dawn::tau * f / 2);
                if (k == 0) profile.startNewSubPath(x, y);
                else profile.lineTo(x, y);
            }
            Path body(profile);
            body.lineTo(671, 297); body.lineTo(95, 297); body.closeSubPath();
            g.setGradientFill({theme.middle.interpolatedWith(mint, .18f - .09f * progress), 0, base - 28,
                               theme.recess.withAlpha(.87f), 0, base + 6.f, false});
            g.fillPath(body);
            stroke(g, profile, mint.interpolatedWith(ivory, .66f * progress).withAlpha(.85f), 1.25f);
        }
    }
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<PrintFace>(*this));
}
} // namespace tintype

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new tintype::Plugin(); }
#endif
