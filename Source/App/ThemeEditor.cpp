// The theme editor, in Settings > Look: the colours, letters, knobs, faders, panels, texture, meters and palette of the theme
// in use. What changes shows at once everywhere; Save writes it to the theme's file, Save as a new theme to a file of its own.
// Everything it changes is skin() itself, never the editor: a picker left open keeps working while the sections are made again.
#include "App/Form.h"
#include "App/Pages.h"

namespace lb
{
namespace
{
// A colour picker that passes on each change as it happens.
class Picker final : public juce::ColourSelector, private juce::ChangeListener
{
public:
    Picker (juce::Colour c, std::function<void (juce::Colour)> f)
        : juce::ColourSelector (juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour | juce::ColourSelector::showSliders
                                | juce::ColourSelector::showColourspace | juce::ColourSelector::showAlphaChannel),
          onPick (std::move (f))
    {
        setCurrentColour (c, juce::dontSendNotification);
        setSize (300, 330);
        addChangeListener (this);
    }
    ~Picker() override { removeChangeListener (this); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (onPick) onPick (getCurrentColour());
    }
    std::function<void (juce::Colour)> onPick;
};

// A colour to click. Right-click lets the theme work it out again, where it can.
class Swatch final : public juce::Button
{
public:
    Swatch (const juce::String& n, std::function<juce::Colour()> get, std::function<void (juce::Colour)> set, std::function<void()> clear = {},
            std::function<bool()> isOwn = {})
        : juce::Button (n), current (std::move (get)), pick (std::move (set)), forget (std::move (clear)), own (std::move (isOwn))
    {
        setTitle (n);
        setInfo (*this, n + ": click to change it" + juce::String (forget ? ". Right-click to let the theme work it out again" : ""));
    }
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.5f);
        {
            // squares under it show how see-through it is
            juce::Graphics::ScopedSaveState keep (g);
            g.reduceClipRegion (r.toNearestInt());
            g.setColour (col::white);
            g.fillRect (r);
            g.setColour (col::black.withAlpha (0.25f));
            for (int y = 0; (float) y * 6 < r.getHeight(); ++y)
                for (int x = 0; (float) x * 6 < r.getWidth(); ++x)
                    if ((x + y) % 2 == 0) g.fillRect (r.getX() + (float) x * 6, r.getY() + (float) y * 6, 6.0f, 6.0f);
        }
        const auto c = current();
        g.setColour (c);
        g.fillRect (r);
        if (own != nullptr && own())
        {
            // the theme says this one itself
            g.setColour (c.getPerceivedBrightness() > 0.5f ? col::black : col::white);
            g.fillEllipse (r.getRight() - 8, r.getY() + 3, 5, 5);
        }
        g.setColour (over || hasKeyboardFocus (false) ? col::greenLight : col::frame);
        g.drawRect (r, over ? 2.0f : 1.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            if (forget)
            {
                forget();
                repaint();
            }
            return;
        }
        juce::Button::mouseDown (e);
    }
    void clicked() override
    {
        // the picker may outlive this swatch: it only knows what to change
        auto set = pick;
        juce::CallOutBox::launchAsynchronously (std::make_unique<Picker> (current(), [set] (juce::Colour c) { set (c); }), getScreenBounds(), nullptr);
    }

private:
    std::function<juce::Colour()> current;
    std::function<void (juce::Colour)> pick;
    std::function<void()> forget;
    std::function<bool()> own;
};

// What each style is called, in the order of its enum.
const juce::StringArray kAccents { "As they are", "Tinted", "The nearest of the palette", "One phosphor" };
const juce::StringArray kKnobs { "Ring of light", "Flat", "Pixel", "Chrome", "Dial" };
const juce::StringArray kFaders { "Slot", "Pixel", "Chrome", "Vintage" };
const juce::StringArray kPanels { "Glass", "Flat", "Pixel", "Bubble", "Brushed metal" };
const juce::StringArray kCorners { "Cut", "Square", "Round" };
const juce::StringArray kTextures { "None", "Scanlines", "Brushed metal", "Pixels", "Noise" };
const juce::StringArray kMeters { "Bar", "LEDs", "Blocks" };

bool isBuiltIn (const juce::String& name)
{
    for (auto& [n, json] : builtInSkins())
        if (n == name) return true;
    return false;
}

void storeTheme (Studio& studio, Shell& shell, const juce::String& as)
{
    auto s = skin();
    s.name = as.trim();
    if (s.name.isEmpty()) return;
    if (! saveTheme (s))
    {
        studio.toast ("Could not save the theme " + s.name, true);
        return;
    }
    studio.toast ("Saved the theme " + s.name + " (" + themeFile (s.name).getFileName() + ")");
    shell.useTheme (s.name);      // and everything made again in it
}

class ThemeEditor final : public juce::Component, public Sized
{
public:
    ThemeEditor (Studio& s, Shell& sh) : studio (s), shell (sh)
    {
        setTitle ("Theme editor");
        const auto preview = [&sh] { sh.previewTheme(); };
        // what to do with it
        for (auto* b : { &save, &saveNew, &reset, &folder, &recolour, &addColour, &removeColour }) addAndMakeVisible (b);
        setInfo (save, "Keeps these changes in the theme's own file, in the Themes folder");
        setInfo (saveNew, "Keeps these changes as a theme of its own, under a new name");
        setInfo (folder, "Opens the Themes folder: one JSON file for each theme. A theme file changed there shows at once");
        setInfo (recolour, "Gives every track, channel, pattern and lane a colour from this theme's palette. One step to undo");
        setInfo (addColour, "One more colour in the palette");
        setInfo (removeColour, "The last colour of the palette goes");
        save.onClick = [this] { storeTheme (studio, shell, skin().name); };
        saveNew.onClick = [this]
        {
            shell.askText ("Name of the new theme", skin().name + " 2", [&st = studio, &shl = shell] (juce::String n)
                           {
                               if (n.trim().isNotEmpty()) storeTheme (st, shl, n);
                           });
        };
        if (isBuiltIn (skin().name))
        {
            reset.setButtonText ("Back to Loopblade's own");
            setInfo (reset, "This built-in theme as it came, changes in its file undone");
            reset.onClick = [this]
            {
                const auto name = skin().name;
                for (auto& [n, json] : builtInSkins())
                    if (n == name)
                    {
                        Skin fresh;
                        if (parseSkin (json, fresh)) saveTheme (fresh);
                    }
                shell.useTheme (name);
            };
        }
        else
        {
            reset.setButtonText ("Delete this theme");
            setInfo (reset, "Its file goes to the Recycle Bin, and the Blade theme is used again");
            reset.onClick = [this]
            {
                const auto name = skin().name;
                shell.confirm ("Delete the theme " + name + "? Its file goes to the Recycle Bin.", "Delete", [&st = studio, &shl = shell, name]
                               {
                                   themeFile (name).moveToTrash();
                                   st.settings.setValue ("themeName", "Blade");
                                   shl.useTheme ("Blade");
                               });
            };
        }
        folder.onClick = [] { themeFolder().startAsProcess(); };
        recolour.onClick = [this] { recolourFromPalette (studio); };
        addColour.onClick = [this, preview]
        {
            auto& p = skin().palette;
            p.push_back (p.empty() ? col::green.getARGB() : juce::Colour (p.back()).withRotatedHue (0.13f).getARGB());
            makePalette();
            resized();
            preview();
            if (auto* f = findParentComponentOfClass<Form>(); f != nullptr && f->relayout) f->relayout();
        };
        removeColour.onClick = [this, preview]
        {
            if (skin().palette.empty()) return;
            skin().palette.pop_back();
            makePalette();
            resized();
            preview();
            if (auto* f = findParentComponentOfClass<Form>(); f != nullptr && f->relayout) f->relayout();
        };

        // how it draws
        combo ("Colours of the sections", "How every other colour is brought into the theme: as it is, drawn toward the tint, the nearest colour of the palette, "
               "or a shade of one phosphor colour, the tint",
               kAccents, (int) skin().accents, [] (int i) { skin().accents = (Skin::Accents) i; });
        cells.push_back ({ "Tint", std::make_unique<Swatch> ("Tint", [] { return skin().tint; }, [preview] (juce::Colour c) { skin().tint = c; preview(); }) });
        addAndMakeVisible (*cells.back().control);
        slider ("How much tint", "How far colours are drawn toward the tint, when the colours are tinted", 0, 1, skin().tintAmount, [] (double v) { skin().tintAmount = (float) v; });
        combo ("Knobs", "How knobs are drawn", kKnobs, (int) skin().knob, [] (int i) { skin().knob = (Skin::Knob) i; });
        combo ("Faders", "How faders and sliders are drawn", kFaders, (int) skin().fader, [] (int i) { skin().fader = (Skin::Fader) i; });
        combo ("Panels and buttons", "How raised tiles and buttons are drawn", kPanels, (int) skin().panel, [] (int i) { skin().panel = (Skin::Panel) i; });
        combo ("Corners", "The corners of panels and buttons", kCorners, (int) skin().corners, [] (int i) { skin().corners = (Skin::Corners) i; });
        combo ("Texture", "Drawn over the backdrop", kTextures, (int) skin().texture, [] (int i) { skin().texture = (Skin::Texture) i; });
        slider ("How much texture", "How strongly the texture and the scanlines show", 0, 1, skin().textureStrength, [] (double v) { skin().textureStrength = (float) v; });
        combo ("Level meters", "How the level meters light up", kMeters, (int) skin().meter, [] (int i) { skin().meter = (Skin::Meter) i; });
        {
            auto t = std::make_unique<juce::TextEditor>();
            t->setText (skin().font, false);
            t->setTextToShowWhenEmpty ("the usual letters", col::textSoft);
            t->setTitle ("Letters");
            setInfo (*t, "The letters: the first of these that this computer has, separated by |, for example Consolas|Courier New");
            auto* raw = t.get();
            t->onReturnKey = t->onFocusLost = [raw, preview]
            {
                if (skin().font == raw->getText()) return;
                skin().font = raw->getText().trim();
                preview();
            };
            addAndMakeVisible (*t);
            cells.push_back ({ "Letters", std::move (t) });
        }
        slider ("Size of the letters", "Larger or smaller letters everywhere, for this theme", 0.7, 1.4, skin().fontScale, [] (double v) { skin().fontScale = (float) v; });
        toggle ("Scanlines over everything", "Thin dark lines over the whole window, as on a screen of old", skin().scanlines, [] (bool on) { skin().scanlines = on; });
        toggle ("Numbers in hexadecimal", "The clock and other readouts count 0 to F, as a tracker does", skin().hex, [] (bool on) { skin().hex = on; });
        toggle ("Floor of lines", "The floor of lines at the foot of the backdrop", skin().horizon, [] (bool on) { skin().horizon = on; });

        // every colour it can set
        for (auto& n : colourNames())
        {
            auto sw = std::make_unique<Swatch> (
                n, [n] { return themeColour (n); },
                [n, preview] (juce::Colour c)
                {
                    skin().colours[n] = c;
                    preview();
                },
                [n, preview]
                {
                    skin().colours.erase (n);
                    preview();
                },
                [n] { return skin().colours.contains (n); });
            addAndMakeVisible (*sw);
            swatches.push_back ({ n, std::move (sw) });
        }
        makePalette();
    }

    int heightFor (int width) const override
    {
        const int cols = std::max (2, width / 210), rows = ((int) cells.size() + cols - 1) / cols;
        const int swCols = std::max (2, width / 170), swRows = ((int) swatches.size() + swCols - 1) / swCols;
        const int palCols = std::max (4, (width - 220) / 34), palRows = std::max (1, ((int) palette.size() + palCols - 1) / palCols);
        return kHead + kBar + rows * kCell + kHead + swRows * kSwatch + kHead + palRows * kSwatch + kBar + 10;
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (kHead);
        {
            auto bar = r.removeFromTop (kBar).reduced (0, 4);
            for (auto* b : { &save, &saveNew, &reset, &folder })
            {
                b->setBounds (bar.removeFromLeft (std::min (190, bar.getWidth() / 4 - 6)));
                bar.removeFromLeft (8);
            }
        }
        const int cols = std::max (2, getWidth() / 210), cw = getWidth() / cols;
        for (size_t i = 0; i < cells.size(); ++i)
        {
            const int x = (int) (i % (size_t) cols) * cw, y = r.getY() + (int) (i / (size_t) cols) * kCell;
            auto* c = cells[i].control.get();
            const bool labelInside = dynamic_cast<juce::ToggleButton*> (c) != nullptr;
            c->setBounds (x, y + (labelInside ? 8 : 18), cw - 12, labelInside ? 36 : 28);
            if (dynamic_cast<Swatch*> (c) != nullptr) c->setBounds (x, y + 18, 60, 28);
        }
        r.removeFromTop (((int) cells.size() + cols - 1) / cols * kCell);
        swatchTop = r.getY();
        r.removeFromTop (kHead);
        const int swCols = std::max (2, getWidth() / 170), sw = getWidth() / swCols;
        for (size_t i = 0; i < swatches.size(); ++i)
            swatches[i].control->setBounds ((int) (i % (size_t) swCols) * sw, r.getY() + (int) (i / (size_t) swCols) * kSwatch + 3, 44, kSwatch - 6);
        r.removeFromTop (((int) swatches.size() + swCols - 1) / swCols * kSwatch);
        paletteTop = r.getY();
        r.removeFromTop (kHead);
        const int palCols = std::max (4, (getWidth() - 220) / 34);
        for (size_t i = 0; i < palette.size(); ++i)
            palette[i]->setBounds ((int) (i % (size_t) palCols) * 34, r.getY() + (int) (i / (size_t) palCols) * kSwatch + 3, 30, kSwatch - 6);
        auto row = r.removeFromTop (std::max (1, ((int) palette.size() + palCols - 1) / palCols) * kSwatch);
        auto pm = row.removeFromRight (210).withHeight (kSwatch).reduced (0, 3);
        addColour.setBounds (pm.removeFromLeft (100));
        pm.removeFromLeft (8);
        removeColour.setBounds (pm.removeFromLeft (100));
        recolour.setBounds (r.removeFromTop (kBar).reduced (0, 4).withWidth (std::min (460, getWidth())));
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (col::ink);
        g.setFont (uiFont (18, true));
        g.drawText ("The theme " + skin().name + (isBuiltIn (skin().name) ? juce::String (" (built in: Save keeps your changes in its file)") : juce::String()), 0, 0,
                    getWidth(), kHead, juce::Justification::centredLeft);
        g.setFont (uiFont (13, true));
        g.setColour (col::inkSoft);
        for (auto& c : cells)
            if (dynamic_cast<juce::ToggleButton*> (c.control.get()) == nullptr)
                g.drawText (c.label, c.control->getX(), c.control->getY() - 18, getWidth() / std::max (2, getWidth() / 210) - 12, 16, juce::Justification::centredLeft);
        g.setColour (col::ink);
        g.setFont (uiFont (16, true));
        g.drawText ("Colours (a dot: the theme sets it; right-click: worked out from the rest)", 0, swatchTop, getWidth(), kHead, juce::Justification::centredLeft);
        g.drawText ("Palette: new tracks and clips, and the nearest colours", 0, paletteTop, getWidth(), kHead, juce::Justification::centredLeft);
        g.setFont (uiFont (13));
        g.setColour (col::inkSoft);
        for (auto& s : swatches)
            g.drawText (s.label, s.control->getRight() + 6, s.control->getY(), getWidth() / std::max (2, getWidth() / 170) - 56, s.control->getHeight(),
                        juce::Justification::centredLeft);
    }

private:
    static constexpr int kHead = 34, kBar = 44, kCell = 54, kSwatch = 30;
    struct Cell
    {
        juce::String label;
        std::unique_ptr<juce::Component> control;
    };
    void combo (const juce::String& label, const juce::String& info, const juce::StringArray& items, int index, std::function<void (int)> f)
    {
        auto c = std::make_unique<juce::ComboBox>();
        c->setTitle (label);
        setInfo (*c, info);
        c->addItemList (items, 1);
        c->setSelectedItemIndex (index, juce::dontSendNotification);
        auto* raw = c.get();
        c->onChange = [raw, f, &sh = shell]
        {
            f (raw->getSelectedItemIndex());
            sh.previewTheme();
        };
        addAndMakeVisible (*c);
        cells.push_back ({ label, std::move (c) });
    }
    void slider (const juce::String& label, const juce::String& info, double lo, double hi, double v, std::function<void (double)> f)
    {
        auto s = std::make_unique<juce::Slider> (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
        s->setTitle (label);
        setInfo (*s, info);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 22);
        s->setRange (lo, hi, 0.01);
        s->setValue (v, juce::dontSendNotification);
        auto* raw = s.get();
        s->onValueChange = [raw, f, &sh = shell]
        {
            f (raw->getValue());
            sh.previewTheme();
        };
        addAndMakeVisible (*s);
        cells.push_back ({ label, std::move (s) });
    }
    void toggle (const juce::String& label, const juce::String& info, bool on, std::function<void (bool)> f)
    {
        auto b = std::make_unique<juce::ToggleButton> (label);
        setInfo (*b, info);
        b->setToggleState (on, juce::dontSendNotification);
        auto* raw = b.get();
        b->onClick = [raw, f, &sh = shell]
        {
            f (raw->getToggleState());
            sh.previewTheme();
        };
        addAndMakeVisible (*b);
        cells.push_back ({ label, std::move (b) });
    }
    void makePalette()
    {
        palette.clear();
        for (size_t i = 0; i < skin().palette.size(); ++i)
        {
            auto sw = std::make_unique<Swatch> (
                "Palette colour " + juce::String ((int) i + 1),
                [i] { return i < skin().palette.size() ? juce::Colour (skin().palette[i]) : juce::Colour(); },
                [i, &sh = shell] (juce::Colour c)
                {
                    if (i >= skin().palette.size()) return;
                    skin().palette[i] = c.getARGB();
                    sh.previewTheme();
                });
            addAndMakeVisible (*sw);
            palette.push_back (std::move (sw));
        }
    }

    Studio& studio;
    Shell& shell;
    juce::TextButton save { "Save" }, saveNew { "Save as a new theme" }, reset { "Reset" }, folder { "Themes folder" },
        recolour { "Recolour tracks, channels, patterns and lanes from the palette" }, addColour { "Add a colour" }, removeColour { "Remove the last" };
    std::vector<Cell> cells, swatches;
    std::vector<std::unique_ptr<Swatch>> palette;
    int swatchTop = 0, paletteTop = 0;
};
}

std::unique_ptr<juce::Component> makeThemeEditor (Studio& s, Shell& sh)
{
    return std::make_unique<ThemeEditor> (s, sh);
}

void recolourFromPalette (Studio& studio)
{
    studio.doc.edit ("Colours from the theme", [] (Project& p)
                     {
                         for (size_t i = 0; i < p.tracks.size(); ++i) p.tracks[i].colour = paletteColour ((int) i);
                         // a channel with a track of its own takes that track's colour, as when it was made
                         for (size_t i = 0; i < p.channels.size(); ++i)
                         {
                             auto& c = p.channels[i];
                             const auto* t = c.track > 1 ? p.track (c.track) : nullptr;
                             c.colour = t != nullptr ? t->colour : paletteColour ((int) i);
                         }
                         for (size_t i = 0; i < p.lanes.size(); ++i) p.lanes[i].colour = paletteColour ((int) i);
                         std::vector<Id> ids;
                         for (auto& pt : p.patterns) ids.push_back (pt->id);
                         for (size_t i = 0; i < ids.size(); ++i)
                             if (auto* pt = p.editPattern (ids[i])) pt->colour = paletteColour ((int) i);
                     });
    studio.toast ("Every track, channel, pattern and lane has a colour of the theme now. Undo puts the old ones back");
}
}
