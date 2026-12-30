// SPDX-License-Identifier: GPL-3.0-or-later
// ixi audio template (from Clinamen) — the cards of the side panel that the user puts in the order they like, and that all fold (README §3, "Cards that move").
// For a panel that is one component which lays out everything in resized(): no card has to become a component. The code that laid out each card goes, as it is,
// into a function given to add(); this class calls them in the order of the user, hides the body of the closed ones, and does the bar, the drag and the paint.
//
//   In the constructor, in the order of the app (its own cards first; SAMPLING, SESSIONS and SETTINGS last):
//       cards.add ("pad", { &volSlider, ... }, [this] (juce::Rectangle<int> top) { ...; return bottom; });
//       cards.onHeight = [this] { panel lays out again: its height may be another };       // an order or a fold has changed
//       cards.onOrder  = [this] { model.cardOrder = cards.getOrder(); };                    // the app's state, never the sessions
//       cards.onFold   = [this] (const juce::String& name) { model.toggleCard (name); };    // double-click on the bar; the title line does the same
//   resized():            for each card setOpen (name, ...); height = cards.layOut (8, 6, getWidth() - 16);
//   paint():              cards.paint (g);        paintOverChildren(): cards.paintOver (g);
//   Esc, in the editor:   if (cards.cancelDrag()) return true;       reset to default: cards.setOrder ({});
// To keep in mind (Lauki, the first one that used it):
//   - cancelDrag() also when the app goes to full screen, which hides the panel, and when another state is loaded.
//   - setOrder() lays out only if the order is another. A state that comes with the window open and changes only what is open: the app lays out.
//   - Over the title line of a card that did not fold before, the badges and labels must let the click through to it, or it does not open there.
//   - `new session` keeps the order, `reset to default` does not: mind it if they share a function.
#pragma once

#include <JuceHeader.h>
#include "../look/IxiUiKit.h"

namespace ixi::ui
{

class CardStack : private juce::Timer
{
public:
    static constexpr int kGap = 6;

    explicit CardStack (juce::Component& panelContent) : content (panelContent) {}

    /** name: what the saved order calls it. It must never change. body: what goes away when it is closed (all but the title line and its badges).
        layOut: places the card, whose corner and width it is given, and returns its bottom. */
    void add (const juce::String& name, std::vector<juce::Component*> body, std::function<int (juce::Rectangle<int>)> layOut)
    {
        cards.push_back (std::make_unique<Card> (*this, name, std::move (body), std::move (layOut)));
        order.push_back (cards.back().get());
        content.addAndMakeVisible (cards.back()->grip);
    }

    std::function<void()> onHeight, onOrder;
    std::function<void (const juce::String&)> onFold;

    void setOpen (const juce::String& name, bool open)   { if (auto* c = find (name)) c->open = open; }
    bool isOpen (const juce::String& name) const         { auto* c = find (name); return c != nullptr && c->open; }
    juce::Rectangle<int> getBounds (const juce::String& name) const { auto* c = find (name); return c != nullptr ? c->area : juce::Rectangle<int>(); }

    /** From inside a card's layOut: a thin line across it. */
    void separator (int y) { if (placing != nullptr) placing->lines.push_back (y); }

    /** Places every card, and returns the height of the panel. */
    int layOut (int x, int top, int width)
    {
        int y = top;
        for (auto* c : order)
        {
            c->lines.clear();
            placing = c;
            int bottom = c->layOut ({ x, y, width, 0 });
            placing = nullptr;
            if (! c->open)
            {
                for (auto* b : c->body) b->setBounds ({});
                c->lines.clear();
                bottom = y + FoldHead::kClosed;
            }
            c->area = { x, y, width, bottom - y };
            c->grip.setBounds (x + width / 2 - Grip::W / 2, y - kGap, Grip::W, Grip::H);
            c->grip.toFront (false);
            y = bottom + kGap;
        }
        return y;
    }

    /** What the app has remembered. A card that it does not know goes after the one it follows in the app; a name that no longer exists is left out. */
    void setOrder (const juce::StringArray& saved)
    {
        const auto all = names();
        juce::StringArray list;
        for (auto& n : saved) if (all.contains (n)) list.addIfNotAlreadyThere (n);
        for (int i = 0; i < all.size(); ++i)
            if (! list.contains (all[i])) list.insert (i > 0 ? list.indexOf (all[i - 1]) + 1 : 0, all[i]);
        std::vector<Card*> wanted;
        for (auto& n : list) wanted.push_back (find (n));
        if (wanted == order) return;
        cancelDrag();
        order = wanted;
        if (onHeight) onHeight();
    }

    /** Empty when it is the one of the app: who never moved a card gets the order of a later version. */
    juce::StringArray getOrder() const { const auto list = getShown(); return list == names() ? juce::StringArray() : list; }
    juce::StringArray getShown() const { juce::StringArray list; for (auto* c : order) list.add (c->name); return list; }

    /** Esc, or another state. False: there was none. */
    bool cancelDrag()
    {
        if (held == nullptr) return false;
        stopTimer();
        held = nullptr;
        line = -1;
        for (auto& c : cards) c->grip.down = false;
        content.repaint();
        return true;
    }

    void paint (juce::Graphics& g) const
    {
        for (auto* c : order)
        {
            paintCard (g, c->area);
            for (int y : c->lines) paintSeparator (g, c->area, y);
        }
    }

    /** The card in the hand, paler, and where it would fall. */
    void paintOver (juce::Graphics& g) const
    {
        if (held == nullptr) return;
        g.setColour (panel.withAlpha (0.6f));
        g.fillRect (held->area);
        if (line < 0) return;
        g.setColour (blue);
        g.fillRoundedRectangle ((float) held->area.getX(), (float) line, (float) held->area.getWidth(), 2.0f, 1.0f);
    }

    // for the tests
    juce::Component* getGrip (const juce::String& name) { auto* c = find (name); return c != nullptr ? &c->grip : nullptr; }
    std::function<int()> pointerY;                       // the mouse's, over the panel

private:
    struct Card;

    /** The bar, and some room around it to catch it, from the gap above the card. */
    struct Grip : juce::Component, juce::SettableTooltipClient
    {
        static constexpr int W = 72, H = 16;
        Grip (CardStack& s, Card& c) : stack (s), card (c)
        {
            setTooltip ("Drag to move this card. Double-click to open or close it");
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            setMouseClickGrabsKeyboardFocus (false);
            setRepaintsOnMouseActivity (true);
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (isMouseOverOrDragging() ? muted : slate300);
            g.fillRoundedRectangle (24.0f, 9.0f, 24.0f, 3.0f, 1.5f);
        }
        void mouseDown (const juce::MouseEvent& e) override { down = e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu(); }
        void mouseDrag (const juce::MouseEvent& e) override { if (down && std::abs (e.getDistanceFromDragStartY()) >= 4) stack.gripMoved (card); }
        void mouseUp (const juce::MouseEvent&) override { down = false; stack.gripUp(); }
        void mouseDoubleClick (const juce::MouseEvent&) override { if (stack.onFold) stack.onFold (juce::String (card.name)); }
        CardStack& stack;
        Card& card;
        bool down = false;                               // Esc lets the card go, and the same drag does not take it again
    };

    struct Card
    {
        Card (CardStack& s, const juce::String& n, std::vector<juce::Component*> b, std::function<int (juce::Rectangle<int>)> f)
            : name (n), body (std::move (b)), layOut (std::move (f)), grip (s, *this) {}
        const juce::String name;
        const std::vector<juce::Component*> body;
        const std::function<int (juce::Rectangle<int>)> layOut;
        bool open = true;
        juce::Rectangle<int> area;
        std::vector<int> lines;
        Grip grip;
    };

    Card* find (const juce::String& name) const
    {
        for (auto& c : cards) if (c->name == name) return c.get();
        return nullptr;
    }
    juce::StringArray names() const { juce::StringArray list; for (auto& c : cards) list.add (c->name); return list; }

    void gripMoved (Card& c)
    {
        if (held == nullptr)
        {
            held = &c;
            content.repaint();
            startTimerHz (60);                           // it goes on scrolling while the pointer waits at an end
        }
        place();
    }

    void timerCallback() override { place(); }

    /** Before the first card whose middle is under the pointer. */
    void place()
    {
        if (held == nullptr) return;
        const auto pointer = [this] { return pointerY ? pointerY() : content.getMouseXYRelative().y; };
        if (auto* view = content.findParentComponentOfClass<juce::Viewport>())
        {
            const int y = pointer() - view->getViewPositionY(), d = y < 30 ? -8 : y > view->getHeight() - 30 ? 8 : 0;
            if (d != 0) view->setViewPosition (0, juce::jlimit (0, std::max (0, content.getHeight() - view->getHeight()), view->getViewPositionY() + d));
        }
        const int y = pointer(), n = (int) order.size();
        int to = 0;
        while (to < n && y >= order[(size_t) to]->area.getCentreY()) ++to;
        const int at = (int) (std::find (order.begin(), order.end(), held) - order.begin());
        const bool stays = to == at || to == at + 1;
        const int l = stays ? -1 : to < n ? order[(size_t) to]->area.getY() - 4 : order.back()->area.getBottom() + 2;
        if (l == line && to == before) return;
        before = to;
        line = l;
        content.repaint();
    }

    void gripUp()
    {
        if (held == nullptr) return;
        place();
        auto* card = held;
        const bool stays = line < 0;
        auto* next = before < (int) order.size() ? order[(size_t) before] : nullptr;
        cancelDrag();
        if (stays) return;
        order.erase (std::find (order.begin(), order.end(), card));
        order.insert (next != nullptr ? std::find (order.begin(), order.end(), next) : order.end(), card);
        if (onHeight) onHeight();
        if (onOrder) onOrder();
    }

    juce::Component& content;
    std::vector<std::unique_ptr<Card>> cards;            // in the order of the app
    std::vector<Card*> order;
    Card* placing = nullptr;
    Card* held = nullptr;
    int before = 0, line = -1;                           // it would fall before the card with that index; line < 0: where it is
};

} // namespace ixi::ui
