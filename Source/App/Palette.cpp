#include "App/Palette.h"

namespace lb
{
int findScore (const FoundThing& f, const juce::StringArray& words)
{
    if (words.isEmpty()) return 1;
    const auto title = f.title.toLowerCase(), rest = (f.kind + " " + f.words).toLowerCase();
    int total = 0;
    for (auto& w : words)
    {
        int s = 0;
        if (title == w)
            s = 100;
        else if (title.startsWith (w))
            s = 70;
        else if (title.contains (" " + w))
            s = 50;
        else if (title.contains (w))
            s = 30;
        else if (rest.startsWith (w) || rest.contains (" " + w))
            s = 20;
        else if (rest.contains (w))
            s = 8;
        if (s == 0) return 0;
        total += s;
    }
    return total * 100 / words.size() + 50 - std::min (50, title.length());      // the shorter name first
}

namespace
{
class PaletteBox final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener
{
public:
    PaletteBox (std::vector<FoundThing> all_, std::function<void()> c) : all (std::move (all_)), close (std::move (c))
    {
        setTitle ("Find anything");
        edit.setTitle ("Find anything");
        edit.setTextToShowWhenEmpty ("A blade, a plug-in, a track, a pattern, something to do...", col::textSoft);
        edit.setFont (uiFont (20));
        edit.onTextChange = [this] { find(); };
        edit.onReturnKey = [this] { run (list.getSelectedRow()); };
        edit.onEscapeKey = [this] { close(); };
        edit.addKeyListener (this);
        addAndMakeVisible (edit);
        list.setModel (this);
        list.setTitle ("Found");
        list.setRowHeight (32);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        addAndMakeVisible (list);
        find();
        juce::MessageManager::callAsync (
            [safe = juce::Component::SafePointer<PaletteBox> (this)]
            {
                if (safe != nullptr && safe->isShowing()) safe->edit.grabKeyboardFocus();
            });
    }
    ~PaletteBox() override { edit.removeKeyListener (this); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (18);
        edit.setBounds (r.removeFromTop (40));
        r.removeFromTop (8);
        list.setBounds (r);
    }
    void paint (juce::Graphics& g) override { drawInset (g, getLocalBounds().toFloat().reduced (2), 14); }

private:
    using juce::Component::keyPressed;      // the component's own stays in sight beside the listener's
    bool keyPressed (const juce::KeyPress& k, juce::Component*) override
    {
        const int by = k == juce::KeyPress::downKey ? 1 : k == juce::KeyPress::upKey ? -1 : 0;
        if (by == 0 || found.empty()) return false;
        list.selectRow (juce::jlimit (0, (int) found.size() - 1, list.getSelectedRow() + by));
        return true;
    }
    void find()
    {
        auto words = juce::StringArray::fromTokens (edit.getText().toLowerCase(), " ", "");
        words.removeEmptyStrings();
        std::vector<std::pair<int, size_t>> scored;
        for (size_t i = 0; i < all.size(); ++i)
            if (const int s = findScore (all[i], words); s > 0) scored.push_back ({ s, i });
        std::stable_sort (scored.begin(), scored.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        if (words.isEmpty()) std::stable_sort (scored.begin(), scored.end(), [] (auto& a, auto& b) { return a.second < b.second; });
        found.clear();
        for (auto& [s, i] : scored)
            if (found.size() < 200) found.push_back (i);
        list.updateContent();
        list.selectRow (0);
        list.repaint();
    }
    void run (int row)
    {
        if (row < 0 || row >= (int) found.size()) return;
        const auto go = all[found[(size_t) row]].go;
        close();
        if (go) go();
    }
    int getNumRows() override { return (int) found.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (row < 0 || row >= (int) found.size()) return;
        const auto& f = all[found[(size_t) row]];
        if (sel) drawGloss (g, juce::Rectangle<int> (w, h).toFloat().reduced (1), 5, col::green);
        auto r = juce::Rectangle<int> (w, h).reduced (10, 0);
        g.setColour (col::textSoft);
        g.setFont (uiFont (13));
        g.drawText (f.kind, r.removeFromRight (120), juce::Justification::centredRight);
        g.setColour (col::text);
        g.setFont (uiFont (16));
        g.drawFittedText (f.title, r, juce::Justification::centredLeft, 1, 0.8f);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { run (row); }
    juce::String getNameForRow (int row) override { return row >= 0 && row < (int) found.size() ? all[found[(size_t) row]].title : juce::String(); }
    std::vector<FoundThing> all;
    std::vector<size_t> found;
    std::function<void()> close;
    TextBox edit;
    juce::ListBox list;
};
}

std::unique_ptr<juce::Component> makePalette (std::vector<FoundThing> all, std::function<void()> close)
{
    return std::make_unique<PaletteBox> (std::move (all), std::move (close));
}
}
