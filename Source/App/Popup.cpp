#include "App/Popup.h"

namespace lb
{
juce::AudioBuffer<float> laserSound (double rate)
{
    const int n = (int) (rate * 0.34);
    juce::AudioBuffer<float> b (2, n);
    double phase[2] {}, low[2] {};
    for (int i = 0; i < n; ++i)
    {
        const double t = i / rate;
        const double hz = 170 + 3000 * std::exp (-t * 17);
        const double env = std::min (1.0, t / 0.002) * std::exp (-t * 9) * std::min (1.0, (n - i) / (0.02 * rate));
        for (int c = 0; c < 2; ++c)
        {
            phase[c] += hz * (c == 0 ? 0.994 : 1.006) / rate;
            phase[c] -= std::floor (phase[c]);
            const double saw = 2 * phase[c] - 1, sine = std::sin (phase[c] * juce::MathConstants<double>::twoPi);
            // a soft top: the sweep, not the fizz
            low[c] += (0.45 * saw + 0.55 * sine - low[c]) * std::min (1.0, juce::MathConstants<double>::twoPi * std::min (hz * 3, rate * 0.12) / rate);
            b.setSample (c, i, (float) (low[c] * env * 0.6));
        }
    }
    return b;
}

Popup::Popup()
{
    setInterceptsMouseClicks (true, false);
    setTitle ("Party message");
    setVisible (false);
}

void Popup::place (juce::Rectangle<int> area)
{
    const int w = std::min (kW, area.getWidth() - 20);
    setBounds (area.getCentreX() - w / 2, area.getBottom() - kH - 46, w, kH);
}

void Popup::show (const juce::String& title, const juce::String& text, juce::Colour c, bool sound)
{
    if (queue.size() >= 8) return;      // a whole party at once is enough
    queue.push_back ({ title, text, c, sound });
    juce::AccessibilityHandler::postAnnouncement (title + ". " + text, juce::AccessibilityHandler::AnnouncementPriority::medium);
    if (queue.size() > 1) return;
    began = juce::Time::getMillisecondCounterHiRes();
    setVisible (true);
    toFront (false);
    if (sound && onSound) onSound();
    startTimerHz (60);
}

void Popup::timerCallback()
{
    const double t = (juce::Time::getMillisecondCounterHiRes() - began) * 0.001;
    if (t > (kGrow + kOpen) * 2 + kHold)
    {
        queue.pop_front();
        if (queue.empty())
        {
            stopTimer();
            setVisible (false);
            return;
        }
        began = juce::Time::getMillisecondCounterHiRes();
        if (queue.front().sound && onSound) onSound();
    }
    // still while it only waits
    if (t < kGrow + kOpen + 0.1 || t > kGrow + kOpen + kHold - 0.1) repaint();
}

void Popup::clear()
{
    queue.clear();
    stopTimer();
    setVisible (false);
}

float Popup::openness() const
{
    if (theme().reduceMotion) return 1;
    const double t = (juce::Time::getMillisecondCounterHiRes() - began) * 0.001 - kGrow;
    const double x = t < kOpen ? t / kOpen : 1 - (t - kOpen - kHold) / kOpen;
    const double c = juce::jlimit (0.0, 1.0, x);
    return (float) (1 - std::pow (1 - c, 3));
}

void Popup::paint (juce::Graphics& g)
{
    if (queue.empty()) return;
    const auto& item = queue.front();
    const double t = (juce::Time::getMillisecondCounterHiRes() - began) * 0.001, total = (kGrow + kOpen) * 2 + kHold;
    const float grow = theme().reduceMotion ? 1.0f : (float) juce::jlimit (0.0, 1.0, std::min (t, total - t) / kGrow);
    const float ring = 64 * (0.4f + 0.6f * grow), open = openness();
    g.setOpacity (grow);
    const auto all = getLocalBounds().toFloat().reduced (4);
    const float w = ring + (all.getWidth() - ring) * open;
    const auto body = juce::Rectangle<float> (w, 58).withCentre (all.getCentre());
    if (open > 0.02f)
    {
        const auto shape = cutCorners (body, 14);
        g.setGradientFill (juce::ColourGradient (col::themed (0xf2121a26), 0, body.getY(), col::themed (0xf206090f), 0, body.getBottom(), false));
        g.fillPath (shape);
        g.setColour (item.colour.withAlpha (grow));
        g.strokePath (shape, juce::PathStrokeType (1.8f));
        // a blade of light along the foot, as far as it is open
        g.fillRect (body.getX() + ring, body.getBottom() - 3, (body.getWidth() - ring - 16) * open, 2.0f);
    }
    const auto disc = juce::Rectangle<float> (ring, ring).withCentre ({ body.getX() + ring / 2, body.getCentreY() });
    g.setColour (col::themed (0xff070a10).withAlpha (grow));
    g.fillEllipse (disc);
    for (int i = 3; i > 0; --i)
    {
        g.setColour (item.colour.withAlpha (grow * 0.16f));
        g.drawEllipse (disc.expanded ((float) i - 2), (float) i * 2);
    }
    g.setColour (item.colour.withAlpha (grow));
    g.drawEllipse (disc.reduced (1), 2);
    drawSymbol (g, disc.reduced (ring * 0.1f), false);
    if (open < 0.6f) return;
    const float ink = (open - 0.6f) / 0.4f;
    auto words = body.withTrimmedLeft (ring + 12).withTrimmedRight (14).reduced (0, 7);
    g.setColour (col::white.withAlpha (ink));
    g.setFont (uiFont (18, true));
    g.drawFittedText (item.title, words.removeFromTop (24).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
    g.setColour (col::white.withAlpha (ink * 0.75f));
    g.setFont (uiFont (14));
    g.drawFittedText (item.text, words.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
}

bool Popup::hitTest (int x, int y)
{
    return getLocalBounds().reduced (4, 9).contains (x, y) && openness() > 0.6f;
}

void Popup::mouseUp (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() < 8 && onClick) onClick();
}
}
