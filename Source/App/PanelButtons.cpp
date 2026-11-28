// Settings > Buttons: what each controller button does, a Shift button for a second layer, and scripts.
#include "App/Form.h"
#include "App/Pages.h"
#include "App/Palette.h"
#include <map>

namespace lb
{
namespace
{
juce::String shownRef (const juce::String& ref)
{
    if (ref.startsWith ("do:")) return ref.substring (3);
    if (ref.startsWith ("script:")) return "Script: " + ref.substring (7);
    return ref;
}

// Everything a button can do, in a menu by kind; ids point into refs.
struct Choices
{
    juce::StringArray refs;      // index = id - 2; id 1 is "the usual"
    void fill (juce::ComboBox& box, const std::vector<FoundThing>& things, const PadSetup& setup, const juce::String& usual, const juce::String& current)
    {
        box.clear (juce::dontSendNotification);
        refs.clear();
        auto* root = box.getRootMenu();
        root->addItem (1, usual);
        std::map<juce::String, juce::PopupMenu> byKind;
        juce::StringArray order;
        const auto put = [&] (const juce::String& kind, const juce::String& ref, const juce::String& text)
        {
            if (! order.contains (kind)) order.add (kind);
            refs.add (ref);
            byKind[kind].addItem (refs.size() + 1, text);
        };
        for (auto& s : setup.scripts) put ("Scripts", "script:" + s.name, s.name);
        for (auto& t : things)
            if (t.kind != "Help" && refs.size() < 3000) put (t.kind, "do:" + t.title, t.title);
        for (auto& k : order) root->addSubMenu (k, byKind[k]);
        int id = 1;
        if (current.isNotEmpty())
        {
            const int i = refs.indexOf (current);
            if (i >= 0)
                id = i + 2;
            else
            {
                // what is not here today (an instrument of another song) stays chosen
                refs.add (current);
                root->addItem (refs.size() + 1, shownRef (current) + " (not in this song)");
                id = refs.size() + 1;
            }
        }
        box.setSelectedId (id, juce::dontSendNotification);
    }
    juce::String refOf (int id) const { return id >= 2 ? refs[id - 2] : juce::String(); }
};

class ButtonRow final : public juce::Component
{
public:
    explicit ButtonRow (PadButton b) : button (b)
    {
        setTitle (juce::String (padButtonName (b)) + " button");
        for (auto* c : { &press, &shifted })
        {
            addAndMakeVisible (*c);
            c->setTitle (juce::String (padButtonName (b)) + (c == &press ? " pressed" : " with Shift"));
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        const int w = (r.getWidth() - 10) / 2;
        press.setBounds (r.removeFromLeft (w));
        r.removeFromLeft (10);
        shifted.setBounds (r.removeFromLeft (w));
    }
    void paint (juce::Graphics& g) override
    {
        if (! lit) return;
        g.setColour (col::green.withAlpha (0.35f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().expanded (0, 2), 3);
    }
    const PadButton button;
    juce::ComboBox press, shifted;
    Choices pressChoices, shiftedChoices;
    bool lit = false;
};

// Records the next key pressed while it has the focus.
class ShortcutButton final : public juce::TextButton
{
public:
    ShortcutButton()
    {
        setWantsKeyboardFocus (true);
        onClick = [this]
        {
            listening = ! listening;
            show();
            if (listening) grabKeyboardFocus();
        };
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (! listening) return juce::TextButton::keyPressed (k);
        listening = false;
        if (k.getKeyCode() == juce::KeyPress::escapeKey || k.getKeyCode() == juce::KeyPress::backspaceKey)
            keys = {};
        else
            keys = k.getTextDescription();
        show();
        if (onKeys) onKeys (keys);
        return true;
    }
    void focusLost (FocusChangeType) override
    {
        listening = false;
        show();
    }
    void set (const juce::String& k)
    {
        keys = k;
        listening = false;
        show();
    }
    std::function<void (juce::String)> onKeys;

private:
    void show() { setButtonText (listening ? "Press the keys now (Esc: none)" : keys.isEmpty() ? juce::String ("No shortcut: press to set one") : "Shortcut: " + keys); }
    juce::String keys;
    bool listening = false;
};

class ButtonsForm final : public Form
{
public:
    ButtonsForm (Studio& s, Shell& sh)
        : Form ("Buttons and scripts", "Choose what each controller button does. Pick a Shift button to give every other button a second job while it is held. "
                                      "Scripts do several things in a row: run one from a button, a key of its own, or Find anything (Ctrl+K)."),
          studio (s),
          shell (sh)
    {
        things = shell.things();
        juce::StringArray names { "None" };
        for (int i = 0; i < kPadButtons; ++i) names.add (padButtonName ((PadButton) i));
        shiftBox = choice ("Shift button", "Held, it gives the other buttons their second job and does nothing itself. Shoulders and triggers suit it best.", names,
                           shell.padSetup().shift + 1,
                           [this] (int i)
                           {
                               auto& p = shell.padSetup();
                               p.shift = i - 1;
                               if (p.shift >= 0) p.press[(size_t) p.shift] = {};
                               save();
                               fillRows();
                           });
        header = add (std::make_unique<juce::Label> (juce::String(), juce::String ("Pressed                                                           With Shift held")), "Button", {}, 28);
        for (int i = 0; i < kPadButtons; ++i)
        {
            auto* r = add (std::make_unique<ButtonRow> ((PadButton) i), padButtonName ((PadButton) i), "What this button does, and what it does while Shift is held.", 40);
            r->press.onChange = [this, r]
            {
                shell.padSetup().press[(size_t) r->button] = r->pressChoices.refOf (r->press.getSelectedId());
                save();
            };
            r->shifted.onChange = [this, r]
            {
                shell.padSetup().shifted[(size_t) r->button] = r->shiftedChoices.refOf (r->shifted.getSelectedId());
                save();
            };
            rowsByButton.push_back (r);
        }
        button ("All buttons back to the usual", "Clears every choice above. Scripts stay.",
                [this]
                {
                    auto& p = shell.padSetup();
                    p.shift = -1;
                    p.press = {};
                    p.shifted = {};
                    shiftBox->setSelectedId (1, juce::dontSendNotification);
                    save();
                    fillRows();
                });

        pick = choice ("Script", "Choose a script to change, or make a new one.", {}, 0, [this] (int) { showScript(); });
        name = add (std::make_unique<juce::TextEditor>(), "Name", "What the script is called: buttons and Find anything show it by this name.", 38);
        name->onTextChange = [this]
        {
            if (auto* x = current())
            {
                const auto was = x->name;
                const auto n = name->getText().trim().substring (0, 60);
                if (n.isEmpty() || n == was) return;
                x->name = n;
                // buttons that run it follow the new name
                auto& p = shell.padSetup();
                for (auto* list : { &p.press, &p.shifted })
                    for (auto& ref : *list)
                        if (ref == "script:" + was) ref = "script:" + n;
                save();
                fillPick (n);
                fillRows();
            }
        };
        keys = add (std::make_unique<ShortcutButton>(), "Shortcut", "Keys that run this script anywhere in Loopblade, such as Ctrl+1.", 40);
        keys->onKeys = [this] (juce::String k)
        {
            if (auto* x = current())
            {
                x->shortcut = k;
                save();
            }
        };
        text = add (std::make_unique<juce::TextEditor>(), "Steps",
                    "One step a line. A name from Find anything does that thing; wait 2 beats, wait 500 ms, wait next bar; key ctrl + s; tempo 128 or tempo +2; say some words; "
                    "run another script. Anything after # is a note.",
                    230);
        text->setMultiLine (true, false);
        text->setReturnKeyStartsNewLine (true);
        text->setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 15.0f, juce::Font::plain));
        text->onTextChange = [this]
        {
            if (auto* x = current())
            {
                x->text = text->getText();
                save();
                check();
            }
        };
        problems = add (std::make_unique<juce::Label>(), "Check", "Whether Loopblade understands every line.", 56);
        problems->setJustificationType (juce::Justification::topLeft);
        run = button ("Run it now", "Runs the script once, as a button would.",
                      [this]
                      {
                          if (auto* x = current()) shell.runScript (x->name);
                      });
        remove = button ("Delete this script", "Buttons that ran it go back to the usual.",
                         [this]
                         {
                             auto& p = shell.padSetup();
                             const int i = pick->getSelectedItemIndex();
                             if (i < 0 || i >= (int) p.scripts.size()) return;
                             const auto gone = "script:" + p.scripts[(size_t) i].name;
                             p.scripts.erase (p.scripts.begin() + i);
                             for (auto* list : { &p.press, &p.shifted })
                                 for (auto& ref : *list)
                                     if (ref == gone) ref = {};
                             save();
                             fillPick ({});
                             fillRows();
                         });
        fillRows();
        fillPick ({});
    }

    void tick() override
    {
        const auto& p = shell.gamepads().state();
        for (auto* r : rowsByButton)
            if (const bool on = p.connected && p.is (r->button); on != r->lit)
            {
                r->lit = on;
                r->repaint();
            }
    }

    // for tests
    PadScript* current()
    {
        auto& p = shell.padSetup();
        const int i = pick->getSelectedItemIndex();
        return i >= 0 && i < (int) p.scripts.size() ? &p.scripts[(size_t) i] : nullptr;
    }

private:
    void save() { shell.padSetupChanged(); }
    void fillRows()
    {
        const auto& p = shell.padSetup();
        for (auto* r : rowsByButton)
        {
            const auto b = (size_t) r->button;
            const bool isShift = p.shift == (int) r->button;
            r->pressChoices.fill (r->press, things, p, isShift ? "Shift (nothing else)" : juce::String ("Usual: ") + usualPadAction (r->button), p.press[b]);
            r->shiftedChoices.fill (r->shifted, things, p, "Same as without Shift", p.shifted[b]);
            r->press.setEnabled (! isShift);
            r->shifted.setEnabled (! isShift && p.shift >= 0);
        }
    }
    void fillPick (const juce::String& select)
    {
        auto& p = shell.padSetup();
        pick->clear (juce::dontSendNotification);
        int i = 1, chosen = 0;
        for (auto& s : p.scripts)
        {
            if (s.name == select) chosen = i;
            pick->addItem (s.name, i++);
        }
        pick->addItem ("New script", 10000);
        if (chosen == 0 && ! p.scripts.empty()) chosen = 1;
        if (chosen > 0)
            pick->setSelectedId (chosen, juce::dontSendNotification);
        showScript();
    }
    void showScript()
    {
        auto& p = shell.padSetup();
        if (pick->getSelectedId() == 10000)
        {
            juce::String n = "Script 1";
            for (int k = 1; p.script (n) != nullptr; ++k) n = "Script " + juce::String (k + 1);
            p.scripts.push_back ({ n, {}, "# For example:\nPlay or stop\nwait 4 beats\nsay Here it comes\n" });
            save();
            fillPick (n);
            fillRows();
            return;
        }
        auto* x = current();
        for (auto* c : std::initializer_list<juce::Component*> { name, keys, text, run, remove }) c->setEnabled (x != nullptr);
        name->setText (x ? x->name : juce::String(), juce::dontSendNotification);
        text->setText (x ? x->text : juce::String(), juce::dontSendNotification);
        keys->set (x ? x->shortcut : juce::String());
        check();
    }
    void check()
    {
        auto* x = current();
        if (x == nullptr)
        {
            problems->setText ("Choose New script to make one.", juce::dontSendNotification);
            return;
        }
        const auto r = readScript (x->text, [this] (const juce::String& n) { return shell.knownThing (n); });
        problems->setText (r.problems.isEmpty() ? "Ready: " + juce::String ((int) r.steps.size()) + " steps" : r.problems.joinIntoString ("\n"), juce::dontSendNotification);
        problems->setColour (juce::Label::textColourId, r.problems.isEmpty() ? col::ink : col::bad);
    }

    [[maybe_unused]] Studio& studio;
    Shell& shell;
    std::vector<FoundThing> things;
    std::vector<ButtonRow*> rowsByButton;
    juce::ComboBox *shiftBox = nullptr, *pick = nullptr;
    juce::Label *header = nullptr, *problems = nullptr;
    juce::TextEditor *name = nullptr, *text = nullptr;
    ShortcutButton* keys = nullptr;
    juce::TextButton *run = nullptr, *remove = nullptr;
};
}

std::unique_ptr<Form> makeButtonsForm (Studio& s, Shell& sh)
{
    return std::make_unique<ButtonsForm> (s, sh);
}
}
