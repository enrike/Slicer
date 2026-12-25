// ixi template (from Lauki; palette and fonts from look/IxiUiKit.h) — toast: dark rounded box at the bottom right of its parent,
// shown 2400 ms then faded out in 180 ms (same timings as the web version). Never takes clicks.
// Errors (something could not be done or found) are red and stay 5 s: toast.show ("Missing: kick.wav", true). Another error replaces
// one at once; any other message waits until the error has been there as long as a normal one.
// Usage: parent.addChildComponent (toast); toast.relayout = [&] { toast.placeIn (parent.getLocalBounds()); };
//        toast.show ("Session loaded: 8 pads."); toast.toFront (false);
#pragma once

#include "../look/IxiUiKit.h"

namespace ixi
{

class Toast : public juce::Component, private juce::Timer
{
public:
    static constexpr double showMs = 2400, errorMs = 5000, fadeMs = 180;

    Toast() { setInterceptsMouseClicks (false, false); }

    std::function<void()> relayout;   // call placeIn() from here (also from the parent's resized())
    juce::String text;
    juce::Font font = ui::sans (12.0f, true);
    juce::Colour background = ui::slate800, border = ui::slate700;   // same as Lauki and the web version
    juce::Colour errorBackground = ui::rose, errorBorder { 0xff9f1239 };
    std::function<double()> clock = [] { return juce::Time::getMillisecondCounterHiRes(); };   // ms; the tests put their own

    void show (const juce::String& msg, bool isError = false)
    {
        if (! isError && error && isVisible() && clock() - shownAt < showMs) { waiting = msg; return; }
        waiting.clear();
        text = msg;
        error = isError;
        shownAt = clock();
        alpha = 1;
        if (relayout) relayout();
        setVisible (true);
        repaint();
        startTimerHz (30);
    }
    bool isError() const { return error; }

    // bottom-right of the area, as wide as the text (two lines when it doesn't fit)
    void placeIn (juce::Rectangle<int> area, int margin = 16)
    {
        const int maxW = std::max (120, area.getWidth() - 2 * margin);
        const int w = juce::jlimit (120, maxW, (int) juce::GlyphArrangement::getStringWidth (font, text) + 30);
        const int h = 18 + 16 * (w >= maxW ? 2 : 1);
        setBounds (area.getRight() - margin - w, area.getBottom() - margin - h, w, h);
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour ((error ? errorBackground : background).withMultipliedAlpha (alpha)); g.fillRoundedRectangle (r, 6.0f);
        g.setColour ((error ? errorBorder : border).withMultipliedAlpha (alpha));     g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (juce::Colours::white.withMultipliedAlpha (alpha));
        g.setFont (font);
        g.drawFittedText (text, getLocalBounds().reduced (14, 4), juce::Justification::centredLeft, 3);
    }

    /** Called by the timer. */
    void update()
    {
        const double t = clock() - shownAt, hold = error ? errorMs : showMs;
        if (waiting.isNotEmpty() && t >= showMs) { show (juce::String (waiting)); return; }
        if (t < hold) { if (getTimerInterval() != 100) startTimer (100); return; }
        if (getTimerInterval() != 33) startTimer (33);
        alpha = (float) juce::jlimit (0.0, 1.0, 1.0 - (t - hold) / fadeMs);
        repaint();
        if (alpha <= 0) { stopTimer(); setVisible (false); }
    }

private:
    void timerCallback() override { update(); }

    double shownAt = 0;
    float alpha = 1;
    bool error = false;
    juce::String waiting;
};

} // namespace ixi
