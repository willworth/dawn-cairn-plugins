#pragma once

#include "Processor.h"

namespace dawn::ui {
using juce::Colour;
using juce::Graphics;
using juce::Justification;
using juce::String;
using Rect = juce::Rectangle<int>;
using Box = juce::Rectangle<float>;
using Point = juce::Point<float>;
using Path = juce::Path;

inline const Colour linen {0xffefe9dc}, paper {0xfffaf6ec}, shelf {0xffe6dece};
inline const Colour rule {0xffc7bca7}, ink {0xff241f1a}, pencil {0xff645d51}, gold {0xffedb760};
inline const Colour ivory {0xfff4ead7}, coral {0xffe46b42}, mint {0xff8ac8be};

struct Theme {
    Colour accent, recess, middle, light, signal;
    const char* subtitle;
    const char* help;
};
enum class Style { paperKey, key, beacon, arrow, dots };

juce::Font type(float size, float tracking = 0, bool heavy = false);
juce::Font italic(float size);
void text(Graphics&, Box, const String&, juce::Font, Colour, Justification = Justification::centred);
void small(Graphics&, Box, const String&, Colour, Justification = Justification::centred, float size = 10.2f);
void line(Graphics&, Point, Point, Colour, float thick = 1.f);
void disc(Graphics&, Point, float radius, Colour);
void stroke(Graphics&, const Path&, Colour, float weight = 1.4f);
void glow(Graphics&, Point, float radius, Colour);
void recess(Graphics&, Box, const Theme&);
void cornerMarks(Graphics&, Box, Colour);
void pilot(Graphics&, Point, Colour, float strength);
void drawCaret(Graphics&, Point, bool right, Colour);
void drawMeter(Graphics&, Box, float db, Colour, Colour);
float db(float v) noexcept;

class Hardware final : public juce::LookAndFeel_V4 {
public:
    explicit Hardware(Theme);
    void drawButtonBackground(Graphics&, juce::Button&, const Colour&, bool over, bool down) override;
    void drawButtonText(Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawComboBox(Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    void drawRotarySlider(Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    Theme theme;
};

// Fixed logical coordinates, scaled as a unit. The controls remain real JUCE
// components with accessible titles, host gestures and editable numeric labels.
class Face : public juce::Component {
public:
    static constexpr int width = 1000, height = 640;
    static inline const Rect stage {18, 83, 964, 376};
    Face(ProcessorBase&, Theme);
    ~Face() override;
    void paint(Graphics&) final;
    void advance();
    void status(String message, int frames = 100);
    virtual void refresh() = 0;
    virtual void draw(Graphics&) = 0;
    // A face with a moving picture can ask for more frames. animate() runs on every
    // frame; everything else (meters, help line, refresh) keeps its 30 a second.
    virtual int framesPerSecond() const { return 30; }
    virtual void animate() {}
    // An area some child always paints solid. A repaint wholly inside it skips the face underneath.
    virtual Rect covered() const { return {}; }

protected:
    using Button = juce::TextButton;
    using Menu = juce::ComboBox;
    using Slider = juce::Slider;
    Button& button(const String& id, const String& title, Rect, Style, const String& tip, std::function<void()> = {});
    Button& toggle(size_t parameter, Rect);
    Menu& selector(size_t parameter, Rect);
    // Returns the row's number. `spare` keeps room free at the right-hand end for other controls.
    size_t knobs(int x, int w, const String& caption, std::initializer_list<size_t> parameters, bool alternate = false, int spare = 0);
    // Rows may share one place, with one of them showing at a time.
    void showRow(size_t row, bool on);
    void relabel(size_t parameter, const String& shorter);
    void help(juce::Component&, const String&);
    void begin(size_t);
    void move(size_t, float actual);
    void end(size_t);
    ProcessorBase& unit;
    const Theme theme;
    std::unique_ptr<juce::FileChooser> filePicker;

private:
    struct Row { Rect bounds; String caption; bool shown = true; };
    struct Dial { Rect bounds; size_t index, row; String name; juce::Component* knob; };
    Hardware hardware;
    std::vector<std::unique_ptr<juce::Component>> widgets;
    std::vector<std::unique_ptr<State::SliderAttachment>> dials;
    std::vector<std::unique_ptr<State::ButtonAttachment>> switches;
    std::vector<std::unique_ptr<State::ComboBoxAttachment>> menus;
    std::vector<Row> rows;
    std::vector<Dial> labels;
    std::array<float, 2> levels {};
    Menu programs;
    String savedName, notice, bottomText;
    int messageFrames = 0, knownRecall = -1;
    juce::Image texture;
    juce::File folder() const;
    String extension() const;
    void files(Button&);
    void choose(bool save);
    void open(const juce::File&);
    void changeProgram(int delta);
    void header(Graphics&);
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer {
public:
    Editor(ProcessorBase&, std::unique_ptr<Face>);
    ~Editor() override;
    void resized() override;
    void paint(Graphics& g) override { g.fillAll(linen); }
    void advance() { face->animate(); face->advance(); }
    Face& getFace() { return *face; }
private:
    void timerCallback() override {
        if (++frame % std::max(1, face->framesPerSecond() / 30) == 0) advance();
        else face->animate();
    }
    std::unique_ptr<Face> face;
    int frame = 0;
    juce::TooltipWindow tips {this, 680};
};
} // namespace dawn::ui
