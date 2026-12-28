#include "Panel.h"

namespace dawn::ui {
namespace {
Style style(const juce::Button& b) { return static_cast<Style>(int(b.getProperties()["dawnStyle"])); }
bool isDark(const juce::Component& c) { return bool(c.getProperties()["dawnDark"]); }
constexpr auto left = Justification::centredLeft;
constexpr auto right = Justification::centredRight;
}

juce::Font type(float size, float tracking, bool heavy) {
    return juce::Font(juce::FontOptions("Avenir Next", heavy ? "Demi Bold" : "Medium", size)
                        .withPointHeight(size).withKerningFactor(tracking));
}

juce::Font italic(float size) {
    return juce::Font(juce::FontOptions("Iowan Old Style", "Italic", size).withPointHeight(size));
}

void text(Graphics& g, Box area, const String& s, juce::Font font, Colour colour, Justification where) {
    g.setColour(colour);
    g.setFont(font);
    g.drawText(s, area, where, true);
}

void small(Graphics& g, Box area, const String& s, Colour colour, Justification where, float size) {
    text(g, area, s.toUpperCase(), type(size, .126f, true), colour, where);
}

void line(Graphics& g, Point a, Point b, Colour colour, float thick) {
    g.setColour(colour);
    g.drawLine({a, b}, thick);
}

void disc(Graphics& g, Point centre, float radius, Colour colour) {
    g.setColour(colour);
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2, radius * 2);
}

void stroke(Graphics& g, const Path& p, Colour colour, float weight) {
    g.setColour(colour);
    g.strokePath(p, juce::PathStrokeType(weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void glow(Graphics& g, Point centre, float radius, Colour colour) {
    g.setGradientFill({colour, centre.x, centre.y, colour.withAlpha(0.f), centre.x + radius, centre.y, true});
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2, radius * 2);
}

void pilot(Graphics& g, Point centre, Colour colour, float strength) {
    const auto t = dawn::unit(strength);
    disc(g, centre.translated(0, .8f), 5, ivory.withAlpha(.2f));
    disc(g, centre, 5, ink.withAlpha(.84f));
    if (t > .01f) glow(g, centre, 15, colour.withAlpha(t * .5f));
    disc(g, centre, 3.4f, colour.darker(1.7f).interpolatedWith(colour, t));
    disc(g, centre.translated(-.8f, -1.1f), 1.35f, ivory.withAlpha(.12f + .66f * t));
}

void drawCaret(Graphics& g, Point c, bool forward, Colour colour) {
    const float d = forward ? 2.5f : -2.5f;
    Path p;
    p.startNewSubPath(c.x - d, c.y - 5);
    p.lineTo(c.x + d, c.y);
    p.lineTo(c.x - d, c.y + 5);
    stroke(g, p, colour, 1.8f);
}

void cornerMarks(Graphics& g, Box area, Colour colour) {
    for (auto fx : {-1.f, 1.f})
        for (auto fy : {-1.f, 1.f}) {
            const Point p = area.getCentre().translated(.5f * fx * area.getWidth(), .5f * fy * area.getHeight());
            line(g, p, p.translated(-fx * 9, 0), colour);
            line(g, p, p.translated(0, -fy * 9), colour);
        }
}

void recess(Graphics& g, Box bounds, const Theme& theme) {
    g.setColour(paper);
    g.fillRoundedRectangle(bounds.translated(0, 1), 9);
    g.setGradientFill({theme.middle, bounds.getX(), bounds.getBottom(), theme.recess, bounds.getRight(), bounds.getY(), false});
    g.fillRoundedRectangle(bounds, 9);
    g.setColour(ink.withAlpha(.58f));
    g.drawRoundedRectangle(bounds.reduced(.5f), 9, 1.f);
    g.setColour(ivory.withAlpha(.09f));
    g.drawRoundedRectangle(bounds.reduced(3), 7, .8f);
}

float db(float x) noexcept { return juce::Decibels::gainToDecibels(std::abs(clean(x)), -72.f); }

void drawMeter(Graphics& g, Box area, float level, Colour background, Colour on) {
    const int count = 25;
    const auto slot = area.getWidth() / count;
    const auto active = juce::jlimit(0, count, juce::roundToInt((level + 52.f) * count / 52.f));
    for (int i = 0; i < count; ++i) {
        g.setColour(i < active ? (i > count - 3 ? coral : on) : background);
        g.fillRoundedRectangle(area.getX() + slot * static_cast<float>(i), area.getY(), slot - 1.5f, area.getHeight(), .65f);
    }
}

Hardware::Hardware(Theme t) : theme(t) {
    setColour(juce::PopupMenu::backgroundColourId, paper);
    setColour(juce::PopupMenu::textColourId, ink);
    setColour(juce::PopupMenu::headerTextColourId, pencil);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, t.accent);
    setColour(juce::PopupMenu::highlightedTextColourId, paper);
    setColour(juce::Slider::textBoxTextColourId, ink);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::TextEditor::backgroundColourId, paper);
    setColour(juce::TextEditor::textColourId, ink);
    setColour(juce::CaretComponent::caretColourId, ink);
    setColour(juce::Label::textWhenEditingColourId, ink);
    setColour(juce::Label::backgroundWhenEditingColourId, paper);
    setColour(juce::ComboBox::textColourId, ink);
    setColour(juce::TooltipWindow::textColourId, ink);
    setColour(juce::TooltipWindow::backgroundColourId, paper);
    setColour(juce::TooltipWindow::outlineColourId, rule);
}

void Hardware::drawButtonBackground(Graphics& g, juce::Button& b, const Colour&, bool over, bool down) {
    const auto a = b.getLocalBounds().toFloat().reduced(1.f, 1.7f);
    const auto dark = isDark(b);
    const bool lit = b.getToggleState() || style(b) == Style::beacon;
    const Colour base = lit ? (dark ? theme.signal : theme.accent) :
                        (dark ? theme.middle.brighter(.11f) : paper);
    const auto bg = (!b.isEnabled() ? base.withAlpha(.48f) :
                    (down ? base.darker(.18f) : (over ? base.brighter(.10f) : base)));
    g.setColour((dark ? juce::Colours::black : pencil).withAlpha(.35f));
    g.fillRoundedRectangle(a.translated(0, down ? 0 : 1.25f), 5.f);
    g.setGradientFill({bg.brighter(.045f), a.getX(), a.getY(), bg.darker(.035f), a.getX(), a.getBottom(), false});
    g.fillRoundedRectangle(a, 5.f);
    g.setColour(lit ? base.darker(.17f) : (dark ? theme.light.withAlpha(.29f) : rule));
    g.drawRoundedRectangle(a, 5.f, 1.f);
    if (b.hasKeyboardFocus(false)) { g.setColour(theme.light); g.drawRoundedRectangle(a.reduced(2), 3.f, 1.f); }
}

void Hardware::drawButtonText(Graphics& g, juce::TextButton& b, bool, bool down) {
    const auto a = b.getLocalBounds().toFloat().translated(0, down ? 1.f : 0.f);
    const bool lit = b.getToggleState() || style(b) == Style::beacon;
    Colour colour = isDark(b) ? (lit ? theme.recess : ivory) : (lit ? paper : ink);
    if (!b.isEnabled()) colour = colour.withAlpha(.42f);
    if (style(b) == Style::arrow) drawCaret(g, a.getCentre(), b.getComponentID() == "next", colour);
    else if (style(b) == Style::dots) {
        for (auto dx : {-6.f, 0.f, 6.f}) disc(g, a.getCentre().translated(dx, 0), 1.7f, colour);
    } else {
        const auto size = a.getHeight() >= 37 ? 12.f : 10.7f;
        small(g, a.reduced(3, 0), b.getButtonText(), colour, Justification::centred, size);
    }
}

void Hardware::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b) {
    const auto r = b.getLocalBounds().toFloat().reduced(1, 1.6f);
    const bool dark = isDark(b);
    g.setColour((dark ? juce::Colours::black : pencil).withAlpha(.28f));
    g.fillRoundedRectangle(r.translated(0, 1.3f), 5);
    g.setColour(dark ? theme.middle.brighter(.08f) : paper);
    g.fillRoundedRectangle(r, 5);
    g.setColour(b.isMouseOver(true) ? theme.signal : (dark ? theme.light.withAlpha(.36f) : rule));
    g.drawRoundedRectangle(r, 5, 1);
    Path caret;
    const float x = static_cast<float>(w) - 16.f, y = static_cast<float>(h) * .5f;
    caret.startNewSubPath(x - 4, y - 2);
    caret.lineTo(x, y + 2);
    caret.lineTo(x + 4, y - 2);
    stroke(g, caret, dark ? ivory : pencil, 1.5f);
}

void Hardware::positionComboBoxText(juce::ComboBox& b, juce::Label& l) {
    l.setBounds(7, 0, b.getWidth() - 29, b.getHeight());
    l.setFont(getComboBoxFont(b));
    l.setColour(juce::Label::textColourId, isDark(b) ? ivory : ink);
}

juce::Font Hardware::getComboBoxFont(juce::ComboBox& b) { return type(isDark(b) ? 13.f : 15.f, .012f); }
juce::Font Hardware::getPopupMenuFont() { return type(14); }
juce::Label* Hardware::createSliderTextBox(juce::Slider& s) {
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(s);
    label->setFont(type(13.1f, 0, true));
    return label;
}

void Hardware::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float value, float start, float end, juce::Slider& s) {
    const auto centre = Rect(x, y, w, h).toFloat().getCentre();
    const float r = .485f * static_cast<float>(std::min(w, h));
    const auto accent = s.findColour(juce::Slider::rotarySliderFillColourId);
    const float angle = start + (end - start) * value;
    auto radial = [&](float a, float length) {return centre.translated(std::sin(a) * length, -std::cos(a) * length);};
    for (int i = 0; i <= 20; ++i) {
        const float a = start + (end - start) * static_cast<float>(i) / 20.f;
        line(g, radial(a, r * .93f), radial(a, r * (i % 5 == 0 ? 1.06f : 1.f)),
             i % 5 == 0 ? pencil : rule.darker(.15f), i % 5 == 0 ? 1.15f : .7f);
    }
    auto arc = [&](float stop, Colour c) {
        Path path;
        path.addCentredArc(centre.x, centre.y, r * .85f, r * .85f, 0, start, stop, true);
        stroke(g, path, c, r * .084f);
    };
    arc(end, rule);
    arc(angle, accent);
    disc(g, centre.translated(0, 2), r * .744f, pencil.withAlpha(.34f));
    disc(g, centre, r * .73f, ink);
    g.setGradientFill({Colour(0xff524e45), centre.x - .3f * r, centre.y - .54f * r,
                       Colour(0xff1a1918), centre.x + .21f * r, centre.y + .68f * r, false});
    g.fillEllipse(Box(0, 0, 1.36f * r, 1.36f * r).withCentre(centre));
    for (int i = 1; i < 6; ++i) {
        g.setColour(ink.withAlpha(.21f));
        const auto diam = r * (1.35f - .105f * static_cast<float>(i));
        g.drawEllipse(Box(0, 0, diam, diam).withCentre(centre), .7f);
    }
    line(g, radial(angle, .24f * r), radial(angle, .67f * r), ivory, 2.6f);
    if (s.isMouseOverOrDragging()) disc(g, centre, 2.f, accent.brighter(.6f));
}

Face::Face(ProcessorBase& p, Theme t) : unit(p), theme(t), hardware(t) {
    setSize(width, height);
    setLookAndFeel(&hardware);
    setWantsKeyboardFocus(false);
    texture = juce::Image(juce::Image::ARGB, 128, 128, true);
    Random rng;
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 128; ++x)
            texture.setPixelAt(x, y, ink.withAlpha(.013f * (1.f + rng.bipolar())));

    button("previous", "Previous", {257, 13, 35, 36}, Style::arrow, "Previous factory sound", [this] { changeProgram(-1); });
    button("next", "Next", {609, 13, 35, 36}, Style::arrow, "Next factory sound", [this] { changeProgram(1); });
    auto& options = button("files", "Presets", {650, 13, 40, 36}, Style::dots, "Save and open personal presets");
    options.onClick = [this, &options] { files(options); };
    programs.setComponentID("program");
    programs.setTitle("Factory sound");
    programs.setWantsKeyboardFocus(false);
    for (int i = 0; i < p.getNumPrograms(); ++i)
        programs.addItem(p.getProgramName(i), i + 1);
    programs.setSelectedItemIndex(p.getCurrentProgram(), juce::dontSendNotification);
    programs.onChange = [this] { unit.recall(programs.getSelectedItemIndex(), true); };
    programs.setBounds(297, 13, 307, 36);
    addAndMakeVisible(programs);
}

Face::~Face() { setLookAndFeel(nullptr); }

void Face::help(juce::Component& c, const String& tip) {
    c.getProperties().set("help", tip);
    if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(&c)) client->setTooltip(tip);
    c.setWantsKeyboardFocus(false);
    c.setMouseClickGrabsKeyboardFocus(false);
}

Face::Button& Face::button(const String& id, const String& title, Rect area, Style look, const String& tip, std::function<void()> clicked) {
    auto b = std::make_unique<Button>(title);
    b->setTitle(title);
    b->setComponentID(id);
    b->getProperties().set("dawnStyle", int(look));
    b->getProperties().set("dawnDark", look == Style::key || look == Style::beacon);
    b->onClick = std::move(clicked);
    b->setBounds(area);
    help(*b, tip);
    addAndMakeVisible(*b);
    auto& result = *b;
    widgets.push_back(std::move(b));
    return result;
}

Face::Button& Face::toggle(size_t i, Rect area) {
    const auto& spec = unit.specs[i];
    auto& b = button(spec.id, spec.name, area, Style::key, spec.tip);
    b.setClickingTogglesState(true);
    switches.push_back(std::make_unique<State::ButtonAttachment>(unit.state, spec.id, b));
    return b;
}

Face::Menu& Face::selector(size_t i, Rect area) {
    const auto& spec = unit.specs[i];
    auto b = std::make_unique<Menu>();
    b->getProperties().set("dawnDark", true);
    b->setTitle(spec.name);
    b->setComponentID(spec.id);
    b->setColour(Menu::textColourId, ivory);
    b->addItemList(juce::StringArray::fromTokens(spec.labels, "|", ""), 1);
    b->setBounds(area);
    help(*b, spec.tip);
    addAndMakeVisible(*b);
    menus.push_back(std::make_unique<State::ComboBoxAttachment>(unit.state, spec.id, *b));
    auto& result = *b;
    widgets.push_back(std::move(b));
    return result;
}

size_t Face::knobs(int x, int w, const String& caption, std::initializer_list<size_t> parameters, bool alternate, int spare) {
    const auto row = rows.size();
    rows.push_back({{x, 471, w, 139}, caption});
    if (parameters.size() == 0) return row;
    const int wide = (w - 12 - spare) / static_cast<int>(parameters.size());
    int at = x + (w - spare - wide * static_cast<int>(parameters.size())) / 2;
    for (auto i : parameters) {
        const auto& spec = unit.specs[i];
        auto s = std::make_unique<Slider>();
        labels.push_back({{at, 495, wide, 18}, i, row, spec.name, s.get()});
        s->setTitle(spec.name);
        s->setComponentID(spec.id);
        s->setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
        s->setRotaryParameters(3.88f, 8.68637f, true);
        // JUCE creates the label before the slider inherits our window theme.
        // Pin these here so a host's default dark theme can't turn the text white.
        s->setColour(Slider::textBoxTextColourId, ink);
        s->setColour(Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s->setColour(Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s->setTextBoxStyle(Slider::TextBoxBelow, false, wide - 2, 20);
        s->setMouseDragSensitivity(195);
        s->setColour(Slider::rotarySliderFillColourId, alternate ? Colour(0xff337776) : theme.accent);
        help(*s, spec.tip);
        s->setBounds(at, 512, wide, 92);
        addAndMakeVisible(*s);
        dials.push_back(std::make_unique<State::SliderAttachment>(unit.state, spec.id, *s));
        s->textFromValueFunction = [spec](double x0) { return display(spec, static_cast<float>(x0)); };
        s->valueFromTextFunction = [spec](const String& v) { return parse(spec, v); };
        const auto& parameter = unit.parameter(i);
        s->setDoubleClickReturnValue(true, parameter.convertFrom0to1(parameter.getDefaultValue()));
        s->updateText();
        widgets.push_back(std::move(s));
        at += wide;
    }
    return row;
}

void Face::showRow(size_t row, bool on) {
    if (std::exchange(rows[row].shown, on) == on) return;
    for (const auto& label : labels) if (label.row == row) label.knob->setVisible(on);
    repaint(rows[row].bounds.expanded(2));
}

void Face::relabel(size_t parameter, const String& shorter) {
    for (auto& label : labels) if (label.index == parameter) label.name = shorter;
}

void Face::begin(size_t i) { unit.parameter(i).beginChangeGesture(); }
void Face::move(size_t i, float actual) { unit.set(i, actual, false); }
void Face::end(size_t i) { unit.parameter(i).endChangeGesture(); }

void Face::changeProgram(int delta) {
    const int count = unit.getNumPrograms();
    unit.recall((unit.getCurrentProgram() + count + delta) % count, true);
}

void Face::status(String message, int frames) {
    notice = std::move(message);
    messageFrames = frames;
    repaint(14, 611, 950, 28);
}

juce::File Face::folder() const {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Audio/Presets/Will Worth").getChildFile(unit.getName());
}
String Face::extension() const { return "." + unit.getName().toLowerCase() + "preset"; }

void Face::files(Button& b) {
    juce::PopupMenu m;
    m.addItem(1, "Save preset...");
    m.addItem(2, "Open preset...");
    const auto own = folder().findChildFiles(juce::File::findFiles, false, "*" + extension());
    if (!own.isEmpty()) {
        m.addSectionHeader("Saved here");
        for (int i = 0; i < own.size(); ++i) m.addItem(i + 3, own[i].getFileNameWithoutExtension());
    }
    SafePointer<Face> self(this);
    m.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&b), [self, own](int i) {
        if (self == nullptr || i == 0) return;
        if (i <= 2) self->choose(i == 1);
        else self->open(own[i - 3]);
    });
}

void Face::choose(bool save) {
    if (save && folder().createDirectory().failed()) { status("Could not create the preset folder."); return; }
    filePicker = std::make_unique<juce::FileChooser>(save ? "Save preset" : "Open preset", folder(), "*" + extension());
    const int flags = save ? (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting)
                           : juce::FileBrowserComponent::openMode;
    SafePointer<Face> self(this);
    filePicker->launchAsync(flags | juce::FileBrowserComponent::canSelectFiles, [self, save](const juce::FileChooser& f) {
        if (self == nullptr || f.getResult() == juce::File()) return;
        if (!save) { self->open(f.getResult()); return; }
        auto file = f.getResult();
        if (!file.hasFileExtension(self->extension())) {
            file = file.withFileExtension(self->extension());
            if (file.exists()) { self->status("That name is taken. Choose a different one."); return; }
        }
        if (self->unit.snapshot()->writeTo(file)) {
            self->savedName = file.getFileNameWithoutExtension();
            self->programs.setText(self->savedName, juce::dontSendNotification);
            self->status("Saved " + self->savedName);
        } else self->status("Could not save this preset.");
    });
}

void Face::open(const juce::File& file) {
    if (file.getSize() < 4 * 1024 * 1024)
        if (const auto xml = juce::parseXML(file); xml && unit.restore(*xml, true)) {
            knownRecall = unit.recallCount.load();
            savedName = file.getFileNameWithoutExtension();
            programs.setText(savedName, juce::dontSendNotification);
            status("Opened " + savedName);
            return;
        }
    status("Could not read that preset. Your sound is unchanged.");
}

void Face::advance() {
    if (knownRecall != unit.recallCount.load()) {
        knownRecall = unit.recallCount.load();
        savedName = {};
        programs.setSelectedItemIndex(unit.getCurrentProgram(), juce::dontSendNotification);
        repaint(248, 4, 606, 75);
    }
    const auto previous = levels;
    for (size_t i = 0; i < levels.size(); ++i) {
        levels[i] = std::max(unit.meter[i].read(), levels[i] * .83f);
        if (levels[i] < .002f) levels[i] = 0.f;
    }
    if (previous != levels) repaint(819, 5, 164, 52);
    refresh();
    String s = theme.help;
    if (messageFrames > 0) { s = notice; --messageFrames; }
    else if (auto* c = getComponentAt(getMouseXYRelative())) {
        while (c != nullptr && c != this) {
            if (c->getProperties().contains("help")) { s = c->getProperties()["help"].toString(); break; }
            c = c->getParentComponent();
        }
    }
    if (s != bottomText) { bottomText = s; repaint(12, 610, 973, 29); }
}

void Face::header(Graphics& g) {
    const auto mark = juce::Font(juce::FontOptions("Futura", "Medium", 37.f).withPointHeight(37.f).withKerningFactor(-.025f));
    const auto word = unit.getName().toLowerCase();
    text(g, {19, 3, 220, 54}, word, mark, ink, left);
    const auto markEnd = juce::GlyphArrangement::getStringWidth(mark, word);
    disc(g, {24.f + markEnd, 41}, 3.8f, theme.accent);
    text(g, {21, 51, 229, 22}, theme.subtitle, italic(14.5f), pencil, left);
    text(g, {259, 49, 551, 27}, unit.hint(), italic(13.7f), pencil, left);
    small(g, {804, 17, 54, 25}, "Out", pencil, right);
    for (size_t i = 0; i < 2; ++i)
        drawMeter(g, {869, 21.f + 10.f * static_cast<float>(i), 113, 7}, db(levels[i]), rule, theme.accent);
    small(g, {793, 51, 188, 21}, "Dawn Cairn Studio", pencil, right, 10.1f);
}

void Face::paint(Graphics& g) {
    if (covered().contains(g.getClipBounds())) return;
    g.fillAll(linen);
    g.setTiledImageFill(texture, 0, 0, 1);
    g.fillRect(getLocalBounds());
    if (g.clipRegionIntersects({0, 0, width, 80})) header(g);
    if (g.clipRegionIntersects(stage)) {
        Graphics::ScopedSaveState save(g);
        recess(g, stage.toFloat(), theme);
        g.reduceClipRegion(stage);
        draw(g);
    }
    if (g.clipRegionIntersects({0, 464, width, 176})) {
        for (const auto& row : rows) {
            if (!row.shown) continue;
            const auto a = row.bounds.toFloat();
            g.setColour(paper); g.fillRoundedRectangle(a.translated(0, 1), 6);
            g.setColour(shelf); g.fillRoundedRectangle(a, 6);
            g.setColour(rule); g.drawRoundedRectangle(a, 6, 1);
            const auto font = type(10.3f, .156f, true);
            text(g, a.reduced(14, 0).withTrimmedTop(4).withHeight(17), row.caption.toUpperCase(), font, ink, left);
            const auto labelEnd = juce::GlyphArrangement::getStringWidth(font, row.caption.toUpperCase()) + a.getX() + 26;
            line(g, {labelEnd, a.getY() + 13}, {a.getRight() - 14, a.getY() + 13}, rule);
        }
        for (const auto& label : labels)
            if (rows[label.row].shown) small(g, label.bounds.toFloat(), label.name, pencil, Justification::centred, 10.5f);
        disc(g, {24, 624}, 2.75f, theme.accent);
        text(g, {35, 612, 930, 24}, bottomText.isEmpty() ? String(theme.help) : bottomText,
             type(12.1f), messageFrames ? theme.accent : pencil, left);
    }
}

Editor::Editor(ProcessorBase& processorIn, std::unique_ptr<Face> f)
    : AudioProcessorEditor(processorIn), face(std::move(f)) {
    setWantsKeyboardFocus(false);
    addAndMakeVisible(*face);
    setResizable(true, true);
    setResizeLimits(750, 480, 1750, 1120);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio(double(Face::width) / Face::height);
    setSize(Face::width, Face::height);
    face->advance();
    startTimerHz(face->framesPerSecond());
}
Editor::~Editor() { stopTimer(); }
void Editor::resized() {
    const float scale = std::min(static_cast<float>(getWidth()) / Face::width, static_cast<float>(getHeight()) / Face::height);
    face->setTransform(juce::AffineTransform::scale(scale).translated(
        (static_cast<float>(getWidth()) - Face::width * scale) * .5f, (static_cast<float>(getHeight()) - Face::height * scale) * .5f));
}
} // namespace dawn::ui
