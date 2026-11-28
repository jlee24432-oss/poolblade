#include "App/Theme.h"
#include "Core/Model.h"

namespace lb
{
ThemeSettings& theme()
{
    static ThemeSettings t;
    return t;
}

Skin& skin()
{
    static Skin s;
    return s;
}

// ================================================================ theme files
const std::vector<juce::String>& colourNames()
{
    static const std::vector<juce::String> n { "accent", "silver", "silverDark", "ink",      "inkSoft",  "panel",    "panelDark",  "panelLight", "text",
                                               "textSoft", "warn", "bad",        "card",     "white",    "black",    "deep",       "night",      "glass",
                                               "frame",  "tab",    "metal",      "handle",   "knobBack", "capTop",   "capBottom",  "capEdge",    "row",
                                               "rowDark", "backTop", "backBottom", "glow" };
    return n;
}

namespace
{
juce::Colour* token (const juce::String& n)
{
    static const std::map<juce::String, juce::Colour*> all {
        { "silver", &col::silver },     { "silverDark", &col::silverDark }, { "ink", &col::ink },           { "inkSoft", &col::inkSoft },
        { "panel", &col::panel },       { "panelDark", &col::panelDark },   { "panelLight", &col::panelLight }, { "text", &col::text },
        { "textSoft", &col::textSoft }, { "warn", &col::warn },             { "bad", &col::bad },           { "card", &col::card },
        { "white", &col::white },       { "black", &col::black },           { "deep", &col::deep },         { "night", &col::night },
        { "glass", &col::glass },       { "frame", &col::frame },           { "tab", &col::tab },           { "metal", &col::metal },
        { "handle", &col::handle },     { "knobBack", &col::knobBack },     { "capTop", &col::capTop },     { "capBottom", &col::capBottom },
        { "capEdge", &col::capEdge },   { "row", &col::row },               { "rowDark", &col::rowDark },   { "backTop", &col::backTop },
        { "backBottom", &col::backBottom }, { "glow", &col::glow }
    };
    auto it = all.find (n);
    return it == all.end() ? nullptr : it->second;
}

template <typename E>
const char* const* namesOf();
template <>
const char* const* namesOf<Skin::Accents>()
{
    static const char* const n[] = { "keep", "tint", "palette", "mono", nullptr };
    return n;
}
template <>
const char* const* namesOf<Skin::Knob>()
{
    static const char* const n[] = { "ring", "flat", "pixel", "chrome", "dial", nullptr };
    return n;
}
template <>
const char* const* namesOf<Skin::Fader>()
{
    static const char* const n[] = { "slot", "pixel", "chrome", "vintage", nullptr };
    return n;
}
template <>
const char* const* namesOf<Skin::Panel>()
{
    static const char* const n[] = { "gloss", "flat", "pixel", "bubble", "metal", nullptr };
    return n;
}
template <>
const char* const* namesOf<Skin::Corners>()
{
    static const char* const n[] = { "cut", "square", "round", nullptr };
    return n;
}
template <>
const char* const* namesOf<Skin::Texture>()
{
    static const char* const n[] = { "none", "scanlines", "brushed", "pixels", "noise", nullptr };
    return n;
}
template <>
const char* const* namesOf<Skin::Meter>()
{
    static const char* const n[] = { "bar", "leds", "blocks", nullptr };
    return n;
}
template <typename E>
bool readEnum (const juce::var& v, E& out)
{
    if (v.isVoid()) return true;
    const auto s = v.toString().trim().toLowerCase();
    const auto* n = namesOf<E>();
    for (int i = 0; n[i] != nullptr; ++i)
        if (s == n[i])
        {
            out = (E) i;
            return true;
        }
    return false;
}
template <typename E>
juce::String enumName (E e)
{
    return namesOf<E>()[(int) e];
}
bool readColour (const juce::var& v, juce::Colour& out)
{
    auto s = v.toString().trim();
    if (! s.startsWithChar ('#')) return false;
    s = s.substring (1);
    if (! s.containsOnly ("0123456789abcdefABCDEF") || (s.length() != 6 && s.length() != 8)) return false;
    out = juce::Colour ((juce::uint32) (s.length() == 6 ? 0xff000000u | (juce::uint32) s.getHexValue32() : (juce::uint32) s.getHexValue32()));
    return true;
}
juce::String colourText (juce::Colour c)
{
    return "#" + (c.getAlpha() == 255 ? c.toDisplayString (false) : c.toDisplayString (true)).toLowerCase();
}
}

bool parseSkin (const juce::String& json, Skin& out, juce::String* error)
{
    const auto fail = [error] (const juce::String& e)
    {
        if (error != nullptr) *error = e;
        return false;
    };
    juce::var v;
    if (juce::JSON::parse (json, v).failed() || v.getDynamicObject() == nullptr) return fail ("It is not a theme file (JSON)");
    Skin s;
    s.name = v["name"].toString().trim();
    if (s.name.isEmpty()) return fail ("The theme has no name");
    if (! readEnum (v["accents"], s.accents)) return fail ("accents: keep, tint, palette or mono");
    if (v.hasProperty ("tint") && ! readColour (v["tint"], s.tint)) return fail ("tint: a colour like #33ff66");
    s.tintAmount = (float) juce::jlimit (0.0, 1.0, (double) v.getProperty ("tintAmount", 0.0));
    if (auto* c = v["colours"].getDynamicObject())
        for (auto& p : c->getProperties())
        {
            juce::Colour x;
            if (! readColour (p.value, x)) return fail ("colours." + p.name.toString() + ": a colour like #33ff66");
            if (std::find (colourNames().begin(), colourNames().end(), p.name.toString()) == colourNames().end()) return fail ("No colour is called " + p.name.toString());
            s.colours[p.name.toString()] = x;
        }
    s.font = v["font"].toString();
    s.fontScale = (float) juce::jlimit (0.7, 1.6, (double) v.getProperty ("fontScale", 1.0));
    if (! readEnum (v["knob"], s.knob)) return fail ("knob: ring, flat, pixel, chrome or dial");
    if (! readEnum (v["fader"], s.fader)) return fail ("fader: slot, pixel, chrome or vintage");
    if (! readEnum (v["panel"], s.panel)) return fail ("panel: gloss, flat, pixel, bubble or metal");
    if (! readEnum (v["corners"], s.corners)) return fail ("corners: cut, square or round");
    if (! readEnum (v["texture"], s.texture)) return fail ("texture: none, scanlines, brushed, pixels or noise");
    if (! readEnum (v["meter"], s.meter)) return fail ("meter: bar, leds or blocks");
    s.textureStrength = (float) juce::jlimit (0.0, 1.0, (double) v.getProperty ("textureStrength", 0.3));
    s.horizon = (bool) v.getProperty ("horizon", true);
    s.scanlines = (bool) v.getProperty ("scanlines", false);
    s.hex = (bool) v.getProperty ("hex", false);
    if (auto* a = v["palette"].getArray())
        for (auto& x : *a)
        {
            juce::Colour c;
            if (! readColour (x, c)) return fail ("palette: colours like #33ff66");
            if (s.palette.size() < 64) s.palette.push_back (c.getARGB());
        }
    out = std::move (s);
    return true;
}

juce::String skinToJson (const Skin& s)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("name", s.name);
    o->setProperty ("accents", enumName (s.accents));
    o->setProperty ("tint", colourText (s.tint));
    o->setProperty ("tintAmount", s.tintAmount);
    auto* c = new juce::DynamicObject();
    for (auto& n : colourNames())
        if (auto it = s.colours.find (n); it != s.colours.end()) c->setProperty (n, colourText (it->second));
    o->setProperty ("colours", juce::var (c));
    o->setProperty ("font", s.font);
    o->setProperty ("fontScale", s.fontScale);
    o->setProperty ("knob", enumName (s.knob));
    o->setProperty ("fader", enumName (s.fader));
    o->setProperty ("panel", enumName (s.panel));
    o->setProperty ("corners", enumName (s.corners));
    o->setProperty ("texture", enumName (s.texture));
    o->setProperty ("textureStrength", s.textureStrength);
    o->setProperty ("meter", enumName (s.meter));
    o->setProperty ("horizon", s.horizon);
    o->setProperty ("scanlines", s.scanlines);
    o->setProperty ("hex", s.hex);
    juce::Array<juce::var> p;
    for (auto x : s.palette) p.add (colourText (juce::Colour (x)));
    o->setProperty ("palette", p);
    return juce::JSON::toString (juce::var (o));
}

// Six of Loopblade's own: as it came, and five from other times. Their own colours and shapes, no one else's.
const std::vector<std::pair<juce::String, juce::String>>& builtInSkins()
{
    static const std::vector<std::pair<juce::String, juce::String>> all {
        { "Blade", R"({ "name": "Blade", "accents": "keep" })" },
        { "Pixel",
          R"({ "name": "Pixel", "accents": "palette", "font": "Press Start 2P|Fixedsys|Lucida Console|Consolas", "fontScale": 0.9,
              "knob": "pixel", "fader": "pixel", "panel": "pixel", "corners": "square", "texture": "pixels", "textureStrength": 0.35, "meter": "blocks",
              "horizon": false,
              "palette": [ "#000000", "#1d2b53", "#7e2553", "#008751", "#ab5236", "#5f574f", "#c2c3c7", "#fff1e8",
                           "#ff004d", "#ffa300", "#ffec27", "#00e436", "#29adff", "#83769c", "#ff77a8", "#ffccaa" ],
              "colours": { "accent": "#29adff", "text": "#fff1e8", "textSoft": "#c2c3c7", "ink": "#fff1e8", "inkSoft": "#c2c3c7",
                           "panel": "#1d2b53", "panelDark": "#000000", "panelLight": "#5f574f", "card": "#1d2b53", "silver": "#000000",
                           "warn": "#ffa300", "bad": "#ff004d" } })" },
        { "Tracker",
          R"({ "name": "Tracker", "accents": "tint", "tint": "#3a6cff", "tintAmount": 0.55, "font": "Consolas|Lucida Console|Courier New",
              "knob": "flat", "fader": "slot", "panel": "flat", "corners": "square", "texture": "none", "meter": "blocks", "horizon": false, "hex": true,
              "palette": [ "#5fd7ff", "#87ff87", "#ffd75f", "#ff8787", "#d787ff", "#87d7d7", "#ffaf5f", "#afafff" ],
              "colours": { "accent": "#5fd7ff", "silver": "#000a3c", "backTop": "#00145a", "backBottom": "#000a2e", "panel": "#00106a", "panelDark": "#000a46",
                           "panelLight": "#2a3c9a", "card": "#000e52", "text": "#e0e8ff", "textSoft": "#8fa0e0", "ink": "#e0e8ff", "inkSoft": "#8fa0e0",
                           "deep": "#00082e", "night": "#000a3c", "row": "#000f5a", "rowDark": "#000a46", "frame": "#2a3c9a", "metal": "#26389a",
                           "tab": "#2a3c9a" } })" },
        { "Chrome",
          R"({ "name": "Chrome", "accents": "tint", "tint": "#cfe3ff", "tintAmount": 0.25, "font": "Trebuchet MS|Segoe UI", "fontScale": 1.02,
              "knob": "chrome", "fader": "chrome", "panel": "bubble", "corners": "round", "texture": "none", "meter": "bar", "horizon": false,
              "palette": [ "#4fb3ff", "#9b7bff", "#ff7bd5", "#7dffcf", "#ffd36b", "#ff8a6b", "#b9f06b", "#6be3ff" ],
              "colours": { "accent": "#3ab0ff", "silver": "#c9d6e3", "backTop": "#e9f1fa", "backBottom": "#9fb3c8", "panel": "#3d5470", "panelDark": "#24364c",
                           "panelLight": "#8aa4c0", "card": "#c0e2ecf7", "text": "#f4f9ff", "textSoft": "#c3d4e6", "ink": "#122033", "inkSoft": "#3e5470",
                           "metal": "#8aa4c0", "tab": "#6f8aa8", "frame": "#7d97b3", "glass": "#2c3e55", "glow": "#9b7bff" } })" },
        { "Rack",
          R"({ "name": "Rack", "accents": "tint", "tint": "#ff9a2e", "tintAmount": 0.3, "font": "Arial Narrow|Bahnschrift|Segoe UI",
              "knob": "dial", "fader": "vintage", "panel": "metal", "corners": "square", "texture": "brushed", "textureStrength": 0.45, "meter": "leds",
              "horizon": false,
              "palette": [ "#ff9a2e", "#e8d04a", "#7fd34a", "#4ac0d3", "#d34a4a", "#b07ad3", "#d3a17a", "#9aa6ad" ],
              "colours": { "accent": "#ff9a2e", "silver": "#2a2d30", "backTop": "#4a4e52", "backBottom": "#2a2d30", "panel": "#3a3e42", "panelDark": "#1e2023",
                           "panelLight": "#6a6f75", "card": "#d0303336", "text": "#f2efe6", "textSoft": "#b9b4a8", "ink": "#f2efe6", "inkSoft": "#b9b4a8",
                           "metal": "#7a8087", "tab": "#5c6167", "frame": "#5c6167", "glass": "#2a2d30", "knobBack": "#111214" } })" },
        { "CRT",
          R"({ "name": "CRT", "accents": "mono", "tint": "#33ff66", "font": "Lucida Console|Consolas|Courier New",
              "knob": "flat", "fader": "slot", "panel": "flat", "corners": "square", "texture": "scanlines", "textureStrength": 0.4, "meter": "blocks",
              "horizon": false, "scanlines": true,
              "palette": [ "#33ff66", "#22cc55", "#66ff99", "#19a347", "#99ffbb", "#2ee65c" ] })" },
        { "CRT amber",
          R"({ "name": "CRT amber", "accents": "mono", "tint": "#ffb000", "font": "Lucida Console|Consolas|Courier New",
              "knob": "flat", "fader": "slot", "panel": "flat", "corners": "square", "texture": "scanlines", "textureStrength": 0.4, "meter": "blocks",
              "horizon": false, "scanlines": true,
              "palette": [ "#ffb000", "#cc8c00", "#ffc84d", "#a37000", "#ffd98a", "#e69e00" ] })" },
    };
    return all;
}

namespace
{
juce::File& folderHeld()
{
    static juce::File f;
    return f;
}
juce::Time& loadedTime()
{
    static juce::Time t;
    return t;
}
}

void setThemeFolder (const juce::File& f)
{
    folderHeld() = f;
    f.createDirectory();
    for (auto& [name, json] : builtInSkins())
        if (const auto file = themeFile (name); ! file.existsAsFile())
        {
            // written out tidily, so it is easy to change
            Skin s;
            if (parseSkin (json, s)) file.replaceWithText (skinToJson (s));
        }
}

juce::File themeFolder()
{
    return folderHeld();
}

juce::File themeFile (const juce::String& name)
{
    return folderHeld().getChildFile (juce::File::createLegalFileName (name) + ".json");
}

juce::StringArray themeNames()
{
    juce::StringArray out;
    for (auto& [name, json] : builtInSkins()) out.add (name);
    if (folderHeld() != juce::File())
    {
        juce::StringArray own;
        for (auto& f : folderHeld().findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            Skin s;
            if (parseSkin (f.loadFileAsString(), s) && ! out.contains (s.name)) own.add (s.name);
        }
        own.sort (true);
        out.addArray (own);
    }
    return out;
}

bool loadTheme (const juce::String& name, juce::String* error)
{
    Skin s;
    const auto f = themeFile (name);
    bool ok = false;
    if (f.existsAsFile())
    {
        ok = parseSkin (f.loadFileAsString(), s, error);
        loadedTime() = f.getLastModificationTime();
    }
    if (! ok)
        for (auto& [n, json] : builtInSkins())
            if (n == name)
            {
                if (error != nullptr && f.existsAsFile()) *error = "The file of " + name + " has a mistake: " + *error + ". Loopblade's own is used";
                ok = parseSkin (json, s);
            }
    if (! ok) return false;
    skin() = std::move (s);
    applyTheme();
    return true;
}

bool saveTheme (const Skin& s)
{
    if (folderHeld() == juce::File() || s.name.trim().isEmpty()) return false;
    const auto ok = themeFile (s.name).replaceWithText (skinToJson (s));
    loadedTime() = themeFile (s.name).getLastModificationTime();
    return ok;
}

juce::Time themeLoadedFileTime()
{
    return loadedTime();
}

// ================================================================ colours
namespace col
{
juce::Colour themed (juce::Colour c)
{
    const auto& s = skin();
    if (theme().highContrast) return c;
    switch (s.accents)
    {
        case Skin::Accents::keep: return c;
        case Skin::Accents::tint: return c.interpolatedWith (s.tint.withAlpha (c.getFloatAlpha()), s.tintAmount * (0.35f + 0.65f * c.getSaturation()));
        case Skin::Accents::palette:
        {
            if (s.palette.empty()) return c;
            // the nearest of a limited palette, by how far apart the eye finds them
            juce::Colour best = c;
            float least = 1e9f;
            for (auto p : s.palette)
            {
                const juce::Colour q (p);
                const float dr = c.getFloatRed() - q.getFloatRed(), dg = c.getFloatGreen() - q.getFloatGreen(), db = c.getFloatBlue() - q.getFloatBlue();
                const float d = 0.3f * dr * dr + 0.59f * dg * dg + 0.11f * db * db;
                if (d < least)
                {
                    least = d;
                    best = q;
                }
            }
            return best.withAlpha (c.getFloatAlpha());
        }
        case Skin::Accents::mono:
        {
            // one phosphor: how bright it is, in the theme's colour
            const float y = 0.2126f * c.getFloatRed() + 0.7152f * c.getFloatGreen() + 0.0722f * c.getFloatBlue();
            const float lift = juce::jlimit (0.0f, 1.0f, 0.06f + y * 1.15f);
            return juce::Colours::black.interpolatedWith (s.tint, lift).interpolatedWith (juce::Colours::white, std::max (0.0f, y - 0.85f) * 1.2f).withAlpha (c.getFloatAlpha());
        }
    }
    return c;
}
juce::Colour themed (juce::uint32 argb)
{
    return themed (juce::Colour (argb));
}
}

// JUCE keeps a component's own colours with it as "jcclr_" and the id in hexadecimal; the colour they came from goes beside them
void setThemedColour (juce::Component& c, int id, juce::uint32 argb)
{
    c.getProperties().set ("lbclr_" + juce::String::toHexString (id), (int) argb);
    c.setColour (id, col::themed (argb));
}

juce::Colour themeColour (const juce::String& n)
{
    if (n == "accent") return col::green;
    if (auto* c = token (n)) return *c;
    return {};
}

void drawMeterFill (juce::Graphics& g, juce::Rectangle<float> r, float f, bool vertical)
{
    f = juce::jlimit (0.0f, 1.0f, f);
    const auto& s = skin();
    if (s.meter == Skin::Meter::bar || theme().highContrast)
    {
        const auto lit = vertical ? r.withTop (r.getBottom() - r.getHeight() * f) : r.withWidth (r.getWidth() * f);
        juce::ColourGradient grad (col::green, r.getX(), r.getBottom(), col::bad, vertical ? r.getX() : r.getRight(), vertical ? r.getY() : r.getBottom(), false);
        grad.addColour (0.6, col::greenLight);
        grad.addColour (0.78, col::warn);
        g.setGradientFill (grad);
        g.fillRect (lit);
        return;
    }
    // LEDs or blocks: a lamp for each step, lit up to the level, the rest dark
    const auto at = [] (float t) { return t < 0.6f ? col::green : t < 0.78f ? col::greenLight : t < 0.92f ? col::warn : col::bad; };
    const bool leds = s.meter == Skin::Meter::leds;
    const float across = vertical ? r.getWidth() : r.getHeight(), length = vertical ? r.getHeight() : r.getWidth();
    const float step = leds ? std::max (4.0f, across + 1.5f) : std::max (3.0f, across * 0.6f + 2.0f);
    const int n = std::max (1, (int) (length / step));
    for (int i = 0; i < n; ++i)
    {
        const float t = ((float) i + 0.5f) / (float) n;
        const bool on = t <= f;
        auto cell = vertical ? juce::Rectangle<float> (r.getX(), r.getBottom() - (float) (i + 1) * step, across, step)
                             : juce::Rectangle<float> (r.getX() + (float) i * step, r.getY(), step, across);
        cell = cell.reduced (vertical ? 0.0f : 0.75f, vertical ? 0.75f : 0.0f);
        const auto c = at (t);
        g.setColour (on ? c : c.withAlpha (0.12f));
        if (! leds)
        {
            g.fillRect (cell);
            continue;
        }
        const float d = std::min (cell.getWidth(), cell.getHeight());
        g.fillEllipse (cell.withSizeKeepingCentre (d, d));
        if (on)
        {
            g.setColour (col::white.withAlpha (0.35f));      // the glint of a lamp
            g.fillEllipse (cell.withSizeKeepingCentre (d * 0.4f, d * 0.4f).translated (-d * 0.12f, -d * 0.12f));
        }
    }
}

std::vector<juce::Colour> themeTokens()
{
    std::vector<juce::Colour> out { col::green, col::greenDark, col::greenLight };
    for (auto& n : colourNames())
        if (auto* c = token (n)) out.push_back (*c);
    return out;
}

void recolourTree (juce::Component& root, const std::vector<juce::Colour>& was)
{
    const auto now = themeTokens();
    if (was.size() != now.size()) return;
    // by red, green and blue: the same name is more or less see-through in places. Where two names had the same colour and only
    // one of them changed, it stays: which one a control was given cannot be told
    std::map<juce::uint32, juce::uint32> to;
    for (size_t i = 0; i < was.size(); ++i)
    {
        const auto from = was[i].getARGB() & 0xffffffu, into = now[i].getARGB() & 0xffffffu;
        if (auto [it, fresh] = to.emplace (from, into); ! fresh && it->second != into && into == from) it->second = from;
    }
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
    {
        std::vector<std::pair<int, juce::Colour>> changes;
        const auto& props = c.getProperties();
        for (int i = 0; i < props.size(); ++i)
        {
            const auto name = props.getName (i).toString();
            if (name.startsWith ("lbclr_"))
                changes.push_back ({ name.substring (6).getHexValue32(), col::themed ((juce::uint32) (int) props.getValueAt (i)) });
            else if (name.startsWith ("jcclr_") && ! props.contains (juce::Identifier ("lbclr_" + name.substring (6))))
            {
                const auto old = (juce::uint32) (int) props.getValueAt (i);
                if (const auto it = to.find (old & 0xffffffu); it != to.end() && it->second != (old & 0xffffffu))
                    changes.push_back ({ name.substring (6).getHexValue32(), juce::Colour ((old & 0xff000000u) | it->second) });
            }
        }
        for (auto& [id, colour] : changes) c.setColour (id, colour);
        for (auto* child : c.getChildren()) walk (*child);
    };
    walk (root);
}

juce::String readout (int v, int digits)
{
    return skin().hex ? juce::String::toHexString (v).toUpperCase().paddedLeft ('0', digits) : juce::String (v).paddedLeft ('0', digits);
}

const std::vector<Accent>& accents()
{
    static const std::vector<Accent> a { { "Cyan", 0xff00e5ff },    { "Blue", 0xff2f7bff },  { "Amber", 0xffffa31a },  { "Violet", 0xffa64dff },
                                         { "Magenta", 0xffff2bd6 }, { "Green", 0xff22ff9c }, { "Yellow", 0xfff2f500 }, { "Steel", 0xff9fb4c8 } };
    return a;
}

void applyTheme()
{
    const auto& t = theme();
    const juce::Colour base (accents()[(size_t) juce::jlimit (0, (int) accents().size() - 1, t.accent)].colour);
    col::green = base;
    col::greenDark = base.withMultipliedBrightness (0.45f);
    col::greenLight = base.interpolatedWith (juce::Colours::white, 0.35f);
    col::silver = juce::Colour (t.darkMode ? 0xff0d1118 : 0xffd3dae1);
    col::silverDark = juce::Colour (0xff62758a);
    col::ink = juce::Colour (t.darkMode ? 0xffe9f4ff : 0xff10161d);
    col::inkSoft = juce::Colour (t.darkMode ? 0xff8fa6bd : 0xff4a5866);
    col::card = juce::Colour (t.darkMode ? 0xb0080c12 : 0xa0ffffff);
    col::text = juce::Colour (0xffe9f4ff);
    col::textSoft = juce::Colour (0xff8fa6bd);
    col::panel = juce::Colour (0xff0e141c);
    col::panelDark = juce::Colour (0xff070a0f);
    col::panelLight = juce::Colour (0xff2a3848);
    col::warn = juce::Colour (0xffffb000);
    col::bad = juce::Colour (0xffff2e4c);
    // what used to be written into the drawing
    col::white = juce::Colours::white;
    col::black = juce::Colours::black;
    col::deep = juce::Colour (0xff05080c);
    col::night = juce::Colour (0xff05080d);
    col::glass = juce::Colour (0xff070b11);
    col::frame = juce::Colour (0xff2a3848);
    col::tab = juce::Colour (0xff44566b);
    col::metal = juce::Colour (0xff4f647a);
    col::handle = juce::Colour (0xff8aa0b8);
    col::knobBack = juce::Colour (0xff1a2430);
    col::capTop = juce::Colour (0xff2b3846);
    col::capBottom = juce::Colour (0xff080b10);
    col::capEdge = juce::Colour (0xff50657b);
    col::row = juce::Colour (0xff11171f);
    col::rowDark = juce::Colour (0xff0a0e13);
    col::backTop = juce::Colour (t.darkMode ? 0xff0b0f16 : 0xffe4eaf0);
    col::backBottom = juce::Colour (t.darkMode ? 0xff04060a : 0xffb4c0cb);
    col::glow = juce::Colour (0xffff2bd6);
    // the theme: what it does not say is brought into it like everything else; what it says, as it says
    const auto& s = skin();
    for (auto& n : colourNames())
        if (auto* c = token (n)) *c = col::themed (*c);
    col::green = col::themed (col::green);
    col::greenDark = col::themed (col::greenDark);
    col::greenLight = col::themed (col::greenLight);
    for (auto& [n, c] : s.colours)
        if (n == "accent")
        {
            col::green = c;
            col::greenDark = c.withMultipliedBrightness (0.45f);
            col::greenLight = c.interpolatedWith (juce::Colours::white, 0.35f);
        }
        else if (auto* x = token (n))
            *x = c;
    setPalette (s.palette);
    if (t.highContrast)
    {
        col::ink = t.darkMode ? juce::Colours::white : juce::Colours::black;
        col::inkSoft = col::ink;
        col::text = col::textSoft = juce::Colours::white;
        col::panel = col::panelDark = juce::Colours::black;
        col::silver = t.darkMode ? juce::Colours::black : juce::Colours::white;
        col::card = t.darkMode ? juce::Colours::black : juce::Colours::white;
        col::greenLight = juce::Colour (0xffffff40);
    }
}

juce::Font uiFont (float h, bool bold)
{
    // the theme's own letters when this computer has them; otherwise a technical, narrow face that has come with Windows
    static const juce::StringArray installed = juce::Font::findAllTypefaceNames();
    static juce::String asked, face;
    if (skin().font != asked || face.isEmpty())
    {
        asked = skin().font;
        face = installed.contains ("Bahnschrift") ? "Bahnschrift" : "Segoe UI";
        for (auto& f : juce::StringArray::fromTokens (asked, "|", ""))
            if (installed.contains (f.trim()))
            {
                face = f.trim();
                break;
            }
    }
    return juce::Font (juce::FontOptions (face, h * theme().textScale * skin().fontScale, bold || theme().boldText ? juce::Font::bold : juce::Font::plain));
}

juce::Path cutCorners (juce::Rectangle<float> r, float cut)
{
    cut = std::min ({ cut, r.getHeight() * 0.45f, r.getWidth() * 0.45f });
    juce::Path p;
    if (skin().corners == Skin::Corners::square)
    {
        p.addRectangle (r);
        return p;
    }
    if (skin().corners == Skin::Corners::round)
    {
        p.addRoundedRectangle (r, std::min (r.getHeight() * 0.5f, cut * 1.6f));
        return p;
    }
    p.startNewSubPath (r.getX() + cut, r.getY());
    p.lineTo (r.getRight(), r.getY());
    p.lineTo (r.getRight(), r.getBottom() - cut);
    p.lineTo (r.getRight() - cut, r.getBottom());
    p.lineTo (r.getX(), r.getBottom());
    p.lineTo (r.getX(), r.getY() + cut);
    p.closeSubPath();
    return p;
}

void drawBackdrop (juce::Graphics& g, juce::Rectangle<int> b, juce::Colour accent)
{
    const auto r = b.toFloat();
    if (theme().highContrast)
    {
        g.setColour (col::silver);
        g.fillRect (r);
        return;
    }
    const bool dark = theme().darkMode;
    const auto& s = skin();
    accent = col::themed (accent);
    g.setGradientFill (juce::ColourGradient (col::backTop, r.getX(), r.getY(), col::backBottom, r.getX(), r.getBottom(), false));
    g.fillRect (r);
    const float glow = theme().glossiness;
    g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.16f * glow), r.getRight(), r.getBottom(), accent.withAlpha (0.0f), r.getX() + r.getWidth() * 0.35f,
                                             r.getY() + r.getHeight() * 0.3f, true));
    g.fillRect (r);
    g.setGradientFill (juce::ColourGradient (col::glow.withAlpha (0.07f * glow), r.getX(), r.getY(), juce::Colours::transparentBlack, r.getX() + r.getWidth() * 0.4f,
                                             r.getY() + r.getHeight() * 0.7f, true));
    g.fillRect (r);
    // the theme's texture
    const float strength = s.textureStrength;
    switch (s.texture)
    {
        case Skin::Texture::none: break;
        case Skin::Texture::scanlines:
            g.setColour (col::black.withAlpha (0.35f * strength));
            for (float y = r.getY(); y < r.getBottom(); y += 3) g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
            break;
        case Skin::Texture::brushed:
        {
            // fine lines of metal, the same every time
            juce::Random rnd (7);
            for (float y = r.getY(); y < r.getBottom(); y += 1.5f)
            {
                g.setColour ((rnd.nextBool() ? col::white : col::black).withAlpha (0.05f * strength + 0.05f * strength * rnd.nextFloat()));
                const float x0 = r.getX() + rnd.nextFloat() * r.getWidth() * 0.3f;
                g.fillRect (x0, y, r.getWidth() * (0.4f + 0.6f * rnd.nextFloat()), 1.0f);
            }
            break;
        }
        case Skin::Texture::pixels:
            g.setColour (col::black.withAlpha (0.4f * strength));
            for (float x = r.getX(); x < r.getRight(); x += 4) g.fillRect (x, r.getY(), 1.0f, r.getHeight());
            for (float y = r.getY(); y < r.getBottom(); y += 4) g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
            break;
        case Skin::Texture::noise:
        {
            juce::Random rnd (11);
            const int n = (int) (r.getWidth() * r.getHeight() / 60);
            for (int i = 0; i < n && i < 40000; ++i)
            {
                g.setColour ((rnd.nextBool() ? col::white : col::black).withAlpha (0.08f * strength));
                g.fillRect (r.getX() + rnd.nextFloat() * r.getWidth(), r.getY() + rnd.nextFloat() * r.getHeight(), 1.0f, 1.0f);
            }
            break;
        }
    }
    if (! s.horizon) return;
    // a floor of lines running to the horizon
    const auto ink = dark ? accent : col::black;
    const float horizon = r.getY() + r.getHeight() * 0.62f, depth = r.getBottom() - horizon;
    for (int i = -14; i <= 14; ++i)
    {
        g.setColour (ink.withAlpha (0.05f));
        g.drawLine (r.getCentreX() + (float) i * r.getWidth() * 0.018f, horizon, r.getCentreX() + (float) i * r.getWidth() * 0.11f, r.getBottom(), 1);
    }
    for (int i = 0; i < 9; ++i)
    {
        const float f = (float) i / 8;
        g.setColour (ink.withAlpha (0.02f + 0.06f * f));
        g.drawHorizontalLine ((int) (horizon + depth * f * f), r.getX(), r.getRight());
    }
}

// The one panel everything is made of: cut corners, dark glass, an edge of light.
void drawGloss (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour c, bool lit)
{
    c = col::themed (c);
    const float alpha = c.getFloatAlpha();
    if (theme().highContrast)
    {
        g.setColour (c.getPerceivedBrightness() > 0.55f ? c.darker (0.9f) : c);
        g.fillRect (r);
        g.setColour (lit ? col::greenLight : juce::Colours::white);
        g.drawRect (r, lit ? 2.5f : 1.0f);
        return;
    }
    const auto shape = cutCorners (r.reduced (0.5f), std::max (2.0f, radius * 0.75f));
    const auto solid = c.withAlpha (1.0f), base = col::glass;
    switch (skin().panel)
    {
        case Skin::Panel::gloss: break;
        case Skin::Panel::flat:
            // one colour and a thin line, nothing shines
            g.setColour (base.interpolatedWith (solid, lit ? 0.55f : 0.32f).withAlpha (alpha));
            g.fillPath (shape);
            g.setColour (solid.withAlpha (alpha * (lit ? 1.0f : 0.6f)));
            g.strokePath (shape, juce::PathStrokeType (lit ? 1.5f : 1.0f));
            return;
        case Skin::Panel::pixel:
        {
            // chunky: a solid block, a hard light edge, a hard shadow
            const auto box = r.reduced (1).toNearestInt().toFloat();
            g.setColour (col::black.withAlpha (alpha));
            g.fillRect (box.translated (2, 2));
            g.setColour (base.interpolatedWith (solid, lit ? 0.75f : 0.45f).withAlpha (alpha));
            g.fillRect (box);
            g.setColour (solid.interpolatedWith (col::white, lit ? 0.5f : 0.2f).withAlpha (alpha));
            g.fillRect (box.withHeight (2));
            g.fillRect (box.withWidth (2));
            return;
        }
        case Skin::Panel::bubble:
        {
            // round and glassy: the light caught in the top half
            g.setGradientFill (juce::ColourGradient (solid.interpolatedWith (col::white, 0.25f).withAlpha (alpha), 0, r.getY(), solid.withMultipliedBrightness (0.6f).withAlpha (alpha),
                                                     0, r.getBottom(), false));
            g.fillPath (shape);
            auto shine = r.reduced (r.getHeight() * 0.12f, r.getHeight() * 0.08f).withHeight (r.getHeight() * 0.42f);
            g.setGradientFill (juce::ColourGradient (col::white.withAlpha (0.55f * alpha * theme().glossiness), 0, shine.getY(), col::white.withAlpha (0.05f * alpha), 0,
                                                     shine.getBottom(), false));
            g.fillRoundedRectangle (shine, shine.getHeight() * 0.5f);
            g.setColour (solid.interpolatedWith (col::white, lit ? 0.6f : 0.3f).withAlpha (alpha));
            g.strokePath (shape, juce::PathStrokeType (lit ? 1.8f : 1.1f));
            return;
        }
        case Skin::Panel::metal:
        {
            // brushed metal plate, lit from the top left, with its colour as a lamp along the edge
            g.setGradientFill (juce::ColourGradient (col::metal.interpolatedWith (col::white, 0.15f).withAlpha (alpha), r.getX(), r.getY(),
                                                     col::metal.withMultipliedBrightness (0.55f).withAlpha (alpha), r.getRight(), r.getBottom(), false));
            g.fillPath (shape);
            g.setColour (col::white.withAlpha (0.25f * alpha));
            g.drawLine (r.getX() + 1, r.getY() + 1, r.getRight() - 1, r.getY() + 1, 1);
            g.setColour (col::black.withAlpha (0.45f * alpha));
            g.drawLine (r.getX() + 1, r.getBottom() - 1, r.getRight() - 1, r.getBottom() - 1, 1);
            g.setColour (solid.withAlpha (alpha * (lit ? 1.0f : 0.55f)));
            g.fillRect (r.getX() + 3, r.getBottom() - 4, r.getWidth() - 6, lit ? 3.0f : 2.0f);
            return;
        }
    }
    // greys stay quiet; colours shine
    const float strength = (0.17f + 0.40f * c.getSaturation()) * (lit ? 1.45f : 1.0f);
    g.setGradientFill (juce::ColourGradient (base.interpolatedWith (solid, std::min (0.85f, strength * 1.15f)).withAlpha (alpha), 0, r.getY(),
                                             base.interpolatedWith (solid, strength * 0.55f).withAlpha (alpha), 0, r.getBottom(), false));
    g.fillPath (shape);
    if (r.getHeight() > 14 && r.getWidth() > 14)
    {
        // a hard line of light along the top
        g.setColour (solid.interpolatedWith (col::white, 0.35f).withAlpha (alpha * (lit ? 0.75f : 0.32f) * theme().glossiness));
        g.fillRect (r.getX() + std::max (3.0f, radius), r.getY() + 1, r.getWidth() - std::max (3.0f, radius) - 2, 1.0f);
    }
    if (lit)
    {
        g.setColour (solid.withAlpha (0.22f * theme().glossiness * alpha));
        g.strokePath (shape, juce::PathStrokeType (4.0f));
    }
    g.setColour (solid.interpolatedWith (col::white, lit ? 0.35f : 0.05f).withAlpha (alpha * (lit ? 1.0f : 0.45f + 0.4f * c.getSaturation())));
    g.strokePath (shape, juce::PathStrokeType (lit ? 1.6f : 1.0f));
}

void drawInset (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    g.setGradientFill (juce::ColourGradient (col::panelDark, 0, r.getY(), col::panel, 0, r.getBottom(), false));
    const auto shape = cutCorners (r.reduced (0.5f), std::max (3.0f, radius));
    g.fillPath (shape);
    g.setColour (theme().highContrast ? juce::Colours::white : col::green.withAlpha (0.28f));
    g.strokePath (shape, juce::PathStrokeType (1.0f));
    if (! theme().highContrast && r.getWidth() > 120)
    {
        // two bright brackets
        g.setColour (col::green.withAlpha (0.8f * theme().glossiness));
        g.fillRect (r.getRight() - 26, r.getY(), 26.0f, 2.0f);
        g.fillRect (r.getX(), r.getBottom() - 2, 26.0f, 2.0f);
    }
}

void drawFocus (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    const auto shape = cutCorners (r, std::max (3.0f, radius));
    for (int i = 3; i >= 1; --i)
    {
        g.setColour (col::greenLight.withAlpha (0.16f));
        g.strokePath (shape, juce::PathStrokeType (theme().focusWidth + (float) i * 2.5f));
    }
    g.setColour (col::greenLight);
    g.strokePath (shape, juce::PathStrokeType (theme().focusWidth));
}

// A sword, point up, through a ring.
void drawSymbol (juce::Graphics& g, juce::Rectangle<float> r, bool backing)
{
    const float s = std::min (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (s, s);
    const auto at = [&] (float x, float y) { return juce::Point<float> (r.getX() + x * s, r.getY() + y * s); };
    const auto shape = [&] (std::initializer_list<juce::Point<float>> points)
    {
        juce::Path p;
        bool first = true;
        for (auto q : points)
        {
            first ? p.startNewSubPath (at (q.x, q.y)) : p.lineTo (at (q.x, q.y));
            first = false;
        }
        p.closeSubPath();
        return p;
    };
    const juce::Colour cyan = col::themed (0xff00e5ff), magenta = col::themed (0xffff2bd6), night = col::night;
    const auto ring = juce::Rectangle<float> (s * 0.78f, s * 0.78f).withCentre (at (0.5f, 0.5f));
    if (backing)
    {
        g.setGradientFill (juce::ColourGradient (col::themed (0xff14202e), r.getCentreX(), ring.getY(), night, r.getCentreX(), ring.getBottom(), false));
        g.fillEllipse (ring.expanded (s * 0.02f));
    }
    // the ring, with a light behind it
    g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.28f), ring.getX(), ring.getY(), magenta.withAlpha (0.28f), ring.getRight(), ring.getBottom(), false));
    g.drawEllipse (ring, s * 0.11f);
    g.setGradientFill (juce::ColourGradient (cyan, ring.getX(), ring.getY(), magenta, ring.getRight(), ring.getBottom(), false));
    g.drawEllipse (ring, s * 0.052f);
    if (s >= 40)
    {
        g.setColour (col::white.withAlpha (0.16f));
        g.drawEllipse (ring.reduced (s * 0.075f), std::max (0.7f, s * 0.008f));
    }
    const auto left = shape ({ { 0.5f, 0.02f }, { 0.5f, 0.66f }, { 0.458f, 0.66f }, { 0.458f, 0.14f } }),
               right = shape ({ { 0.5f, 0.02f }, { 0.542f, 0.14f }, { 0.542f, 0.66f }, { 0.5f, 0.66f } });
    const auto guard =
        shape ({ { 0.25f, 0.60f }, { 0.345f, 0.655f }, { 0.655f, 0.655f }, { 0.75f, 0.60f }, { 0.69f, 0.698f }, { 0.55f, 0.715f }, { 0.45f, 0.715f }, { 0.31f, 0.698f } });
    const auto grip = shape ({ { 0.464f, 0.72f }, { 0.536f, 0.72f }, { 0.53f, 0.86f }, { 0.47f, 0.86f } });
    const auto pommel = shape ({ { 0.5f, 0.84f }, { 0.548f, 0.91f }, { 0.5f, 0.985f }, { 0.452f, 0.91f } });
    // it is cut out of the ring first
    juce::Path all;
    for (auto* p : { &left, &right, &guard, &grip, &pommel }) all.addPath (*p);
    g.setColour (night);
    g.strokePath (all, juce::PathStrokeType (s * 0.042f, juce::PathStrokeType::mitered));
    g.setColour (col::white);
    g.fillPath (left);
    g.setColour (col::themed (0xff9fc4dd));
    g.fillPath (right);
    g.setGradientFill (juce::ColourGradient (cyan, at (0.27f, 0.6f).x, 0, magenta, at (0.73f, 0.6f).x, 0, false));
    g.fillPath (guard);
    g.setColour (col::themed (0xffd9e6f0));
    g.fillPath (grip);
    if (s >= 48)
    {
        g.setColour (night);
        for (int i = 0; i < 3; ++i) g.drawLine ({ at (0.464f, 0.765f + 0.032f * (float) i), at (0.536f, 0.75f + 0.032f * (float) i) }, s * 0.011f);
    }
    g.setColour (magenta);
    g.fillPath (pommel);
}

juce::Image symbolImage (int size)
{
    // drawn large and brought down, so that small ones are clean
    juce::Image big (juce::Image::ARGB, size * 4, size * 4, true);
    {
        juce::Graphics g (big);
        // what is drawn depends on the size it will be seen at
        g.addTransform (juce::AffineTransform::scale (4));
        drawSymbol (g, juce::Rectangle<float> ((float) size, (float) size), true);
    }
    return big.rescaled (size, size, juce::Graphics::highResamplingQuality);
}

// Thin, straight and sharp.
void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour c)
{
    const float s = std::min (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (s, s);
    const auto pt = [&] (float fx, float fy) { return juce::Point<float> (r.getX() + fx * s, r.getY() + fy * s); };
    const float w = std::max (1.2f, s * 0.085f);
    const juce::PathStrokeType line (w, juce::PathStrokeType::mitered, juce::PathStrokeType::butt);
    const auto poly = [&] (std::initializer_list<juce::Point<float>> points, bool closed)
    {
        juce::Path p;
        bool first = true;
        for (auto q : points)
        {
            first ? p.startNewSubPath (pt (q.x, q.y)) : p.lineTo (pt (q.x, q.y));
            first = false;
        }
        if (closed) p.closeSubPath();
        return p;
    };
    const auto fill = [&] (std::initializer_list<juce::Point<float>> points) { g.fillPath (poly (points, true)); };
    const auto stroke = [&] (std::initializer_list<juce::Point<float>> points, bool closed = false) { g.strokePath (poly (points, closed), line); };
    g.setColour (c);
    switch (icon)
    {
        case Icon::play: fill ({ { 0.22f, 0.1f }, { 0.88f, 0.5f }, { 0.22f, 0.9f }, { 0.36f, 0.5f } }); break;
        case Icon::stop: fill ({ { 0.3f, 0.2f }, { 0.8f, 0.2f }, { 0.8f, 0.7f }, { 0.7f, 0.8f }, { 0.2f, 0.8f }, { 0.2f, 0.3f } }); break;
        case Icon::record:
            fill ({ { 0.5f, 0.14f }, { 0.76f, 0.25f }, { 0.86f, 0.5f }, { 0.76f, 0.75f }, { 0.5f, 0.86f }, { 0.24f, 0.75f }, { 0.14f, 0.5f }, { 0.24f, 0.25f } });
            break;
        case Icon::plug:
            stroke ({ { 0.34f, 0.06f }, { 0.34f, 0.3f } });
            stroke ({ { 0.66f, 0.06f }, { 0.66f, 0.3f } });
            fill ({ { 0.2f, 0.3f }, { 0.8f, 0.3f }, { 0.8f, 0.52f }, { 0.62f, 0.72f }, { 0.38f, 0.72f }, { 0.2f, 0.52f } });
            stroke ({ { 0.5f, 0.7f }, { 0.5f, 0.95f } });
            break;
        case Icon::note:
            fill ({ { 0.12f, 0.76f }, { 0.26f, 0.64f }, { 0.44f, 0.64f }, { 0.44f, 0.76f }, { 0.3f, 0.88f }, { 0.12f, 0.88f } });
            stroke ({ { 0.4f, 0.74f }, { 0.4f, 0.12f }, { 0.82f, 0.3f }, { 0.82f, 0.52f } });
            break;
        case Icon::grid:
            for (int i = 0; i < 4; ++i)
            {
                const float ox = 0.12f + 0.42f * (float) (i % 2), oy = 0.12f + 0.42f * (float) (i / 2);
                if (i == 0 || i == 3)
                    fill ({ { ox, oy }, { ox + 0.34f, oy }, { ox + 0.34f, oy + 0.34f }, { ox, oy + 0.34f } });
                else
                    stroke ({ { ox + 0.04f, oy + 0.04f }, { ox + 0.3f, oy + 0.04f }, { ox + 0.3f, oy + 0.3f }, { ox + 0.04f, oy + 0.3f } }, true);
            }
            break;
        case Icon::wave:
            stroke ({ { 0.03f, 0.5f }, { 0.2f, 0.5f }, { 0.32f, 0.14f }, { 0.48f, 0.88f }, { 0.64f, 0.26f }, { 0.76f, 0.62f }, { 0.83f, 0.5f }, { 0.97f, 0.5f } });
            break;
        case Icon::sliders:
            for (int i = 0; i < 3; ++i)
            {
                const float cx = 0.2f + 0.3f * (float) i, cy = i == 0 ? 0.34f : i == 1 ? 0.66f : 0.24f;
                stroke ({ { cx, 0.08f }, { cx, 0.92f } });
                fill ({ { cx - 0.13f, cy }, { cx, cy - 0.1f }, { cx + 0.13f, cy }, { cx, cy + 0.1f } });
            }
            break;
        case Icon::gear:
        {
            // six teeth, cut straight
            juce::Path p;
            for (int i = 0; i < 24; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * ((float) i - 0.5f) / 24, rad = i % 4 < 2 ? 0.47f : 0.34f;
                const auto q = pt (0.5f + std::sin (a) * rad, 0.5f - std::cos (a) * rad);
                i == 0 ? p.startNewSubPath (q) : p.lineTo (q);
            }
            p.closeSubPath();
            p.addPolygon (pt (0.5f, 0.5f), 6, s * 0.16f, 0);
            p.setUsingNonZeroWinding (false);
            g.fillPath (p);
            break;
        }
        case Icon::house:
            stroke ({ { 0.06f, 0.52f }, { 0.5f, 0.1f }, { 0.94f, 0.52f } });
            stroke ({ { 0.2f, 0.46f }, { 0.2f, 0.9f }, { 0.42f, 0.9f }, { 0.42f, 0.62f }, { 0.58f, 0.62f }, { 0.58f, 0.9f }, { 0.8f, 0.9f }, { 0.8f, 0.46f } });
            break;
        case Icon::people:
            for (int i = 0; i < 2; ++i)
            {
                const float o = i == 0 ? 0.3f : 0.7f;
                fill ({ { o, 0.12f }, { o + 0.13f, 0.22f }, { o + 0.13f, 0.36f }, { o, 0.46f }, { o - 0.13f, 0.36f }, { o - 0.13f, 0.22f } });
                fill ({ { o - 0.14f, 0.54f }, { o + 0.14f, 0.54f }, { o + 0.24f, 0.72f }, { o + 0.24f, 0.9f }, { o - 0.24f, 0.9f }, { o - 0.24f, 0.72f } });
            }
            break;
        case Icon::folder: stroke ({ { 0.08f, 0.84f }, { 0.08f, 0.18f }, { 0.38f, 0.18f }, { 0.5f, 0.32f }, { 0.92f, 0.32f }, { 0.92f, 0.84f } }, true); break;
        case Icon::star: fill ({ { 0.5f, 0.02f }, { 0.6f, 0.4f }, { 0.98f, 0.5f }, { 0.6f, 0.6f }, { 0.5f, 0.98f }, { 0.4f, 0.6f }, { 0.02f, 0.5f }, { 0.4f, 0.4f } }); break;
        case Icon::plus:
            stroke ({ { 0.5f, 0.1f }, { 0.5f, 0.9f } });
            stroke ({ { 0.1f, 0.5f }, { 0.9f, 0.5f } });
            break;
        case Icon::mic:
            fill ({ { 0.4f, 0.06f }, { 0.6f, 0.06f }, { 0.66f, 0.14f }, { 0.66f, 0.5f }, { 0.58f, 0.6f }, { 0.42f, 0.6f }, { 0.34f, 0.5f }, { 0.34f, 0.14f } });
            stroke ({ { 0.2f, 0.42f }, { 0.2f, 0.56f }, { 0.36f, 0.74f }, { 0.64f, 0.74f }, { 0.8f, 0.56f }, { 0.8f, 0.42f } });
            stroke ({ { 0.5f, 0.74f }, { 0.5f, 0.95f } });
            break;
        case Icon::loop:
            stroke ({ { 0.62f, 0.2f }, { 0.28f, 0.2f }, { 0.12f, 0.36f }, { 0.12f, 0.64f }, { 0.28f, 0.8f }, { 0.72f, 0.8f }, { 0.88f, 0.64f }, { 0.88f, 0.42f } });
            fill ({ { 0.58f, 0.02f }, { 0.88f, 0.2f }, { 0.58f, 0.38f } });
            break;
        case Icon::pad:
            stroke ({ { 0.24f, 0.26f },
                      { 0.76f, 0.26f },
                      { 0.94f, 0.46f },
                      { 0.88f, 0.8f },
                      { 0.74f, 0.8f },
                      { 0.64f, 0.64f },
                      { 0.36f, 0.64f },
                      { 0.26f, 0.8f },
                      { 0.12f, 0.8f },
                      { 0.06f, 0.46f } },
                    true);
            stroke ({ { 0.32f, 0.36f }, { 0.32f, 0.54f } });
            stroke ({ { 0.23f, 0.45f }, { 0.41f, 0.45f } });
            fill ({ { 0.68f, 0.36f }, { 0.77f, 0.45f }, { 0.68f, 0.54f }, { 0.59f, 0.45f } });
            break;
        case Icon::disk:
            stroke ({ { 0.1f, 0.1f }, { 0.72f, 0.1f }, { 0.9f, 0.28f }, { 0.9f, 0.9f }, { 0.1f, 0.9f } }, true);
            fill ({ { 0.3f, 0.1f }, { 0.66f, 0.1f }, { 0.66f, 0.34f }, { 0.3f, 0.34f } });
            stroke ({ { 0.28f, 0.9f }, { 0.28f, 0.58f }, { 0.72f, 0.58f }, { 0.72f, 0.9f } });
            break;
        case Icon::expand:
            stroke ({ { 0.1f, 0.36f }, { 0.1f, 0.1f }, { 0.36f, 0.1f } });
            stroke ({ { 0.64f, 0.1f }, { 0.9f, 0.1f }, { 0.9f, 0.36f } });
            stroke ({ { 0.9f, 0.64f }, { 0.9f, 0.9f }, { 0.64f, 0.9f } });
            stroke ({ { 0.36f, 0.9f }, { 0.1f, 0.9f }, { 0.1f, 0.64f } });
            break;
        case Icon::disc:
            stroke ({ { 0.34f, 0.06f }, { 0.66f, 0.06f }, { 0.94f, 0.34f }, { 0.94f, 0.66f }, { 0.66f, 0.94f }, { 0.34f, 0.94f }, { 0.06f, 0.66f }, { 0.06f, 0.34f } }, true);
            fill ({ { 0.5f, 0.38f }, { 0.62f, 0.5f }, { 0.5f, 0.62f }, { 0.38f, 0.5f } });
            stroke ({ { 0.5f, 0.38f }, { 0.5f, 0.1f } });
            break;
        case Icon::list:
            for (int i = 0; i < 3; ++i)
            {
                const float cy = 0.22f + 0.28f * (float) i;
                fill ({ { 0.06f, cy - 0.06f }, { 0.16f, cy }, { 0.06f, cy + 0.06f } });
                stroke ({ { 0.28f, cy }, { i == 1 ? 0.78f : 0.94f, cy } });
            }
            break;
    }
}
// ================================================================ look and feel
Look::Look()
{
    refreshColours();
}

void Look::refreshColours()
{
    using B = juce::TextButton;
    applyTheme();
    setColour (juce::ResizableWindow::backgroundColourId, col::silver);
    setColour (B::buttonColourId, col::metal);
    setColour (B::buttonOnColourId, col::green);
    setColour (B::textColourOffId, col::text);
    setColour (B::textColourOnId, col::white);
    setColour (juce::ComboBox::backgroundColourId, col::panel);
    setColour (juce::ComboBox::textColourId, col::text);
    setColour (juce::ComboBox::outlineColourId, col::panelLight);
    setColour (juce::ComboBox::arrowColourId, col::greenLight);
    setColour (juce::PopupMenu::backgroundColourId, theme().darkMode || theme().highContrast ? col::panelDark : col::silver);
    setColour (juce::PopupMenu::textColourId, col::ink);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, col::green);
    setColour (juce::PopupMenu::highlightedTextColourId, col::black);
    setColour (juce::TextEditor::backgroundColourId, col::panelDark);
    setColour (juce::TextEditor::textColourId, col::text);
    setColour (juce::TextEditor::outlineColourId, col::panelLight);
    setColour (juce::TextEditor::focusedOutlineColourId, col::green);
    setColour (juce::CaretComponent::caretColourId, col::greenLight);
    setColour (juce::Label::textColourId, col::ink);
    setColour (juce::ListBox::backgroundColourId, col::panelDark);
    setColour (juce::ListBox::textColourId, col::text);
    setColour (juce::ToggleButton::textColourId, col::ink);
    setColour (juce::ToggleButton::tickColourId, theme().darkMode ? col::greenLight : col::greenDark);
    setColour (juce::ToggleButton::tickDisabledColourId, col::inkSoft);
    setColour (juce::AlertWindow::backgroundColourId, col::silver);
    setColour (juce::AlertWindow::textColourId, col::ink);
    setColour (juce::ScrollBar::thumbColourId, col::silverDark);
    setColour (juce::Slider::thumbColourId, col::green);
    setColour (juce::Slider::textBoxTextColourId, col::ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

juce::Font Look::getTextButtonFont (juce::TextButton&, int h)
{
    return uiFont (juce::jlimit (10.5f, 15.0f, (float) h * 0.45f), true);
}
juce::Font Look::getPopupMenuFont()
{
    return uiFont (16);
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down)
{
    auto colour = b.isEnabled() ? c : c.withMultipliedSaturation (0.2f).withAlpha (0.55f);
    if (down) colour = colour.darker (0.2f);
    const auto r = b.getLocalBounds().toFloat().reduced (1).withTrimmedBottom (1);
    drawGloss (g, r, std::min (9.0f, r.getHeight() * 0.35f), colour, (over || b.getToggleState()) && b.isEnabled());
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText (b.getButtonText().toUpperCase(), b.getLocalBounds().reduced (5, 1), juce::Justification::centred, 2, 0.75f);
}

void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float d = std::min (area.getWidth(), area.getHeight()) - 4;
    const auto r = area.withSizeKeepingCentre (d, d);
    const float angle = a0 + pos * (a1 - a0), centre = s.getMinimum() < 0 && s.getMaximum() > 0 ? a0 + (float) s.valueToProportionOfLength (0) * (a1 - a0) : a0;
    juce::Path back, arc;
    back.addCentredArc (r.getCentreX(), r.getCentreY(), d / 2, d / 2, 0, a0, a1, true);
    arc.addCentredArc (r.getCentreX(), r.getCentreY(), d / 2, d / 2, 0, centre, angle, true);
    const float t = std::max (2.0f, d * 0.085f);
    const juce::PathStrokeType ring (t, juce::PathStrokeType::mitered, juce::PathStrokeType::butt);
    const auto light = s.isEnabled() ? col::green : col::silverDark;
    const auto pointer = [&] (juce::Rectangle<float> k, float length, float width, juce::Colour c)
    {
        juce::Path tick;
        tick.addRectangle (-width / 2, -k.getHeight() * 0.5f, width, k.getHeight() * length);
        g.setColour (c);
        g.fillPath (tick, juce::AffineTransform::rotation (angle).translated (k.getCentreX(), k.getCentreY()));
    };
    switch (skin().knob)
    {
        case Skin::Knob::ring: break;
        case Skin::Knob::flat:
        {
            // a plain disc, a line for where it points, its value as a thin arc
            g.setColour (col::knobBack);
            g.fillEllipse (r.reduced (t));
            g.setColour (light);
            g.strokePath (arc, juce::PathStrokeType (std::max (1.5f, t * 0.6f)));
            pointer (r.reduced (t), 0.5f, std::max (1.5f, d * 0.05f), s.isEnabled() ? col::white : col::silverDark);
            return;
        }
        case Skin::Knob::pixel:
        {
            // eleven blocks round it, lit as far as it goes, and a square knob in the middle
            for (int i = 0; i < 11; ++i)
            {
                const float a = a0 + (a1 - a0) * (float) i / 10, bs = std::max (2.0f, d * 0.12f);
                const auto at = r.getCentre() + juce::Point<float> (std::sin (a), -std::cos (a)) * (d * 0.44f);
                g.setColour ((float) i / 10 <= pos + 1e-4f ? light : col::knobBack);
                g.fillRect (juce::Rectangle<float> (bs, bs).withCentre (at).toNearestInt().toFloat());
            }
            const auto k = r.reduced (d * 0.26f).toNearestInt().toFloat();
            g.setColour (col::black);
            g.fillRect (k.translated (1, 1));
            g.setColour (col::metal);
            g.fillRect (k);
            pointer (k, 0.5f, std::max (2.0f, d * 0.08f), col::white);
            return;
        }
        case Skin::Knob::chrome:
        {
            // a polished ball: light from above, a soft ring of the colour
            g.setColour (light.withAlpha (0.3f));
            g.strokePath (back, juce::PathStrokeType (t * 0.6f));
            g.setColour (light);
            g.strokePath (arc, juce::PathStrokeType (t * 0.8f));
            const auto k = r.reduced (t * 1.4f);
            g.setGradientFill (juce::ColourGradient (col::white, k.getCentreX(), k.getY(), col::metal.withMultipliedBrightness (0.5f), k.getCentreX(), k.getBottom(), false));
            g.fillEllipse (k);
            g.setGradientFill (juce::ColourGradient (col::white.withAlpha (0.8f), k.getCentreX(), k.getY() + k.getHeight() * 0.05f, col::white.withAlpha (0.0f), k.getCentreX(),
                                                     k.getCentreY(), false));
            g.fillEllipse (k.reduced (k.getWidth() * 0.18f, 0).withHeight (k.getHeight() * 0.45f).translated (0, k.getHeight() * 0.04f));
            pointer (k, 0.38f, std::max (1.5f, d * 0.05f), col::ink);
            return;
        }
        case Skin::Knob::dial:
        {
            // a black skirted knob on a plate, with a scale of ticks lit as far as it goes
            for (int i = 0; i < 11; ++i)
            {
                const float a = a0 + (a1 - a0) * (float) i / 10;
                const auto in = r.getCentre() + juce::Point<float> (std::sin (a), -std::cos (a)) * (d * 0.42f),
                           out = r.getCentre() + juce::Point<float> (std::sin (a), -std::cos (a)) * (d * 0.5f);
                g.setColour ((float) i / 10 <= pos + 1e-4f ? light : col::textSoft.withAlpha (0.5f));
                g.drawLine ({ in, out }, i % 5 == 0 ? 1.6f : 1.0f);
            }
            const auto k = r.reduced (d * 0.14f);
            g.setColour (col::knobBack);
            g.fillEllipse (k);
            g.setGradientFill (juce::ColourGradient (col::metal.withMultipliedBrightness (0.7f), k.getX(), k.getY(), col::black, k.getRight(), k.getBottom(), false));
            g.fillEllipse (k.reduced (k.getWidth() * 0.14f));
            pointer (k, 0.42f, std::max (1.5f, d * 0.05f), col::white);
            return;
        }
    }
    g.setColour (col::knobBack);
    g.strokePath (back, ring);
    if (s.isEnabled() && ! theme().highContrast)
    {
        g.setColour (light.withAlpha (0.25f * theme().glossiness));
        g.strokePath (arc, juce::PathStrokeType (t * 2.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    }
    g.setColour (light);
    g.strokePath (arc, ring);
    // a twelve-sided cap of dark metal
    const auto k = r.reduced (t * 1.7f);
    juce::Path cap;
    cap.addPolygon (k.getCentre(), 12, k.getWidth() / 2, angle);
    g.setGradientFill (juce::ColourGradient (col::capTop, k.getX(), k.getY(), col::capBottom, k.getRight(), k.getBottom(), false));
    g.fillPath (cap);
    g.setColour (col::capEdge);
    g.strokePath (cap, juce::PathStrokeType (1.0f));
    juce::Path tick;
    tick.addRectangle (-std::max (1.0f, d * 0.035f), -k.getHeight() * 0.5f, std::max (2.0f, d * 0.07f), k.getHeight() * 0.42f);
    g.setColour (s.isEnabled() ? col::white : col::silverDark);
    g.fillPath (tick, juce::AffineTransform::rotation (angle).translated (k.getCentreX(), k.getCentreY()));
}
void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle style, juce::Slider&)
{
    const auto kind = skin().fader;
    // the cap, in the theme's way: a glossy block, a pixel block, a shining one, or an old ridged one
    const auto cap = [&] (juce::Rectangle<float> c, bool vertical)
    {
        switch (kind)
        {
            case Skin::Fader::slot: drawGloss (g, c, 5, col::handle); break;
            case Skin::Fader::pixel:
            {
                const auto b = c.toNearestInt().toFloat();
                g.setColour (col::black);
                g.fillRect (b.translated (2, 2));
                g.setColour (col::handle);
                g.fillRect (b);
                g.setColour (col::white.withAlpha (0.7f));
                g.fillRect (b.withHeight (2));
                break;
            }
            case Skin::Fader::chrome:
                g.setGradientFill (juce::ColourGradient (col::white, c.getX(), c.getY(), col::metal.withMultipliedBrightness (0.5f), c.getX(), c.getBottom(), false));
                g.fillRoundedRectangle (c, 4);
                g.setColour (col::white.withAlpha (0.8f));
                g.drawRoundedRectangle (c.reduced (0.5f), 4, 1);
                break;
            case Skin::Fader::vintage:
                g.setGradientFill (juce::ColourGradient (col::metal.withMultipliedBrightness (0.8f), c.getX(), c.getY(), col::black, c.getX(), c.getBottom(), false));
                g.fillRect (c);
                g.setColour (col::white.withAlpha (0.25f));
                for (int i = 1; i < 5; ++i)
                {
                    if (vertical)
                        g.fillRect (c.getX() + 2, c.getY() + c.getHeight() * (float) i / 5, c.getWidth() - 4, 1.0f);
                    else
                        g.fillRect (c.getX() + c.getWidth() * (float) i / 5, c.getY() + 2, 1.0f, c.getHeight() - 4);
                }
                break;
        }
    };
    if (style == juce::Slider::LinearVertical)
    {
        const float cx = (float) x + (float) w / 2;
        g.setColour (col::deep);
        g.fillRect (cx - 3, (float) y, 6.0f, (float) h);
        g.setColour (col::frame);
        g.drawRect (cx - 3, (float) y, 6.0f, (float) h, 1.0f);
        if (kind == Skin::Fader::vintage)
        {
            // a printed scale beside the slot
            g.setColour (col::textSoft.withAlpha (0.6f));
            for (int i = 0; i <= 10; ++i) g.fillRect (cx + 6, (float) y + (float) h * (float) i / 10, i % 5 == 0 ? 8.0f : 4.0f, 1.0f);
        }
        g.setColour (col::green.withAlpha (0.85f));
        g.fillRect (cx - 1, pos, 2.0f, (float) (y + h) - pos);
        cap ({ cx - std::min (15.0f, (float) w / 2 - 1), pos - 11, std::min (30.0f, (float) w - 2), 22 }, true);
        g.setColour (col::greenLight);
        g.fillRect (cx - std::min (12.0f, (float) w / 2 - 4), pos - 1, std::min (24.0f, (float) w - 8), 2.0f);
        return;
    }
    const float cy = (float) y + (float) h / 2;
    g.setColour (col::deep);
    g.fillRect ((float) x, cy - 3, (float) w, 6.0f);
    g.setColour (col::frame);
    g.drawRect ((float) x, cy - 3, (float) w, 6.0f, 1.0f);
    g.setColour (col::green);
    g.fillRect ((float) x, cy - 1, pos - (float) x, 2.0f);
    cap ({ pos - 6, cy - 10, 12, 20 }, false);
    g.setColour (col::greenLight);
    g.fillRect (pos - 1, cy - 7, 2.0f, 14.0f);
}
void Look::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool)
{
    g.setColour (col::black.withAlpha (0.3f));
    g.fillRect (juce::Rectangle<int> (x, y, w, h).reduced (3));
    g.setColour (over ? col::green : col::silverDark);
    const auto r = vertical ? juce::Rectangle<int> (x, start, w, size) : juce::Rectangle<int> (start, y, size, h);
    g.fillRect (r.toFloat().reduced (3));
}

juce::Rectangle<int> Look::getTooltipBounds (const juce::String& text, juce::Point<int> p, juce::Rectangle<int> area)
{
    juce::GlyphArrangement ga;
    const auto f = uiFont (14);
    const int w = std::min (340, (int) juce::GlyphArrangement::getStringWidth (f, text) + 24);
    juce::AttributedString a;
    a.append (text, f);
    juce::TextLayout l;
    l.createLayout (a, (float) w - 16);
    return juce::Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 8 : p.x + 16, p.y > area.getCentreY() ? p.y - (int) l.getHeight() - 20 : p.y + 16, w, (int) l.getHeight() + 14)
        .constrainedWithin (area);
}

void Look::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    g.fillAll (col::panelDark);
    g.setColour (col::green);
    g.drawRect (0, 0, w, h, 1);
    juce::AttributedString a;
    a.append (text, uiFont (14), col::text);
    juce::TextLayout l;
    l.createLayout (a, (float) w - 16);
    l.draw (g, juce::Rectangle<int> (w, h).reduced (8, 7).toFloat());
}

void Look::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool)
{
    const auto r = juce::Rectangle<float> (x, y, w, h).reduced (1.5f);
    const auto shape = cutCorners (r, r.getHeight() * 0.28f);
    g.setColour (col::deep.withAlpha (enabled ? 1.0f : 0.5f));
    g.fillPath (shape);
    g.setColour ((ticked || over ? col::green : col::silverDark).withAlpha (enabled ? 1.0f : 0.5f));
    g.strokePath (shape, juce::PathStrokeType (1.4f));
    if (! ticked) return;
    g.setColour (col::greenLight.withAlpha (enabled ? 1.0f : 0.5f));
    g.fillPath (cutCorners (r.reduced (r.getWidth() * 0.26f), r.getHeight() * 0.16f));
}

void Look::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& b)
{
    const auto r = juce::Rectangle<int> (w, h).toFloat().reduced (1);
    drawGloss (g, r, 6, col::metal, b.hasKeyboardFocus (true));
    juce::Path p;
    const float cx = (float) w - 15, cy = (float) h / 2;
    p.addTriangle (cx - 5, cy - 3, cx + 5, cy - 3, cx, cy + 4);
    g.setColour (b.isEnabled() ? col::greenLight : col::silverDark);
    g.fillPath (p);
}

void Look::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor&)
{
    g.setColour (col::deep);
    g.fillPath (cutCorners (juce::Rectangle<int> (w, h).toFloat().reduced (0.5f), 5));
}

void Look::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.hasKeyboardFocus (true) ? col::green : col::panelLight);
    g.strokePath (cutCorners (juce::Rectangle<int> (w, h).toFloat().reduced (0.5f), 5), juce::PathStrokeType (e.hasKeyboardFocus (true) ? 1.6f : 1.0f));
}

void Look::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
    g.setColour (col::green);
    g.drawRect (0, 0, w, h, 1);
    g.fillRect (0, 0, 3, h);
}

void Look::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    const float size = std::min (22.0f, (float) b.getHeight() - 4);
    const auto box = juce::Rectangle<float> (4, ((float) b.getHeight() - size) / 2, size, size);
    drawTickBox (g, b, box.getX(), box.getY(), size, size, b.getToggleState(), b.isEnabled(), over, false);
    g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.setFont (uiFont (16));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) size + 12), juce::Justification::centredLeft, 2, 0.8f);
}

void fitRow (juce::Rectangle<int> row, std::initializer_list<std::pair<juce::Component*, int>> left, std::initializer_list<std::pair<juce::Component*, int>> right)
{
    int total = 0;
    for (auto* list : { &left, &right })
        for (auto& [c, w] : *list) total += w;
    const double scale = total > row.getWidth() ? (double) row.getWidth() / total : 1.0;
    for (auto& [c, w] : left)
    {
        const auto b = row.removeFromLeft ((int) (w * scale)).reduced (2, 3);
        if (c != nullptr) c->setBounds (b);
    }
    for (auto& [c, w] : right) c->setBounds (row.removeFromRight ((int) (w * scale)).reduced (2, 3));
}

void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (1).withTrimmedBottom (1);
    const bool on = getToggleState();
    auto c = on ? (onColour == 0 ? col::green : col::themed (onColour)) : col::metal;
    if (down) c = c.darker (0.2f);
    if (! isEnabled()) c = c.withAlpha (0.5f);
    drawGloss (g, r, std::min (9.0f, r.getHeight() * 0.35f), c, over || on);
    drawIcon (g, icon, r.reduced (r.getHeight() * 0.26f), on ? col::white : col::text);
}
}
