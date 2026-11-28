// The Copilot panel: a chat with an AI that can change the song. Its conversation lives in Studio (App/AiChat), so the panel
// can be closed, made again with a new theme, or put in a window of its own without losing it. Beside the chat: the log of
// everything an AI did, from here or from another program through the MCP server.
#include "App/AiChat.h"
#include "App/Pages.h"

namespace lb
{
namespace
{
// The conversation, drawn: the person's words to the right, the AI's to the left, what it did and Loopblade's notes in
// small letters between.
class Talk final : public juce::Component
{
public:
    explicit Talk (AiChat& c) : chat (c) { setTitle ("The conversation"); }
    int heightFor (int width)
    {
        int h = 8;
        for (auto& l : chat.transcript()) h += (int) std::ceil (layout (l, width).getHeight()) + 18;
        return std::max (h, 60);
    }
    void paint (juce::Graphics& g) override
    {
        if (chat.transcript().empty())
        {
            g.setColour (col::inkSoft);
            g.setFont (uiFont (15));
            g.drawFittedText ("Ask for anything in your own words, for example:\n\"make a 4-bar disco bassline in A minor on a new track\"\n\nOr press one of the buttons below. "
                              "Each answer's changes are one step to undo.",
                              getLocalBounds().reduced (14), juce::Justification::topLeft, 8, 0.9f);
            return;
        }
        float y = 8;
        for (auto& l : chat.transcript())
        {
            const auto t = layout (l, getWidth());
            const float h = t.getHeight();
            const bool you = l.who == AiChat::Line::Who::you;
            const float w = std::min ((float) getWidth() - 40, t.getWidth() + 20);
            juce::Rectangle<float> box (you ? (float) getWidth() - w - 8 : 8, y, w, h + 10);
            if (l.who == AiChat::Line::Who::you || l.who == AiChat::Line::Who::ai)
            {
                g.setColour (you ? col::green.withAlpha (0.22f) : col::panelLight.withAlpha (0.5f));
                g.fillPath (cutCorners (box, 8));
            }
            t.draw (g, box.reduced (10, 5));
            y += h + 18;
        }
    }

private:
    juce::TextLayout layout (const AiChat::Line& l, int width) const
    {
        using W = AiChat::Line::Who;
        juce::AttributedString a;
        const bool small = l.who == W::did || l.who == W::note;
        a.append (l.who == W::did ? "Did: " + l.text : l.text, uiFont (small ? 13.0f : 15.0f, l.who == W::note), small ? (l.who == W::note ? col::warn : col::inkSoft) : col::ink);
        juce::TextLayout t;
        t.createLayout (a, (float) std::max (80, width - 60));
        return t;
    }
    AiChat& chat;
};

class CopilotPanel final : public juce::Component, private juce::ChangeListener
{
public:
    CopilotPanel (Studio& s, Shell& sh) : studio (s), shell (sh), talk (s.chat())
    {
        setTitle ("Copilot");
        view.setViewedComponent (&talk, false);
        view.setScrollBarsShown (true, false);
        backend.addItem ("Claude", 1);
        backend.addItem ("A model on this computer", 2);
        backend.setSelectedId (s.chat().backend() == AiChat::Backend::local ? 2 : 1, juce::dontSendNotification);
        backend.setTitle ("Copilot: which AI");
        setInfo (backend, "Claude (Anthropic's API: a key goes in Settings > AI) or a model running on this computer in LM Studio, fully offline");
        backend.onChange = [this] { studio.chat().setBackend (backend.getSelectedId() == 2 ? AiChat::Backend::local : AiChat::Backend::claude); };
        mode.addItem ("Just do it", 1);
        mode.addItem ("Teach me", 2);
        mode.setSelectedId (s.chat().mode() == AiChat::Mode::teachMe ? 2 : 1, juce::dontSendNotification);
        mode.setTitle ("Copilot: how it works with you");
        setInfo (mode, "Just do it: it makes the change and says so in one line. Teach me: one step at a time, explained, and then it is your turn");
        mode.onChange = [this] { studio.chat().setMode (mode.getSelectedId() == 2 ? AiChat::Mode::teachMe : AiChat::Mode::justDoIt); };
        actions.setClickingTogglesState (true);
        actions.setTitle ("Copilot: what AI did");
        setInfo (actions, "Everything an AI did in this song, from here or from another program through the MCP server");
        actions.onClick = [this] { showWhich(); };
        fresh.setTitle ("Copilot: a new conversation");
        setInfo (fresh, "Starts a new conversation. What was changed stays");
        fresh.onClick = [this] { studio.chat().clear(); };
        apart.setTitle ("Copilot: in a window of its own");
        setInfo (apart, "Puts the Copilot in a window of its own, for another screen, and back");
        apart.onClick = [this] { shell.isDetached ("Copilot") ? shell.dockSection ("Copilot") : shell.detachSection ("Copilot"); };
        input.setTitle ("Copilot: ask");
        input.setTextToShowWhenEmpty ("Ask in your own words...", col::inkSoft);
        input.setMultiLine (false);
        input.setReturnKeyStartsNewLine (false);
        input.onReturnKey = [this] { go(); };
        setInfo (input, "What you would like. Enter sends it");
        go_.setTitle ("Copilot: send");
        go_.onClick = [this] { studio.chat().isBusy() ? studio.chat().stopAsking() : go(); };
        for (auto& [label, prompt] : AiChat::quickActions())
        {
            auto b = std::make_unique<juce::TextButton> (label);
            b->setTitle ("Copilot: " + label);
            setInfo (*b, juce::String ("Asks: ") + prompt);
            b->onClick = [this, p = prompt] { studio.chat().send (p); };
            addAndMakeVisible (*b);
            quick.push_back (std::move (b));
        }
        log.setMultiLine (true);
        log.setReadOnly (true);
        log.setTitle ("What AI did");
        for (auto* c : std::initializer_list<juce::Component*> { &view, &backend, &mode, &actions, &fresh, &apart, &input, &go_ })
            addAndMakeVisible (c);
        addChildComponent (log);
        studio.chat().onChange = [safe = juce::Component::SafePointer<CopilotPanel> (this)]
        {
            if (safe != nullptr) safe->changed();
        };
        studio.ai().addChangeListener (this);
        changed();
    }
    ~CopilotPanel() override
    {
        studio.ai().removeChangeListener (this);
        studio.chat().onChange = nullptr;
    }
    void paint (juce::Graphics& g) override
    {
        drawGloss (g, getLocalBounds().toFloat().reduced (1), 10, col::panel.withAlpha (0.9f));
        g.setColour (col::ink);
        g.setFont (uiFont (18, true));
        g.drawText ("Copilot", head, juce::Justification::centredLeft);
        g.setColour (studio.chat().status().startsWith ("Waiting") ? col::warn : col::inkSoft);
        g.setFont (uiFont (13));
        g.drawText (studio.chat().status(), statusArea, juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        auto top = r.removeFromTop (30);
        apart.setBounds (top.removeFromRight (64).reduced (1));
        fresh.setBounds (top.removeFromRight (52).reduced (1));
        actions.setBounds (top.removeFromRight (70).reduced (1));
        head = top;
        auto choices = r.removeFromTop (30);
        backend.setBounds (choices.removeFromLeft (choices.getWidth() * 55 / 100).reduced (1, 2));
        mode.setBounds (choices.reduced (3, 2));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (32);
        go_.setBounds (bottom.removeFromRight (70).reduced (1));
        input.setBounds (bottom.reduced (0, 1));
        statusArea = r.removeFromBottom (22);
        const int perRow = 2, rows = ((int) quick.size() + perRow - 1) / perRow;
        auto grid = r.removeFromBottom (rows * 30);
        for (int i = 0; i < (int) quick.size(); ++i)
            quick[(size_t) i]->setBounds (grid.getX() + (i % perRow) * grid.getWidth() / perRow, grid.getY() + (i / perRow) * 30, grid.getWidth() / perRow - 4, 26);
        r.removeFromBottom (6);
        view.setBounds (r);
        log.setBounds (r);
        layoutTalk();
    }

private:
    void go()
    {
        const auto text = input.getText().trim();
        if (text.isEmpty()) return;
        input.clear();
        studio.chat().send (text);
    }
    void changed()
    {
        go_.setButtonText (studio.chat().isBusy() ? "Stop" : "Send");
        for (auto& b : quick) b->setEnabled (! studio.chat().isBusy());
        layoutTalk();
        view.setViewPosition (0, std::max (0, talk.getHeight() - view.getHeight()));      // the newest in sight
        repaint();
    }
    void layoutTalk()
    {
        const int w = std::max (100, view.getWidth() - view.getScrollBarThickness());
        talk.setSize (w, talk.heightFor (w));
        talk.repaint();
    }
    void showWhich()
    {
        const bool l = actions.getToggleState();
        log.setVisible (l);
        view.setVisible (! l);
        if (l) changeListenerCallback (nullptr);
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        juce::String t;
        const auto& all = studio.ai().log();
        for (auto it = all.rbegin(); it != all.rend(); ++it)
            t << it->at.toString (false, true, true, true) << "  " << it->source << "  " << it->what << "  [" << it->outcome << "]\n";
        if (t.isEmpty()) t = "Nothing yet. Everything an AI does in Loopblade is listed here, newest first.";
        log.setText (t, false);
    }
    Studio& studio;
    Shell& shell;
    Talk talk;
    juce::Viewport view;
    juce::ComboBox backend, mode;
    juce::TextButton actions { "Actions" }, fresh { "New" }, apart { "Window" }, go_ { "Send" };
    juce::TextEditor input, log;
    std::vector<std::unique_ptr<juce::TextButton>> quick;
    juce::Rectangle<int> head, statusArea;
};
}

std::unique_ptr<juce::Component> makeCopilotPanel (Studio& s, Shell& sh)
{
    return std::make_unique<CopilotPanel> (s, sh);
}
}
