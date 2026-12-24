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

#include "PluginEditor.h"
#include "X11FullScreen.h"
#include <BinaryData.h>

#if JucePlugin_Build_Standalone
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

using namespace ui;

namespace
{
constexpr int kTopBarH = 44;

juce::String formatDb (float db)
{
    if (db <= -60.0f) return u8 ("-" SLICER_INF " dB");
    return (db > 0 ? "+" : "") + juce::String (db, 1) + " dB";
}

// Hints line: alternating keycaps and descriptions.
const std::vector<std::pair<juce::String, juce::String>>& hintItems()
{
    static const std::vector<std::pair<juce::String, juce::String>> items {
        { "Space", " Play/Stop" }, { u8 ("1" SLICER_ENDASH "8"), " Mute" }, { "L", " Shuffle boxes" },
        { "N", " Shuffle nodes" }, { "A", " Auto" }, { "G", " Guides" }, { "C", " Panel" }, { "V", " Full screen" }
    };
    return items;
}

float hintsWidth()
{
    float w = 0;
    for (auto& [k, d] : hintItems())
        w += textWidth (mono (10.0f), k) + 10 + textWidth (sans (11.0f), d) + textWidth (sans (11.0f), u8 (" " SLICER_MIDDOT " "));
    return w;
}

/** Colour picker shown in a call-out next to the background swatch. */
class BackgroundPicker : public juce::ColourSelector, private juce::ChangeListener
{
public:
    BackgroundPicker (juce::Colour initial, std::function<void (juce::Colour)> cb)
        : juce::ColourSelector (juce::ColourSelector::showColourAtTop | juce::ColourSelector::editableColour
                                | juce::ColourSelector::showSliders | juce::ColourSelector::showColourspace),
          onPick (std::move (cb))
    {
        setCurrentColour (initial, juce::dontSendNotification);
        setSize (300, 300);
        addChangeListener (this);
    }
    ~BackgroundPicker() override { removeChangeListener (this); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { onPick (getCurrentColour().withAlpha (1.0f)); }
    std::function<void (juce::Colour)> onPick;
};
} // namespace

//==============================================================================
/** The version shown next to the name: the project version (CMakeLists.txt), as in the release tag. */
static juce::String versionLabel() { return "v" + juce::String (JucePlugin_VersionString); }

SlicerAudioProcessorEditor::SlicerAudioProcessorEditor (SlicerAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      masterAttachment (p.apvts, "masterDb", masterSlider),
      field (p),
      sidePanel (p, InspectorPanel::Actions {
          [this] { chooseSampleFiles(); },
          [this] { saveSession(); },
          [this] { importSession(); },
          [this] { resetToDefault(); },
          [this] { newSession(); },
          [this] (juce::Component& c) { chooseBackground (c); },
          [this] { chooseImage(); },
          [this] (int i) { selectSession (i); },
          [this] (int i) { removeSession (i); },
          [this] (const juce::String& s) { status (s); } })
{
    setLookAndFeel (&lnf);
    addChildComponent (toast);
    toast.relayout = [this] { toast.placeIn (field.getBounds()); };
    lastStatusSerial = proc.statusSerial.load();   // no toast for what happened before the editor opened
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf);

    logoLink = std::make_unique<LogoLink> (juce::ImageCache::getFromMemory (BinaryData::ixi_logo_png, BinaryData::ixi_logo_pngSize));
    addAndMakeVisible (*logoLink);

    playBtn.onClick = [this] { togglePlay(); };
    playBtn.setTooltip ("Play / Stop (Space)");

    engineBadge.onClick = [this] { onEngineBadgeClicked(); };
    peakL.onClick = peakR.onClick = [this] { vu.resetPeaks(); };
    peakL.setTooltip ("Click to reset L peak");
    peakR.setTooltip ("Click to reset R peak");

    volLbl.setText ("Vol");
    masterSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    masterSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    masterSlider.setWantsKeyboardFocus (false);
    masterSlider.setDoubleClickReturnValue (true, -3.1);

    recBtn.onClick = [this] { toggleRecording(); };
    recBtn.setTooltip ("Record the stereo master output to ~/Music/Slicer/slicer_YYYY_MM_DD_HH_MM_SS.wav (24-bit)");
    helpBtn.onClick = [this] { if (help.isVisible()) closeHelp(); else openHelp(); };
    helpBtn.setTooltip ("Quick help (H or ?)");
    panelBtn.setIcon (panelIcon);
    panelBtn.onClick = [this] { showPanel (! panelVisible); };
    panelBtn.setTooltip ("Show or hide right panel (C)");
    fullBtn.onClick = [this] { setFull (true); };
    fullBtn.setTooltip ("Only the field, without the top bar and the panel (V or F11). Esc comes back");
    exitFullBtn.onClick = [this] { setFull (false); };
    exitFullBtn.setTooltip ("Back to the top bar and the panel (Esc, V or F11)");

    for (auto* c : std::initializer_list<juce::Component*> { &playBtn, &engineBadge, &vu, &peakL, &peakR,
                                                             &volLbl, &masterSlider, &masterDbLbl, &recBtn, &helpBtn, &panelBtn, &fullBtn,
                                                             &field, &sidePanel })
        addAndMakeVisible (c);

    addChildComponent (exitFullBtn);
    addChildComponent (help);
    help.onClose = [this] { closeHelp(); };

    rebuildSessionList (proc.selectedSession);
    lastSessionsVersion = proc.sessionsVersion.load();
    lastDirectory = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (960, 600, 4000, 3000);
    setSize (1280, 780);
    if (getWidth() < 900) showPanel (false);

    lastLabelsMs = -1000.0;   // fill every label right away
    timerCallback();
    startTimerHz (60);
}

SlicerAudioProcessorEditor::~SlicerAudioProcessorEditor()
{
    stopTimer();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

//==============================================================================
void SlicerAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (panel);

    // top bar
    g.setColour (panel);
    g.fillRect (0, 0, getWidth(), kTopBarH);
    g.setColour (line);
    g.fillRect (0, kTopBarH - 1, getWidth(), 1);

    // title
    auto t = titleArea.toFloat();
    g.setFont (sans (14.0f, true)); g.setColour (fg);
    const float tx = t.getX();
    g.drawText ("Slicer", juce::Rectangle<float> (tx, t.getY(), 80, t.getHeight()), juce::Justification::centredLeft);
    const float tw = textWidth (sans (14.0f, true), "Slicer");
    g.setFont (sans (11.0f)); g.setColour (muted);
    g.drawText (versionLabel(), juce::Rectangle<float> (tx + tw + 5, t.getY() + 1, 60, t.getHeight()), juce::Justification::centredLeft);

    // keyboard hints
    if (! hintsArea.isEmpty())
    {
        float x = (float) hintsArea.getX();
        const float cy = (float) hintsArea.getCentreY();
        const auto& items = hintItems();
        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto& [k, d] = items[i];
            const float kw = textWidth (mono (10.0f), k) + 10;
            auto kr = juce::Rectangle<float> (x, cy - 8, kw, 16);
            g.setColour (juce::Colours::white); g.fillRoundedRectangle (kr, 3.0f);
            g.setColour (slate300);             g.drawRoundedRectangle (kr.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (slate700); g.setFont (mono (10.0f));
            g.drawText (k, kr, juce::Justification::centred);
            x += kw;
            const auto desc = d + (i + 1 < items.size() ? u8 (" " SLICER_MIDDOT " ") : juce::String());
            g.setColour (muted); g.setFont (sans (11.0f));
            const float dw = textWidth (sans (11.0f), desc);
            g.drawText (desc, juce::Rectangle<float> (x, cy - 8, dw + 2, 16), juce::Justification::centredLeft);
            x += dw;
        }
    }

    // master group box
    auto mg = masterGroupBounds.toFloat().reduced (0.5f);
    g.setColour (juce::Colours::white); g.fillRoundedRectangle (mg, 4.0f);
    g.setColour (line);                 g.drawRoundedRectangle (mg, 4.0f, 1.0f);
}

void SlicerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    help.setBounds (area);
    showTopBar (! full);
    if (full)
    {
        sidePanel.setVisible (false);
        field.setBounds (area);
        exitFullBtn.setBounds (area.getRight() - 10 - 116, 10, 116, 26);
        if (toast.relayout) toast.relayout();
        return;
    }
    exitFullBtn.setVisible (false);
    auto top = area.removeFromTop (kTopBarH).withTrimmedBottom (1).reduced (14, 0);

    auto centred = [] (juce::Rectangle<int> r, int h) { return r.withSizeKeepingCentre (r.getWidth(), h); };
    auto takeRight = [&] (juce::Component& c, int w, int h = 26, int gap = 8)
    {
        c.setBounds (centred (top.removeFromRight (w), h));
        top.removeFromRight (gap);
    };

    // Full Screen: only when everything else fits (the keys V and F11 are always there)
    const float titleW = textWidth (sans (14.0f, true), "Slicer") + 5 + textWidth (sans (11.0f), versionLabel()) + 2;
    constexpr int fullW = 84;
    constexpr int groupW = 8 + 66 + 8 + 124 + 8 + 54 + 8 + 54 + 8 + 22 + 5 + 76 + 5 + 50 + 8;
    const int needed = (int) titleW + 8 + logoLink->idealWidth() + 10 + (78 + 8) + (groupW + 8) + (88 + 8) + (52 + 8) + (104 + 8) + (fullW + 8);
    fullBtn.setVisible (top.getWidth() >= needed);
    if (fullBtn.isVisible()) takeRight (fullBtn, fullW);
    takeRight (panelBtn, 104);
    takeRight (helpBtn, 52);
    takeRight (recBtn, 88);

    // master group: [badge][vu][L][R][Vol][slider][dB]
    {
        masterGroupBounds = centred (top.removeFromRight (groupW), 34);
        top.removeFromRight (8);
        auto r = masterGroupBounds.reduced (8, 0);
        auto put = [&] (juce::Component& c, int w, int h, int gap = 8) { c.setBounds (centred (r.removeFromLeft (w), h)); r.removeFromLeft (gap); };
        put (engineBadge, 66, 16);
        put (vu, 124, 26);
        put (peakL, 54, 20);
        put (peakR, 54, 20);
        put (volLbl, 22, 16, 5);
        put (masterSlider, 76, 20, 5);
        put (masterDbLbl, 50, 16, 0);
    }
    takeRight (playBtn, 78);

    // left side: title + link (+ hints when there is room)
    titleArea = top.removeFromLeft ((int) titleW);
    top.removeFromLeft (8);
    logoLink->setBounds (centred (top.removeFromLeft (logoLink->idealWidth()), LogoLink::kHeight));
    top.removeFromLeft (10);

    const int hw = (int) hintsWidth();
    if (top.getWidth() - 16 >= hw)
        hintsArea = centred (top.removeFromLeft (hw), 18);
    else
        hintsArea = {};

    // body
    if (panelVisible)
    {
        const int pw = juce::jlimit (290, 350, (int) (getWidth() * 0.24f));
        sidePanel.setBounds (area.removeFromRight (pw));
    }
    sidePanel.setVisible (panelVisible);
    field.setBounds (area);
    if (toast.relayout) toast.relayout();
}

//==============================================================================
void SlicerAudioProcessorEditor::timerCallback()
{
    if (heldFullKey.isValid() && ! heldFullKey.isCurrentlyDown()) heldFullKey = {};
    if (full)
    {
        // the way out shows while the pointer is near the top and nothing is being dragged
        const auto mouse = getMouseXYRelative();
        exitFullBtn.setVisible (getLocalBounds().withHeight (60).contains (mouse) && ! field.isInteracting());
    }

    // Standalone: remember the window size while it is not maximised (see parentHierarchyChanged) nor full screen.
    if (maximiseButtonRequested && ! windowMaximised && ! full)
        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
            if (! window->isFullScreen())
                windowRestoreBounds = window->getBounds();

    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = lastTickMs > 0 ? std::min (0.1, (now - lastTickMs) / 1000.0) : 1.0 / 60.0;
    lastTickMs = now;
    ++frame;

    // meters: follow the animation rate (max 30 fps); peaks accumulate in between, nothing is lost
    juce::ignoreUnused (dt);
    const double vuInterval = 1000.0 / juce::jlimit (5, 30, proc.ui.animationFps);
    if (now - lastVuMs >= vuInterval - 4.0)
    {
        const double vuDt = lastVuMs > 0 ? std::min (0.2, (now - lastVuMs) / 1000.0) : vuInterval / 1000.0;
        lastVuMs = now;
        auto toDb = [] (float a) { return a > 0.0f ? 20.0f * std::log10 (a) : -std::numeric_limits<float>::infinity(); };
        vu.update (now, vuDt, toDb (proc.peakL.exchange (0.0f)), toDb (proc.peakR.exchange (0.0f)));
        peakL.setValue (vu.getMax (0));
        peakR.setValue (vu.getMax (1));
        sidePanel.tickSampler();
    }

    // colours are regenerated whenever the layer layout is rebuilt (like rebuildBoxesForCount)
    const int lv = proc.layoutVersion.load();
    if (const int sv = proc.sessionsVersion.load(); sv != lastSessionsVersion)
    {
        lastSessionsVersion = sv;                     // the list was restored from a saved state
        rebuildSessionList (proc.selectedSession);
    }
    if (lv != lastLayoutVersion)
    {
        if (lastLayoutVersion >= 0) proc.regenerateLayerColours();
        lastLayoutVersion = lv;
        field.pruneSelection (proc.getLayerCount());
    }
    field.tick();

    // The editor wakes at 60 Hz only while something is being dragged; otherwise at the animation rate.
    const int wantHz = field.isInteracting() ? 60 : juce::jlimit (10, 60, proc.ui.animationFps);
    if (getTimerInterval() != 1000 / wantHz) startTimerHz (wantHz);

    if (now - lastLabelsMs >= 96.0)   // labels / inspector at ~10 Hz
    {
        lastLabelsMs = now;
        proc.checkSamplerLimit();
        sidePanel.refresh();

        const bool playing = proc.isPlaying();
        if ((int) playing != playShown)   // setIcon always repaints
        {
            playShown = (int) playing;
            playBtn.setButtonText (playing ? "Stop" : "Play");
            playBtn.setStyle (playing ? StyledButton::stop() : StyledButton::play());
            playBtn.setIcon (playing ? stopIcon : playIcon);
        }

        const bool running = now - proc.lastProcessMs.load() < 500.0;
        engineBadge.set (running ? "running" : "suspended", running ? Badge::Tone::ok : Badge::Tone::warn);
        masterDbLbl.setText (formatDb (proc.getParam ("masterDb")));

        const bool rec = proc.isRecording();
        recBtn.setButtonText (rec ? "Stop Rec" : "Rec WAV");
        recBtn.setStyle (rec ? StyledButton::rec() : StyledButton::normal());
        const bool dot = std::fmod (now, 1000.0) < 600.0;
        if (rec != recBtn.showDot || (rec && dot != recBtn.dotVisible))
        {
            recBtn.showDot = rec;
            recBtn.dotVisible = dot;
            recBtn.repaint();
        }

        const int serial = proc.statusSerial.load();
        if (serial != lastStatusSerial)
        {
            lastStatusSerial = serial;
            toast.show (proc.getStatus());
            toast.toFront (false);
        }
    }
}

//==============================================================================
void SlicerAudioProcessorEditor::parentHierarchyChanged()
{
    // JUCE's StandaloneFilterWindow only asks for minimise + close; add the maximise button.
    // (Plugin hosts own their windows, so this only applies to the standalone app.)
    // It is done asynchronously: this runs while the window is still being built (before it
    // has been sized to fit the editor), and changing the title bar then makes the window lay
    // itself out at its provisional size, which squeezed the editor down to its minimum size.
    if (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone || maximiseButtonRequested)
        return;
    if (findParentComponentOfClass<juce::DocumentWindow>() == nullptr)
        return;
    maximiseButtonRequested = true;
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SlicerAudioProcessorEditor> (this)]
    {
        if (safe == nullptr)
            return;
        auto* window = safe->findParentComponentOfClass<juce::DocumentWindow>();
        if (window == nullptr)
            return;
        if (window->getMaximiseButton() == nullptr)
            window->setTitleBarButtonsRequired (juce::DocumentWindow::allButtons, false);

        // Restoring relies on our own record instead of the window's full-screen flag, which some
        // window managers / JUCE versions reset. onClick runs after JUCE's maximiseButtonPressed.
        // (Also re-wired when "Reset to default state" creates a new editor.)
        if (auto* button = window->getMaximiseButton())
            button->onClick = [safe]
            {
                if (safe == nullptr)
                    return;
                safe->grabKeyboardFocus();   // the click left it on the title bar: the shortcuts would not work
                auto* win = safe->findParentComponentOfClass<juce::DocumentWindow>();
                if (win == nullptr)
                    return;
                if (! safe->windowMaximised)
                {
                    safe->windowMaximised = true;
                    return;
                }
                safe->windowMaximised = false;
                win->setFullScreen (false);
                if (! safe->windowRestoreBounds.isEmpty())
                    win->setBounds (safe->windowRestoreBounds);
            };
    });
}

//==============================================================================
bool SlicerAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() || mods.isCtrlDown()) return false;

    const auto ch = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
    if (help.isVisible())
    {
        if (key == juce::KeyPress::escapeKey || ch == 'h' || ch == '?') { closeHelp(); return true; }
        return true;
    }
    if ((ch == 'h' || ch == '?') && ! mods.isAltDown()) { openHelp(); return true; }

    if (key == juce::KeyPress::escapeKey)              // a drag first, then full screen; it never stops the sound
    {
        if (field.isInteracting()) { field.cancelInteraction(); return true; }
        if (full)                  { setFull (false); return true; }
        return false;
    }
    if (ch == 'v' || key == juce::KeyPress::F11Key)
    {
        if (heldFullKey.isValid()) return true;
        if (key.isCurrentlyDown()) heldFullKey = key;
        setFull (! full);
        return true;
    }

    if (key == juce::KeyPress::spaceKey)               { togglePlay(); return true; }
    if (ch >= '1' && ch <= '8')
    {
        const int idx = (int) (ch - '1');
        if (idx < proc.getLayerCount()) proc.toggleMute (idx);
        return true;
    }
    switch (ch)
    {
        case 'l': proc.randomizeBoxes(); status ("Layers scrambled."); return true;
        case 'r': proc.toggleSampler(); return true;   // R = Sampling, same key as Lauki
        case 'n':
        {
            bool any = false;
            for (int n = 0; n < 3; ++n) any = proc.randomizeControlNode (n) || any;
            status (any ? "Control nodes scrambled." : "Control nodes not moved: their axes are locked.");
            return true;
        }
        case 'a': proc.setParam ("boxSpeed", proc.getParam ("boxSpeed") > 0.0f ? 0.0f : 0.5f); return true;
        case 'g': toggleGuides(); return true;
        case 'c': if (! full) showPanel (! panelVisible); return true;
        default: break;
    }
    return false;
}

void SlicerAudioProcessorEditor::togglePlay()
{
    if (proc.getActiveSample() == nullptr) { status ("Load a sample first."); return; }
    proc.setParam ("play", proc.isPlaying() ? 0.0f : 1.0f);
}

void SlicerAudioProcessorEditor::toggleGuides()
{
    proc.ui.guides = ! proc.ui.guides;
    status (proc.ui.guides ? "Pitch reference marks shown." : "Pitch reference marks hidden.");
}

void SlicerAudioProcessorEditor::showPanel (bool v)
{
    panelVisible = v;
    panelBtn.setButtonText (v ? "Hide Panel" : "Show Panel");
    resized();
}

void SlicerAudioProcessorEditor::showTopBar (bool v)
{
    logoLink->setVisible (v);
    for (auto* c : std::initializer_list<juce::Component*> { &playBtn, &engineBadge, &vu, &peakL, &peakR, &volLbl, &masterSlider,
                                                             &masterDbLbl, &recBtn, &helpBtn, &panelBtn, &fullBtn })
        c->setVisible (v);
}

/** Full screen (ixi-juce-guide §3): only the field. The Standalone fills the display; in a plugin the window is the
    host's, so the field fills the plugin's window. */
void SlicerAudioProcessorEditor::setFull (bool v)
{
    if (v == full) return;
    field.cancelInteraction();
    full = v;
    resized();
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone) setWindowFullScreen (v);
    grabKeyboardFocus();
    if (v) status (u8 ("Full screen " SLICER_MIDDOT " Esc or V: back"));
}

void SlicerAudioProcessorEditor::setWindowFullScreen (bool v)
{
    auto* window = findParentComponentOfClass<juce::DocumentWindow>();
    if (window == nullptr || window->getPeer() == nullptr) return;
    if (resizableCorner != nullptr) resizableCorner->setVisible (! v);
   #if JUCE_LINUX || JUCE_BSD
    // before JUCE changes the size, so the window manager remembers the normal one
    x11RequestFullScreen ((unsigned long) (juce::pointer_sized_uint) window->getPeer()->getNativeHandle(), v);
   #endif
    juce::Desktop::getInstance().setKioskModeComponent (v ? window : nullptr, false);
}

void SlicerAudioProcessorEditor::openHelp()
{
    field.cancelInteraction();
    help.setVisible (true);
    help.toFront (false);
}

void SlicerAudioProcessorEditor::closeHelp()
{
    help.setVisible (false);
    grabKeyboardFocus();
}

void SlicerAudioProcessorEditor::setDropOverlay (bool on)
{
    field.showDropOverlay = on;
    field.tick();
}

void SlicerAudioProcessorEditor::onEngineBadgeClicked()
{
   #if JucePlugin_Build_Standalone
    if (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone)
        if (auto* holder = juce::StandalonePluginHolder::getInstance())
        {
            holder->showAudioSettingsDialog();
            return;
        }
   #endif
    status (proc.isPlaying() ? "Audio engine running." : "The audio engine is driven by the host.");
}

//==============================================================================
// Files: samples
void SlicerAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    setDropOverlay (false);
    juce::Array<juce::File> audio;
    juce::File image;
    for (auto& f : files)
    {
        juce::File file (f);
        if (file.existsAsFile() && slicer::FieldImage::isImageFile (file))
        {
            if (image == juce::File()) image = file;
        }
        else if (file.existsAsFile() && ! file.hasFileExtension ("json"))
            audio.add (file);
    }
    if (image != juce::File()) proc.loadFieldImage (image);
    proc.loadSampleFiles (audio);
}

void SlicerAudioProcessorEditor::chooseImage()
{
    chooser = std::make_unique<juce::FileChooser> ("Load background image", lastDirectory, "*.png;*.jpg;*.jpeg;*.PNG;*.JPG;*.JPEG");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f == juce::File()) return;
                              lastDirectory = f.getParentDirectory();
                              proc.loadFieldImage (f);
                          });
}

void SlicerAudioProcessorEditor::chooseSampleFiles()
{
    // Both cases: on Linux zenity/kdialog match the patterns case-sensitively (RIDED0.WAV).
    chooser = std::make_unique<juce::FileChooser> ("Load sample(s)", lastDirectory, "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.WAV;*.AIF;*.AIFF;*.FLAC;*.OGG;*.MP3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto results = fc.getResults();
                              if (results.isEmpty()) return;
                              lastDirectory = results.getFirst().getParentDirectory();
                              proc.loadSampleFiles (results);
                          });
}

//==============================================================================
// Recording
void SlicerAudioProcessorEditor::toggleRecording()
{
    // Same as the other ixi apps: straight to Music/Slicer, no dialog.
    if (! proc.isRecording())
    {
        juce::String err;
        if (proc.startRecording (&err))
            status ("Recording to " + proc.getRecordingFile().getFileName());
        else
            status ("Recording failed: " + err);
        return;
    }

    if (proc.stopRecording() > 0)
        status ("Recording saved to " + proc.getRecordingFile().getFullPathName());
    else
        status ("Nothing was recorded.");   // e.g. the audio engine was suspended; the empty file is deleted
}

//==============================================================================
// Sessions
void SlicerAudioProcessorEditor::rebuildSessionList (const juce::String& selectKey)
{
    juce::StringArray names;
    int sel = -1, i = 0;
    for (auto& [key, entry] : proc.sessions)
    {
        names.add (key.upToLastOccurrenceOf (".json", false, true));
        if (key == selectKey) sel = i;
        ++i;
    }
    sidePanel.setSessions (names, sel);
}

/** Applies a stored session and reports it (and any samples that could not be found). */
static juce::String applyStoredSession (SlicerAudioProcessor& proc, const juce::String& key)
{
    auto it = proc.sessions.find (key);
    if (it == proc.sessions.end() || ! proc.applySession (it->second.data, it->second.file))
        return "Could not apply session \"" + key.upToLastOccurrenceOf (".json", false, true) + "\".";
    proc.selectedSession = key;
    auto msg = "Session \"" + key.upToLastOccurrenceOf (".json", false, true) + "\" loaded.";
    if (! proc.lastMissingSamples.isEmpty())
        msg << " Missing: " << proc.lastMissingSamples.joinIntoString (", ") << ".";
    return msg;
}

void SlicerAudioProcessorEditor::selectSession (int index)
{
    if (index < 0 || index >= (int) proc.sessions.size()) return;
    status (applyStoredSession (proc, std::next (proc.sessions.begin(), index)->first));
}

void SlicerAudioProcessorEditor::newSession()
{
    proc.clearLibrary();
    proc.resetToDefaults();
    {
        const juce::ScopedLock sl (proc.sessionsLock);
        proc.selectedSession = {};
    }
    rebuildSessionList ({});
    status ("New session: no samples, default settings.");
}

void SlicerAudioProcessorEditor::removeSession (int index)
{
    juce::String key;
    {
        const juce::ScopedLock sl (proc.sessionsLock);
        if (index < 0 || index >= (int) proc.sessions.size()) return;
        key = std::next (proc.sessions.begin(), index)->first;
        proc.sessions.erase (key);
        if (proc.selectedSession == key) proc.selectedSession = {};
    }
    rebuildSessionList (proc.selectedSession);
    status ("Removed \"" + key.upToLastOccurrenceOf (".json", false, true) + "\" from the list (the file is kept).");
}

void SlicerAudioProcessorEditor::resetToDefault()
{
    proc.resetToDefaults();
    status ("Back to the default settings.");
}

void SlicerAudioProcessorEditor::saveSession()
{
    const auto now = juce::Time::getCurrentTime();
    const auto stamp = now.formatted ("%Y-%m-%dT%H-%M-%S");
    juce::String base = "session";
    if (auto s = proc.getActiveSample())
    {
        base = s->name.upToLastOccurrenceOf (".", false, false).toLowerCase();
        juce::String clean;
        bool lastUnderscore = false;
        for (auto c : base)
        {
            const bool ok = juce::CharacterFunctions::isLetterOrDigit (c) && c < 128;
            if (ok || c == '_' || c == '-') { clean += c; lastUnderscore = false; }
            else if (! lastUnderscore)      { clean += '_'; lastUnderscore = true; }
        }
        base = clean.isNotEmpty() ? clean : "session";
    }
    const auto fileName = "slicer-" + base + "-" + stamp + ".json";   // the app name tells it apart from other apps' sessions

    chooser = std::make_unique<juce::FileChooser> ("Save Slicer session", lastDirectory.getChildFile (fileName), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("json");
                              const auto data = proc.snapshotSession();
                              if (! f.replaceWithText (juce::JSON::toString (data)))
                              {
                                  status ("Could not write \"" + f.getFileName() + "\".");
                                  return;
                              }
                              lastDirectory = f.getParentDirectory();
                              {
                                  const juce::ScopedLock sl (proc.sessionsLock);
                                  proc.sessions[f.getFileName()] = { f, data };
                                  proc.selectedSession = f.getFileName();
                              }
                              rebuildSessionList (f.getFileName());
                              status ("Saved \"" + f.getFileName() + "\".");
                          });
}

void SlicerAudioProcessorEditor::importSession()
{
    chooser = std::make_unique<juce::FileChooser> ("Import Slicer session(s)", lastDirectory, "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto picked = fc.getResults();
                              if (picked.isEmpty()) return;
                              lastDirectory = picked.getFirst().getParentDirectory();

                              juce::String firstKey;
                              juce::StringArray skipped;
                              for (const auto& f : picked)
                              {
                                  auto parsed = juce::JSON::parse (f.loadFileAsString());
                                  if (! SlicerAudioProcessor::isSessionObject (parsed)) { skipped.add (f.getFileName()); continue; }
                                  SlicerAudioProcessor::prepareSessionImage (parsed);
                                  const juce::ScopedLock sl (proc.sessionsLock);
                                  proc.sessions[f.getFileName()] = { f, parsed };
                                  if (firstKey.isEmpty()) firstKey = f.getFileName();
                              }
                              const auto skippedMsg = skipped.isEmpty() ? juce::String()
                                                                        : " Not Slicer sessions: " + skipped.joinIntoString (", ") + ".";
                              if (firstKey.isEmpty()) { status ("Nothing imported." + skippedMsg); return; }

                              // The first imported session becomes the current one.
                              const int count = picked.size() - skipped.size();
                              const auto msg = applyStoredSession (proc, firstKey);
                              rebuildSessionList (firstKey);
                              status ("Imported " + juce::String (count) + " session" + (count > 1 ? "s." : ".") + skippedMsg
                                      + (proc.lastMissingSamples.isEmpty() ? juce::String() : " " + msg));
                          });
}

void SlicerAudioProcessorEditor::chooseBackground (juce::Component& anchor)
{
    auto picker = std::make_unique<BackgroundPicker> (proc.ui.background, [this] (juce::Colour c)
    {
        proc.ui.background = c;
        field.tick();
    });
    juce::CallOutBox::launchAsynchronously (std::move (picker), getLocalArea (&anchor, anchor.getLocalBounds()), this);
}
