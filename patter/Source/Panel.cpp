#include "Plugin.h"
#include "Panel.h"

namespace patter {
using namespace dawn::ui;
namespace {
const Theme printing {Colour(0xffa54828), Colour(0xff112627), Colour(0xff1d3738),
                      Colour(0xffaad4c6), Colour(0xffffb26a), "taps, marks & moving time",
                      "Record starts on your first hit. Finish on the next beat one, then drag MIDI to an instrument track."};
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
const std::array<Colour, 3> inks {Colour(0xfff3a363), Colour(0xff91d5c6), Colour(0xfff3d37e)};
const Rect staves {241, 197, 712, 174};
constexpr std::array<const char*, 3> surfaces {"Felt", "Nib", "Paper"};

class ExportKey final : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit ExportKey(Plugin& p, Face& f) : proc(p), face(f) {
        setTitle("Drag or save MIDI");
        setComponentID("midiFile");
        setTooltip("Drag a MIDI file to the DAW or click to choose a folder.");
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }
    void paint(Graphics& g) override {
        const auto bounds = getLocalBounds().toFloat().reduced(1, 2);
        const auto colour = isEnabled() ? (isMouseOver() ? ivory : mint) : ivory.withAlpha(.46f);
        g.setColour(colour.withAlpha(isEnabled() ? .11f : .03f)); g.fillRoundedRectangle(bounds, 5);
        Path edge, dotted;
        edge.addRoundedRectangle(bounds, 5);
        const float pattern[] {4, 3};
        juce::PathStrokeType(1.f).createDashedStroke(dotted, edge, pattern, 2);
        g.setColour(colour); g.fillPath(dotted);
        for (int i = 0; i < 6; ++i)
            disc(g, {16.f + 5.f * static_cast<float>(i & 1), 14.f + static_cast<float>(i / 2) * 6.f}, 1.15f, colour);
        small(g, bounds.withTrimmedLeft(17), "Drag MIDI", colour, Justification::centred, 11.f);
    }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override { dragged = false; }
    void mouseDrag(const juce::MouseEvent& event) override {
        if (dragged || !isEnabled() || event.getDistanceFromDragStart() < 5) return;
        dragged = true;
        const auto take = proc.engine.pattern();
        const auto grid = proc.activeGrid();
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getNonexistentChildFile(fileName(grid), ".mid", true);
        if (!writeMidi(take, grid, file) ||
            !juce::DragAndDropContainer::performExternalDragDropOfFiles({file.getFullPathName()}, false, this))
            face.status("The drag could not start. Click Drag MIDI to save the file instead.");
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (dragged || !isEnabled() || !getLocalBounds().contains(e.getPosition())) return;
        const auto take = proc.engine.pattern();
        const auto grid = proc.activeGrid();
        const auto path = juce::File::getSpecialLocation(juce::File::userMusicDirectory)
            .getNonexistentChildFile(fileName(grid), ".mid");
        picker = std::make_unique<juce::FileChooser>("Save your rhythm", path, "*.mid");
        SafePointer<ExportKey> self(this);
        picker->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting |
                            juce::FileBrowserComponent::canSelectFiles, [self, take, grid](const juce::FileChooser& f) {
            if (self == nullptr || f.getResult() == juce::File()) return;
            auto file = f.getResult();
            if (!file.hasFileExtension(".mid")) {
                file = file.withFileExtension(".mid");
                if (file.exists()) { self->face.status("That name is taken. Choose a different one."); return; }
            }
            self->face.status(writeMidi(take, grid, file) ? "Saved " + file.getFileName() : String("Could not save this take."));
        });
    }
private:
    static String fileName(Grid grid) {
        return "Patter " + String(grid.measure.numerator) + "-" + String(grid.measure.denominator) + " " +
               String(grid.bars) + (grid.bars == 1 ? " bar" : " bars");
    }
    Plugin& proc;
    Face& face;
    std::unique_ptr<juce::FileChooser> picker;
    bool dragged = false;
};

class DeskFace final : public Face {
public:
    explicit DeskFace(Plugin& owner) : Face(owner, printing), proc(owner), drag(owner, *this) {
        record = &button("record", "Record", {38, 101, 111, 40}, Style::beacon, "Arm a new take. Finish on the next downbeat. CC64 works too.",
                          [this] { unit.post({Patter::record}); });
        play = &button("preview", "Play", {157, 101, 84, 40}, Style::key, "Loop the captured timing. This is a local preview.",
                       [this] { unit.post({Patter::preview}); });
        undo = &button("undo", "Undo", {252, 101, 83, 40}, Style::key, "Swap this take and the last one.",
                       [this] { unit.post({Patter::undo}); });
        clear = &button("clear", "Clear", {343, 101, 89, 40}, Style::key, "Clear a take or cancel recording. Undo recovers a cleared take.",
                        [this] { unit.post({Patter::clear}); });
        drag.setBounds(819, 101, 141, 40);
        help(drag, "Drag a General MIDI drum file to an instrument track, or click here to save it.");
        addAndMakeVisible(drag);
        selector(Patter::sort, {106, 398, 119, 40});
        selector(Patter::metre, {314, 398, 90, 40});
        selector(Patter::bars, {415, 398, 103, 40});
        toggle(Patter::guide, {531, 398, 90, 40});
        toggle(Patter::sync, {628, 398, 81, 40});
        knobs(18, 220, "Pick up", {Patter::floorDb, Patter::gap});
        knobs(248, 304, "Surfaces", {Patter::colour, Patter::decay, Patter::accent}, true);
        knobs(562, 108, "Time", {Patter::pull});
        knobs(680, 302, "Balance", {Patter::direct, Patter::kit, Patter::output}, true);
    }
    static Rect padRect(int i) { return {39, 197 + i * 58, 184, 52}; }
    int padAt(juce::Point<int> p) const {
        for (int i = 0; i < 3; ++i) if (padRect(i).contains(p)) return i;
        return -1;
    }
    bool canEdit() const { return (mode == Patter::live || mode == Patter::looping) && data.size > 0; }
    int hitAt(Point p) const {
        if (!canEdit()) return -1;
        float distance = 15.f;
        int best = -1;
        for (int i = data.size - 1; i >= 0; --i) {
            const auto x = static_cast<float>(staves.getX() + staves.getWidth() * timing.position(data, i));
            const auto y = static_cast<float>(padRect(data.hits[static_cast<size_t>(i)].lane).getCentreY());
            const auto d = p.getDistanceFrom({x, y});
            if (d < distance) { distance = d; best = i; }
        }
        return best;
    }
    static int laneAt(Point p) { return std::clamp((static_cast<int>(p.y) - staves.getY()) / 58, 0, 2); }
    int stamp(Point p) const {
        const auto fraction = dawn::unit((p.x - static_cast<float>(staves.getX())) / static_cast<float>(staves.getWidth()));
        return juce::roundToInt(static_cast<double>(data.duration) * fraction);
    }
    void mouseMove(const juce::MouseEvent& event) override {
        hover = padAt(event.getPosition());
        const bool hit = hitAt(event.position) >= 0;
        setMouseCursor(hit ? juce::MouseCursor::DraggingHandCursor : (hover >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor));
        if (canEdit() && staves.expanded(11, 0).contains(event.getPosition()))
            status("Drag to move. Shift-drag up or down for velocity. Right-click to remove. Double-click an empty space to add a hit.", 38);
        repaint(stage);
    }
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(stage); }
    void mouseDown(const juce::MouseEvent& event) override {
        const int index = hitAt(event.position);
        if (index >= 0) {
            if (event.mods.isPopupMenu()) unit.post({Patter::eraseHit, index * 3});
            else {
                moving = index;
                dragAt = event.position;
                touch = event.mods.isShiftDown() ? data.hits[static_cast<size_t>(index)].velocity : 0;
            }
            return;
        }
        const int lane = padAt(event.getPosition());
        if (lane < 0) return;
        const int force = 42 + (event.y - padRect(lane).getY()) * 85 / (padRect(lane).getHeight() - 1);
        unit.post({Patter::pad, lane, force});
        flash[static_cast<size_t>(lane)] = 1;
        repaint(stage);
    }
    void mouseDoubleClick(const juce::MouseEvent& event) override {
        if (canEdit() && hitAt(event.position) < 0 && staves.contains(event.getPosition()))
            unit.post({Patter::addHit, laneAt(event.position), stamp(event.position)});
    }
    void mouseDrag(const juce::MouseEvent& event) override {
        if (moving < 0 || moving >= data.size) return;
        if (touch) {
            const auto& hit = data.hits[static_cast<size_t>(moving)];
            touch = std::clamp(hit.velocity - event.getDistanceFromDragStartY(), 1, 127);
            status("Velocity    " + String(touch) + " / 127", 42);
        } else dragAt = event.position;
        repaint(stage);
    }
    void mouseUp(const juce::MouseEvent& event) override {
        if (moving >= 0 && moving < data.size && canEdit() && event.getDistanceFromDragStart() > 2) {
            if (touch) unit.post({Patter::setVelocity, moving * 3, touch});
            else unit.post({Patter::moveHit, moving * 3 + laneAt(event.position), stamp(event.position)});
        }
        moving = -1;
        touch = 0;
        repaint(stage);
    }

    void refresh() override {
        auto& view = proc.engine.view;
        const auto previousMode = mode;
        const auto previousGrid = timing;
        mode = view.state.load();
        const bool armed = mode == Patter::armed, recording = mode == Patter::recording;
        const bool busy = armed || recording;
        data = recording ? view.take.read() : proc.engine.pattern();
        timing = proc.activeGrid();
        const bool have = data.size > 0;
        record->setButtonText(armed ? "Armed" : (recording ? "Finish" : "Record"));
        play->setButtonText(mode == Patter::looping ? "Stop" : "Play");
        play->setToggleState(mode == Patter::looping, juce::dontSendNotification);
        play->setEnabled(have && !armed);
        clear->setButtonText(busy ? "Cancel" : "Clear");
        clear->setEnabled(have || busy);
        undo->setEnabled(view.canUndo.load() && !busy);
        drag.setEnabled(have && !busy);
        const int revision = view.revision.load();
        const auto floor = unit.value(Patter::floorDb);
        const auto input = juce::roundToInt(db(view.input.load()));
        bool changed = previousMode != mode || previousGrid != timing || lastRevision != revision ||
                       std::abs(floor - lastFloor) > .01f || input != lastInput || recording || mode == Patter::looping;
        lastFloor = floor;
        lastInput = input;
        if (revision != lastRevision) {
            if (lastRevision >= 0 && revision > lastRevision)
                proc.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
            lastRevision = revision;
        }
        for (size_t i = 0; i < flash.size(); ++i) {
            const float previous = flash[i];
            flash[i] = std::max(view.flash[i].read(), flash[i] * .79f);
            if (flash[i] < .002f) flash[i] = 0;
            changed = changed || std::abs(previous - flash[i]) > .0001f;
        }
        if (changed) repaint(stage);
    }

    void drawPad(Graphics& g, int index) const {
        const auto i = static_cast<size_t>(index);
        const auto rect = padRect(index).toFloat();
        const auto colour = inks[i];
        const float energy = dawn::unit(flash[i]);
        g.setColour(theme.recess.withAlpha(.7f));
        g.fillRoundedRectangle(rect.translated(0, 2), 5.f);
        g.setColour(theme.middle.brighter(index == hover ? .18f : .08f).interpolatedWith(colour, .29f * energy));
        g.fillRoundedRectangle(rect, 5.f);
        g.setColour(colour.withAlpha(.35f + .5f * energy)); g.drawRoundedRectangle(rect, 5.f, 1);
        const auto c = rect.getCentre().withX(rect.getX() + 29.f);
        glow(g, c, 24, colour.withAlpha(.07f + .38f * energy));
        if (i == 0) {
            for (float r : {15.f, 11.f, 6.f}) {
                g.setColour(colour); g.drawEllipse(Box(0, 0, r * 2, r * 2).withCentre(c), 1.45f);
            }
            disc(g, c, 3, colour);
        } else if (i == 1) {
            Path nib;
            nib.startNewSubPath(-10, 11); nib.lineTo(-8, -3); nib.lineTo(4, -14); nib.lineTo(13, -5);
            nib.lineTo(3, 8); nib.closeSubPath();
            nib.applyTransform(juce::AffineTransform::translation(c));
            stroke(g, nib, colour, 1.55f);
            line(g, c.translated(-10, 11), c, colour, 1.4f);
            disc(g, c, 2.45f, colour);
        } else {
            for (int k = 0; k < 3; ++k) {
                const auto y = c.y + static_cast<float>(k - 1) * 6.f;
                Path page;
                page.startNewSubPath(c.x - 15, y - 4); page.lineTo(c.x + 2, y - 10);
                page.lineTo(c.x + 15, y - 3); page.lineTo(c.x - 1, y + 4); page.closeSubPath();
                g.setColour(theme.middle.brighter(.11f)); g.fillPath(page);
                stroke(g, page, colour, 1.3f);
            }
        }
        small(g, {rect.getX() + 56, c.y - 13, 87, 25}, surfaces[i], ivory, left, 11.6f);
        small(g, {rect.getX() + 135, c.y - 13, 31, 25}, String(noteNumbers[i]), colour, right, 10.4f);
    }

    void draw(Graphics& g) override {
        auto& view = proc.engine.view;
        const bool recording = mode == Patter::recording, armed = mode == Patter::armed;
        const auto displayLine = [&]() -> String {
            if (armed) return "Waiting for the first hit";
            if (recording) return "Recording    " + String(data.size) + " hits    " + String(view.elapsed.load(), 1) + " s";
            if (view.full.load()) return "Take full    " + String(data.size) + " hits saved";
            if (data.size == 0) return "Tap a pad or play into the input";
            return String(data.size) + (data.size == 1 ? " hit    " : " hits    ") +
                String(.000001 * data.duration, 2) + " s    " + (mode == Patter::looping ? "Playing" : "Ready");
        };
        pilot(g, {462, 121}, recording || armed ? coral : mint, recording || armed || data.size ? 1.f : .12f);
        text(g, {482, 103, 327, 34}, displayLine(), italic(15.7f), ivory, left);
        line(g, {40, 154}, {959, 154}, theme.light.withAlpha(.18f));
        line(g, {40, 385}, {959, 385}, theme.light.withAlpha(.18f));
        small(g, {40, 158, 70, 32}, "Input", theme.light, left);
        drawMeter(g, {99, 170, 125, 9}, db(view.input.load()), theme.light.withAlpha(.21f), mint);
        const auto floor = dawn::unit((unit.value(Patter::floorDb) + 52.f) / 52.f);
        line(g, {99 + floor * 125.f, 167}, {99 + floor * 125.f, 182}, gold, 1.7f);
        for (int i = 0; i < 3; ++i) drawPad(g, i);

        const auto area = staves.toFloat();
        const float x = area.getX(), wide = area.getWidth(), top = area.getY(), bottom = area.getBottom() - 6.f;
        const int divisions = timing.subdivisions();
        const int perBar = divisions / timing.bars;
        const int perBeat = 16 * timing.measure.group / timing.measure.denominator;
        const auto beatCount = divisions / perBeat;
        const auto faint = theme.light.withAlpha(.13f);
        const auto elapsed = std::max(.7f, view.elapsed.load());
        const float captureWindow = std::max(2.f, std::ceil(elapsed / 2.f) * 2.f);
        const int ticks = recording ? juce::roundToInt(captureWindow * 4.f) : divisions;
        {
            Graphics::ScopedSaveState save(g);
            for (int i = 0; i < ticks; ++i) {
                const float a = x + static_cast<float>(i) / static_cast<float>(ticks) * wide;
                const bool major = recording ? (i % 4 == 0) : (i % perBeat == 0);
                const bool bar = recording ? i == 0 : (i % perBar == 0);
                if (major && (beatCount <= 24 || bar)) {
                    String label = recording ? String(i / 4) + "s" : String(i / perBeat % (perBar / perBeat) + 1);
                    if (timing.bars > 1 && !recording) label = String(i / perBar + 1) + "." + label;
                    text(g, {a, 162, 34, 26}, label, type(11.6f, .022f, true), bar ? gold : ivory, left);
                }
                line(g, {a, top - (major ? 3.f : 0.f)}, {a, bottom}, theme.light.withAlpha(bar ? .57f : major ? .34f : .08f));
                if (!recording && major && (i / perBeat) % 2 == 0) {
                    g.setColour(theme.light.withAlpha(.037f));
                    g.fillRect(a, top, wide / static_cast<float>(beatCount), bottom - top);
                }
            }
            for (int i = 0; i < 3; ++i) {
                const float y = top + static_cast<float>(i) * 58.f + 26.f;
                line(g, {x, y}, {x + wide, y}, faint);
                for (int j = 0; j < ticks; ++j) {
                    const auto a = x + static_cast<float>(j) / static_cast<float>(ticks) * wide;
                    disc(g, {a, y}, 1.6f, theme.light.withAlpha(.29f));
                }
            }
            line(g, {x + wide, top - 3}, {x + wide, bottom}, theme.light.withAlpha(.54f));
            for (int i = 0; i < data.size; ++i) {
                const auto& hit = data.hits[static_cast<size_t>(i)];
                const float y = top + static_cast<float>(hit.lane) * 58.f + 26.f;
                const float raw = recording ? static_cast<float>(hit.us) * .000001f / captureWindow :
                                             static_cast<float>(hit.us) / static_cast<float>(data.duration);
                const float at = recording ? raw : static_cast<float>(timing.position(data, i));
                const auto colour = inks[static_cast<size_t>(hit.lane)];
                const auto centre = Point(x + at * wide, y);
                if (std::abs(raw - at) * wide > 1.f) {
                    line(g, {x + raw * wide, y - 18}, {x + raw * wide, y + 18}, ivory.withAlpha(.46f));
                    line(g, {x + raw * wide, y}, centre, colour, 1.7f);
                }
                const int velocity = i == moving && touch ? touch : hit.velocity;
                const float radius = 4.f + 8.5f * static_cast<float>(velocity) / 127.f;
                glow(g, centre, radius * 2.7f, colour.withAlpha(.22f));
                disc(g, centre, radius + 1.5f, theme.recess);
                disc(g, centre, radius, colour);
                disc(g, centre, radius * .32f, theme.recess.withAlpha(.75f));
            }
            if (moving >= 0 && !touch && canEdit()) {
                const auto centre = Point(std::clamp(dragAt.x, x, x + wide),
                                          static_cast<float>(padRect(laneAt(dragAt)).getCentreY()));
                disc(g, centre, 12, ivory);
                disc(g, centre, 9, inks[static_cast<size_t>(laneAt(dragAt))]);
            }
        }
        if (mode == Patter::looping || recording) {
            const auto time = recording ? view.elapsed.load() / captureWindow : view.progress.load();
            const auto now = x + wide * dawn::unit(time);
            line(g, {now, top - 4}, {now, bottom + 2}, recording ? coral : ivory, 1.8f);
        } else if (armed || !data.size) {
            const Box card {381, 260, 440, 42};
            g.setColour(theme.recess.withAlpha(.96f)); g.fillRoundedRectangle(card, 6);
            const auto msg = armed ? "Go ahead. The first hit starts the clock." : "Press Record to catch the timing of your taps";
            text(g, card, msg, italic(15), armed ? gold : ivory);
        }
        small(g, {39, 397, 59, 42}, "Sort", theme.light, left);
        small(g, {247, 397, 64, 42}, "Metre", theme.light, left);
        const bool synced = timing.hostBpm > 0;
        String tempoText = synced ? "Host" : (unit.value(Patter::sync) > .5f ? "No host" : "Played");
        if (!recording && !armed && data.size > 0)
            tempoText += "    " + String(timing.bpm(data), 1) + " BPM";
        else tempoText = synced ? String(timing.hostBpm, 1) + " BPM" : String("Free timing");
        text(g, {718, 397, 236, 42}, tempoText, type(13.f, .025f, true), mint, right);
    }

private:
    Plugin& proc;
    ExportKey drag;
    Button *record = nullptr, *play = nullptr, *undo = nullptr, *clear = nullptr;
    Pattern data;
    Grid timing;
    int mode = 0, hover = -1, lastRevision = -1;
    int moving = -1, touch = 0, lastInput = -100;
    float lastFloor = 0;
    Point dragAt;
    std::array<float, 3> flash {};
};
} // namespace

juce::AudioProcessorEditor* Plugin::createEditor() {
    return new dawn::ui::Editor(*this, std::make_unique<DeskFace>(*this));
}
} // namespace patter

#ifndef DAWN_LAB
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new patter::Plugin(); }
#endif
