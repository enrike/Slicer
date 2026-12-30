/*
    Slicer - 8-layer sample slicer with a 2D control field
    Copyright (C) 2026 ixi audio (www.ixi-audio.net)

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

    SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "InspectorPanel.h"
#include "Readouts.h"
#include "ui/RegionEditor.h"
#include "session/SessionRow.h"

using namespace ui;

namespace
{
juce::Font lblFont() { return sans (11.0f); }

/** Background colour swatch (input[type=color]). */
class ColourSwatch : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void()> onClick;
    juce::Colour colour;
    ColourSwatch() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (juce::Colours::white); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (colour);               g.fillRoundedRectangle (r.reduced (3.0f), 1.5f);
        g.setColour (line);                 g.drawRoundedRectangle (r, 3.0f, 1.0f);
    }
    void mouseUp (const juce::MouseEvent& e) override { if (onClick && contains (e.getPosition())) onClick(); }
};

/** SAMPLING card meter (same as Lauki's): the chosen source (one bar if mono), -60...+6 dBFS,
    with the Start at level as an amber mark. */
class RecMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void update (float pl, float pr, bool st, float thr, double dt)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const float lv[2] = { pl > 0 ? 20.0f * std::log10 (pl) : kFloor, pr > 0 ? 20.0f * std::log10 (pr) : kFloor };
        for (int i = 0; i < 2; ++i)
        {
            auto& c = chans[i];
            const float v = std::max (kFloor, lv[i]);
            c.disp = v > c.disp ? v : std::max (kFloor, c.disp - kFall * (float) dt);
            if (v >= c.hold) { c.hold = v; c.holdUntil = now + 1500; }
            else if (now > c.holdUntil) c.hold = std::max (c.disp, c.hold - kFall * (float) dt);
        }
        stereo = st; threshold = thr;
        juce::String key;
        key << (int) st << juce::roundToInt (xOf (thr)) << "|";
        for (auto& c : chans) key << juce::roundToInt (xOf (c.disp)) << ":" << juce::roundToInt (xOf (c.hold)) << "|";
        if (key != lastKey) { lastKey = key; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        const float w = (float) getWidth(), h = (float) getHeight();
        g.setColour (juce::Colour (0xff171b22));
        g.fillRoundedRectangle (0, 0, w, h, 2.0f);
        juce::ColourGradient grad (juce::Colour (0xff15803d), xOf (kMin), 0, juce::Colour (0xffb91c1c), xOf (kMax), 0, false);
        const std::pair<float, juce::uint32> stops[] = { { -18.f, 0xff22c55e }, { -9.f, 0xffa3e635 }, { -6.f, 0xfffacc15 },
                                                         { -3.f, 0xfffb923c }, { 0.f, 0xffef4444 } };
        for (auto& [db, col] : stops) grad.addColour ((xOf (db) - xOf (kMin)) / (xOf (kMax) - xOf (kMin)), juce::Colour (col));
        const int rows = stereo ? 2 : 1;
        const float gap = 2, bh = (h - 2 - gap * (float) (rows - 1)) / (float) rows;
        for (int i = 0; i < rows; ++i)
        {
            const auto& c = chans[i];
            const float y = 1 + (float) i * (bh + gap);
            if (c.disp > kMin) { g.setGradientFill (grad); g.fillRect (1.0f, y, xOf (c.disp) - 1.0f, bh); }
            if (c.hold > kMin)
            {
                g.setColour (c.hold > 0 ? juce::Colour (0xffef4444) : juce::Colours::white.withAlpha (0.8f));
                g.fillRect (xOf (c.hold) - 1.0f, y, 2.0f, bh);
            }
        }
        g.setColour (juce::Colours::white.withAlpha (0.25f));   // 0 dBFS
        g.fillRect (xOf (0), 1.0f, 1.0f, h - 2);
        if (threshold > slicer::kRecThresholdOff + 0.5f)
        {
            g.setColour (juce::Colour (0xfffbbf24));
            g.fillRect (xOf (threshold) - 1.0f, 0.0f, 2.0f, h);
        }
    }

private:
    static constexpr float kMin = -60, kMax = 6, kFloor = -90, kFall = 22;
    struct Ch { float disp = kFloor, hold = kFloor; double holdUntil = 0; };
    Ch chans[2];
    bool stereo = true;
    float threshold = slicer::kRecThresholdOff;
    juce::String lastKey;
    float xOf (float db) const { return 1.0f + (juce::jlimit (kMin, kMax, db) - kMin) / (kMax - kMin) * ((float) getWidth() - 2.0f); }
};

} // namespace

//==============================================================================
class InspectorPanel::Content : public juce::Component
{
public:
    Content (SlicerAudioProcessor& p, Actions a)
        : proc (p), actions (std::move (a)), pitchRange (p),
          boxSpeedAttachment (p.apvts, "boxSpeed", boxSpeed)
    {
        for (auto* c : std::initializer_list<juce::Component*> {
                 &hSamples, &rateBadge, &libraryCount, &durBadge, &sampleBadge, &sampleLbl, &sampleCombo, &loadBtn, &deleteBtn, &deleteAllBtn,
                 &region,
                 &revLbl, &revSeg, &invLbl, &invSeg,
                 &hLayers, &layersLbl, &layersCombo, &bounceBadge, &bounceSeg,
                 &hRandom, &rndWhite, &rndBlack, &rndGrey, &rndWhiteGrey, &rndBox, &rndAll,
                 &hNodes, &boxSpeedLbl, &boxSpeed, &boxSpeedVal,
                 &hSampling, &hSessions, &hSettings, &sessionBadge, &gridBadge, &recMeter, &recBadge, &recSourceLbl, &recSourceCombo, &recGainLbl, &recGain, &recGainVal, &recStartLbl, &recThreshold, &recStartVal, &recActiveLbl, &recActiveSeg, &recBtn,
                 &sessionRow, &resetBtn,
                 &pitchLbl, &pitchVal, &pitchRange, &pitchScaleL, &pitchScaleC, &pitchScaleR,
                 &gridLbl, &gridCombo, &scaleCombo, &bgLbl, &bgSwatch, &guidesBtn,
                 &imageLbl, &imageBtn, &imageDelBtn, &amountLbl, &amount, &amountVal, &fitLbl, &fitSeg, &limiterLbl, &limiterSeg })
            addAndMakeVisible (c);

        auto status = [this] (const juce::String& s) { if (actions.status) actions.status (s); };
        pitchRange.onStatus = status;

        // ---- samples ----
        libraryCount.setFont (mono (9.0f));
        libraryCount.setColour (slate400);
        sampleLbl.setText ("Sample");
        sampleCombo.setTextWhenNoChoicesAvailable (u8 (IXI_EMDASH " Choose or import audio " IXI_EMDASH));
        sampleCombo.setTextWhenNothingSelected (u8 (IXI_EMDASH " Choose or import audio " IXI_EMDASH));
        sampleCombo.onChange = [this]
        {
            const int idx = sampleCombo.getSelectedItemIndex();
            if (! updating && idx >= 0 && idx != proc.getActiveIndex()) proc.activateSample (idx);
        };
        loadBtn.onClick = [this] { if (actions.loadSamples) actions.loadSamples(); };
        loadBtn.setTooltip ("Load one audio file, or select several to add them all");
        // Load Sample(s) | delete | delete all (same row as Lauki; both deletes ask twice, files stay on disk)
        deleteBtn.setTooltip ("Remove the sample shown in the menu from the library (click twice to confirm; the file is kept)");
        deleteBtn.onConfirm = [this]
        {
            const int idx = sampleCombo.getSelectedItemIndex();
            if (idx >= 0) proc.removeSample (idx);
        };
        deleteAllBtn.setTooltip ("Remove every sample from the library (click twice to confirm; the files are kept)");
        deleteAllBtn.onConfirm = [this, status]
        {
            const int count = proc.getLibrary().size();
            if (count == 0) return;
            proc.clearLibrary();
            status ("Deleted " + juce::String (count) + " sample" + (count == 1 ? "." : "s."));
        };

        // Region (Start / End): the guide's RegionEditor; the values are the clipStart / clipEnd host parameters
        region.editor.onGestureStart = [this] { proc.beginGesture ("clipStart"); proc.beginGesture ("clipEnd"); };
        region.editor.onChange = [this] (float a, float b)
        {
            auto q = [] (float v) { return std::round (v * 1000.0f) / 1000.0f; };
            proc.setParamInGesture ("clipStart", q (a));
            proc.setParamInGesture ("clipEnd", q (b));
        };
        region.editor.onGestureEnd = [this]
        {
            proc.endGesture ("clipStart");
            proc.endGesture ("clipEnd");
            proc.relocateVoicesIntoLoop();    // playheads left outside the new region jump into it
        };
        region.editor.onReset = [status] { status (u8 ("Region reset to the whole sample (0% " IXI_ENDASH " 100%).")); };

        revLbl.setText ("Reverse");
        revSeg.onChange = [this, status] (bool on)
        {
            proc.setParam ("reverse", on ? 1.0f : 0.0f);
            status (on ? "Playing in reverse." : "Playing forward.");
        };
        invLbl.setText ("Invert Pan");
        invSeg.onChange = [this, status] (bool on)
        {
            proc.setParam ("invertPan", on ? 1.0f : 0.0f);
            status (on ? u8 ("Panning inverted (L \xe2\x86\x94 R).") : juce::String ("Panning normal."));
        };

        // ---- layers & movement ----
        layersLbl.setText ("Layers");
        for (int i = 1; i <= slicer::kMaxLayers; ++i) layersCombo.addItem (juce::String (i), i);
        layersCombo.onChange = [this, status]
        {
            const int n = layersCombo.getSelectedId();
            if (updating || n <= 0 || n == proc.getLayerCount()) return;
            proc.setParam ("layers", (float) n);
            status (n == 1 ? juce::String ("1 layer (full height).")
                           : juce::String (n) + " layers.");
        };
        bounceSeg.onChange = [this, status] (bool on)
        {
            proc.setParam ("bounce", on ? 1.0f : 0.0f);
            status (on ? "Boxes bounce at the edges." : "Boxes wrap around at the edges.");
        };

        auto rndNodes = [this, status] (std::vector<int> nodes, juce::String label)
        {
            bool any = false;
            for (int n : nodes) any = proc.randomizeControlNode (n) || any;
            status (any ? label + " scrambled." : label + " not moved: axes locked.");
        };
        rndWhite.onClick     = [rndNodes] { rndNodes ({ 0 }, "White node"); };
        rndBlack.onClick     = [rndNodes] { rndNodes ({ 1 }, "Black node"); };
        rndGrey.onClick      = [rndNodes] { rndNodes ({ 2 }, "Grey node"); };
        rndWhiteGrey.onClick = [rndNodes] { rndNodes ({ 0, 2 }, "White + Grey nodes"); };
        rndBox.onClick       = [this, status] { proc.randomizeBoxes(); status ("Layers scrambled."); };
        rndAll.onClick       = [this, status]
        {
            proc.randomizeBoxes();
            for (int n = 0; n < 3; ++n) proc.randomizeControlNode (n);
            status ("Layers and control nodes scrambled.");
        };
        rndWhite.setTooltip ("Scramble the White node (Start)");
        rndBlack.setTooltip ("Scramble the Black node (Len)");
        rndGrey.setTooltip ("Scramble the Grey node (Rate)");
        rndWhiteGrey.setTooltip ("Scramble the White and Grey nodes together");
        rndBox.setTooltip ("Scramble the layer boxes (L)");
        rndAll.setTooltip ("Scramble the layer boxes and all control nodes together");

        const char* names[3] = { "White", "Black", "Grey" };
        for (int n = 0; n < 3; ++n)
        {
            nodeText[n].setFont (mono (9.5f));
            nodeText[n].setColour (juce::Colour (0xff475569));
            addAndMakeVisible (nodeText[n]);
            for (int ax = 0; ax < 2; ++ax)
            {
                auto& b = axisBtn[n][ax];
                b.setButtonText (ax == 0 ? "X" : "Y");
                b.setRadius (3.0f);
                addAndMakeVisible (b);
                b.onClick = [this, n, ax, status, name = juce::String (names[n])]
                {
                    proc.ui.locks[n][ax] = ! proc.ui.locks[n][ax];
                    status (name + " " + (ax == 0 ? "X" : "Y") + ": " + (proc.ui.locks[n][ax] ? "locked" : "unlocked"));
                    refresh();
                };
            }
        }

        boxSpeedLbl.setText ("Box speed");
        boxSpeed.setSliderStyle (juce::Slider::LinearHorizontal);
        boxSpeed.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        boxSpeed.setWantsKeyboardFocus (false);
        boxSpeedVal.setFont (mono (10.0f));

        // ---- cards that fold ----
        const char* titles[] = { "SAMPLES", "LAYERS & MOVEMENT", "SAMPLING", "SESSIONS", "SETTINGS" };   // for the tests
        for (int i = 0; i < Proc::kNumFoldCards; ++i)
        {
            foldHeads[i]->setName (titles[i]);
            foldHeads[i]->onToggle = [this, i] { toggleCard (Proc::kCardNames[i]); };
        }
        cards.add (Proc::kCardNames[Proc::kSamplesCard], { &sampleLbl, &sampleCombo, &loadBtn, &deleteBtn, &deleteAllBtn, &region, &revLbl, &revSeg, &invLbl, &invSeg },
                   [this] (juce::Rectangle<int> c) { return layOutSamples (c); });
        cards.add (Proc::kCardNames[Proc::kLayersCard], { &hRandom, &rndWhite, &rndBlack, &rndGrey, &rndWhiteGrey, &rndBox, &rndAll, &hNodes, &nodeText[0], &nodeText[1], &nodeText[2],
                     &axisBtn[0][0], &axisBtn[0][1], &axisBtn[1][0], &axisBtn[1][1], &axisBtn[2][0], &axisBtn[2][1], &boxSpeedLbl, &boxSpeed, &boxSpeedVal, &bounceBadge, &bounceSeg },
                   [this] (juce::Rectangle<int> c) { return layOutLayers (c); });
        cards.add (Proc::kCardNames[Proc::kSamplingCard], { &recSourceLbl, &recSourceCombo, &recGainLbl, &recGain, &recGainVal, &recStartLbl, &recThreshold,
                     &recStartVal, &recActiveLbl, &recActiveSeg, &recBtn },
                   [this] (juce::Rectangle<int> c) { return layOutSampling (c); });
        cards.add (Proc::kCardNames[Proc::kSessionsCard], { &sessionRow }, [this] (juce::Rectangle<int> c) { return layOutSessions (c); });
        cards.add (Proc::kCardNames[Proc::kSettingsCard], { &pitchLbl, &pitchVal, &pitchRange, &pitchScaleL, &pitchScaleC, &pitchScaleR, &gridLbl, &gridCombo, &scaleCombo,
                     &bgLbl, &bgSwatch, &guidesBtn, &imageLbl, &imageBtn, &imageDelBtn, &amountLbl, &amount, &amountVal, &fitLbl, &fitSeg, &limiterLbl, &limiterSeg, &limiterBadge, &resetBtn },
                   [this] (juce::Rectangle<int> c) { return layOutSettings (c); });
        cards.onHeight = [this]
        {
            proc.cardOrder = cards.getOrder();    // before the layout, which reads it
            if (onFold) onFold();
        };
        cards.onFold   = [this] (const juce::String& name) { toggleCard (name); };
        for (auto* b : { &rateBadge, &durBadge, &sampleBadge }) hSamples.alsoOn (*b);
        hSampling.setTooltip ("Click to open or close this card. R samples in both cases");
        hSampling.alsoOn (recMeter);
        hSampling.alsoOn (recBadge);
        hSessions.alsoOn (sessionBadge);
        hSettings.alsoOn (gridBadge);
        gridBadge.setTooltip ("Grid");

        // ---- sampling (same card as Lauki's) ----
        recBadge.setTooltip ("Samples are saved in " + proc.recordingsFolder().getFullPathName() + " and added to the library");
        recSourceLbl.setText ("Source");
        for (int i = 0; i < slicer::kNumRecSources; ++i) recSourceCombo.addItem (slicer::kRecSourceNames[i], i + 1);
        recSourceCombo.setTooltip ("What to sample: an audio input (Options > Audio/MIDI Settings; in a plugin, the host's input), "
                                   "Slicer's own output, or both mixed");
        recSourceCombo.onChange = [this]
        {
            if (updating || recSourceCombo.getSelectedId() < 1) return;
            proc.setRecSource ((slicer::RecSource) (recSourceCombo.getSelectedId() - 1));
        };
        recMeter.setTooltip ("Level of the source (-60 to +6 dBFS). The amber mark is the Start at level");
        recGainLbl.setText ("Gain");
        recGainLbl.setTooltip ("Gain of the source before the meter and Start at, one value per source (double-click: default). "
                               "Slicer output starts at +10 dB, what a layer at the top of the field takes off, so sampling the "
                               "output again and again keeps the level");
        recGain.setSliderStyle (juce::Slider::LinearHorizontal);
        recGain.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        recGain.setWantsKeyboardFocus (false);
        recGain.setRange (slicer::kRecGainMinDb, slicer::kRecGainMaxDb, 0.0);     // pixel by pixel (ixi-juce-guide §3)
        recGain.setTooltip (recGainLbl.getTooltip());
        recGain.onValueChange = [this]
        {
            if (updating) return;
            proc.setRecGainDb ((float) recGain.getValue());
        };
        recStartLbl.setText ("Start at");
        recStartLbl.setTooltip ("Sampling waits until the source reaches this level, so the sample starts with the sound. "
                                "All the way left: off, sampling starts at once");
        recThreshold.setSliderStyle (juce::Slider::LinearHorizontal);
        recThreshold.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        recThreshold.setWantsKeyboardFocus (false);
        recThreshold.setRange (slicer::kRecThresholdOff, 0.0, 0.0);
        recThreshold.setDoubleClickReturnValue (true, slicer::kRecThresholdOff);
        recThreshold.setTooltip (recStartLbl.getTooltip());
        recThreshold.onValueChange = [this]
        {
            if (updating) return;
            proc.setRecThresholdDb ((float) recThreshold.getValue());
        };
        recActiveLbl.setText ("Make it the active sample");
        recActiveLbl.setTooltip ("On: the new sample becomes the active one and plays at once. "
                                 "Off: it is only added to the list of samples");
        recActiveSeg.onChange = [this, status] (bool on)
        {
            proc.recMakeActive = on;
            ++proc.samplerVersion;
            status (on ? "New samples become the active sample." : "New samples are only added to the list.");
        };
        recBtn.setTooltip ("Start / stop sampling (R)");
        recBtn.onClick = [this] { proc.toggleSampler(); tickSampler (true); };

        // ---- settings ----
        sessionRow.onSelect = [this] (int index) { if (actions.selectSession) actions.selectSession (index); };
        sessionRow.onRemove = [this] (int index) { if (actions.removeSession) actions.removeSession (index); };
        sessionRow.onSave   = [this] { if (actions.saveSession) actions.saveSession(); };
        sessionRow.onImport = [this] { if (actions.importSession) actions.importSession(); };
        sessionRow.onNew    = [this] { if (actions.newSession) actions.newSession(); };
        sessionRow.setNewSessionTooltip ("Start from scratch: removes the loaded samples and goes back to the default settings "
                                         "(saved sessions and the list are kept)");
        resetBtn.setTooltip ("Back to the default settings (keeps the samples and the session list)");
        resetBtn.onConfirm = [this] { if (actions.resetToDefault) actions.resetToDefault(); };

        pitchLbl.setText ("Pitch Range");
        pitchVal.setFont (mono (10.0f));
        pitchRange.setTooltip (u8 ("Bottom = minimum \xc2\xb7 Top = maximum \xc2\xb7 Drag between the thumbs (or Shift + drag one): move both \xc2\xb7 Double-click: reset \xc2\xb1" "12 st"));
        for (auto* l : { &pitchScaleL, &pitchScaleC, &pitchScaleR }) l->setFont (mono (9.0f));
        pitchScaleL.setText ("-36"); pitchScaleC.setText ("0 st"); pitchScaleR.setText ("+36");

        gridLbl.setText ("Grid");
        gridCombo.addItemList ({ "Off", "Cents", "Scale", "Harmonic" }, 1);
        gridCombo.setTooltip ("What the Grey node sticks to. Scale and Harmonic also keep every layer's pitch on the grid.");
        gridCombo.onChange = [this, status]
        {
            const int g = gridCombo.getSelectedId() - 1;
            if (updating || g < 0) return;
            proc.setParam ("pitchGrid", (float) g);
            proc.applySnapToMovablePoints();
            static const char* msg[] = { "Pitch grid off: the Grey node moves freely.",
                                         "Grey node snaps to the cent marks.",
                                         "Every layer plays in the scale (root = the sample's own pitch).",
                                         "Every layer plays on the harmonic series of the lowest pitch of the range." };
            status (msg[g]);
        };
        for (int i = 0; i < slicer::kNumScales; ++i) scaleCombo.addItem (slicer::kScales[i].name, i + 1);
        scaleCombo.setTooltip ("Scale for the Scale grid. Its root is the sample's own pitch (0 st).");
        scaleCombo.onChange = [this, status]
        {
            const int sc = scaleCombo.getSelectedId() - 1;
            if (updating || sc < 0) return;
            proc.setParam ("scale", (float) sc);
            proc.applySnapToMovablePoints();
            status (juce::String ("Scale: ") + slicer::kScales[sc].name + ".");
        };
        bgLbl.setText ("Background");
        bgSwatch.onClick = [this] { if (actions.chooseBackground) actions.chooseBackground (bgSwatch); };

        // Background image: a picture of the user's behind the field; it is only seen
        imageLbl.setText ("Image");
        imageLbl.setTooltip ("A picture of yours behind the field: a score, a graphic score, a map, a photo... It changes nothing in the sound");
        imageBtn.onClick = [this] { if (actions.chooseImage) actions.chooseImage(); };
        imageDelBtn.setTooltip ("Remove the background image");
        imageDelBtn.onClick = [this] { proc.removeFieldImage(); refresh(); };
        amountLbl.setText ("Amount");
        amount.setSliderStyle (juce::Slider::LinearHorizontal);
        amount.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        amount.setWantsKeyboardFocus (false);
        amount.setRange (0.0, 1.0, 0.0);
        amount.setDoubleClickReturnValue (true, ixi::BackImage::kDefaultAmount);
        amount.setTooltip ("How much of the image shows over the background colour (double-click: 35%)");
        amount.onValueChange = [this]
        {
            if (updating) return;
            proc.ui.imageAmount = (float) amount.getValue();
            refresh();
        };
        fitLbl.setText ("Fit");
        fitLbl.setTooltip ("Stretch: every box stays on the same point of the image when the window changes. "
                           "Crop: the image keeps its proportions and fills the field");
        fitSeg.onChange = [this] (bool crop) { proc.ui.imageCrop = crop; };

        limiterLbl.setText ("Limiter");
        limiterLbl.setTooltip ("On: when the output goes over 0 dB it is turned down for a moment, so it does not distort. Under 0 dB it changes nothing");
        limiterSeg.onChange = [this, status] (bool on)
        {
            proc.setParam ("limiter", on ? 1.0f : 0.0f);
            status (on ? "Limiter on." : "Limiter off: over 0 dB the output may distort.");
        };
        limiterBadge.setTooltip ("The limiter is working: this is how much it turns the output down. Lower Vol, or mute some layers, and it goes");
        addChildComponent (limiterBadge);
        proc.takeLimiterDb();   // what it did before the window was open says nothing

        guidesBtn.setTooltip ("Show or hide the pitch & cent reference marks on the right (G)");
        guidesBtn.onClick = [this, status]
        {
            proc.ui.guides = ! proc.ui.guides;
            status (proc.ui.guides ? "Pitch & cent reference marks shown" : "Pitch & cent reference marks hidden");
            refresh();
        };

        refresh();
    }

    /** How much the limiter takes off: the most of the last second, so that it can be read. */
    void tickLimiter (double now)
    {
        const float db = proc.takeLimiterDb();
        if (db > limiterDb && now - limiterAtMs < 1000.0) return;
        limiterDb = db;
        limiterAtMs = now;
        if (limiterWorks()) limiterBadge.set (juce::String (db, 1) + " dB", Badge::Tone::warn);
        limiterBadge.setVisible (limiterWorks());
    }
    bool limiterWorks() const { return limiterDb <= -0.1f; }

    /** SAMPLING card: meter (every call), state badge and button (4 times a second; the button blinks). */
    void tickSampler (bool force = false)
    {
        tickLimiter (juce::Time::getMillisecondCounterHiRes());
        const double now = juce::Time::getMillisecondCounterHiRes();
        float l = 0, r = 0;
        proc.recorder.takePeaks (l, r);
        const double dt = lastMeterMs > 0 ? std::min (0.2, (now - lastMeterMs) / 1000.0) : 1.0 / 15.0;
        lastMeterMs = now;
        recMeter.update (l, r, proc.recorder.sourceIsStereo (proc.recSource()), proc.recThresholdDb(), dt);
        if (! force && now - lastRecTick < 250) return;
        lastRecTick = now;
        const auto st = proc.recorder.getState();
        const double secs = proc.recorder.recordedSeconds();
        const auto t = juce::String ((int) secs / 60) + ":" + juce::String (std::fmod (secs, 60.0), 1).paddedLeft ('0', 4);
        recBlink = ! recBlink;
        if (st == slicer::SampleRecorder::State::Recording)
        {
            recBadge.set (u8 ("\xe2\x97\x8f REC ") + t, Badge::Tone::bad);
            recBtn.setStyle (StyledButton::rec());
            recBtn.setButtonText (u8 (recBlink ? "\xe2\x96\xa0 Stop (R)" : "   Stop (R)"));
        }
        else if (st == slicer::SampleRecorder::State::Waiting)
        {
            recBadge.set ("WAITING", Badge::Tone::warn);
            recBtn.setStyle (StyledButton::active());
            recBtn.setButtonText (u8 ("Waiting\xe2\x80\xa6 (R to cancel)"));
        }
        else
        {
            recBadge.set ("READY", Badge::Tone::neutral);
            recBtn.setStyle (StyledButton::danger());
            recBtn.setButtonText (u8 ("\xe2\x97\x8f Sample (R)"));
        }
        const bool active = st != slicer::SampleRecorder::State::Idle;
        if (recSourceCombo.isEnabled() == active) ixi::ui::enableMenu (recSourceCombo, ! active);   // with R just after using it
        const int bw = recBadge.getIdealWidth();
        if (recBadge.getWidth() != bw && recBadge.getWidth() > 0)
            recBadge.setBounds (recBadge.getRight() - bw, recBadge.getY(), bw, recBadge.getHeight());
    }

    void setSessions (const juce::StringArray& names, int selectedIndex)
    {
        sessionRow.setSessions (names, selectedIndex);
        sessionName = selectedIndex >= 0 ? names[selectedIndex] : u8 (names.isEmpty() ? "No sessions" : "None selected");
        sessionBadge.setTooltip (selectedIndex >= 0 ? sessionName : juce::String());
        placeFoldBadges();
    }

    /** What the closed cards tell: SAMPLES the active sample, SESSIONS the session's name, SETTINGS the grid (nothing when it is Off). */
    void placeFoldBadges()
    {
        auto put = [this] (Badge& b, FoldHead& head, juce::String text, Badge::Tone tone, bool shown)
        {
            const int room = head.getWidth() - head.getTextEnd() - 8 - kCardPadX;
            b.set (text, tone, false);
            for (int n = text.length() - 1; n > 0 && b.getIdealWidth() > room; --n)
                b.set (text.substring (0, n).trimEnd() + u8 ("\xe2\x80\xa6"), tone, false);
            const int bw = b.getIdealWidth();
            b.setBounds (head.getRight() - kCardPadX - bw, head.getY() + kFoldLine - 8, bw, 16);
            b.setVisible (shown);
        };
        if (hSessions.getWidth() == 0) return;   // not laid out yet
        const bool samplesOpen = proc.cardOpen[Proc::kSamplesCard];
        const auto smp = proc.getActiveSample();
        put (sampleBadge, hSamples, smp != nullptr ? smp->name : juce::String ("No sample"), smp != nullptr ? Badge::Tone::neutral : Badge::Tone::warn, ! samplesOpen);
        for (auto* c : std::initializer_list<juce::Component*> { &rateBadge, &libraryCount, &durBadge })
            c->setVisible (samplesOpen);
        put (sessionBadge, hSessions, sessionName, Badge::Tone::neutral, ! proc.cardOpen[Proc::kSessionsCard]);
        const auto mp = proc.getModelParams();
        const bool scale = mp.grid == slicer::PitchGrid::Scale;
        put (gridBadge, hSettings, scale ? juce::String (slicer::kScales[mp.scale].name) : gridCombo.getItemText ((int) mp.grid),
             Badge::Tone::info, ! proc.cardOpen[Proc::kSettingsCard] && (int) mp.grid != 0);
    }

    std::function<void()> onFold;                            // a card was opened or closed: lay the panel out again
    std::function<void (juce::Rectangle<int>)> onCardOpened; // by a click: bring it into view

    void toggleCard (const juce::String& name)
    {
        for (int i = 0; i < Proc::kNumFoldCards; ++i)
        {
            if (name != Proc::kCardNames[i]) continue;
            auto& open = proc.cardOpen[(size_t) i];
            open = ! open;
            refresh();
            if (open && onCardOpened) onCardOpened (cards.getBounds (name));
        }
    }

    //==============================================================================
    void refresh()
    {
        const juce::ScopedValueSetter<bool> svs (updating, true);
        const auto mp = proc.getModelParams();
        const bool reverse = proc.getParam ("reverse") > 0.5f;

        // library
        const int libVersion = proc.libraryVersion.load();
        if (libVersion != lastLibraryVersion)
        {
            lastLibraryVersion = libVersion;
            const auto lib = proc.getLibrary();
            sampleCombo.clear (juce::dontSendNotification);
            for (int i = 0; i < lib.size(); ++i) sampleCombo.addItem (lib[i]->name, i + 1);
            const int active = proc.getActiveIndex();
            if (active >= 0) sampleCombo.setSelectedItemIndex (active, juce::dontSendNotification);
            libraryCount.setText (juce::String (lib.size()) + " loaded");
            deleteAllBtn.setEnabled (lib.size() > 0);
            deleteBtn.setEnabled (active >= 0);
            if (lib.isEmpty()) { deleteAllBtn.disarm(); deleteBtn.disarm(); }
            placeFoldBadges();
        }
        const auto smp = proc.getActiveSample();
        if (smp != nullptr) durBadge.set (juce::String (smp->getDurationSeconds(), 2) + "s", Badge::Tone::info, false);
        else                durBadge.set ("No sample", Badge::Tone::warn, false);

        const double rate = slicer::getRate (mp, 0) * (reverse ? -1.0 : 1.0);
        rateBadge.set (juce::String (rate, 2) + "x", reverse ? Badge::Tone::warn : Badge::Tone::info);

        // region labels
        double c0, c1; slicer::clipBounds (mp, c0, c1);
        const double dur = smp != nullptr ? smp->getDurationSeconds() : 0.0;
        if (smp.get() != lastRegionSample)
        {
            lastRegionSample = smp.get();
            region.editor.setPeaks (++regionPeaksKey, smp != nullptr ? smp->peaks : std::vector<float>{});
        }
        region.setValues ((float) c0, (float) c1, dur);

        revSeg.setState (reverse);
        const bool inv = proc.getParam ("invertPan") > 0.5f;
        limiterSeg.setState (proc.getParam ("limiter") > 0.5f);
        invSeg.setState (inv);
        const bool bounce = proc.getParam ("bounce") > 0.5f;
        bounceSeg.setState (bounce);
        bounceBadge.set (bounce ? "BOUNCE" : "WARP", bounce ? Badge::Tone::ok : Badge::Tone::neutral, false);

        if (layersCombo.getSelectedId() != proc.getLayerCount())
            layersCombo.setSelectedId (proc.getLayerCount(), juce::dontSendNotification);

        const auto items = readouts::nodes (mp, reverse);
        for (int n = 0; n < 3; ++n)
        {
            nodeText[n].setText (items[(size_t) n].full());
            for (int ax = 0; ax < 2; ++ax)
            {
                const bool locked = proc.ui.locks[n][ax];
                if (axisBtn[n][ax].getToggleState() != locked)
                {
                    axisBtn[n][ax].setToggleState (locked, juce::dontSendNotification);
                    axisBtn[n][ax].setStyle (locked ? StyledButton::locked() : StyledButton::axis());
                }
            }
        }
        boxSpeedVal.setText (juce::String (proc.getParam ("boxSpeed"), 2));

        const int b = juce::roundToInt (proc.getParam ("pitchMin")), t = juce::roundToInt (proc.getParam ("pitchMax"));
        pitchVal.setText ((b > 0 ? "+" : "") + juce::String (b) + " to " + (t > 0 ? "+" : "") + juce::String (t) + " st");
        if (std::make_pair (b, t) != lastPitchSig) { lastPitchSig = { b, t }; pitchRange.repaint(); }

        {
            if (gridCombo.getSelectedId() != (int) mp.grid + 1) gridCombo.setSelectedId ((int) mp.grid + 1, juce::dontSendNotification);
            if (scaleCombo.getSelectedId() != mp.scale + 1)     scaleCombo.setSelectedId (mp.scale + 1, juce::dontSendNotification);
            ixi::ui::enableMenu (scaleCombo, mp.grid == slicer::PitchGrid::Scale);
            if (const auto sig = std::make_pair ((int) mp.grid, mp.scale); sig != lastGridSig) { lastGridSig = sig; placeFoldBadges(); }
        }
        if (const int sv = proc.samplerVersion.load(); sv != lastSamplerVersion)
        {
            lastSamplerVersion = sv;
            recSourceCombo.setSelectedId ((int) proc.recSource() + 1, juce::dontSendNotification);
            ixi::ui::enableMenu (recSourceCombo, ! proc.isSamplerActive());
            const float gain = proc.recGainDb();
            recGain.setDoubleClickReturnValue (true, slicer::kRecGainDefaultDb[(int) proc.recSource()]);
            if (! recGain.isMouseButtonDown()) recGain.setValue (gain, juce::dontSendNotification);
            recGainVal.setText ((gain > 0.04f ? "+" : "") + juce::String (gain, 1) + " dB");
            const float thr = proc.recThresholdDb();
            if (! recThreshold.isMouseButtonDown()) recThreshold.setValue (thr, juce::dontSendNotification);
            recActiveSeg.setState (proc.recMakeActive);
            recStartVal.setText (thr <= slicer::kRecThresholdOff + 0.5f ? juce::String ("off") : juce::String (juce::roundToInt (thr)) + " dB");
            tickSampler (true);
        }
        if (bgSwatch.colour != proc.ui.background) { bgSwatch.colour = proc.ui.background; bgSwatch.repaint(); }
        bgSwatch.setTooltip ("Field colour #" + proc.ui.background.toDisplayString (false).toLowerCase() + ". Click to change it");
        const auto* im = proc.ui.image.get();
        if (const auto id = im != nullptr ? im->id + im->name : juce::String(); id != lastImage)
        {
            lastImage = id;
            fitImageName();
            imageBtn.setTooltip (im != nullptr ? im->name + (im->image.isValid() ? "" : " could not be found or read") + ". Click to choose another" : juce::String ("Load a PNG or JPG (also: drop it on the window)"));
        }
        if (! amount.isMouseButtonDown()) amount.setValue (proc.ui.imageAmount, juce::dontSendNotification);
        amountVal.setText (juce::String (juce::roundToInt (proc.ui.imageAmount * 100.0f)) + "%");
        fitSeg.setState (proc.ui.imageCrop);
        guidesBtn.setButtonText (proc.ui.guides ? "Hide Guides (G)" : "Show Guides (G)");
        guidesBtn.setStyle (proc.ui.guides ? StyledButton::normal() : StyledButton::active());
        if ((proc.cardOpen != laidOutOpen || (im != nullptr) != laidOutImage || proc.cardOrder != cards.getOrder()) && onFold)
        {
            cards.cancelDrag();
            onFold();                             // a click, a restored state or reset to default
            proc.cardOrder = cards.getOrder();    // without the names that it does not know
        }
    }

    /** The Image button: the name of the file, cut to fit. */
    void fitImageName()
    {
        const auto name = proc.ui.image != nullptr ? proc.ui.image->name : juce::String ("Load Image");
        auto text = name;
        for (int n = name.length() - 1; n > 0 && imageBtn.getWidth() > 0 && textWidth (sans (10.0f), text) > (float) imageBtn.getWidth() - 12.0f; --n)
            text = name.substring (0, n).trimEnd() + u8 ("\xe2\x80\xa6");
        imageBtn.setButtonText (text);
    }

    //==============================================================================
    using OpenCards = decltype (SlicerAudioProcessor::cardOpen);

    /** Places every card for this width, in the user's order, and returns the height of the panel. */
    int layOut (int width)
    {
        cards.setOrder (proc.cardOrder);
        return placeCards (width, proc.cardOpen);
    }

    /** With the normal spacing. It depends on nothing but the image rows, so it is measured once for each. */
    int heightAllOpen (int width)
    {
        auto& known = allOpen[proc.ui.image != nullptr ? 1 : 0];
        if (known == 0)
        {
            setCompact (false);
            OpenCards every;
            every.fill (true);
            known = placeCards (width, every);
        }
        return known;
    }

    /** The compact panel (same reductions as Lauki v0.3.0) fits at the default window size; short windows tighten it a little more. */
    void setCompact (bool compact)
    {
        padY = compact ? 5 : 8;
        mt = compact ? 3 : 5;
        sec = compact ? 5 : 11;
        rowH = comboH = btnH = compact ? 20 : 22;
        bigBtnH = compact ? 22 : 24;
        tight = compact;
    }

    void paint (juce::Graphics& g) override
    {
        cards.paint (g);
        if (! proc.cardOpen[Proc::kLayersCard]) return;
        for (size_t i = 0; i < swatches.size(); ++i)
        {
            g.setColour (readouts::nodeColours[i]);
            g.fillRoundedRectangle (swatches[i].toFloat(), 2.0f);
            g.setColour (juce::Colour (15, 23, 42).withAlpha (0.35f));
            g.drawRoundedRectangle (swatches[i].toFloat(), 2.0f, 1.0f);
        }
    }
    void paintOverChildren (juce::Graphics& g) override { cards.paintOver (g); }

    void resized() override { layOut (getWidth()); repaint(); }

    ixi::ui::CardStack cards { *this };

private:
    int placeCards (int width, const OpenCards& open)
    {
        laidOutOpen = open;
        laidOutImage = proc.ui.image != nullptr;
        for (auto* c : std::initializer_list<juce::Component*> { &imageDelBtn, &amountLbl, &amount, &amountVal, &fitLbl, &fitSeg })
            c->setVisible (laidOutImage);
        for (int i = 0; i < Proc::kNumFoldCards; ++i)
        {
            foldHeads[i]->setOpen (open[(size_t) i]);
            cards.setOpen (Proc::kCardNames[i], open[(size_t) i]);
        }
        const int h = cards.layOut (6, 6, width - 12);
        fitImageName();
        placeFoldBadges();
        return h;
    }

    // ---- one function for each card: its corner and width in, its bottom out ----
    static void place (juce::Component& c, juce::Rectangle<int> r) { c.setBounds (r); }
    /** From the right end of a row. */
    static void rightAlign (juce::Rectangle<int>& row, juce::Component& c, int cw, int gap = 6)
    {
        place (c, row.removeFromRight (cw).withSizeKeepingCentre (cw, row.getHeight()));
        row.removeFromRight (gap);
    }
    void separator (int& y) { y += mt; cards.separator (y); y += sec - mt; }
    /** Returns the top of the 16 px of the title, whose middle is at the same height with the card open or closed. */
    static int titleLine (FoldHead& head, juce::Rectangle<int> c)
    {
        place (head, { c.getX(), c.getY(), c.getWidth(), FoldHead::kHeight });
        return c.getY() + kFoldLine - 8;
    }

    int layOutSamples (juce::Rectangle<int> c)
    {
        const int x0 = c.getX() + kCardPadX, w = c.getWidth() - 2 * kCardPadX;
        int y = titleLine (hSamples, c);
        {
            auto row = juce::Rectangle<int> (x0, y, w, 16);   // the title line
            rightAlign (row, durBadge, durBadge.getIdealWidth());
            rightAlign (row, libraryCount, libraryCount.getIdealWidth() + 4);
            row.removeFromLeft (hSamples.getTextEnd() - kCardPadX + 2);
            place (rateBadge, row.removeFromLeft (rateBadge.getIdealWidth()).withSizeKeepingCentre (rateBadge.getIdealWidth(), 16));
            y += 16 + mt;
            row = { x0, y, w, comboH };
            place (sampleLbl, row.removeFromLeft (sampleLbl.getIdealWidth() + 4));
            row.removeFromLeft (4);
            place (sampleCombo, row); y += comboH + mt;
            row = { x0, y, w, smallH };
            const int small = (w - 12) / 4;
            rightAlign (row, deleteAllBtn, small);
            rightAlign (row, deleteBtn, small);
            place (loadBtn, row);
            y += smallH;
        }
        separator (y);
        place (region, { x0, y, w, ui::RegionSection::kHeight }); y += ui::RegionSection::kHeight;
        separator (y);
        {
            // Reverse [OFF|ON]   Invert Pan [OFF|ON], half the width each
            auto row = juce::Rectangle<int> (x0, y, w, rowH);
            auto right = row.removeFromRight ((w - 10) / 2);
            row.removeFromRight (10);
            place (revSeg, row.removeFromRight (revSeg.getIdealWidth()));
            place (revLbl, row);
            place (invSeg, right.removeFromRight (invSeg.getIdealWidth()));
            place (invLbl, right);
            y += rowH;
        }
        return y + padY;
    }

    int layOutLayers (juce::Rectangle<int> c)
    {
        const int x0 = c.getX() + kCardPadX, w = c.getWidth() - 2 * kCardPadX;
        int y = titleLine (hLayers, c);
        swatches.clear();
        {
            // LAYERS & MOVEMENT ........ Layers [8]
            // its menu is there with the card closed too
            auto row = juce::Rectangle<int> (x0, c.getY() + kFoldLine - rowH / 2, w, rowH);
            rightAlign (row, layersCombo, 52, 6);
            place (layersLbl, row.removeFromRight (layersLbl.getIdealWidth()));
            y = c.getY() + kFoldLine + rowH / 2;
        }
        separator (y);
        place (hRandom, { x0, y, w, 14 }); y += 17;
        {
            // White | Black | Grey | White+Grey, then Layers (L) | All (Layers + Control)
            const int g = 5, cw = (w - 3 * g) / 4;
            place (rndWhite, { x0, y, cw, btnH });
            place (rndBlack, { x0 + (cw + g), y, cw, btnH });
            place (rndGrey,  { x0 + 2 * (cw + g), y, cw, btnH });
            place (rndWhiteGrey, { x0 + 3 * (cw + g), y, w - 3 * (cw + g), btnH });
            y += btnH + mt;
            const int lw = (w - g) * 2 / 5;
            place (rndBox, { x0, y, lw, btnH });
            place (rndAll, { x0 + lw + g, y, w - lw - g, btnH });
            y += btnH;
        }
        separator (y);
        place (hNodes, { x0, y, w, 14 }); y += 16;
        for (int n = 0; n < 3; ++n)
        {
            auto row = juce::Rectangle<int> (x0, y, w, tight ? 18 : 20);
            rightAlign (row, axisBtn[n][1], 20, 0);
            row.removeFromRight (4);
            rightAlign (row, axisBtn[n][0], 20);
            swatches.push_back ({ row.getX(), row.getCentreY() - 5, 10, 10 });
            row.removeFromLeft (16);
            place (nodeText[n], row);
            y += row.getHeight();
        }
        separator (y);
        {
            auto row = juce::Rectangle<int> (x0, y, w, rowH);
            place (boxSpeedLbl, row.removeFromLeft (boxSpeedLbl.getIdealWidth() + 4));
            place (boxSpeedVal, row.removeFromRight (30));
            place (boxSpeed, row.reduced (4, 0));
            y += rowH + mt;
            // edge behaviour of the moving boxes, right under the speed that drives them
            row = juce::Rectangle<int> (x0, y, w, rowH);
            rightAlign (row, bounceSeg, bounceSeg.getIdealWidth(), 0);
            place (bounceBadge, row.removeFromLeft (bounceBadge.getIdealWidth()).withSizeKeepingCentre (bounceBadge.getIdealWidth(), 16));
            y += rowH;
        }
        return y + padY;
    }

    int layOutSampling (juce::Rectangle<int> c)
    {
        const int x0 = c.getX() + kCardPadX, w = c.getWidth() - 2 * kCardPadX;
        int y = titleLine (hSampling, c);
        {
            const int slotW = (int) std::ceil (textWidth (mono (9.0f), u8 ("\xe2\x97\x8f REC 0:00.0"))) + 14;
            const int titleW = hSampling.getTextEnd() - kCardPadX + 6;
            place (recMeter, { x0 + titleW, y + 3, w - titleW - slotW - 8, 10 });
            const int bw = recBadge.getIdealWidth();
            place (recBadge, { x0 + w - bw, y, bw, 16 });
            y += 16;
        }
        y += mt;
        auto row = juce::Rectangle<int> (x0, y, w, comboH);
        place (recSourceLbl, row.removeFromLeft (52));
        place (recSourceCombo, row);
        y += comboH + mt;
        row = { x0, y, w, smallH };
        place (recGainLbl, row.removeFromLeft (52));
        place (recGainVal, row.removeFromRight (54));
        place (recGain, row.reduced (4, 0));
        y += smallH + 1;   // slider rows are 1 px apart (ixi-juce-guide §3 "Side panel measures")
        row = { x0, y, w, smallH };
        place (recStartLbl, row.removeFromLeft (52));
        place (recStartVal, row.removeFromRight (54));
        place (recThreshold, row.reduced (4, 0));
        y += smallH + mt;
        row = { x0, y, w, smallH };
        place (recActiveSeg, row.removeFromRight (recActiveSeg.getIdealWidth()));
        place (recActiveLbl, row);
        y += smallH + mt;
        place (recBtn, { x0, y, w, bigBtnH });
        y += bigBtnH;
        return y + padY;
    }

    int layOutSessions (juce::Rectangle<int> c)
    {
        const int x0 = c.getX() + kCardPadX, w = c.getWidth() - 2 * kCardPadX;
        int y = titleLine (hSessions, c);
        y += 16;
        y += mt;
        place (sessionRow, { x0, y, w, ixi::SessionRow::idealHeight });
        y += ixi::SessionRow::idealHeight;
        return y + padY;
    }

    int layOutSettings (juce::Rectangle<int> c)
    {
        const int x0 = c.getX() + kCardPadX, w = c.getWidth() - 2 * kCardPadX;
        int y = titleLine (hSettings, c);
        const bool hasImage = proc.ui.image != nullptr;
        y += 16;
        y += mt;
        auto row = juce::Rectangle<int> (x0, y, w, 15);
        place (pitchVal, row.removeFromRight (110));
        place (pitchLbl, row);
        y += tight ? 16 : 17;
        place (pitchRange, { x0, y, w, 18 }); y += 20;
        row = { x0, y, w, 13 };
        place (pitchScaleL, row.removeFromLeft (w / 3));
        place (pitchScaleR, row.removeFromRight (w / 3));
        place (pitchScaleC, row);
        y += 13 + (tight ? 4 : 6);
        row = { x0, y, w, rowH };
        place (gridLbl, row.removeFromLeft (gridLbl.getIdealWidth()));
        row.removeFromLeft (6);
        place (gridCombo, row.removeFromLeft (92));
        row.removeFromLeft (6);
        place (scaleCombo, row);
        y += rowH;
        separator (y);
        // Background | swatch  ·  Hide Guides (G), half the width each (the colour's hex is the swatch's tooltip)
        row = { x0, y, w, rowH };
        const int half = (w - 8) / 2;
        place (guidesBtn, row.removeFromRight (half).withSizeKeepingCentre (half, btnH));
        row.removeFromRight (8);
        place (bgLbl, row.removeFromLeft (bgLbl.getIdealWidth()));
        row.removeFromLeft (8);
        place (bgSwatch, row.removeFromLeft (28));
        y += rowH + mt;
        // Image [name][x]; with an image, Amount and Fit
        row = { x0, y, w, rowH };
        place (imageLbl, row.removeFromLeft (52));
        if (hasImage) rightAlign (row, imageDelBtn, 22);
        place (imageBtn, row);
        y += rowH + mt;
        if (hasImage)
        {
            row = { x0, y, w, smallH };
            place (amountLbl, row.removeFromLeft (52));
            place (amountVal, row.removeFromRight (40));
            place (amount, row.reduced (4, 0));
            y += smallH + mt;
            row = { x0, y, w, smallH };
            place (fitLbl, row.removeFromLeft (52));
            place (fitSeg, row.removeFromRight (fitSeg.getIdealWidth()));
            y += smallH + mt;
        }
        // Limiter  -9.8 dB  [OFF|ON]
        row = { x0, y, w, smallH };
        place (limiterLbl, row.removeFromLeft (limiterLbl.getIdealWidth()));
        row.removeFromLeft (8);
        place (limiterSeg, row.removeFromRight (limiterSeg.getIdealWidth()));
        place (limiterBadge, row.removeFromLeft (58).withSizeKeepingCentre (58, 16));
        y += smallH + mt;
        place (resetBtn, { x0 + w - 104, y, 104, 20 });
        y += 20;
        return y + padY;
    }

    using Proc = SlicerAudioProcessor;
    SlicerAudioProcessor& proc;
    Actions actions;
    bool updating = false;
    int lastLibraryVersion = -1, lastSamplerVersion = -1;
    double lastRecTick = 0, lastMeterMs = 0;
    bool recBlink = false;
    SampleData* lastRegionSample = reinterpret_cast<SampleData*> (1);   // not a real sample: set the peaks the first time
    int regionPeaksKey = 0;
    static constexpr int kCardPadX = 8;
    static constexpr int kFoldLine = FoldHead::kPad + FoldHead::kLine / 2;   // the middle of a title line, from the top of its FoldHead
    std::pair<int, int> lastPitchSig { 999, 999 };
    std::vector<juce::Rectangle<int>> swatches;               // of the three nodes
    static constexpr int smallH = 20;
    int padY = 8, mt = 5, sec = 11, rowH = 22, comboH = 22, btnH = 22, bigBtnH = 24;   // setCompact()
    bool tight = false;
    int allOpen[2] {};                                        // heightAllOpen(), without and with an image
    std::pair<int, int> lastGridSig { -1, -1 };
    OpenCards laidOutOpen = SlicerAudioProcessor::kFirstOpen;
    bool laidOutImage = false;
    juce::String lastImage { "?" };
    TextItem imageLbl { lblFont() }, amountLbl { lblFont() }, fitLbl { lblFont() }, amountVal { mono (10.0f), slate700, juce::Justification::centredRight };
    StyledButton imageBtn { "Load Image", StyledButton::normal(), 10.0f }, imageDelBtn { u8 (IXI_TIMES), StyledButton::danger(), 12.0f };
    juce::Slider amount;
    TextItem limiterLbl { lblFont() };
    Badge limiterBadge;
    float limiterDb = 0.0f;
    double limiterAtMs = -1.0e9;
    SegmentedToggle limiterSeg { "OFF", "ON", green };
    SegmentedToggle fitSeg { "Stretch", "Crop", blue };
    juce::String sessionName { "No sessions" };

    Heading hRandom { "Scramble" }, hNodes { "Control Nodes & Axis Lock" };
    FoldHead hSamples { "Samples" }, hLayers { "Layers & Movement" }, hSampling { "Sampling" }, hSessions { "Sessions" }, hSettings { "Settings" };
    FoldHead* foldHeads[Proc::kNumFoldCards] { &hSamples, &hLayers, &hSampling, &hSessions, &hSettings };
    Badge rateBadge, durBadge, bounceBadge, recBadge, sampleBadge, sessionBadge, gridBadge;
    RecMeter recMeter;
    TextItem recSourceLbl { lblFont() }, recStartLbl { lblFont() }, recActiveLbl { lblFont() }, recStartVal { mono (10.0f), slate700, juce::Justification::centredRight };
    TextItem recGainLbl { lblFont() }, recGainVal { mono (10.0f), slate700, juce::Justification::centredRight };
    juce::ComboBox recSourceCombo;
    juce::Slider recThreshold, recGain;
    StyledButton recBtn { "Sample (R)", StyledButton::danger(), 10.5f };
    TextItem libraryCount, sampleLbl { lblFont() }, revLbl { lblFont() }, invLbl { lblFont() },
             layersLbl { lblFont() }, boxSpeedLbl { lblFont() }, boxSpeedVal { mono (10.0f), slate700, juce::Justification::centredRight },
             pitchLbl { lblFont() }, pitchVal { mono (10.0f), slate700, juce::Justification::centredRight },
             pitchScaleL { mono (9.0f), muted }, pitchScaleC { mono (9.0f), muted, juce::Justification::centred },
             pitchScaleR { mono (9.0f), muted, juce::Justification::centredRight }, bgLbl { lblFont() },
             gridLbl { lblFont() };
    TextItem nodeText[3];
    juce::ComboBox sampleCombo, layersCombo, gridCombo, scaleCombo;
    ixi::SessionRow sessionRow { "Slicer" };
    StyledButton loadBtn { "Load Sample(s)", StyledButton::dark(), 10.0f },
                 rndWhite { "White", StyledButton::normal(), 10.0f, true },
                 rndBlack { "Black", StyledButton::normal(), 10.0f, true },
                 rndGrey { "Grey", StyledButton::normal(), 10.0f, true },
                 rndWhiteGrey { "White+Grey", StyledButton::normal(), 10.0f, true },
                 rndBox { "Layers (L)", StyledButton::normal(), 10.0f, true },
                 rndAll { "All (Layers + Control)", StyledButton::dark(), 10.0f, true },
                 guidesBtn { "Hide Guides (G)", StyledButton::normal(), 10.0f };
    ConfirmButton deleteBtn { "delete", StyledButton::danger(), 10.0f },
                  deleteAllBtn { "delete all", StyledButton::danger(), 10.0f },
                  resetBtn { "reset to default", StyledButton::danger(), 10.0f };
    StyledButton axisBtn[3][2] { { { "X", StyledButton::axis(), 9.0f, true }, { "Y", StyledButton::axis(), 9.0f, true } },
                                 { { "X", StyledButton::axis(), 9.0f, true }, { "Y", StyledButton::axis(), 9.0f, true } },
                                 { { "X", StyledButton::axis(), 9.0f, true }, { "Y", StyledButton::axis(), 9.0f, true } } };
    SegmentedToggle recActiveSeg { "OFF", "ON", blue };
    SegmentedToggle revSeg { "OFF", "ON", amber }, invSeg { "OFF", "ON", blue }, bounceSeg { "WARP", "BOUNCE", green };
    ui::RegionSection region;
    PitchRangeComponent pitchRange;
    juce::Slider boxSpeed;
    juce::AudioProcessorValueTreeState::SliderAttachment boxSpeedAttachment;
    ColourSwatch bgSwatch;
};

//==============================================================================
InspectorPanel::InspectorPanel (SlicerAudioProcessor& p, Actions a)
{
    content = std::make_unique<Content> (p, std::move (a));
    viewport.setViewedComponent (content.get(), false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (6);
    // a click on an empty part must not give the keyboard to the first menu (ixi-juce-guide §10)
    setMouseClickGrabsKeyboardFocus (false);
    viewport.setMouseClickGrabsKeyboardFocus (false);
    content->setMouseClickGrabsKeyboardFocus (false);
    addAndMakeVisible (viewport);
    content->onFold = [this] { resized(); };
    content->onCardOpened = [this] (juce::Rectangle<int> card)
    {
        const int top = viewport.getViewPositionY(), over = card.getBottom() + 6 - (top + viewport.getHeight());
        if (over > 0) viewport.setViewPosition (0, std::min (top + over, card.getY()));
    };
}

InspectorPanel::~InspectorPanel() = default;

void InspectorPanel::refresh()                                                  { content->refresh(); }
void InspectorPanel::setSessions (const juce::StringArray& n, int sel)          { content->setSessions (n, sel); }
void InspectorPanel::tickSampler()                                              { content->tickSampler(); }
bool InspectorPanel::cancelDrag()                                               { return content->cards.cancelDrag(); }
ixi::ui::CardStack& InspectorPanel::getCards()                                  { return content->cards; }
bool InspectorPanel::fitsWithoutScrolling() const                               { return content->getHeight() <= viewport.getHeight(); }

void InspectorPanel::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    g.setColour (line);
    g.fillRect (0, 0, 1, getHeight());
}

void InspectorPanel::resized()
{
    viewport.setBounds (getLocalBounds().withTrimmedLeft (1));
    // the tighter spacing only when the normal one does not fit with every card open, so that the spacing
    // stays the same when a card is opened or closed
    const int w = viewport.getWidth();
    if (w <= 0) return;
    content->setCompact (content->heightAllOpen (w) > viewport.getHeight());
    const int h = content->layOut (w);
    content->setSize (h > viewport.getHeight() ? w - viewport.getScrollBarThickness() : w, h);   // no height depends on the width
    content->resized();
}
