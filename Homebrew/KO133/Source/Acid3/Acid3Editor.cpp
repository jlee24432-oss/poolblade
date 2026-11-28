#include "LoopbladeSkin.h"
#include "Acid3Editor.h"

using namespace juce;
using a3::Step;
using RF = Rectangle<float>;

namespace
{
const Colour kRed (lbskin::tone (0xffff2418)), kRedDim (lbskin::tone (0xff3a0d0a)), kInk (lbskin::tone (0xffd6d8da)), kInkDim (lbskin::tone (0xff8f9498));
const char* kNames[13] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "C" };
Font fnt (float s, bool b = true) { return Font (FontOptions (s, b ? Font::bold : Font::plain)); }

// 5x7 dot-matrix glyphs, one byte per row (bit 4 = left column)
const uint8* glyph (juce_wchar c)
{
    struct G { char c; uint8 r[7]; };
    static const G t[] = {
        {'A',{14,17,17,31,17,17,17}},{'B',{30,17,17,30,17,17,30}},{'C',{14,17,16,16,16,17,14}},{'D',{30,17,17,17,17,17,30}},
        {'E',{31,16,16,30,16,16,31}},{'F',{31,16,16,30,16,16,16}},{'G',{14,17,16,23,17,17,15}},{'H',{17,17,17,31,17,17,17}},
        {'I',{14,4,4,4,4,4,14}},{'J',{7,2,2,2,2,18,12}},{'K',{17,18,20,24,20,18,17}},{'L',{16,16,16,16,16,16,31}},
        {'M',{17,27,21,21,17,17,17}},{'N',{17,25,21,19,17,17,17}},{'O',{14,17,17,17,17,17,14}},{'P',{30,17,17,30,16,16,16}},
        {'Q',{14,17,17,17,21,18,13}},{'R',{30,17,17,30,20,18,17}},{'S',{15,16,16,14,1,1,30}},{'T',{31,4,4,4,4,4,4}},
        {'U',{17,17,17,17,17,17,14}},{'V',{17,17,17,17,17,10,4}},{'W',{17,17,17,21,21,27,17}},{'X',{17,17,10,4,10,17,17}},
        {'Y',{17,17,10,4,4,4,4}},{'Z',{31,1,2,4,8,16,31}},
        {'0',{14,17,19,21,25,17,14}},{'1',{4,12,4,4,4,4,14}},{'2',{14,17,1,6,8,16,31}},{'3',{14,17,1,6,1,17,14}},
        {'4',{2,6,10,18,31,2,2}},{'5',{31,16,30,1,1,17,14}},{'6',{14,16,16,30,17,17,14}},{'7',{31,1,2,4,8,8,8}},
        {'8',{14,17,17,14,17,17,14}},{'9',{14,17,17,15,1,1,14}},
        {'.',{0,0,0,0,0,12,12}},{'-',{0,0,0,14,0,0,0}},{'+',{0,4,4,31,4,4,0}},{'#',{10,10,31,10,31,10,10}},{'/',{1,1,2,4,8,16,16}},
        {'%',{24,25,2,4,8,19,3}},{':',{0,12,12,0,12,12,0}},{'>',{8,4,2,1,2,4,8}},{'~',{0,0,8,21,2,0,0}},{'_',{0,0,0,0,0,0,31}} };
    for (auto& g : t) if ((juce_wchar) g.c == c) return g.r;
    return nullptr;
}

void dotText (Graphics& g, Point<float> at, const String& s, float pitch, Colour on = kRed)
{
    float x = at.x;
    for (auto c : s.toUpperCase())
    {
        if (auto* r = glyph (c))
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if (r[row] & (16 >> col))
                    {
                        const RF d (x + col * pitch, at.y + row * pitch, pitch * 0.82f, pitch * 0.82f);
                        g.setColour (on.withAlpha (0.16f)); g.fillEllipse (d.expanded (pitch * 0.55f));
                        g.setColour (on); g.fillEllipse (d);
                    }
        x += pitch * 6;
    }
}
float dotWidth (const String& s, float pitch) { return s.length() * pitch * 6 - pitch; }

void redGlass (Graphics& g, RF r)
{
    g.setColour (lbskin::tone (0x30ffffff)); g.drawRoundedRectangle (r.translated (0, 1), 4, 1.0f);
    g.setGradientFill (ColourGradient (lbskin::tone (0xff100303), 0, r.getY(), lbskin::tone (0xff1f0605), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 4);
    g.setColour (lbskin::tone (0xff000000)); g.drawRoundedRectangle (r, 4, 1.6f);
}

void led (Graphics& g, Point<float> c, float r, float on)
{
    if (on > 0.05f)
    {
        g.setGradientFill (ColourGradient (kRed.withAlpha (0.55f * on), c.x, c.y, kRed.withAlpha (0.0f), c.x + r * 3.4f, c.y, true));
        g.fillEllipse (c.x - r * 3.4f, c.y - r * 3.4f, r * 6.8f, r * 6.8f);
    }
    g.setColour (lbskin::tone (0xff0a0a0b)); g.fillEllipse (c.x - r - 1.6f, c.y - r - 1.6f, r * 2 + 3.2f, r * 2 + 3.2f);
    g.setGradientFill (ColourGradient (lbskin::tone (0xff6a1611).interpolatedWith (lbskin::tone (0xffffb0a0), on), c.x - r * 0.3f, c.y - r * 0.4f,
                                       lbskin::tone (0xff2a0705).interpolatedWith (kRed, on), c.x + r * 0.8f, c.y + r * 0.8f, true));
    g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
    g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.35f)); g.fillEllipse (c.x - r * 0.5f, c.y - r * 0.65f, r * 0.6f, r * 0.4f);
}

void knobDraw (Graphics& g, Point<float> c, float r, float v, const String& label)
{
    const float a = -2.4f + 4.8f * v;
    const int dots = r > 25 ? 21 : 13;                     // LED ring
    for (int i = 0; i < dots; ++i)
    {
        const float t = i / (float) (dots - 1), b = -2.4f + 4.8f * t, rr = r + (r > 25 ? 9.0f : 6.5f), d = r > 25 ? 1.9f : 1.4f;
        const Point<float> p (c.x + std::sin (b) * rr, c.y - std::cos (b) * rr);
        const bool on = t <= v + 0.001f && v > 0.001f;
        if (on) { g.setColour (kRed.withAlpha (0.22f)); g.fillEllipse (p.x - d * 2, p.y - d * 2, d * 4, d * 4); }
        g.setColour (on ? kRed : kRedDim); g.fillEllipse (p.x - d, p.y - d, d * 2, d * 2);
    }
    for (int i = 5; i > 0; --i) { g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.11f)); g.fillEllipse (c.x - r - i * 0.6f + 1, c.y - r + i * 1.6f, (r + i * 0.6f) * 2, (r + i * 0.3f) * 2); }
    Path sk;                                                // knurled skirt
    const int ridges = r > 25 ? 48 : 32;
    for (int i = 0; i < ridges * 2; ++i)
    {
        const float b = MathConstants<float>::twoPi * i / (ridges * 2) + a, q = (i & 1) ? r : r * 0.955f;
        const Point<float> p (c.x + std::sin (b) * q, c.y - std::cos (b) * q);
        if (i == 0) sk.startNewSubPath (p); else sk.lineTo (p);
    }
    sk.closeSubPath();
    g.setGradientFill (ColourGradient (lbskin::tone (0xff47494d), c.x, c.y - r, lbskin::tone (0xff08090a), c.x, c.y + r, false)); g.fillPath (sk);
    const float ri = r * 0.78f;                             // matte aluminium cap
    g.setGradientFill (ColourGradient (lbskin::tone (0xffb4b8bc), c.x - ri * 0.5f, c.y - ri, lbskin::tone (0xff5c6064), c.x + ri * 0.4f, c.y + ri, false));
    g.fillEllipse (c.x - ri, c.y - ri, ri * 2, ri * 2);
    const float rf = ri * 0.9f;
    g.setGradientFill (ColourGradient (lbskin::tone (0xff8d9195), c.x, c.y - rf, lbskin::tone (0xff797d81), c.x, c.y + rf, false));
    g.fillEllipse (c.x - rf, c.y - rf, rf * 2, rf * 2);
    g.setColour (lbskin::tone (0xff1a0303)); g.drawLine (c.x + std::sin (a) * r * 0.22f, c.y - std::cos (a) * r * 0.22f, c.x + std::sin (a) * r * 0.9f, c.y - std::cos (a) * r * 0.9f, r > 25 ? 4.4f : 3.2f);
    g.setColour (kRed); g.drawLine (c.x + std::sin (a) * r * 0.25f, c.y - std::cos (a) * r * 0.25f, c.x + std::sin (a) * r * 0.87f, c.y - std::cos (a) * r * 0.87f, r > 25 ? 2.2f : 1.6f);
    g.setColour (kInk); g.setFont (fnt (r > 25 ? 11.5f : 9.5f));
    g.drawText (label, RF (c.x - 55, c.y + r + (r > 25 ? 13.0f : 9.0f), 110, 13), Justification::centred);
}

void button (Graphics& g, RF r, const String& text, bool lit, bool down, bool hasLed, bool enabled = true)
{
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.5f)); g.fillRoundedRectangle (r.expanded (1.5f), 5);
    if (down) r = r.translated (0, 1);
    g.setGradientFill (ColourGradient (lbskin::tone ((juce::uint32) (down ? 0xff2e3033 : 0xff55585c)), 0, r.getY(), lbskin::tone ((juce::uint32) (down ? 0xff292b2e : 0xff37393c)), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 4);
    g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.16f)); g.drawLine (r.getX() + 4, r.getY() + 0.8f, r.getRight() - 4, r.getY() + 0.8f, 1.0f);
    auto tr = r.reduced (4, 2);
    if (hasLed) { led (g, { r.getX() + 11, r.getCentreY() }, 3.4f, lit ? 1.0f : 0.0f); tr.removeFromLeft (15); }
    g.setColour (! enabled ? kInkDim.withAlpha (0.5f) : lit && ! hasLed ? kRed.brighter (0.25f) : kInk);
    g.setFont (fnt (11.0f));
    g.drawFittedText (text, tr.toNearestInt(), Justification::centred, 1, 0.75f);
}

struct FxBox { float x, w; const char* title; int btn; };
const FxBox kFx[] = { { 30, 66, "DRIVE", -1 }, { 104, 246, "PHASER", Acid3Editor::bPhOn }, { 358, 306, "HYPER / DIMENSION", Acid3Editor::bHyOn },
                      { 672, 214, "CONVOLVER", Acid3Editor::bCvOn }, { 894, 136, "DELAY", -1 } };
const RF kWave (40, 104, 430, 124);
}

Acid3Editor::Acid3Editor (Acid3Processor& p) : AudioProcessorEditor (p), proc (p)
{
    const char* sy[][2] = { { "tune", "TUNING" }, { "cutoff", "CUTOFF" }, { "reso", "RESONANCE" }, { "envMod", "ENV MOD" }, { "decay", "DECAY" },
                            { "accent", "ACCENT" }, { "shuffle", "SWING" }, { "volume", "VOLUME" } };
    for (int i = 0; i < 8; ++i) knobs.push_back ({ sy[i][0], sy[i][1], 196.0f + i * 108.0f, 156, 30, 0 });
    const char* sm[][2] = { { "sStart", "START" }, { "sEnd", "END" }, { "sPitch", "PITCH" }, { "sDecay", "DECAY" }, { "sLevel", "LEVEL" } };
    for (int i = 0; i < 5; ++i) knobs.push_back ({ sm[i][0], sm[i][1], 800.0f + i * 50.0f, 160, 16, 1 });
    auto fx = [this] (float x0, std::initializer_list<std::pair<const char*, const char*>> l)
    { int i = 0; for (auto& k : l) knobs.push_back ({ k.first, k.second, x0 + 60.0f * i++, 600, 18, -1 }); };
    fx (63, { { "drive", "AMOUNT" } });
    fx (137, { { "phRate", "RATE" }, { "phDepth", "DEPTH" }, { "phFb", "FEEDBACK" }, { "phMix", "MIX" } });
    fx (391, { { "hyRate", "RATE" }, { "hyDetune", "DETUNE" }, { "hyMix", "HYPER" }, { "dimSize", "SIZE" }, { "dimMix", "DIMENSION" } });
    fx (792, { { "cvSize", "SIZE" }, { "cvMix", "MIX" } });
    fx (932, { { "delayTime", "TIME" }, { "delay", "MIX" } });
    bank = proc.curPat.load() / 8;
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (W / (double) H);
    setResizeLimits (W * 6 / 10, H * 6 / 10, W * 2, H * 2);
    setSize (W, H);
    startTimerHz (30);
}

//==============================================================================
RF Acid3Editor::btnRect (int b) const
{
    if (b >= bPat1 && b <= bPat8) return { 164.0f + (b - bPat1) * 38.0f, 264, 34, 30 };
    switch (b)
    {
        case bTabSynth: return { 196, 26, 88, 38 };   case bTabSampler: return { 288, 26, 96, 38 };
        case bPlay: return { 664, 28, 66, 34 };       case bUndo: return { 738, 28, 54, 34 };
        case bRedo: return { 796, 28, 54, 34 };       case bRndSound: return { 858, 28, 92, 34 };
        case bSeqOn: return { 958, 28, 40, 34 };      case bHelp: return { 1002, 28, 34, 34 };
        case bWave: return { 48, 136, 84, 40 };
        case bLoad: return { 482, 104, 88, 34 };      case bRndSample: return { 482, 149, 88, 34 };  case bClrSample: return { 482, 194, 88, 34 };
        case bSource: return { 578, 104, 96, 34 };    case bMode: return { 578, 149, 96, 34 };       case bFilter: return { 578, 194, 96, 34 };
        case bReverse: return { 682, 104, 88, 34 };   case bGate: return { 682, 149, 88, 34 };
        case bBankDn: return { 40, 264, 28, 30 };     case bBankUp: return { 120, 264, 28, 30 };
        case bLenDn: return { 486, 264, 28, 30 };     case bLenUp: return { 566, 264, 28, 30 };
        case bRndSeq: return { 610, 264, 104, 30 };   case bClrSeq: return { 720, 264, 98, 30 };
        case bMidi: return { 824, 264, 104, 30 };     case bTriplet: return { 934, 264, 88, 30 };
        case bPhOn: return { 110, 535, 100, 24 };     case bHyOn: return { 364, 535, 150, 24 };      case bCvOn: return { 678, 535, 110, 24 };
        case bCvType: return { 682, 578, 80, 28 };    case bCvLoad: return { 682, 614, 80, 26 };
        default: return {};
    }
}

RF Acid3Editor::cellRect (int s, int row) const
{
    const float x = 98.0f + s * 58.0f;
    switch (row)
    {
        case rGate: return { x, 320, 52, 40 };
        case rNote: return { x, 368, 52, 56 };
        case rOct:  return { x, 430, 52, 22 };
        case rAcc:  return { x, 458, 52, 22 };
        case rSlide: return { x, 486, 52, 22 };
        default: return {};
    }
}

bool Acid3Editor::btnVisible (int b) const
{
    if (b == bWave) return page == 0;
    if (b >= bLoad && b <= bGate) return page == 1;
    return true;
}

String Acid3Editor::btnLabel (int b) const
{
    if (b >= bPat1 && b <= bPat8) return String (b - bPat1 + 1);
    static const char* src[] = { "SRC: SYNTH", "SRC: BOTH", "SRC: SAMPLE" };
    static const char* sp[] = { "ROOM", "PLATE", "HALL", "SPRING", "METAL", "REVERSE", "USER" };
    switch (b)
    {
        case bTabSynth: return "SYNTH"; case bTabSampler: return "SAMPLER"; case bPlay: return "PLAY"; case bUndo: return "UNDO"; case bRedo: return "REDO";
        case bRndSound: return "RND SOUND"; case bSeqOn: return "SEQ"; case bHelp: return "?";
        case bLoad: return "LOAD"; case bRndSample: return "RANDOM"; case bClrSample: return "REMOVE";
        case bSource: return src[jlimit (0, 2, (int) proc.param ("source"))]; case bMode: return proc.param ("sMode") > 0.5f ? "CHOP 16" : "KEYS";
        case bFilter: return "FILTER"; case bReverse: return "REVERSE"; case bGate: return "GATE";
        case bBankDn: case bLenDn: return "-"; case bBankUp: case bLenUp: return "+";
        case bRndSeq: return "RANDOM SEQ"; case bClrSeq: return "CLEAR SEQ"; case bMidi: return "DRAG MIDI"; case bTriplet: return "TRIPLET";
        case bPhOn: return "PHASER"; case bHyOn: return "HYPER / DIMENSION"; case bCvOn: return "CONVOLVER";
        case bCvType: return sp[jlimit (0, 6, (int) proc.param ("cvType"))]; case bCvLoad: return "LOAD IR";
        default: return {};
    }
}

bool Acid3Editor::btnLit (int b) const
{
    if (b >= bPat1 && b <= bPat8)
    {
        const int idx = bank * 8 + b - bPat1;
        return idx == proc.curPat.load() || (idx == proc.nextPat.load() && (Time::getMillisecondCounter() / 150) % 2 == 0);
    }
    auto on = [this] (const char* id) { return proc.param (id) > 0.5f; };
    switch (b)
    {
        case bTabSynth: return page == 0; case bTabSampler: return page == 1; case bPlay: return proc.playingNow.load();
        case bSeqOn: return on ("seqOn"); case bHelp: return help; case bFilter: return on ("sFilter"); case bReverse: return on ("sReverse"); case bGate: return on ("sGate");
        case bTriplet: return proc.patterns[(size_t) proc.curPat.load()].triplet;
        case bPhOn: return on ("phOn"); case bHyOn: return on ("hyOn"); case bCvOn: return on ("cvOn");
        case bSource: case bMode: case bCvType: return true;
        default: return false;
    }
}

//==============================================================================
void Acid3Editor::drawBackground (Graphics& g)
{
    Image noise (Image::ARGB, 192, 192, true);              // bead-blasted grain
    {
        Random r (9);
        Image::BitmapData bd (noise, Image::BitmapData::writeOnly);
        for (int y = 0; y < 192; ++y) for (int x = 0; x < 192; ++x)
            bd.setPixelColour (x, y, (r.nextBool() ? lbskin::tone (juce::Colours::white) : lbskin::tone (juce::Colours::black)).withAlpha (r.nextFloat() * 0.085f));
    }
    auto grain = [&] (RF r, float rad) { Graphics::ScopedSaveState ss (g); Path p; p.addRoundedRectangle (r, rad); g.reduceClipRegion (p); g.setTiledImageFill (noise, 0, 0, 1.0f); g.fillRect (r); };
    g.fillAll (lbskin::tone (0xff0a0a0b));
    const RF body (3, 3, W - 6.0f, H - 6.0f);
    ColourGradient bg (Colour (0xff1b2c37), 0, 0, Colour (0xff0b151c), (float) W * 0.25f, (float) H, false);      // Loopblade glass
    bg.addColour (0.35, Colour (0xff15242e));
    g.setGradientFill (bg); g.fillRoundedRectangle (body, 12); grain (body, 12);
    g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.28f)); g.drawRoundedRectangle (body.reduced (1), 12, 1.2f);
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.5f)); g.drawRoundedRectangle (body, 12, 1.0f);
    for (auto p : { RF (24, 88, 1012, 156), RF (24, 254, 1012, 262), RF (24, 526, 1012, 146) })
    {
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.22f)); g.drawRoundedRectangle (p.translated (0, 1.2f), 8, 1.2f);
        g.setGradientFill (ColourGradient (lbskin::tone (0xff26282b), 0, p.getY(), lbskin::tone (0xff313437), 0, p.getBottom(), false));
        g.fillRoundedRectangle (p, 8); grain (p, 8);
        g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.75f)); g.drawRoundedRectangle (p, 8, 1.6f);
    }
    for (auto& f : kFx)
    {
        const RF r (f.x, 531, f.w, 136);
        g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.28f)); g.drawRoundedRectangle (r, 6, 1.4f);
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.06f)); g.drawRoundedRectangle (r.translated (0, 1), 6, 1.0f);
        if (f.btn < 0) { g.setColour (kInk); g.setFont (fnt (11.5f)); g.drawText (f.title, RF (f.x, 537, f.w, 18), Justification::centred); }
    }
    Random r (4);
    for (auto c : { Point<float> (14, 14), Point<float> (W - 14.0f, 14), Point<float> (14, H - 14.0f), Point<float> (W - 14.0f, H - 14.0f) })
    {
        g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.6f)); g.fillEllipse (c.x - 6.5f, c.y - 6, 13, 13);
        g.setGradientFill (ColourGradient (lbskin::tone (0xffa0a4a8), c.x, c.y - 5, lbskin::tone (0xff4a4d50), c.x, c.y + 5, false)); g.fillEllipse (c.x - 5.5f, c.y - 5.5f, 11, 11);
        const float a = r.nextFloat() * 3.0f;
        g.setColour (lbskin::tone (0xff1c1d1f)); g.drawLine (c.x - std::cos (a) * 4, c.y - std::sin (a) * 4, c.x + std::cos (a) * 4, c.y + std::sin (a) * 4, 1.6f);
    }
    // engraved name
    g.setFont (Font (FontOptions (42.0f, Font::bold)).withHorizontalScale (1.08f));
    g.setColour (lbskin::tone (0xffffd000).withAlpha (0.35f)); g.drawText ("AC3D", RF (36, 21, 160, 46), Justification::centredLeft);
    g.setColour (Colour (0xffe8f6fa)); g.drawText ("AC3D", RF (36, 19.5f, 160, 46), Justification::centredLeft);
    const char* rows[] = { "STEP", "NOTE", "OCTAVE", "ACCENT", "SLIDE" };
    const int rr[] = { rGate, rNote, rOct, rAcc, rSlide };
    g.setColour (kInk); g.setFont (fnt (11));
    for (int i = 0; i < 5; ++i) g.drawText (rows[i], RF (34, cellRect (0, rr[i]).getY(), 58, cellRect (0, rr[i]).getHeight()), Justification::centredRight);
}

void Acid3Editor::drawSequencer (Graphics& g)
{
    const auto P = proc.patterns[(size_t) proc.curPat.load()];
    const int ps = proc.playingNow.load() ? proc.curStep.load() : -1;
    redGlass (g, { 72, 264, 44, 30 });
    const String bk = String::charToString ((juce_wchar) ('A' + bank));
    dotText (g, { 94 - dotWidth (bk, 2.6f) / 2, 270 }, bk, 2.6f);
    redGlass (g, { 518, 264, 44, 30 });
    const String ln (P.length);
    dotText (g, { 540 - dotWidth (ln, 2.4f) / 2, 271 }, ln, 2.4f);
    for (int i = 0; i < a3::kSteps; ++i)
    {
        const auto& s = P.s[i];
        const bool in = i < P.length, rest = s.time == a3::tRest, tie = s.time == a3::tTie;
        const float x = cellRect (i, rGate).getCentreX();
        led (g, { x, 308 }, 4, i == ps ? 1.0f : 0.0f);
        if (i % 4 == 0) { g.setColour (lbskin::tone (juce::Colours::white).withAlpha (in ? 0.35f : 0.1f)); g.fillRect (RF (x - 25, 307, 10, 2)); }
        Graphics::ScopedSaveState ss (g);
        if (! in) g.setOpacity (0.25f);
        const float dim = in ? 1.0f : 0.25f;
        // step pad
        auto r = cellRect (i, rGate);
        g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.6f)); g.fillRoundedRectangle (r.expanded (2).translated (0, 1), 6);
        const bool on = ! rest && in;
        Colour c1 = on ? (tie ? lbskin::tone (0xff7a1812) : lbskin::tone (0xffff4a36)) : lbskin::tone (0xff55585c), c2 = on ? (tie ? lbskin::tone (0xff4a0d09) : lbskin::tone (0xffb41208)) : lbskin::tone (0xff35373a);
        g.setGradientFill (ColourGradient (c1.withMultipliedAlpha (dim), x, r.getY() + 6, c2.withMultipliedAlpha (dim), x, r.getBottom(), false));
        if (on && ! tie) { g.saveState(); g.setColour (kRed.withAlpha (0.18f)); g.fillRoundedRectangle (r.expanded (5), 9); g.restoreState(); }
        g.fillRoundedRectangle (r, 5);
        g.setColour (lbskin::tone (juce::Colours::white).withAlpha (0.2f * dim)); g.drawLine (r.getX() + 5, r.getY() + 1, r.getRight() - 5, r.getY() + 1, 1.2f);
        g.setColour ((on ? lbskin::tone (juce::Colours::white) : kInkDim).withAlpha (dim)); g.setFont (fnt (tie ? 11.0f : 12.0f));
        g.drawText (tie ? String ("TIE") : String (i + 1), r, Justification::centred);
        // note window
        r = cellRect (i, rNote); redGlass (g, r);
        if (in)
        {
            const Colour col = rest ? kRed.withAlpha (0.28f) : kRed;
            const String n (tie ? "~" : kNames[jlimit (0, 12, (int) s.note)]);
            dotText (g, { x - dotWidth (n, 3.0f) / 2, r.getY() + 10 }, n, 3.0f, col);
            const float v = (s.oct * 12 + s.note + 12) / 36.0f;
            g.setColour (kRedDim); g.fillRect (RF (r.getX() + 6, r.getBottom() - 10, r.getWidth() - 12, 3));
            g.setColour (col); g.fillRect (RF (r.getX() + 6, r.getBottom() - 10, (r.getWidth() - 12) * v, 3));
        }
        r = cellRect (i, rOct); redGlass (g, r);
        for (int o = -1; o <= 1; ++o) led (g, { x + o * 14.0f, r.getCentreY() }, 3.2f, in && s.oct == o ? 1.0f : 0.0f);
        for (int row : { (int) rAcc, (int) rSlide })
        {
            r = cellRect (i, row);
            g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.35f)); g.fillRoundedRectangle (r, 4);
            led (g, r.getCentre(), 5, in && (row == rAcc ? s.acc : s.slide) ? 1.0f : 0.0f);
        }
    }
}

void Acid3Editor::drawWave (Graphics& g)
{
    redGlass (g, kWave);
    p12::SamplePtr s; { const SpinLock::ScopedLockType sl (proc.lock); s = proc.sample; }
    auto r = kWave.reduced (8, 10);
    if (s == nullptr || s->peaks.empty())
    {
        const String a ("DROP A SAMPLE HERE"), b ("OR PRESS RANDOM");
        dotText (g, { r.getCentreX() - dotWidth (a, 2.6f) / 2, r.getCentreY() - 24 }, a, 2.6f);
        dotText (g, { r.getCentreX() - dotWidth (b, 2.0f) / 2, r.getCentreY() + 8 }, b, 2.0f, kRed.withAlpha (0.6f));
        return;
    }
    const float s0 = jmin (proc.param ("sStart"), proc.param ("sEnd")), s1 = jmax (proc.param ("sStart"), proc.param ("sEnd"));
    const int cols = 100; const float cw = r.getWidth() / cols, pos = proc.samplePos.load();
    for (int i = 0; i < cols; ++i)
    {
        const float u = (i + 0.5f) / cols;
        const float pk = s->peaks[(size_t) jmin ((int) s->peaks.size() - 1, (int) (u * s->peaks.size()))];
        const int h = jmax (1, (int) (pk * 11));
        const bool in = u >= s0 && u <= s1, head = pos >= 0 && std::abs (u - pos) < 0.006f;
        g.setColour (head ? lbskin::tone (0xffffd0c8) : in ? kRed : kRed.withAlpha (0.22f));
        for (int k = -h; k < h; ++k) g.fillRect (RF (r.getX() + i * cw, r.getCentreY() + 8 + k * 3.8f, cw - 1.1f, 2.7f));
    }
    if (proc.param ("sMode") > 0.5f)
    {
        g.setColour (lbskin::tone (0x70ffb0a0));
        for (int i = 0; i <= 16; ++i) g.fillRect (RF (r.getX() + r.getWidth() * (s0 + (s1 - s0) * i / 16.0f), r.getY() + 12, 1, r.getHeight() - 12));
    }
    g.setColour (lbskin::tone (0xff100303)); g.fillRect (RF (r.getX(), r.getY() - 6, dotWidth (s->name, 1.7f) + 8, 15));
    dotText (g, { r.getX() + 2, r.getY() - 4 }, s->name, 1.7f);
}

void Acid3Editor::drawHelp (Graphics& g)
{
    g.setColour (lbskin::tone (juce::Colours::black).withAlpha (0.72f)); g.fillRect (0, 0, W, H);
    const RF b (90, 46, 880, 598);
    g.setColour (lbskin::tone (0xff1d1f21)); g.fillRoundedRectangle (b, 12);
    g.setColour (kRed); g.drawRoundedRectangle (b, 12, 1.6f);
    dotText (g, { 120, 68 }, "HOW TO USE AC3D", 2.8f);
    g.setColour (kInkDim); g.setFont (fnt (13)); g.drawText ("click anywhere to close", RF (700, 68, 240, 20), Justification::centredRight);
    const char* l[][2] = {
        { "Start", "Put AC3D on a MIDI track and press play in Live. It follows Live's tempo. PLAY auditions it while Live is stopped." },
        { "STEP pads", "Click to switch a step on or off; drag across to paint. Right-click for a TIE (holds the last note)." },
        { "NOTE", "Drag up or down, or use the mouse wheel, to change the pitch." },
        { "OCT / ACC / SLIDE", "Click the LEDs. Accent hits harder; slide glides into the next note." },
        { "Patterns", "8 banks (A-H) of 8. Click a number to switch; while playing it changes at the end of the pattern. Right-click to copy, paste or chain." },
        { "RANDOM / CLEAR SEQ", "Make a new line, or empty the current one. + and - set its length. Right-click NOTE for shift and transpose." },
        { "RND SOUND", "New random knob and effect settings; the sequence, volume and sample stay. UNDO and REDO step back and forward." },
        { "DRAG MIDI", "Drag this button onto a Live track to get the pattern as a clip. Turn SEQ off if you play that clip into AC3D." },
        { "SEQ", "Off = plain MIDI instrument. Overlapping notes slide; velocity 100 or more is an accent." },
        { "SAMPLER tab", "Drop in, LOAD or RANDOM a sample. SRC picks synth, both or sampler. CHOP 16 = each step plays its own slice; KEYS = follows the notes." },
        { "", "Drag in the waveform to set start and end. FILTER runs the sample through the acid filter. GATE stops it when the note ends." },
        { "Effects", "Click an effect's name to switch it on. HYPER thickens, DIMENSION widens. CONVOLVER has 6 spaces, or LOAD IR for your own." },
        { "Knobs", "Drag; Shift = fine; double-click = reset. Every knob can be automated or MIDI-mapped in Live." } };
    float y = 108;
    for (auto& e : l)
    {
        g.setColour (kRed.brighter (0.2f)); g.setFont (fnt (14)); g.drawText (e[0], RF (116, y, 160, 18), Justification::topLeft);
        g.setColour (kInk); g.setFont (fnt (14, false)); g.drawFittedText (e[1], Rectangle<int> (284, (int) y, 664, 38), Justification::topLeft, 2, 1.0f);
        y += 40;
    }
}

void Acid3Editor::paint (Graphics& g)
{
    const float sc = scale() * jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int bw = jmax (1, roundToInt (W * sc)), bh = jmax (1, roundToInt (H * sc));
    if (background.isNull() || background.getWidth() != bw)
    {
        background = Image (Image::RGB, bw, bh, true);
        Graphics bg (background); bg.addTransform (AffineTransform::scale (sc));
        drawBackground (bg);
    }
    g.drawImage (background, getLocalBounds().toFloat());
    g.addTransform (AffineTransform::scale (scale()));

    // display
    redGlass (g, { 398, 22, 252, 46 });
    const int cp = proc.curPat.load();
    const bool fl = Time::getMillisecondCounter() < flashUntil;
    const String l1 = "PAT " + String::charToString ((juce_wchar) ('A' + cp / 8)) + String (cp % 8 + 1) + "  " + String (proc.displayBpm.load(), 1) + " BPM";
    dotText (g, { 408, 28 }, l1.substring (0, 18), 2.15f);
    if (fl) dotText (g, { 408, 47 }, flashText.substring (0, 18), 2.15f);
    else
    {
        const float lv = jlimit (0.0f, 1.0f, 1.0f + Decibels::gainToDecibels (proc.level.load(), -60.0f) / 48.0f);
        for (int i = 0; i < 46; ++i) { g.setColour (i / 46.0f < lv ? kRed : kRedDim); g.fillRect (RF (408 + i * 5.0f, 50, 3.6f, 10)); }
    }

    for (int b = 0; b < bNum; ++b)
    {
        if (! btnVisible (b) || b == bWave) continue;
        const bool hasLed = b == bPlay || b == bFilter || b == bReverse || b == bGate || b == bTriplet || b == bPhOn || b == bHyOn || b == bCvOn;
        const bool en = b == bUndo ? proc.canUndo() : b == bRedo ? proc.canRedo() : true;
        button (g, btnRect (b), btnLabel (b), btnLit (b), downBtn == b, hasLed, en);
    }
    if (page == 0)
    {
        auto r = btnRect (bWave); const bool sq = proc.param ("wave") > 0.5f;
        redGlass (g, r);
        for (int k = 0; k < 2; ++k)
        {
            auto h = RF (r.getX() + k * r.getWidth() / 2, r.getY(), r.getWidth() / 2, r.getHeight()).reduced (9, 11);
            Path p;
            if (k == 0) { p.startNewSubPath (h.getBottomLeft()); p.lineTo (h.getTopRight()); p.lineTo (h.getBottomRight()); }
            else { p.startNewSubPath (h.getBottomLeft()); p.lineTo (h.getTopLeft()); p.lineTo (h.getCentreX(), h.getY()); p.lineTo (h.getCentreX(), h.getBottom()); p.lineTo (h.getBottomRight()); }
            const bool on = sq == (k == 1);
            if (on) { g.setColour (kRed.withAlpha (0.25f)); g.strokePath (p, PathStrokeType (6)); }
            g.setColour (on ? kRed : kRedDim.brighter (0.15f)); g.strokePath (p, PathStrokeType (2.2f));
        }
        g.setColour (kInk); g.setFont (fnt (11.5f)); g.drawText ("WAVE", r.translated (0, 46).withHeight (14), Justification::centred);
    }
    else drawWave (g);
    for (auto& k : knobs)
        if (k.page < 0 || k.page == page) knobDraw (g, { k.x, k.y }, k.r, proc.apvts.getParameter (k.id)->getValue(), k.label);
    drawSequencer (g);
    if (help) drawHelp (g);
}

//==============================================================================
int Acid3Editor::hitKnob (Point<float> p) const
{
    for (int i = 0; i < (int) knobs.size(); ++i)
    {
        auto& k = knobs[(size_t) i];
        if ((k.page < 0 || k.page == page) && p.getDistanceFrom ({ k.x, k.y }) < k.r + 6) return i;
    }
    return -1;
}
int Acid3Editor::hitBtn (Point<float> p) const
{
    for (int b = 0; b < bNum; ++b) if (btnVisible (b) && btnRect (b).contains (p)) return b;
    return -1;
}
bool Acid3Editor::hitCell (Point<float> p, int& s, int& row) const
{
    for (s = 0; s < a3::kSteps; ++s) for (row = 0; row < 5; ++row) if (cellRect (s, row).expanded (3, 2).contains (p)) return true;
    return false;
}

void Acid3Editor::chooseFile (bool ir)
{
    chooser = std::make_unique<FileChooser> (ir ? "Load impulse response" : "Load sample", File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    SafePointer<Acid3Editor> safe (this);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [safe, ir] (const FileChooser& c)
    {
        if (safe == nullptr || ! c.getResult().existsAsFile()) return;
        safe->proc.pushUndo();
        const bool ok = ir ? safe->proc.loadIR (c.getResult()) : safe->proc.loadSample (c.getResult());
        safe->flash (ok ? (ir ? "IR LOADED" : "SAMPLE LOADED") : "CANNOT READ FILE");
    });
}

void Acid3Editor::filesDropped (const StringArray& files, int x, int y)
{
    if (files.isEmpty()) return;
    const auto p = Point<float> ((float) x, (float) y) / scale();
    proc.pushUndo();
    const bool ir = RF (672, 531, 214, 136).contains (p);
    const bool ok = ir ? proc.loadIR (File (files[0])) : proc.loadSample (File (files[0]));
    if (! ir) page = 1;
    flash (ok ? (ir ? "IR LOADED" : "SAMPLE LOADED") : "CANNOT READ FILE");
}

void Acid3Editor::pressBtn (int b)
{
    if (b >= bPat1 && b <= bPat8)
    {
        const int idx = bank * 8 + b - bPat1;
        if (proc.playingNow.load()) proc.nextPat = idx == proc.curPat.load() ? -1 : idx; else proc.curPat = idx;
        return;
    }
    auto snap = [this] { proc.pushUndo(); };
    auto lockedLen = [this] (int d) { const SpinLock::ScopedLockType sl (proc.lock); auto& P = pat(); P.length = jlimit (1, a3::kSteps, P.length + d); };
    switch (b)
    {
        case bTabSynth: page = 0; break;
        case bTabSampler: page = 1; break;
        case bPlay: if (proc.internalPlay.load()) proc.internalPlay = false; else { proc.resetInternal = true; proc.internalPlay = true; if (proc.param ("seqOn") < 0.5f) flash ("SEQ IS OFF"); } break;
        case bUndo: flash (proc.undo() ? "UNDO" : "NOTHING TO UNDO"); break;
        case bRedo: flash (proc.redo() ? "REDO" : "NOTHING TO REDO"); break;
        case bRndSound: snap(); proc.randomSound(); flash ("RANDOM SOUND"); break;
        case bSeqOn: snap(); toggle ("seqOn"); flash (proc.param ("seqOn") > 0.5f ? "SEQUENCER ON" : "MIDI ONLY"); break;
        case bHelp: help = true; break;
        case bWave: snap(); toggle ("wave"); break;
        case bLoad: chooseFile (false); break;
        case bRndSample: snap(); flash (proc.randomSample() ? "RANDOM SAMPLE" : "NO SAMPLES FOUND"); break;
        case bClrSample: snap(); proc.clearSample(); break;
        case bSource: snap(); proc.setParam ("source", (float) (((int) proc.param ("source") + 1) % 3)); break;
        case bMode: snap(); toggle ("sMode"); break;
        case bFilter: snap(); toggle ("sFilter"); break;
        case bReverse: snap(); toggle ("sReverse"); break;
        case bGate: snap(); toggle ("sGate"); break;
        case bBankDn: bank = (bank + 7) % 8; break;
        case bBankUp: bank = (bank + 1) % 8; break;
        case bLenDn: snap(); lockedLen (-1); break;
        case bLenUp: snap(); lockedLen (1); break;
        case bRndSeq: snap(); proc.randomPattern (proc.curPat.load()); flash ("RANDOM SEQ"); break;
        case bClrSeq: snap(); proc.clearPattern (proc.curPat.load()); flash ("SEQ CLEARED"); break;
        case bMidi: flash ("DRAG TO A TRACK"); break;
        case bTriplet: { snap(); const SpinLock::ScopedLockType sl (proc.lock); pat().triplet = ! pat().triplet; } break;
        case bPhOn: snap(); toggle ("phOn"); break;
        case bHyOn: snap(); toggle ("hyOn"); break;
        case bCvOn: snap(); toggle ("cvOn"); break;
        case bCvType: { snap(); const int lim = proc.irName().isNotEmpty() ? 7 : 6; proc.setParam ("cvType", (float) (((int) proc.param ("cvType") + 1) % lim)); } break;
        case bCvLoad: chooseFile (true); break;
        default: break;
    }
}

void Acid3Editor::shiftPitch (int step, int semis)
{
    const SpinLock::ScopedLockType sl (proc.lock);
    auto& s = pat().s[step];
    const int v = jlimit (-12, 24, semis);
    int o = (int) std::floor (v / 12.0), nn = v - o * 12;
    if (o == 2) { o = 1; nn = 12; }
    s.oct = (int8) o; s.note = (int8) nn;
    if (s.time != a3::tNote) s.time = a3::tNote;
}

void Acid3Editor::stepMenu (int step)
{
    PopupMenu m;
    m.addItem (1, "End pattern at this step");
    m.addSeparator();
    m.addItem (2, "Shift pattern left"); m.addItem (3, "Shift pattern right");
    m.addItem (4, "Transpose +1"); m.addItem (5, "Transpose -1"); m.addItem (6, "Transpose +12"); m.addItem (7, "Transpose -12");
    SafePointer<Acid3Editor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withMousePosition(), [safe, step] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc; const int c = p.curPat.load();
        p.pushUndo();
        if (r == 1) { const SpinLock::ScopedLockType sl (p.lock); safe->pat().length = step + 1; }
        if (r == 2) p.shiftPattern (c, -1);
        if (r == 3) p.shiftPattern (c, 1);
        if (r >= 4) { const int t[] = { 1, -1, 12, -12 }; p.transposePattern (c, t[r - 4]); }
    });
}

void Acid3Editor::patternMenu (int num)
{
    const int idx = bank * 8 + num;
    PopupMenu m;
    m.addItem (1, "Copy"); m.addItem (2, "Paste", copySrc >= 0 && copySrc != idx);
    m.addSeparator();
    m.addItem (3, "Add to chain (" + String ((int) proc.chain.size()) + ")");
    m.addItem (4, "Play chain", ! proc.chain.empty(), proc.chainOn.load());
    m.addItem (5, "Clear chain", ! proc.chain.empty());
    SafePointer<Acid3Editor> safe (this);
    m.showMenuAsync (PopupMenu::Options().withMousePosition(), [safe, idx] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        if (r == 1) { safe->copySrc = idx; safe->flash ("COPIED"); }
        if (r == 2) { p.pushUndo(); p.copyPattern (safe->copySrc, idx); safe->flash ("PASTED"); }
        if (r == 3) { const SpinLock::ScopedLockType sl (p.lock); if ((int) p.chain.size() < a3::kChainMax) p.chain.push_back (idx); p.chainOn = true; }
        if (r == 4) p.chainOn = ! p.chainOn.load();
        if (r == 5) { const SpinLock::ScopedLockType sl (p.lock); p.chain.clear(); p.chainOn = false; p.chainPos = 0; }
    });
}

//==============================================================================
void Acid3Editor::mouseDown (const MouseEvent& e)
{
    if (help) { help = false; return; }
    const auto p = logical (e);
    const bool rc = e.mods.isPopupMenu();
    if (const int b = hitBtn (p); b >= 0)
    {
        if (rc) { if (b >= bPat1 && b <= bPat8) patternMenu (b - bPat1); return; }
        downBtn = b; midiDragging = false; pressBtn (b); return;
    }
    if (const int k = hitKnob (p); k >= 0)
    {
        if (rc) return;
        dragKnob = k; dragY = p.y; knobMoved = false;
        auto* prm = proc.apvts.getParameter (knobs[(size_t) k].id);
        dragVal = prm->getValue(); prm->beginChangeGesture();
        flash (String (knobs[(size_t) k].label) + " " + prm->getText (dragVal, 5));
        return;
    }
    if (page == 1 && kWave.contains (p) && proc.sample != nullptr)
    {
        const float u = jlimit (0.0f, 1.0f, (p.x - kWave.getX() - 8) / (kWave.getWidth() - 16));
        proc.pushUndo();
        dragWave = std::abs (u - proc.param ("sStart")) < std::abs (u - proc.param ("sEnd")) ? 1 : 2;
        proc.setParam (dragWave == 1 ? "sStart" : "sEnd", u);
        return;
    }
    int s, row;
    if (! hitCell (p, s, row)) return;
    if (rc && row != rGate) { stepMenu (s); return; }
    proc.pushUndo();
    int note = 0; bool acc = false;
    {
        const SpinLock::ScopedLockType sl (proc.lock);
        auto& st = pat().s[s];
        if (s >= pat().length) pat().length = s + 1;
        if (row == rGate)
        {
            if (rc) st.time = (int8) (st.time == a3::tTie ? a3::tNote : a3::tTie);
            else { st.time = (int8) (st.time == a3::tRest ? a3::tNote : a3::tRest); dragRow = row; paintVal = st.time; }
        }
        if (row == rOct) { if (st.note == 12 && st.oct == 1) st.note = 0; st.oct = (int8) (st.oct == 0 ? 1 : st.oct == 1 ? -1 : 0); }
        if (row == rAcc) { st.acc = ! st.acc; paintVal = st.acc; dragRow = row; }
        if (row == rSlide) { st.slide = ! st.slide; paintVal = st.slide; dragRow = row; }
        if (row == rNote) { dragRow = row; dragStep = s; dragY = p.y; dragStartPitch = st.oct * 12 + st.note; note = 36 + dragStartPitch; acc = st.acc; }
    }
    if (row == rNote && ! proc.playingNow.load()) { audition = note; proc.uiNote (note, true, acc); }
}

void Acid3Editor::mouseDrag (const MouseEvent& e)
{
    const auto p = logical (e);
    if (downBtn == bMidi && ! midiDragging && e.getDistanceFromDragStart() > 6)
    {
        midiDragging = true;
        const auto f = proc.exportMidi (proc.curPat.load());
        if (f.existsAsFile()) DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        else flash ("EXPORT FAILED");
        downBtn = -1;
        return;
    }
    if (dragKnob >= 0)
    {
        if (! knobMoved)
        {
            if (std::abs (dragY - p.y) < 1.0f) return;
            knobMoved = true; proc.pushUndo();
        }
        auto& k = knobs[(size_t) dragKnob];
        auto* prm = proc.apvts.getParameter (k.id);
        dragVal = jlimit (0.0f, 1.0f, dragVal + (dragY - p.y) / (e.mods.isShiftDown() ? 1000.0f : 200.0f));
        dragY = p.y;
        prm->setValueNotifyingHost (dragVal);
        flash (String (k.label) + " " + prm->getText (prm->getValue(), 5));
        return;
    }
    if (dragWave > 0)
    {
        proc.setParam (dragWave == 1 ? "sStart" : "sEnd", jlimit (0.0f, 1.0f, (p.x - kWave.getX() - 8) / (kWave.getWidth() - 16)));
        return;
    }
    if (dragRow == rNote)
    {
        const int d = (int) ((dragY - p.y) / 8.0f);
        const auto& st = pat().s[dragStep];
        if (d == 0 && st.oct * 12 + st.note == dragStartPitch) return;
        const int v = jlimit (-12, 24, dragStartPitch + d);
        if (st.oct * 12 + st.note == v) return;
        shiftPitch (dragStep, v);
        if (! proc.playingNow.load()) { if (audition >= 0) proc.uiNote (audition, false); audition = 36 + v; proc.uiNote (audition, true); }
        flash (String ("NOTE ") + kNames[(v + 12) % 12] + String ((36 + v) / 12 - 2));
        return;
    }
    int s, row;
    if (dragRow != rNone && hitCell (p, s, row) && row == dragRow)
    {
        const SpinLock::ScopedLockType sl (proc.lock);
        auto& st = pat().s[s];
        if (s >= pat().length) return;
        if (row == rGate) st.time = (int8) paintVal;
        if (row == rAcc) st.acc = paintVal != 0;
        if (row == rSlide) st.slide = paintVal != 0;
    }
}

void Acid3Editor::mouseUp (const MouseEvent&)
{
    if (dragKnob >= 0) proc.apvts.getParameter (knobs[(size_t) dragKnob].id)->endChangeGesture();
    if (audition >= 0) { proc.uiNote (audition, false); audition = -1; }
    dragKnob = downBtn = -1; dragRow = rNone; dragWave = 0;
}

void Acid3Editor::mouseDoubleClick (const MouseEvent& e)
{
    if (help || hitBtn (logical (e)) >= 0) return;
    if (const int k = hitKnob (logical (e)); k >= 0)
    {
        proc.pushUndo();
        auto* prm = proc.apvts.getParameter (knobs[(size_t) k].id);
        prm->setValueNotifyingHost (prm->getDefaultValue());
        dragVal = prm->getValue();
    }
}

void Acid3Editor::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
{
    if (help || w.deltaY == 0.0f) return;
    const auto p = logical (e);
    const int dir = w.deltaY > 0 ? 1 : -1;
    const auto now = Time::getMillisecondCounter();
    auto snap = [&] { if (now - lastWheel > 700) proc.pushUndo(); lastWheel = now; };
    int s, row;
    if (const int k = hitKnob (p); k >= 0)
    {
        snap();
        auto* prm = proc.apvts.getParameter (knobs[(size_t) k].id);
        prm->setValueNotifyingHost (jlimit (0.0f, 1.0f, prm->getValue() + dir * 0.02f));
        flash (String (knobs[(size_t) k].label) + " " + prm->getText (prm->getValue(), 5));
    }
    else if (hitCell (p, s, row) && row == rNote) { snap(); shiftPitch (s, pat().s[s].oct * 12 + pat().s[s].note + dir); }
}
