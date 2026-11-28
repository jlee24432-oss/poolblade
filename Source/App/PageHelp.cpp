// Help.
#include "App/Pages.h"

namespace lb
{
namespace
{
class HelpPage final : public Page, private juce::ListBoxModel
{
public:
    HelpPage (Studio& s, Shell& sh) : Page (s, sh, "Help", Icon::star, 0xffe8ff00)
    {
        search.setTextToShowWhenEmpty ("Search help", col::textSoft);
        search.setTitle ("Search help");
        search.onTextChange = [this] { filter(); };
        list.setModel (this);
        list.setTitle ("Help topics");
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        for (auto* c : std::initializer_list<juce::Component*> { &search, &list, &go, &tour, &helper, &info, &up, &down }) addAndMakeVisible (c);
        up.onClick = [this] { list.selectRow (std::max (0, list.getSelectedRow() - 1)); };
        down.onClick = [this] { list.selectRow (std::min ((int) shown.size() - 1, list.getSelectedRow() + 1)); };
        down.getProperties().set ("navFirst", true);
        go.onClick = [this]
        {
            if (const auto* t = topic()) shell.showPage (t->page);
        };
        go.setColour (juce::TextButton::buttonColourId, col::green);
        tour.onClick = [this] { shell.startTour(); };
        helper.onClick = [this] { shell.showHelper (true); };
        info.onClick = [this] { shell.setInfoBar (! shell.hasInfoBar()); };
        filter();
    }
    juce::String help() const override { return "Search, or pick a topic. Take me there opens the right blade."; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 12);
        auto side = r.removeFromLeft (std::min (320, r.getWidth() * 2 / 5));
        search.setBounds (side.removeFromTop (36));
        side.removeFromTop (6);
        auto nav = side.removeFromBottom (42);
        up.setBounds (nav.removeFromLeft (nav.getWidth() / 2).reduced (2));
        down.setBounds (nav.reduced (2));
        sideArea = side;
        list.setRowHeight (juce::roundToInt (34 * std::max (1.0f, theme().textScale)));
        list.setBounds (side.reduced (4));
        list.scrollToEnsureRowIsOnscreen (std::max (0, list.getSelectedRow()));
        r.removeFromLeft (14);
        auto top = r.removeFromTop (44);
        const int w = std::min (160, top.getWidth() / 3);
        for (auto* b : { &tour, &helper, &info }) b->setBounds (top.removeFromLeft (w).reduced (2));
        r.removeFromTop (8);
        area = r;
        go.setBounds (r.reduced (20).removeFromBottom (46).removeFromLeft (180));
    }
    void paint (juce::Graphics& g) override
    {
        drawInset (g, sideArea.toFloat(), 10);
        g.setColour (col::card);
        g.fillRoundedRectangle (area.toFloat(), 2);
        const auto* t = topic();
        if (t == nullptr) return;
        auto r = area.reduced (24, 18);
        g.setColour (col::ink);
        g.setFont (uiFont (28, true));
        g.drawFittedText (t->title, r.removeFromTop (44), juce::Justification::centredLeft, 1, 0.8f);
        juce::AttributedString a;
        a.append (t->body, uiFont (18), col::ink);
        a.setLineSpacing (5);
        juce::TextLayout l;
        l.createLayout (a, (float) r.getWidth());
        l.draw (g, r.toFloat());
    }

private:
    const HelpTopic* topic() const
    {
        const int i = list.getSelectedRow();
        return i >= 0 && i < (int) shown.size() ? shown[(size_t) i] : nullptr;
    }
    void filter()
    {
        shown.clear();
        const auto words = juce::StringArray::fromTokens (search.getText().toLowerCase(), " ", "");
        for (auto& t : helpTopics())
        {
            bool ok = true;
            for (auto& w : words) ok = ok && (t.title + " " + t.body).toLowerCase().contains (w);
            if (ok) shown.push_back (&t);
        }
        list.updateContent();
        list.selectRow (0);
        repaint();
    }
    int getNumRows() override { return (int) shown.size(); }
    juce::String getNameForRow (int r) override { return r >= 0 && r < (int) shown.size() ? shown[(size_t) r]->title : juce::String(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 6, col::green);
        g.setColour (col::text);
        g.setFont (uiFont (16, sel));
        g.drawFittedText (shown[(size_t) row]->title, 12, 0, w - 16, h, juce::Justification::centredLeft, 1, 0.8f);
    }
    void selectedRowsChanged (int) override
    {
        list.scrollToEnsureRowIsOnscreen (list.getSelectedRow());
        repaint();
    }
    TextBox search;
    juce::ListBox list;
    juce::TextButton go { "Take me there" }, tour { "Guided tour" }, helper { "Helper (F3)" }, info { "Info bar (F2)" }, up { "Previous" }, down { "Next" };
    std::vector<const HelpTopic*> shown;
    juce::Rectangle<int> area, sideArea;
};
}

std::unique_ptr<Page> makeHelpPage (Studio& s, Shell& sh)
{
    return std::make_unique<HelpPage> (s, sh);
}
}
