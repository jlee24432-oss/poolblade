// The look: dark glass with cut corners, thin lines of light, sharp icons. All drawn in code.
#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <map>
#include <vector>

namespace lb
{
// Adjustable while running; see Settings > Look and Accessibility.
struct ThemeSettings
{
    int accent = 0;              // index into accents()
    float textScale = 1.0f;      // 0.8 .. 1.8
    bool highContrast = false, reduceMotion = false, darkMode = true, boldText = false;
    float focusWidth = 2.5f;      // 2 .. 8
    float glossiness = 1.0f;      // 0 .. 1
};
ThemeSettings& theme();
struct Accent
{
    const char* name;
    juce::uint32 colour;
};
const std::vector<Accent>& accents();
void applyTheme();      // recomputes the colours below

// A theme, as its file says: its colours, its letters, how knobs, faders and panels are drawn, a texture over the backdrop,
// how the colours of the program's sections are brought into it, and the colours new tracks and clips get. Theme files are
// JSON in the Themes folder; the built-in ones are written there, so they can be changed too.
struct Skin
{
    juce::String name = "Blade";
    enum class Accents
    {
        keep,       // every colour as it is
        tint,       // drawn toward the tint colour, by tintAmount
        palette,    // each to the nearest of the palette: a limited palette
        mono        // every colour to a shade of the tint: one phosphor
    };
    Accents accents = Accents::keep;
    juce::Colour tint { 0xff00e5ff };
    float tintAmount = 0;
    std::map<juce::String, juce::Colour> colours;      // by the names of colourNames()
    juce::String font;           // the first of these (separated by |) that this computer has; empty: the usual
    float fontScale = 1;
    enum class Knob
    {
        ring,
        flat,
        pixel,
        chrome,
        dial
    } knob = Knob::ring;
    enum class Fader
    {
        slot,
        pixel,
        chrome,
        vintage
    } fader = Fader::slot;
    enum class Panel
    {
        gloss,
        flat,
        pixel,
        bubble,
        metal
    } panel = Panel::gloss;
    enum class Corners
    {
        cut,
        square,
        round
    } corners = Corners::cut;
    enum class Texture
    {
        none,
        scanlines,
        brushed,
        pixels,
        noise
    } texture = Texture::none;
    float textureStrength = 0.3f;
    enum class Meter
    {
        bar,
        leds,
        blocks
    } meter = Meter::bar;
    bool horizon = true;         // the floor of lines on the backdrop
    bool scanlines = false;      // lines over everything, as a screen of old
    bool hex = false;            // the clock in hexadecimal, as a tracker
    std::vector<juce::uint32> palette;      // for new tracks and clips, and for Accents::palette
};
Skin& skin();
bool parseSkin (const juce::String& json, Skin&, juce::String* error = nullptr);
juce::String skinToJson (const Skin&);
const std::vector<juce::String>& colourNames();      // every colour a theme can set
const std::vector<std::pair<juce::String, juce::String>>& builtInSkins();      // name, JSON
// the theme files
void setThemeFolder (const juce::File&);      // the built-in ones that are not there are written to it
juce::File themeFolder();
juce::File themeFile (const juce::String& name);
juce::StringArray themeNames();      // the built-in ones first, then the person's own
bool loadTheme (const juce::String& name, juce::String* error = nullptr);      // into skin(); then applyTheme
bool saveTheme (const Skin&);      // into its own file, by its name
juce::Time themeLoadedFileTime();      // of the file loaded last, to see when it has been changed

namespace col
{
inline juce::Colour green { 0xff6cb52d }, greenDark { 0xff3d7a12 }, greenLight { 0xffb4e66e };
inline juce::Colour silver { 0xffd9dee2 }, silverDark { 0xff9aa4ab }, ink { 0xff252c31 }, inkSoft { 0xff5a666e };
inline juce::Colour panel { 0xff2a3137 }, panelDark { 0xff1c2226 }, panelLight { 0xff3a444b }, text { 0xfff2f5f6 }, textSoft { 0xffa9b5bc };
inline juce::Colour warn { 0xffe8a33a }, bad { 0xffd9534f }, card { 0x8cffffff };
// what used to be written into the drawing: light and dark, the darkest grounds, frames, metal, rows, the backdrop
inline juce::Colour white { 0xffffffff }, black { 0xff000000 }, deep { 0xff05080c }, night { 0xff05080d }, glass { 0xff070b11 }, frame { 0xff2a3848 },
    tab { 0xff44566b }, metal { 0xff4f647a }, handle { 0xff8aa0b8 }, knobBack { 0xff1a2430 }, capTop { 0xff2b3846 }, capBottom { 0xff080b10 },
    capEdge { 0xff50657b }, row { 0xff11171f }, rowDark { 0xff0a0e13 }, backTop { 0xff0b0f16 }, backBottom { 0xff04060a }, glow { 0xffff2bd6 };
// Any other colour the program draws, brought into the theme: as it is, tinted, the nearest of a limited palette, or a
// shade of one phosphor.
juce::Colour themed (juce::uint32 argb);
juce::Colour themed (juce::Colour);
}
// A control given a colour of its own when it is made: the colour is kept with it, so the next theme can bring it in too.
void setThemedColour (juce::Component&, int colourId, juce::uint32 argb);
// The colours of the theme's names as they are now, to compare one theme with the next.
std::vector<juce::Colour> themeTokens();
juce::Colour themeColour (const juce::String& name);      // one of colourNames(), as it is now
// The lit part of a level meter, from the bottom (or the left), as the theme draws meters: a bar, LEDs or blocks.
void drawMeterFill (juce::Graphics&, juce::Rectangle<float>, float fraction, bool vertical = true);
// Everything in there that was given a colour by hand goes from the last theme's colours to this one's, alpha kept.
void recolourTree (juce::Component&, const std::vector<juce::Colour>& was);
juce::Font uiFont (float height, bool bold = false);
juce::String readout (int value, int digits = 1);      // a number as the theme shows it (hexadecimal in a tracker)

void drawBackdrop (juce::Graphics&, juce::Rectangle<int>, juce::Colour accent);
void drawGloss (juce::Graphics&, juce::Rectangle<float>, float radius, juce::Colour, bool lit = false);      // a raised glossy tile
void drawInset (juce::Graphics&, juce::Rectangle<float>, float radius);                                      // a dark working area
void drawFocus (juce::Graphics&, juce::Rectangle<float>, float radius);
enum class Icon
{
    play,
    stop,
    record,
    plug,
    note,
    grid,
    wave,
    sliders,
    gear,
    house,
    people,
    folder,
    star,
    plus,
    mic,
    loop,
    pad,
    disk,
    list,
    expand,
    disc
};
void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour);
void drawSymbol (juce::Graphics&, juce::Rectangle<float>, bool backing);      // the program's own: a sword in a ring
juce::Image symbolImage (int size);
juce::Path cutCorners (juce::Rectangle<float>, float cut);

class Look final : public juce::LookAndFeel_V4
{
public:
    Look();
    void refreshColours();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return uiFont (16); }
    juce::Font getLabelFont (juce::Label&) override { return uiFont (16); }
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawTickBox (juce::Graphics&, juce::Component&, float, float, float, float, bool, bool, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void fillTextEditorBackground (juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    int getDefaultScrollbarWidth() override { return 18; }
    int getMinimumScrollbarThumbSize (juce::ScrollBar&) override { return 40; }
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
};

// Lays components along a row; when there is not room for all, every one gives up its share.
void fitRow (juce::Rectangle<int> row, std::initializer_list<std::pair<juce::Component*, int>> left, std::initializer_list<std::pair<juce::Component*, int>> right = {});

// A glossy button with an icon.
class IconButton final : public juce::Button
{
public:
    // on: its colour when on, as written (the theme brings it in when drawn); 0 is the accent
    IconButton (const juce::String& name, Icon i, juce::uint32 on = 0) : juce::Button (name), icon (i), onColour (on)
    {
        setTooltip (name);
        setTitle (name);
    }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    Icon icon;
    juce::uint32 onColour;
};

// A text box that leaves the program's shortcuts to the program, and lets go of the keyboard on Escape.
class TextBox final : public juce::TextEditor
{
public:
    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto m = k.getModifiers();
        const int c = k.getKeyCode();
        if ((m.isAltDown() && ! m.isCtrlDown()) || (c >= juce::KeyPress::F1Key && c <= juce::KeyPress::F12Key) || c == juce::KeyPress::pageUpKey ||
            c == juce::KeyPress::pageDownKey)
            return false;
        if (m.isCtrlDown() && ! m.isAltDown() && juce::String ("SONERLBFH").containsChar ((juce::juce_wchar) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) c)))
            return false;
        if (c == juce::KeyPress::escapeKey)
        {
            giveAwayKeyboardFocus();
            if (onEscapeKey) onEscapeKey();
            return true;
        }
        return juce::TextEditor::keyPressed (k);
    }
};

// A small knob that shows its value while moved and resets on double-click.
class Knob final : public juce::Slider
{
public:
    Knob (const juce::String& name, double lo, double hi, double def)
    {
        setName (name);
        setTitle (name);
        setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        setRange (lo, hi, 0);
        setDoubleClickReturnValue (true, def);
        setTooltip (name);
        setScrollWheelEnabled (true);
    }
};
}
