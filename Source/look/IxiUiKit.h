/*
    ixi audio — shared look for the JUCE apps (from Slicer, src/UiKit.h).
    SPDX-License-Identifier: GPL-3.0-or-later

    Palette (Tailwind slate + a few accents), fonts (CSS px -> JUCE height), flat bordered buttons
    with named styles, the "Sure?" ConfirmButton, badges, two-segment toggles, cheap text items,
    top-bar icons (Play, Stop, Panel), the ixi logo link,
    card painting and the LookAndFeel (combo, popup, slider, tick box, tooltip colours).
    Usage: `ixi::ui::IxiLookAndFeel lnf; setLookAndFeel (&lnf);` in the editor (and reset it
    to nullptr in the destructor), then build the UI from these components.
*/
#pragma once

#include <JuceHeader.h>

namespace ixi::ui
{
// ---- Unicode helpers (kept as UTF-8 escapes so every compiler is happy) -----
#define IXI_DELTA    "\xce\x94"
#define IXI_ARROW    "\xe2\x86\x92"
#define IXI_INF      "\xe2\x88\x9e"
#define IXI_MIDDOT   "\xc2\xb7"
#define IXI_ELLIPSIS "\xe2\x80\xa6"
#define IXI_ENDASH   "\xe2\x80\x93"
#define IXI_EMDASH   "\xe2\x80\x94"
#define IXI_TIMES    "\xc3\x97"
inline juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }

// ---- palette -----------------------------------------------------------------
inline const juce::Colour panel      { 0xfff5f6f8 };
inline const juce::Colour fg         { 0xff1f242d };
inline const juce::Colour muted      { 0xff64748b };
inline const juce::Colour line       { 0xffcfd4dc };
inline const juce::Colour lineSoft   { 0xffeef0f3 };
inline const juce::Colour slate100   { 0xfff1f5f9 };
inline const juce::Colour slate200   { 0xffe2e8f0 };
inline const juce::Colour slate300   { 0xffcbd5e1 };
inline const juce::Colour slate400   { 0xff94a3b8 };
inline const juce::Colour slate50    { 0xfff8fafc };
inline const juce::Colour slate700   { 0xff334155 };
inline const juce::Colour slate800   { 0xff1e293b };
inline const juce::Colour slate900   { 0xff0f172a };
inline const juce::Colour blue       { 0xff2563eb };
inline const juce::Colour blue500    { 0xff3b82f6 };
inline const juce::Colour green      { 0xff059669 };
inline const juce::Colour amber      { 0xffd97706 };
inline const juce::Colour rose       { 0xffbe123c };

// ---- fonts (CSS px -> JUCE font height) -------------------------------------
inline float cssToHeight (float cssPx) { return cssPx * 1.18f; }
inline juce::Font sans (float cssPx, bool bold = false)
{
    return juce::Font (juce::FontOptions (cssToHeight (cssPx), bold ? juce::Font::bold : juce::Font::plain));
}
inline juce::Font mono (float cssPx, bool bold = false)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), cssToHeight (cssPx),
                                          bold ? juce::Font::bold : juce::Font::plain));
}
inline float textWidth (const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth (f, s); }

/** Draws an image rendered at physical resolution over the whole component.
    At 1:1 it is a plain integer copy (the fastest path of the software renderer). */
inline void blit (juce::Graphics& g, const juce::Image& img, const juce::Component& c)
{
    if (img.getWidth() == c.getWidth() && img.getHeight() == c.getHeight())
        g.drawImageAt (img, 0, 0);
    else
        g.drawImageTransformed (img, juce::AffineTransform::scale ((float) c.getWidth() / (float) img.getWidth(),
                                                                   (float) c.getHeight() / (float) img.getHeight()));
}

//==============================================================================
/** A flat, bordered button like .btn / .btn-dark / .btn-play / ... */
class StyledButton : public juce::Button
{
public:
    struct Style
    {
        juce::Colour bg, bgHover, border, textColour;
        bool operator== (const Style& o) const { return bg == o.bg && bgHover == o.bgHover && border == o.border && textColour == o.textColour; }
        bool operator!= (const Style& o) const { return ! (*this == o); }
    };

    static Style normal()  { return { juce::Colours::white, slate100, line, slate700 }; }
    static Style dark()    { return { slate800, slate700, slate800, juce::Colours::white }; }
    static Style danger()  { return { juce::Colour (0xfffff1f2), juce::Colour (0xffffe4e6), juce::Colour (0xfffecdd3), rose }; }
    static Style armed()   { return { juce::Colour (0xffe11d48), juce::Colour (0xffe11d48), rose, juce::Colours::white }; }
    static Style play()    { return { blue, blue500, blue, juce::Colours::white }; }
    static Style stop()    { return { green, juce::Colour (0xff10b981), green, juce::Colours::white }; }
    static Style rec()     { return { juce::Colour (0xffdc2626), juce::Colour (0xffef4444), juce::Colour (0xffb91c1c), juce::Colours::white }; }
    static Style active()  { return { juce::Colour (0xfffef3c7), juce::Colour (0xfffde68a), juce::Colour (0xfffbbf24), juce::Colour (0xff78350f) }; }
    static Style axis()    { return { slate50, slate100, line, muted }; }
    static Style locked()  { return { rose, juce::Colour (0xffe11d48), juce::Colour (0xff9f1239), juce::Colours::white }; }

    StyledButton (const juce::String& buttonText = {}, Style s = normal(), float cssFont = 12.0f, bool monoFont = false)
        : juce::Button (buttonText), style (s), fontPx (cssFont), useMono (monoFont)
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    // Only repaint on a real change: editors refresh their buttons from timers several times a second
    // (Slicer's code review, Dec 2026: ~35 needless button repaints a second while idle).
    void setStyle (Style s)              { if (s != style) { style = s; repaint(); } }
    void setFontPx (float px)            { if (! juce::exactlyEqual (px, fontPx)) { fontPx = px; repaint(); } }
    void setIcon (std::function<void (juce::Graphics&, juce::Rectangle<float>, juce::Colour)> f) { icon = std::move (f); repaint(); }   // always repaints: set it on changes only
    void setRadius (float r)             { if (! juce::exactlyEqual (r, radius)) { radius = r; repaint(); } }
    bool showDot = false;                // blinking record dot
    bool dotVisible = true;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const float alpha = isEnabled() ? 1.0f : 0.4f;
        g.setColour ((over || down ? style.bgHover : style.bg).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, radius);
        g.setColour (style.border.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (r, radius, 1.0f);

        g.setFont (useMono ? mono (fontPx) : sans (fontPx));
        const auto label = getButtonText();
        float contentW = textWidth (g.getCurrentFont(), label);
        const float iconW = (icon || showDot) ? (showDot ? 7.0f : fontPx + 2.0f) : 0.0f;
        const float gap = (iconW > 0 && label.isNotEmpty()) ? 6.0f : 0.0f;
        contentW += iconW + gap;
        float x = r.getCentreX() - contentW * 0.5f;
        const auto textCol = style.textColour.withMultipliedAlpha (alpha);

        if (showDot)
        {
            if (dotVisible)
            {
                g.setColour (textCol);
                g.fillEllipse (x, r.getCentreY() - 3.5f, 7.0f, 7.0f);
            }
            x += iconW + gap;
        }
        else if (icon)
        {
            icon (g, { x, r.getCentreY() - iconW * 0.5f, iconW, iconW }, textCol);
            x += iconW + gap;
        }
        g.setColour (textCol);
        g.drawText (label, juce::Rectangle<float> (x, r.getY(), r.getRight() - x, r.getHeight()), juce::Justification::centredLeft, false);
    }

private:
    Style style;
    float fontPx;
    bool useMono;
    float radius = 4.0f;
    std::function<void (juce::Graphics&, juce::Rectangle<float>, juce::Colour)> icon;
};

//==============================================================================
/** Pitch Range: two thumbs, and dragging between them moves the whole range up or down with its width unchanged, as the region of a sound
    (owner, 27 Dec 2026). In place of a juce::Slider with TwoValueHorizontal; the rest is the same (setMinAndMaxValues, onValueChange, onDragStart, onDragEnd). */
class RangeSlider : public juce::Slider
{
public:
    RangeSlider() : juce::Slider (juce::Slider::TwoValueHorizontal, juce::Slider::NoTextBox) {}

    /** Between the thumbs, and on neither of them. */
    bool isOverBand (float x)
    {
        const auto r = (float) getLookAndFeel().getSliderThumbRadius (*this);
        return x > getPositionOfValue (getMinValue()) + r && x < getPositionOfValue (getMaxValue()) - r;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (isEnabled() && isOverBand (e.position.x) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        juce::Slider::mouseMove (e);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isEnabled() || ! e.mods.isLeftButtonDown() || ! isOverBand (e.position.x)) { juce::Slider::mouseDown (e); return; }
        lo0 = getMinValue(); hi0 = getMaxValue();
        band = std::make_unique<juce::Slider::ScopedDragNotification> (*this);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (band == nullptr) { juce::Slider::mouseDrag (e); return; }
        const double from = getMinimum(), to = getMaximum(), track = getPositionOfValue (to) - getPositionOfValue (from);
        if (track <= 0) return;
        double d = (to - from) * e.getDistanceFromDragStartX() / track;
        if (getInterval() > 0) d = getInterval() * std::round (d / getInterval());   // the width never changes, not even by rounding
        d = juce::jlimit (from - lo0, to - hi0, d);                                   // it stops whole at the ends
        setMinAndMaxValues (lo0 + d, hi0 + d, juce::sendNotificationSync);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (band == nullptr) juce::Slider::mouseUp (e); else band.reset();
    }

private:
    double lo0 = 0, hi0 = 0;
    std::unique_ptr<juce::Slider::ScopedDragNotification> band;   // while the range is dragged
};

/** setEnabled for a menu that a shortcut can switch off (Source, with R). Switched off while it has the keyboard, it would take the shortcuts with it: no key
    works until a click on the field (GrainBox, Dec 2026). So the editor takes the keyboard first. */
inline void enableMenu (juce::Component& menu, bool on)
{
    if (! on && menu.hasKeyboardFocus (true))
        if (auto* editor = menu.findParentComponentOfClass<juce::AudioProcessorEditor>()) editor->grabKeyboardFocus();
    menu.setEnabled (on);
}

/** The mouse wheel never changes a value (owner, 26 Dec 2026): over a slider it scrolls the panel under it. Call it with the editor
    once all its children are there, and again with a slider made later. */
inline void wheelOnlyScrolls (juce::Component& c)
{
    if (auto* s = dynamic_cast<juce::Slider*> (&c)) s->setScrollWheelEnabled (false);
    if (auto* b = dynamic_cast<juce::ComboBox*> (&c)) b->setScrollWheelEnabled (false);
    for (auto* child : c.getChildren()) wheelOnlyScrolls (*child);
}

/** Top-bar icons for StyledButton::setIcon (the same in every app): Play, Stop, Panel and Full Screen.
    Panel and Full Screen are icons without text (owner, 26 Dec 2026): setPanelButton, setFullScreenButton. */
inline void playIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    juce::Path p;
    p.addTriangle (r.getX() + 2, r.getY() + 1, r.getX() + 2, r.getBottom() - 1, r.getRight() - 1, r.getCentreY());
    g.setColour (c); g.fillPath (p);
}

inline void stopIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    g.setColour (c); g.fillRect (r.reduced (2.0f));
}

/** The side panel: a frame with its right part split off; that part is filled while the panel is shown. */
inline void drawPanelIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool shown)
{
    const float s = r.getWidth() / 24.0f;
    g.setColour (c);
    g.drawRoundedRectangle (r.getX() + 3 * s, r.getY() + 4 * s, 18 * s, 16 * s, 2 * s, 2 * s);
    if (shown) g.fillRect (r.getX() + 14 * s, r.getY() + 5 * s, 6 * s, 14 * s);
    else       g.drawLine (r.getX() + 15 * s, r.getY() + 4 * s, r.getX() + 15 * s, r.getY() + 20 * s, 2 * s);
}
inline void panelIcon      (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { drawPanelIcon (g, r, c, false); }
inline void panelShownIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) { drawPanelIcon (g, r, c, true); }

/** Full screen: the four corners of a frame. */
inline void fullScreenIcon (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    const float s = r.getWidth() / 24.0f, a = 4 * s, b = 20 * s, l = 5 * s;
    juce::Path p;
    for (const float x : { a, b })
        for (const float y : { a, b })
        {
            const float dx = x < 12 * s ? l : -l, dy = y < 12 * s ? l : -l;
            p.startNewSubPath (r.getX() + x + dx, r.getY() + y);
            p.lineTo (r.getX() + x, r.getY() + y);
            p.lineTo (r.getX() + x, r.getY() + y + dy);
        }
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (2 * s));
}

static constexpr int kIconButtonWidth = 32;   // Panel and Full Screen in the top bar

/** A button with an icon and no text: the tooltip says what it does, and the title is what a screen reader says. */
inline void setIconOnly (StyledButton& b, std::function<void (juce::Graphics&, juce::Rectangle<float>, juce::Colour)> icon,
                         const juce::String& title, const juce::String& tooltip)
{
    b.setButtonText ({});
    b.setFontPx (14.0f);   // the icon is 2 px more: 16
    b.setIcon (std::move (icon));
    b.setTitle (title);
    b.setTooltip (tooltip);
}

/** Call it at the start and whenever the panel is shown or hidden (not from a timer: it repaints). */
inline void setPanelButton (StyledButton& b, bool panelShown)
{
    setIconOnly (b, panelShown ? panelShownIcon : panelIcon, panelShown ? "Hide Panel" : "Show Panel",
                 panelShown ? "Hide the panel" : "Show the panel");
}

inline void setFullScreenButton (StyledButton& b)
{
    setIconOnly (b, fullScreenIcon, "Full Screen", "Full screen: only the field, without the top bar and the panel (V or F11). Esc comes back");
}

//==============================================================================
/** The ixi logo in the top bar, 20 px high: it is the link to the site (no separate text link).
    Pointing-hand cursor, tooltip "www.ixi-audio.net", a click opens https://www.ixi-audio.net. */
class LogoLink : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kHeight = 20;

    explicit LogoLink (juce::Image logo) : image (std::move (logo))
    {
        setTooltip ("www.ixi-audio.net");
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTitle ("ixi audio website");
    }

    /** Width for kHeight, keeping the image's proportions. */
    int idealWidth() const
    {
        return image.isValid() ? juce::roundToInt ((float) kHeight * (float) image.getWidth() / (float) image.getHeight()) : 0;
    }

    void paint (juce::Graphics& g) override
    {
        if (image.isValid())
            g.drawImage (image, getLocalBounds().toFloat(), juce::RectanglePlacement::centred);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()))
            juce::URL ("https://www.ixi-audio.net").launchInDefaultBrowser();
    }

private:
    juce::Image image;
};

//==============================================================================
/** A button for actions that lose something: the first click turns it into "Sure?"
    for 3 seconds, a second click in that time runs onConfirm.
    For a delete button that follows its card's badge (guide §3), set `asks` (false: the click runs onConfirm at once)
    and `minGapMs` (600: clicks closer than that to the previous one neither ask nor confirm). */
class ConfirmButton : public StyledButton, private juce::Timer
{
public:
    ConfirmButton (const juce::String& buttonText, Style s, float cssFont)
        : StyledButton (buttonText, s, cssFont), idleText (buttonText), idleStyle (s)
    {
        StyledButton::onClick = [this]
        {
            const auto now = juce::Time::getMillisecondCounter();
            const bool tooSoon = clicked && now - lastClick < (juce::uint32) minGapMs;
            clicked = true;
            lastClick = now;
            if (asks && ! asks()) { disarm(); if (onConfirm) onConfirm(); return; }
            if (tooSoon) return;
            if (! armed) { armed = true; setButtonText ("Sure?"); setStyle (StyledButton::armed()); startTimer (3000); return; }
            disarm();
            if (onConfirm) onConfirm();
        };
    }

    std::function<void()> onConfirm;
    std::function<bool()> asks;
    int minGapMs = 0;
    bool isArmed() const { return armed; }

    void disarm()
    {
        stopTimer();
        armed = false;
        setButtonText (idleText);
        setStyle (idleStyle);
    }

private:
    void timerCallback() override { disarm(); }

    juce::String idleText;
    Style idleStyle;
    bool armed = false, clicked = false;
    juce::uint32 lastClick = 0;
};

//==============================================================================
/** Small rounded pill (.badge, .badge-blue, ...). Optionally clickable. */
class Badge : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Tone { neutral, info, ok, warn, bad, all };   // all: solid amber, the card acts on every item (guide §3)

    void set (const juce::String& t, Tone tone, bool monoFont = true)
    {
        if (t == text && tone == currentTone && monoFont == useMono) return;
        text = t; currentTone = tone; useMono = monoFont;
        repaint();
    }
    const juce::String& getText() const { return text; }
    std::function<void()> onClick;

    int getIdealWidth() const { return (int) std::ceil (textWidth (font(), text)) + 14; }

    void paint (juce::Graphics& g) override
    {
        juce::Colour fgc = muted, bgc = slate100, bc = slate200;
        switch (currentTone)
        {
            case Tone::info:  fgc = juce::Colour (0xff1e40af); bgc = juce::Colour (0xffdbeafe); bc = juce::Colour (0xff93c5fd); break;
            case Tone::ok: fgc = juce::Colour (0xff065f46); bgc = juce::Colour (0xffd1fae5); bc = juce::Colour (0xff6ee7b7); break;
            case Tone::warn: fgc = juce::Colour (0xff92400e); bgc = juce::Colour (0xfffef3c7); bc = juce::Colour (0xfffcd34d); break;
            case Tone::bad:   fgc = juce::Colour (0xff9f1239); bgc = juce::Colour (0xffffe4e6); bc = juce::Colour (0xfffda4af); break;
            case Tone::all:   fgc = juce::Colours::white; bgc = bc = juce::Colour (0xffd97706); break;
            case Tone::neutral: break;
        }
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const float rad = std::min (9.0f, r.getHeight() * 0.5f);
        g.setColour (bgc); g.fillRoundedRectangle (r, rad);
        g.setColour (bc);  g.drawRoundedRectangle (r, rad, 1.0f);
        g.setColour (fgc); g.setFont (font());
        g.drawText (text, getLocalBounds(), juce::Justification::centred, false);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick && getLocalBounds().contains (e.getPosition())) onClick();
    }

private:
    juce::Font font() const { const float px = currentTone == Tone::all ? 11.0f : 9.0f; return useMono ? mono (px) : sans (px); }
    juce::String text;
    Tone currentTone = Tone::neutral;
    bool useMono = true;
};

//==============================================================================
/** Two-segment switch (.seg) – e.g. OFF/ON, WARP/BOUNCE. */
class SegmentedToggle : public juce::Component
{
public:
    SegmentedToggle (juce::String offText, juce::String onText, juce::Colour onColour)
        : labels { std::move (offText), std::move (onText) }, onCol (onColour)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void setState (bool s)                     { if (s != state || mixed) { state = s; mixed = false; repaint(); } }
    /** Several items, some on and some off: neither side is lit, a click on either sets them all. */
    void setMixed()                            { if (! mixed) { mixed = true; repaint(); } }
    bool isMixed() const                       { return mixed; }
    bool getState() const                      { return state; }
    std::function<void (bool)> onChange;

    int getIdealWidth() const
    {
        const auto f = mono (10.0f);
        return (int) (textWidth (f, labels[0]) + textWidth (f, labels[1])) + 4 * 8 + 6;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (slate100); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (slate200); g.drawRoundedRectangle (r, 3.0f, 1.0f);
        g.setFont (mono (10.0f));
        for (int i = 0; i < 2; ++i)
        {
            auto seg = segmentBounds (i).toFloat();
            const bool selected = ! mixed && (i == 1) == state;
            juce::Colour txt = muted;
            if (selected)
            {
                if (i == 1) { g.setColour (onCol); txt = juce::Colours::white; }
                else
                {
                    g.setColour (juce::Colours::black.withAlpha (0.12f));
                    g.fillRoundedRectangle (seg.translated (0, 1.0f), 2.0f);
                    g.setColour (juce::Colours::white); txt = slate800;
                }
                g.fillRoundedRectangle (seg, 2.0f);
            }
            g.setColour (txt);
            g.drawText (labels[i], seg, juce::Justification::centred, false);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const bool newState = segmentBounds (1).contains (e.getPosition());
        if (newState != state || mixed)
        {
            mixed = false;
            state = newState;
            repaint();
            if (onChange) onChange (state);
        }
    }

private:
    juce::Rectangle<int> segmentBounds (int i) const
    {
        auto r = getLocalBounds().reduced (2);
        const auto f = mono (10.0f);
        const float w0 = textWidth (f, labels[0]) + 16, w1 = textWidth (f, labels[1]) + 16;
        const int split = r.getX() + juce::roundToInt (r.getWidth() * w0 / (w0 + w1));
        return i == 0 ? r.withRight (split) : r.withLeft (split);
    }

    juce::String labels[2];
    juce::Colour onCol;
    bool state = false, mixed = false;
};

//==============================================================================
/** Text label drawn with a fixed font/colour (cheaper and simpler than juce::Label). */
class TextItem : public juce::Component, public juce::SettableTooltipClient
{
public:
    TextItem (juce::Font f = sans (11.0f), juce::Colour c = slate700, juce::Justification j = juce::Justification::centredLeft)
        : font (f), colour (c), just (j) { setInterceptsMouseClicks (false, false); }

    void setText (const juce::String& t)       { if (t != text) { text = t; repaint(); } }
    void setColour (juce::Colour c)            { if (c != colour) { colour = c; repaint(); } }
    void setFont (juce::Font f)                { font = f; repaint(); }
    const juce::String& getText() const        { return text; }
    int getIdealWidth() const                  { return (int) std::ceil (textWidth (font, text)) + 2; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colour); g.setFont (font);
        g.drawText (text, getLocalBounds(), just, true);
    }

private:
    juce::String text;
    juce::Font font;
    juce::Colour colour;
    juce::Justification just;
};

//==============================================================================
class IxiLookAndFeel : public juce::LookAndFeel_V4
{
public:
    IxiLookAndFeel()
    {
        setColour (juce::ComboBox::backgroundColourId, slate50);
        setColour (juce::ComboBox::outlineColourId, line);
        setColour (juce::ComboBox::textColourId, slate800);
        setColour (juce::ComboBox::arrowColourId, muted);
        setColour (juce::ComboBox::focusedOutlineColourId, blue500);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colours::white);
        setColour (juce::PopupMenu::textColourId, slate800);
        setColour (juce::PopupMenu::headerTextColourId, slate900);   // JUCE's is white: not seen on a white menu
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffdbeafe));
        setColour (juce::PopupMenu::highlightedTextColourId, slate900);
        setColour (juce::ToggleButton::textColourId, slate700);
        setColour (juce::ToggleButton::tickColourId, fg);
        setColour (juce::ToggleButton::tickDisabledColourId, line);
        setColour (juce::ScrollBar::thumbColourId, slate300);
        setColour (juce::TooltipWindow::backgroundColourId, slate800);
        setColour (juce::TooltipWindow::textColourId, juce::Colours::white);
        setColour (juce::TooltipWindow::outlineColourId, slate800);
        setColour (juce::CaretComponent::caretColourId, fg);
        setColour (juce::ResizableWindow::backgroundColourId, panel);
        setColour (juce::DocumentWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::backgroundColourId, juce::Colours::white);
        setColour (juce::AlertWindow::textColourId, slate800);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override              { return sans (12.0f); }
    juce::Font getPopupMenuFont() override                            { return sans (12.0f); }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (box.hasKeyboardFocus (false) ? blue500 : line);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        juce::Path p;
        const float cx = (float) w - 10.0f, cy = (float) h * 0.5f;
        p.addTriangle (cx - 3.5f, cy - 1.5f, cx + 3.5f, cy - 1.5f, cx, cy + 2.5f);
        g.setColour (muted);
        g.fillPath (p);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (4, 1, box.getWidth() - 20, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    /** One thumb, or two (TwoValueHorizontal: Pitch Range): the same round one. */
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float minPos, float maxPos,
                           const juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        const bool two = style == juce::Slider::TwoValueHorizontal;
        const float cy = (float) y + (float) h * 0.5f;
        auto track = juce::Rectangle<float> ((float) x, cy - 2.0f, (float) w, 4.0f);
        g.setColour (slate200);
        g.fillRoundedRectangle (track, 2.0f);
        g.setColour (fg);
        if (two) g.fillRect (juce::Rectangle<float> (minPos, cy - 2.0f, maxPos - minPos, 4.0f));
        else     g.fillRoundedRectangle (track.withRight (sliderPos), 2.0f);
        const float r = 6.5f;
        auto thumb = [&] (float p)
        {
            g.setColour (s.isMouseOverOrDragging() ? slate700 : fg);
            g.fillEllipse (p - r, cy - r, r * 2, r * 2);
            g.setColour (juce::Colours::white);
            g.drawEllipse (p - r + 0.5f, cy - r + 0.5f, r * 2 - 1, r * 2 - 1, 1.0f);
        };
        if (two) { thumb (minPos); thumb (maxPos); }
        else     thumb (sliderPos);
    }

    int getSliderThumbRadius (juce::Slider&) override { return 7; }

    void drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                      bool ticked, bool, bool, bool) override
    {
        auto r = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
        g.setColour (ticked ? fg : juce::Colours::white);
        g.fillRoundedRectangle (r, 2.5f);
        g.setColour (ticked ? fg : slate400);
        g.drawRoundedRectangle (r, 2.5f, 1.0f);
        if (ticked)
        {
            juce::Path tick;
            tick.startNewSubPath (r.getX() + r.getWidth() * 0.22f, r.getCentreY());
            tick.lineTo (r.getX() + r.getWidth() * 0.43f, r.getBottom() - r.getHeight() * 0.25f);
            tick.lineTo (r.getRight() - r.getWidth() * 0.2f, r.getY() + r.getHeight() * 0.25f);
            g.setColour (juce::Colours::white);
            g.strokePath (tick, juce::PathStrokeType (1.6f));
        }
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool down) override
    {
        const float box = 13.0f;
        drawTickBox (g, b, 0.0f, ((float) b.getHeight() - box) * 0.5f, box, box, b.getToggleState(), b.isEnabled(), over, down);
        g.setColour (slate700);
        g.setFont (sans (11.0f));
        g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) box + 6), juce::Justification::centredLeft, true);
    }
};

//==============================================================================
/** Section title inside a card: uppercase, small, muted, letter-spaced. Not bold. */
class Heading : public juce::Component
{
public:
    explicit Heading (juce::String t) : text (t.toUpperCase()) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (muted);
        g.setFont (font());
        g.drawText (text, getLocalBounds(), juce::Justification::centredLeft, false);
    }
    int getIdealWidth() const { return (int) textWidth (font(), text) + 4; }
private:
    static juce::Font font() { return sans (10.0f).withExtraKerningFactor (0.06f); }
    juce::String text;
};

/** The title line of a card that folds (guide §3): a triangle (closed / open) and the title. A click anywhere on it, or on
    what is put over it (`alsoOn`: a meter, a badge), runs onToggle. Add it before those, over the whole line:
    from the top of the card, `kHeight` high. A closed card is `kClosed` high. */
class FoldHead : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kPad = 8, kLine = 14, kHeight = kPad + kLine + 6, kClosed = kPad + kLine + kPad, kText = 10 + 8 + 5;

    explicit FoldHead (juce::String t) : text (t.toUpperCase())
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Click to open or close this card");
        setMouseClickGrabsKeyboardFocus (false);   // or JUCE gives the focus to the panel's first menu, and it takes the arrows
    }
    std::function<void()> onToggle;
    void setOpen (bool o)                 { if (o != open) { open = o; repaint(); } }
    bool isOpen() const                   { return open; }
    void alsoOn (juce::Component& c)
    {
        c.addMouseListener (this, false);
        c.setMouseCursor (juce::MouseCursor::PointingHandCursor);
        c.setMouseClickGrabsKeyboardFocus (false);
    }
    /** From the card's left edge to the end of the title. */
    int getTextEnd() const                { return kText + (int) textWidth (font(), text) + 4; }

    void paint (juce::Graphics& g) override
    {
        const auto t = juce::Rectangle<float> (10.0f, (float) kPad + ((float) kLine - 8.0f) * 0.5f, 8.0f, 8.0f);
        juce::Path p;
        if (open) p.addTriangle (t.getX(), t.getY() + 1.5f, t.getRight(), t.getY() + 1.5f, t.getCentreX(), t.getBottom() - 1.0f);
        else      p.addTriangle (t.getX() + 1.5f, t.getY(), t.getRight() - 1.0f, t.getCentreY(), t.getX() + 1.5f, t.getBottom());
        g.setColour (muted);
        g.fillPath (p);
        g.setFont (font());
        g.drawText (text, getLocalBounds().withTrimmedLeft (kText).withY (kPad).withHeight (kLine), juce::Justification::centredLeft, false);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && e.mods.isLeftButtonDown() && onToggle) onToggle();
    }

private:
    static juce::Font font() { return sans (10.0f).withExtraKerningFactor (0.06f); }
    juce::String text;
    bool open = true;
};

/** Side-panel cards: white, radius 4, 1 px `line` border; thin `lineSoft` separators inside.
    Lay the panel out top to bottom, collecting each card's rectangle, then paint them first. */
inline void paintCard (juce::Graphics& g, juce::Rectangle<int> card)
{
    g.setColour (juce::Colours::white);
    g.fillRoundedRectangle (card.toFloat(), 4.0f);
    g.setColour (line);
    g.drawRoundedRectangle (card.toFloat().reduced (0.5f), 4.0f, 1.0f);
}
inline void paintSeparator (juce::Graphics& g, juce::Rectangle<int> card, int y)
{
    g.setColour (lineSoft);
    g.fillRect (card.getX() + 10, y, card.getWidth() - 20, 1);
}
} // namespace ixi::ui
