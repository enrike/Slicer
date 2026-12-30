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

// Headless checks for the Slicer engine. Run: SlicerTest <output-dir>
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Widgets.h"
#include "InspectorPanel.h"
#include "ui/ReselectComboBox.h"
#include "session/SessionRow.h"
#include "ui/Toast.h"
#include "FieldComponent.h"
#include <sys/resource.h>
#include <map>
#include <thread>
#include <typeinfo>
#if __has_include (<cxxabi.h>)
 #include <cxxabi.h>
#endif

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  [ok]   " : "  [FAIL] ") << what << std::endl;
    if (! ok) ++failures;
}

juce::File writeTestWav (const juce::File& dir)
{
    // 2 s stereo: 220 Hz sine on L, 330 Hz on R, with a decaying envelope every 0.25 s.
    const double sr = 44100.0;
    juce::AudioBuffer<float> b (2, (int) (sr * 2));
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / sr, env = std::exp (-std::fmod (t, 0.25) * 12.0);
        b.setSample (0, i, (float) (0.8 * env * std::sin (2 * juce::MathConstants<double>::pi * 220 * t)));
        b.setSample (1, i, (float) (0.8 * env * std::sin (2 * juce::MathConstants<double>::pi * 330 * t)));
    }
    auto f = dir.getChildFile ("test_tone.wav");
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (16));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

void waitFor (std::function<bool()> cond, int ms = 5000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (! cond() && juce::Time::getMillisecondCounter() < end)
        juce::Thread::sleep (10);
}

float render (SlicerAudioProcessor& p, juce::AudioBuffer<float>& out, int blocks, int bs = 512)
{
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block (2, bs);
    out.setSize (2, blocks * bs);
    float peak = 0;
    for (int i = 0; i < blocks; ++i)
    {
        p.processBlock (block, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, i * bs, block, ch, 0, bs);
        peak = std::max (peak, block.getMagnitude (0, bs));
    }
    return peak;
}

/** Holds the editor in a real window and counts every paint of it while `counting` is on, with the
    components that were painted (so a failure names the culprit). */
bool waitFor2 (std::function<bool()> cond) { waitFor (cond); return cond(); }

struct PaintProbe : juce::Component
{
    explicit PaintProbe (juce::AudioProcessorEditor* ed) : editor (ed)
    {
        setOpaque (true);
        setSize (ed->getWidth(), ed->getHeight());
        addAndMakeVisible (*editor);
    }

    // runs at the end of each paint of the window, whichever child asked for it
    void paintOverChildren (juce::Graphics& g) override
    {
        ++total;
        if (! counting) return;
        ++paints;
        juce::StringArray names;
        collect (*editor, g, names);
        ++where[g.getClipBounds().toString() + " " + names.joinIntoString (", ", 0, 5)
                + (names.size() > 5 ? " and " + juce::String (names.size() - 5) + " more" : juce::String())];
    }

    juce::String report() const
    {
        juce::String s;
        for (auto& [what, n] : where) s << "\n           " << n << " x " << what;
        return s;
    }

    std::unique_ptr<juce::AudioProcessorEditor> editor;
    bool counting = false;             // message thread only, like the rest
    int paints = 0, total = 0;

private:
    static juce::String describe (juce::Component& c)
    {
        juce::String type (typeid (c).name());
       #if __has_include (<cxxabi.h>)
        int status = 0;
        if (char* d = abi::__cxa_demangle (typeid (c).name(), nullptr, nullptr, &status)) { type = d; std::free (d); }
       #endif
        if (auto* b = dynamic_cast<juce::Button*> (&c)) type << " \"" << b->getButtonText() << "\"";
        return type;
    }

    // the innermost visible components inside the painted region
    void collect (juce::Component& c, juce::Graphics& g, juce::StringArray& names)
    {
        bool inChild = false;
        for (auto* ch : c.getChildren())
            if (ch->isVisible() && g.clipRegionIntersects (getLocalArea (ch, ch->getLocalBounds())))
            {
                inChild = true;
                collect (*ch, g, names);
            }
        if (! inChild) names.add (describe (c));
    }

    std::map<juce::String, int> where;
};
} // namespace

static int runBenchmark (const juce::File& outDir, float realSpeed, int fps)
{
    auto proc = std::make_unique<SlicerAudioProcessor>();
    proc->prepareToPlay (48000.0, 256);
    proc->loadSampleFiles ({ writeTestWav (outDir) });
    waitFor ([&] { return proc->getActiveSample() != nullptr && ! proc->isLoadingSamples(); });
    proc->setParam ("play", 1.0f);
    juce::AudioBuffer<float> out;
    render (*proc, out, 50, 256);

    // audio: 10 s of audio in 256-sample blocks
    const int blocks = (int) (10.0 * 48000 / 256);
    auto t0 = juce::Time::getMillisecondCounterHiRes();
    render (*proc, out, blocks, 256);
    const double audioMs = juce::Time::getMillisecondCounterHiRes() - t0;
    std::cout << "audio: " << audioMs << " ms for 10 s of audio  (" << (audioMs / 100.0) << " % of one core)" << std::endl;

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    ed->setSize (1360, 800);
    juce::Image img (juce::Image::ARGB, 1360, 800, true);
    for (float speed : { 0.0f, 0.5f })
    {
        proc->setParam ("boxSpeed", speed);
        const int frames = 120;
        t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < frames; ++i)
        {
            render (*proc, out, 8, 256);    // ~1 frame worth of audio
            juce::Graphics g (img);
            ed->paintEntireComponent (g, true);
        }
        const double ms = (juce::Time::getMillisecondCounterHiRes() - t0) / frames;
        std::cout << "full editor paint (box speed " << speed << "): " << ms << " ms/frame  -> at 60 fps = "
                  << ms * 60.0 / 10.0 << " % of one core" << std::endl;
    }

    // Realistic run: editor in an on-screen window, message loop running, audio thread in real time.
    ed.reset();
    auto cpuSeconds = []
    {
        rusage ru {};
        getrusage (RUSAGE_SELF, &ru);
        return ru.ru_utime.tv_sec + ru.ru_stime.tv_sec + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
    };
    // (the message loop can only be run once per process, so one speed per run)
    proc->ui.animationFps = fps;
    for (float speed : { realSpeed })
    {
        proc->setParam ("boxSpeed", speed);
        std::unique_ptr<juce::AudioProcessorEditor> win (proc->createEditor());
        win->setSize (1360, 800);
        win->addToDesktop (0);
        win->setVisible (true);

        std::atomic<bool> run { true };
        std::thread audio ([&]
        {
            juce::AudioBuffer<float> b (2, 256);
            juce::MidiBuffer m;
            auto next = juce::Time::getMillisecondCounterHiRes();
            while (run)
            {
                proc->processBlock (b, m);
                next += 256.0 / 48.0;
                const auto wait = next - juce::Time::getMillisecondCounterHiRes();
                if (wait > 0) juce::Thread::sleep ((int) wait);
            }
        });

        const double c0 = cpuSeconds(), w0 = juce::Time::getMillisecondCounterHiRes();
        juce::Timer::callAfterDelay (8000, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        juce::MessageManager::getInstance()->runDispatchLoop();
        const double cpu = cpuSeconds() - c0, wall = (juce::Time::getMillisecondCounterHiRes() - w0) / 1000.0;
        run = false;
        audio.join();
        std::cout << "REAL window + audio (box speed " << speed << "): " << juce::String (100.0 * cpu / wall, 1)
                  << " % of one core  (animation " << fps << " fps)" << std::endl;
        win.reset();
    }
    return 0;
}

/** Cards that move (ixi-juce-guide §3, `ui/CardStack.h`), and all of them fold. Leaves the panel as the first time. */
static void testMovingCards (SlicerAudioProcessor& proc, juce::AudioProcessorEditor& ed, InspectorPanel* panel, const juce::File& outDir)
{
    using P = SlicerAudioProcessor;
    if (panel == nullptr) return;
    auto& cards = panel->getCards();
    proc.cardOpen = P::kFirstOpen;
    panel->refresh();
    auto event = [] (juce::Component* c, float y, float fromY, int clicks)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 36.0f, y }, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, { 36.0f, fromY }, now, clicks, clicks == 0);
    };
    int pointer = 0;
    cards.pointerY = [&] { return pointer; };
    auto take = [&] (const char* name, int y) { auto* g = cards.getGrip (name); pointer = y; g->mouseDown (event (g, 9, 9, 1)); g->mouseDrag (event (g, 60, 9, 0)); };
    auto drop = [&] (const char* name) { auto* g = cards.getGrip (name); g->mouseUp (event (g, 60, 9, 0)); };
    auto order = [&] { return cards.getShown().joinIntoString (" "); };
    auto tidy = [&]
    {
        int y = 6;
        for (auto& n : cards.getShown())
        {
            const auto b = cards.getBounds (n);
            if (b.getY() != y || b.getHeight() < 30) return false;
            y = b.getBottom() + 6;
        }
        return true;
    };
    auto shot = [&] (const char* name)
    {
        auto f = outDir.getChildFile (name);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (panel->createComponentSnapshot (panel->getLocalBounds(), true, 2.0f), os);
    };
    const juce::String first ("samples layers sampling sessions settings");
    check (order() == first && proc.cardOrder.isEmpty() && tidy(), "five cards, in the order of the app");
    shot ("cards-first.png");

    take ("settings", cards.getBounds ("samples").getY() + 5);
    shot ("cards-drag.png");
    ed.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    drop ("settings");
    check (order() == first && proc.cardOrder.isEmpty(), "Esc leaves the card where it was");
    take ("settings", cards.getBounds ("samples").getY() + 5);
    drop ("settings");
    check (order() == "settings samples layers sampling sessions" && proc.cardOrder == cards.getShown() && tidy(), "SETTINGS dragged to the top: " + order());
    panel->refresh();
    check (order().startsWith ("settings"), "... and it stays there");

    for (auto* name : { "samples", "layers", "settings" })
    {
        auto* g = cards.getGrip (name);
        g->mouseDoubleClick (event (g, 9, 9, 2));
    }
    bool closed = tidy();
    for (auto& n : cards.getShown()) closed = closed && cards.getBounds (n).getHeight() == 30;
    check (closed, "a double-click on the bar closes the card, and every card can be closed");
    shot ("cards-closed.png");

    proc.cardOrder = { "sessions", "gone", "samples", "samples" };        // e.g. a state of another version
    panel->refresh();
    check (cards.getShown().size() == 5 && order() == "sessions settings samples layers sampling" && proc.cardOrder == cards.getOrder() && tidy(), "an order with unknown or missing cards loses none: " + order());
    proc.cardOpen = P::kFirstOpen;
    proc.cardOrder.clear();
    panel->refresh();
    check (order() == first && tidy(), "back to the order of the app");
    cards.pointerY = nullptr;
}

/** Cards that fold (ixi-juce-guide §3): SAMPLING, SESSIONS, SETTINGS. Leaves the grid Off and no sampling state changed. */
static void testFoldingCards (SlicerAudioProcessor& proc, InspectorPanel* panel, const juce::File& outDir)
{
    using P = SlicerAudioProcessor;
    if (panel == nullptr) { check (false, "the editor has a side panel"); return; }
    std::function<juce::Component* (juce::Component&, const std::function<bool (juce::Component&)>&)> find
        = [&] (juce::Component& c, const std::function<bool (juce::Component&)>& is) -> juce::Component*
    {
        if (is (c)) return &c;
        for (auto* ch : c.getChildren())
            if (auto* f = find (*ch, is)) return f;
        return nullptr;
    };
    auto button = [&] (const juce::String& text)
    {
        return find (*panel, [&] (juce::Component& c) { auto* b = dynamic_cast<juce::Button*> (&c); return b != nullptr && b->getButtonText() == text; });
    };
    auto badge = [&] (const juce::String& text)
    {
        auto* b = find (*panel, [&] (juce::Component& c) { auto* x = dynamic_cast<ui::Badge*> (&c); return x != nullptr && x->isVisible() && x->getText() == text; });
        return b != nullptr;
    };
    juce::Component* heads[P::kNumFoldCards];
    const char* names[] = { "SAMPLES", "LAYERS & MOVEMENT", "SAMPLING", "SESSIONS", "SETTINGS" };
    for (int i = 0; i < P::kNumFoldCards; ++i)
    {
        heads[i] = find (*panel, [&] (juce::Component& c) { return c.getName() == names[i]; });
        if (heads[i] == nullptr) { check (false, "the five cards"); return; }
    }
    auto click = [&] (juce::Component& c)
    {
        const auto at = c.getLocalBounds().toFloat().getCentre();
        const auto now = juce::Time::getCurrentTime();
        c.mouseUp (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false));
    };
    auto shot = [&] (const char* name)
    {
        auto f = outDir.getChildFile (name);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (panel->createComponentSnapshot (panel->getLocalBounds(), true, 2.0f), os);
    };
    {
        // else JUCE gives the keyboard to the first menu, which takes the arrows (ixi-juce-guide §10)
        int takers = 0;
        for (auto* c = heads[0]; c != nullptr; c = c == panel ? nullptr : c->getParentComponent()) 
        {
            bool own = true, children = true;
            c->getInterceptsMouseClicks (own, children);
            if (own && c->getMouseClickGrabsKeyboardFocus()) ++takers;      // the Viewport's own holder hears no clicks
        }
        check (takers == 0, "a click on an empty part of the panel gives the keyboard to nobody");
    }
    auto* save = button ("Save");
    auto* reset = button ("reset to default");
    auto shown = [&] (juce::Component* c) { for (; c != panel; c = c->getParentComponent()) if (! c->isVisible() || c->getBounds().isEmpty()) return false; return true; };
    check (heads[0]->getY() < heads[1]->getY() && heads[1]->getY() < heads[2]->getY() && heads[2]->getY() < heads[3]->getY() && heads[3]->getY() < heads[4]->getY(), "the panel ends with SAMPLING, SESSIONS, SETTINGS");
    check (save != nullptr && ! shown (save) && reset != nullptr && shown (reset) && panel->fitsWithoutScrolling(),
           "SESSIONS closed, SETTINGS open: only its controls are there");
    check (badge ("None selected"), "closed, SESSIONS tells that no session is selected");
    shot ("fold-first.png");

    const int y = heads[P::kSettingsCard]->getY();
    click (*heads[P::kSessionsCard]);
    check (proc.cardOpen[P::kSessionsCard] && shown (save) && heads[P::kSettingsCard]->getY() > y && ! badge ("None selected"),
           "a click on the title line opens SESSIONS and hides its badge");
    click (*heads[P::kSamplingCard]);
    shot ("fold-open.png");
    auto slider = [&] (double min)
    {
        return find (*panel, [&] (juce::Component& c) { auto* s = dynamic_cast<juce::Slider*> (&c); return s != nullptr && ! s->getBounds().isEmpty() && juce::exactlyEqual (s->getMinimum(), min); });
    };
    auto* gain = slider (slicer::kRecGainMinDb);
    auto* startAt = slider (slicer::kRecThresholdOff);
    check (gain != nullptr && startAt != nullptr && startAt->getY() == gain->getBottom() + 1, "SAMPLING: the Gain and Start at rows are 1 px apart");
    {
        juce::StringArray coarse;
        int count = 0;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (&c)) { ++count; if (s->getInterval() > s->getRange().getLength() / 400.0) coarse.add (juce::String (s->getInterval())); }
            for (auto* ch : c.getChildren()) look (*ch);
        };
        look (*panel);
        check (count == 4 && coarse.isEmpty(), "the panel's sliders move pixel by pixel (" + juce::String (count) + ")");
        proc.setParam ("boxSpeed", 0.12345f);
        check (std::abs (proc.getParam ("boxSpeed") - 0.12345f) < 1.0e-5f, "... and Box Speed is not rounded by the host parameter");
        proc.setParam ("boxSpeed", 0.0f);
    }
    click (*heads[P::kSessionsCard]);
    click (*heads[P::kSamplingCard]);
    check (! shown (save) && heads[P::kSettingsCard]->getY() == y, "clicking again closes them");

    panel->setSessions ({ "a very long session name that can not fit in the title line of the card" }, 0);
    auto* cut = find (*panel, [] (juce::Component& c) { auto* b = dynamic_cast<ui::Badge*> (&c); return b != nullptr && b->isVisible() && b->getText().startsWith ("a very long"); });
    check (cut != nullptr && static_cast<ui::Badge*> (cut)->getText().endsWith (juce::String::fromUTF8 ("\xe2\x80\xa6"))
               && cut->getX() >= heads[P::kSessionsCard]->getX() + 70 && cut->getRight() == heads[P::kSessionsCard]->getRight() - 8, "closed, SESSIONS shows the session's name, cut to fit");
    click (*heads[P::kSettingsCard]);
    check (! shown (reset) && ! badge ("Off"), "closed, SETTINGS tells nothing with the grid Off");
    proc.setParam ("pitchGrid", 2.0f);
    panel->refresh();
    check (badge (slicer::kScales[proc.getModelParams().scale].name), "... and the scale with the Scale grid");
    shot ("fold-closed.png");
    proc.setParam ("pitchGrid", 0.0f);
    panel->setSessions ({}, -1);
    proc.cardOpen = P::kFirstOpen;      // e.g. a restored state
    panel->refresh();
    check (shown (reset) && heads[P::kSettingsCard]->getY() == y, "the panel follows a restored state");
}

/** A state written by v0.4.1, before the common session code (Tests/state-v0.4.1.xml): two samples, two sessions, the
    second one selected. Its folder is @DIR@. */
static void testOldState (const juce::File& outDir)
{
    using P = SlicerAudioProcessor;
    auto dir = outDir.getChildFile ("v041");
    dir.deleteRecursively();
    dir.createDirectory();
    for (auto* name : { "one.wav", "two.wav" })
    {
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (dir.getChildFile (name));
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (8000).withNumChannels (1).withBitsPerSample (16));
        juce::AudioBuffer<float> b (1, 800);
        b.clear();
        writer->writeFromAudioSampleBuffer (b, 0, 800);
    }
    const auto text = juce::File (SLICER_TEST_DIR).getChildFile ("state-v0.4.1.xml").loadFileAsString();
    // the paths are inside JSON: a Windows one would need its backslashes doubled
    const auto xml = juce::parseXML (text.replace ("@DIR@", dir.getFullPathName().replace ("\\", "\\\\")));
    if (xml == nullptr) { check (false, "the state of v0.4.1 can be read"); return; }
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (*xml, state);

    P p;
    p.setStateInformation (state.getData(), (int) state.getSize());
    auto ready = [&] (const juce::String& active)
    {
        return waitFor2 ([&] { const auto s = p.getActiveSample(); return ! p.isLoadingSamples() && p.getLibrary().size() == 2 && s != nullptr && s->name == active; });
    };
    check (ready ("two.wav") && p.getLayerCount() == 3 && std::abs (p.getParam ("masterDb") + 12.0f) < 0.05f && p.ui.background == juce::Colour (0xffeeddcc),
           "v0.4.1: its samples and settings are back");
    check (p.store.displayNames() == juce::StringArray { "1 Calm", "2 Rhythm", "3 Melody", "4 Extreme", "a first", "b second" } && p.store.selected == "b second.json"
               && p.store.sessions["a first.json"].file == dir.getChildFile ("a first.json"), "v0.4.1: the same list, with the same session selected, and the presets");
    check (p.store.select (4) == "Session \"a first\" loaded." && ready ("one.wav") && p.getLayerCount() == 5
               && std::abs (p.getParam ("boxSpeed") - 0.2f) < 0.005f && p.ui.background == juce::Colour (0xff336699) && p.lastMissingSamples.isEmpty(),
           "v0.4.1: its sessions open");

    juce::MemoryBlock again;
    p.getStateInformation (again);
    P q;
    q.setStateInformation (again.getData(), (int) again.getSize());
    check (q.store.displayNames() == p.store.displayNames() && q.store.selected == "a first.json", "... and are kept when it is saved again");
}

/** As loud as a file can be: a chord of saws up to 0 dBFS that never stops. */
static void writeLoudWav (const juce::File& file)
{
    juce::AudioBuffer<float> b (1, 44100 * 3);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float v = 0;
        for (double f : { 110.0, 220.0, 331.0 }) v += (float) (2.0 * std::fmod (i * f / 44100.0, 1.0) - 1.0);
        b.setSample (0, i, v);
    }
    b.applyGain (0.999f / b.getMagnitude (0, b.getNumSamples()));
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100).withNumChannels (1).withBitsPerSample (24));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

static juce::MouseEvent mouseAt (juce::Component& c, float x, float fromX, int mods = juce::ModifierKeys::leftButtonModifier)
{
    const float y = (float) c.getHeight() * 0.5f;
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), { x, y }, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, { fromX, y }, now, 1, x != fromX };
}

/** The limiter (ixi-juce-guide §6), and in the editor: its row, Pitch Range moved whole, the wheel and the two buttons with only an icon. */
static void testLimiterAndEditor (const juce::File& outDir)
{
    std::cout << "Limiter" << std::endl;
    const auto loud = outDir.getChildFile ("limiter-loud.wav");
    loud.deleteFile();
    writeLoudWav (loud);
    SlicerAudioProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    check (p.getParam ("limiter") > 0.5f && p.getLatencySamples() == ixi::Limiter::latency (48000.0), "on at first; the host is told its delay (" + juce::String (p.getLatencySamples()) + " samples)");
    p.loadSampleFiles ({ loud });
    waitFor ([&] { return p.getActiveSample() != nullptr && ! p.isLoadingSamples(); });
    p.setParam ("layers", 8.0f);
    p.setParam ("boxSpeed", 0.0f);
    for (auto& b : p.boxes) { b.x.store (0.5f); b.y.store (0.05f); }   // all of them loud, and in the middle
    p.setParam ("masterDb", 6.0f);
    p.setParam ("play", 1.0f);
    juce::AudioBuffer<float> out;
    p.takeLimiterDb();
    p.setParam ("limiter", 0.0f);
    const float free = render (p, out, 400);
    check (free > 1.0f && p.takeLimiterDb() > -0.1f, "off: 8 loud layers with Vol at +6 dB go over 0 dBFS (" + juce::String (juce::Decibels::gainToDecibels (free), 1) + " dBFS) and it takes nothing off");
    p.setParam ("limiter", 1.0f);
    render (p, out, 4);
    const float held = render (p, out, 400), took = p.takeLimiterDb();
    check (held > 0.5f && held <= 1.0001f && took < -0.1f, "on: never over 0 dBFS (" + juce::String (juce::Decibels::gainToDecibels (held), 2) + " dBFS), and it says how much it takes off (" + juce::String (took, 1) + " dB)");

    p.setParam ("limiter", 0.0f);
    auto session = p.snapshotSession();
    juce::MemoryBlock state;
    p.getStateInformation (state);
    p.setParam ("limiter", 1.0f);
    check (session["limiter"].isBool() && p.applySession (session) && p.getParam ("limiter") < 0.5f, "off is saved in the session");
    session.getDynamicObject()->removeProperty ("limiter");
    check (p.applySession (session) && p.getParam ("limiter") > 0.5f, "a session from before it opens with it on");
    SlicerAudioProcessor q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    check (q.getParam ("limiter") < 0.5f, "... and in the plugin's state");

    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setSize (1280, 780);
    std::vector<juce::Component*> all;
    std::function<void (juce::Component&)> collect = [&] (juce::Component& c) { all.push_back (&c); for (auto* ch : c.getChildren()) collect (*ch); };
    collect (*ed);
    auto shot = [&] (const char* name)
    {
        auto f = outDir.getChildFile (name);
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), os);
    };
    InspectorPanel* panel = nullptr;
    PitchRangeComponent* range = nullptr;
    ui::StyledButton *panelBtn = nullptr, *fullBtn = nullptr;
    int wheels = 0, sliders = 0;
    for (auto* c : all)
    {
        if (auto* x = dynamic_cast<InspectorPanel*> (c)) panel = x;
        if (auto* x = dynamic_cast<PitchRangeComponent*> (c)) range = x;
        if (auto* x = dynamic_cast<ui::StyledButton*> (c)) { if (x->getTitle() == "Hide Panel") panelBtn = x; if (x->getTitle() == "Full Screen") fullBtn = x; }
        if (auto* x = dynamic_cast<juce::Slider*> (c)) { ++sliders; if (x->isScrollWheelEnabled()) ++wheels; }
    }
    if (panel == nullptr || range == nullptr || panelBtn == nullptr || fullBtn == nullptr) { check (false, "the editor has its panel, Pitch Range and the two buttons"); return; }
    auto amber = [&]
    {
        for (auto* c : all)
            if (auto* b = dynamic_cast<ui::Badge*> (c); b != nullptr && b->isVisible() && b->getText().startsWith ("-") && b->getText().endsWith (" dB")) return b->getText();
        return juce::String();
    };
    panel->tickSampler();
    check (amber().isEmpty(), "what the limiter did before the window was open is not shown");
    render (p, out, 40);
    panel->tickSampler();
    check (amber().isNotEmpty(), "while it works, SETTINGS says how much it takes off (" + amber() + ")");
    check (panel->fitsWithoutScrolling(), "the panel still fits at the default size");
    shot ("limiter.png");
    p.setParam ("play", 0.0f);
    render (p, out, 400);
    p.takeLimiterDb();
    juce::Thread::sleep (1050);
    panel->tickSampler();
    check (amber().isEmpty(), "... and a second later it is gone");

    check (sliders >= 5 && wheels == 0, "the wheel changes no slider (" + juce::String (sliders) + ")");
    check (panelBtn->getButtonText().isEmpty() && fullBtn->getButtonText().isEmpty() && fullBtn->getX() > panelBtn->getX() && panelBtn->getWidth() == ui::kIconButtonWidth, "Panel and Full Screen: only the icon, at the end of the bar");
    ed->setSize (960, 600);
    check (fullBtn->isVisible() && fullBtn->getRight() <= 960, "Full Screen is there in the narrowest window");
    shot ("narrow.png");
    ed->setSize (1280, 780);

    p.setParam ("pitchGrid", 0.0f);
    auto lo = [&] { return juce::roundToInt (p.getParam ("pitchMin")); };
    auto hi = [&] { return juce::roundToInt (p.getParam ("pitchMax")); };
    auto text = [&] { return " (" + juce::String (lo()) + " to " + juce::String (hi()) + ")"; };
    const float w = (float) range->getWidth(), perSt = (w - 13.0f) / 72.0f, mid = w * 0.5f;
    auto drag = [&] (float from, float to, int mods = juce::ModifierKeys::leftButtonModifier)
    {
        range->mouseDown (mouseAt (*range, from, from, mods));
        if (to != from) range->mouseDrag (mouseAt (*range, to, from, mods));
        range->mouseUp (mouseAt (*range, to, from, mods));
    };
    p.setParam ("pitchMin", -12.0f); p.setParam ("pitchMax", 7.0f);
    drag (mid, mid);
    check (lo() == -12 && hi() == 7, "Pitch Range: a click between the thumbs moves nothing");
    drag (mid, mid + 5.0f * perSt);
    check (lo() == -7 && hi() == 12, "... dragging there moves both" + text());
    drag (mid, mid + 500.0f);
    check (lo() == 17 && hi() == 36, "... and it stops whole at the end" + text());
    p.setParam ("pitchMin", 10.0f); p.setParam ("pitchMax", -10.0f);
    drag (mid, mid - 3.0f * perSt);
    check (lo() == 7 && hi() == -13, "... also upside down" + text());
    p.setParam ("pitchMin", -12.0f); p.setParam ("pitchMax", 12.0f);
    const float top = mid + 12.0f * perSt;
    drag (top, top + 4.0f * perSt);
    check (lo() == -12 && hi() == 16, "... a thumb still moves alone" + text());
    p.setParam ("pitchMin", 0.0f); p.setParam ("pitchMax", 0.0f);
    drag (mid, mid + 6.0f * perSt, juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier);
    check (lo() == 6 && hi() == 6, "... and with Shift both, for when they are together" + text());
    loud.deleteFile();
}

/** The sound inside the app (ixi-juce-guide §4). */
static void testSoundInside (const juce::File& outDir)
{
    std::cout << "Sound inside" << std::endl;
    using P = SlicerAudioProcessor;
    juce::MemoryBlock without, with;
    P empty;                                      // startWithSound is still false
    empty.getStateInformation (without);

    P::startWithSound = true;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    P p;
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    P::startWithSound = false;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> out;
    check (p.getLibrary().size() == 1 && p.getActiveSample() != nullptr && p.getActiveSample()->name == "snake" && std::abs (p.getActiveSample()->getDurationSeconds() - 12.83) < 0.01,
           "the first start has it (made in " + juce::String (ms, 0) + " ms)");
    check (! p.isPlaying() && render (p, out, 20) <= 0.0f, "... stopped");
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto f = outDir.getChildFile ("first-start.png");
        f.deleteFile();
        juce::FileOutputStream os (f);
        juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), os);
    }
    p.setParam ("play", 1.0f);
    p.takeLimiterDb();
    const float peak = render (p, out, 20 * 48000 / 512);
    check (peak > 0.05f && peak < 0.9f && p.takeLimiterDb() > -0.1f, "the first Play sounds at a moderate level (peak " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dBFS, RMS " + juce::String (juce::Decibels::gainToDecibels (out.getRMSLevel (0, 0, out.getNumSamples())), 1) + ")");

    const auto session = p.snapshotSession();
    check (session["samples"][0]["path"].toString() == "builtin:snake" && session["samples"][0]["name"].toString() == "snake", "the session writes it as built in");
    p.getStateInformation (with);
    P q;
    q.setStateInformation (with.getData(), (int) with.getSize());
    waitFor ([&] { return ! q.isLoadingSamples() && q.getActiveSample() != nullptr; });
    check (q.getLibrary().size() == 1 && q.getActiveSample() != nullptr && q.getActiveSample()->name == "snake" && q.lastMissingSamples.isEmpty(), "a state brings it back");

    const auto wav = writeTestWav (outDir);
    p.loadSampleFiles ({ wav });
    waitFor ([&] { return ! p.isLoadingSamples() && p.getLibrary().size() == 2; });
    P r;
    r.applySession (p.snapshotSession());
    waitFor ([&] { return ! r.isLoadingSamples() && r.getLibrary().size() == 2; });
    check (r.getLibrary().size() == 2 && r.getLibrary()[0]->name == "snake" && r.getActiveIndex() == 1, "... also together with other samples");

    p.removeSample (0);
    p.getStateInformation (without);
    for (const bool old : { false, true })
    {
        P::startWithSound = true;
        P s;
        P::startWithSound = false;
        if (old) { p.clearLibrary(); p.getStateInformation (without); }
        s.setStateInformation (without.getData(), (int) without.getSize());
        waitFor ([&] { return ! s.isLoadingSamples(); });
        bool has = false;
        for (auto* x : s.getLibrary()) has = has || x->name == "snake";
        check (! has && s.getLibrary().size() == (old ? 0 : 1), old ? "nor a state without samples" : "deleted, a saved state does not get it back");
    }
}

/** Sessions keep the colour of each layer, with the editor open too (it gives new ones when the number of layers changes). */
static void testLayerColours()
{
    std::cout << "Layer colours" << std::endl;
    SlicerAudioProcessor p, q;
    std::unique_ptr<juce::AudioProcessorEditor> ed (q.createEditor());
    ed->addToDesktop (0);
    ed->setVisible (true);
    waitFor ([] { return false; }, 150);
    p.setParam ("layers", 5.0f);
    const auto want = p.ui.layerColours;
    auto same = [&] (const SlicerAudioProcessor& x) { for (size_t i = 0; i < 5; ++i) if (x.ui.layerColours[i] != want[i]) return false; return x.getLayerCount() == 5; };
    auto session = juce::JSON::parse (juce::JSON::toString (p.snapshotSession()));
    q.applySession (session);
    waitFor ([] { return false; }, 150);
    check (same (q), "a session brings back the colours of its layers, with the window open");
    juce::MemoryBlock st;
    p.getStateInformation (st);
    SlicerAudioProcessor r;
    r.setStateInformation (st.getData(), (int) st.getSize());
    check (same (r), "... and so does the state");

    q.setParam ("layers", 8.0f);
    waitFor ([] { return false; }, 150);
    check (q.ui.layerColours != want && q.ui.layerColours.size() == slicer::kMaxLayers, "another number of layers: new colours");
    for (auto& b : *session["boxes"].getArray()) b.getDynamicObject()->removeProperty ("color");
    session["boxes"][1].getDynamicObject()->setProperty ("color", "red?");
    session["boxes"][2].getDynamicObject()->setProperty ("color", "#0f8");
    q.applySession (session);
    waitFor ([] { return false; }, 150);
    check (q.ui.layerColours[0] != want[0] && q.ui.layerColours[1].isOpaque() && q.ui.layerColours[2] == juce::Colour (0xff00ff88), "a session without them, or with a wrong one, gets random ones");
}

/** "reset to default" brings back the order of the cards and what is open the first time; "new session" does not. */
static void testResetCards()
{
    using P = SlicerAudioProcessor;
    P p;
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    std::function<ui::ConfirmButton* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& text) -> ui::ConfirmButton*
    {
        if (auto* b = dynamic_cast<ui::ConfirmButton*> (&c); b != nullptr && b->getButtonText() == text) return b;
        for (auto* ch : c.getChildren()) if (auto* f = find (*ch, text)) return f;
        return nullptr;
    };
    auto set = [&] { p.cardOrder = { "settings", "samples", "layers", "sampling", "sessions" }; p.cardOpen = { false, false, true, true, true }; };
    auto* reset = find (*ed, "reset to default");
    auto* fresh = find (*ed, "new session");
    if (reset == nullptr || fresh == nullptr) { check (false, "the reset to default and new session buttons"); return; }
    set();
    fresh->onConfirm();
    const bool kept = p.cardOrder.size() == 5 && ! p.cardOpen[0];
    reset->onConfirm();
    check (kept && p.cardOrder.isEmpty() && p.cardOpen == P::kFirstOpen, "reset to default brings back the order of the cards; new session keeps the user's");
}

/** Guide rows 27, 29 and 32, and what may put a NaN in the engine (ixi-juce-guide §6, §10). */
static void testRecordingsAndNaN (const juce::File& outDir)
{
    std::cout << "Recordings and NaN" << std::endl;
    using S = slicer::SampleRecorder;
    const auto dir = outDir.getChildFile ("rate-test");
    dir.deleteRecursively();
    dir.createDirectory();
    {
        // stopped while it starts by itself: it must stay stopped
        S r;
        r.prepare (48000.0, 256);
        r.source = (int) slicer::RecSource::Output;
        r.thresholdDb = -20.0f;
        std::atomic<bool> done { false };
        std::atomic<int> blocks { 0 };
        std::thread audio ([&]
        {
            const std::vector<float> x (256, 0.5f);
            while (! done) { r.process (x.data(), x.data(), 256); ++blocks; }
        });
        int stuck = 0;
        juce::Random rnd (1);
        for (int i = 0; i < 1500; ++i)
        {
            juce::String e;
            r.start (dir.getChildFile ("race.wav"), e);
            for (int k = rnd.nextInt (400); --k >= 0;) std::atomic_signal_fence (std::memory_order_seq_cst);
            r.stop();
            const int b0 = blocks;
            while (blocks < b0 + 2) juce::Thread::yield();
            stuck += r.getState() != S::State::Idle ? 1 : 0;
        }
        done = true;
        audio.join();
        check (stuck == 0, "sampling stopped while it starts by itself stays stopped (" + juce::String (stuck) + " of 1500 did not)");
    }

    const auto loud = dir.getChildFile ("loud.wav");
    writeLoudWav (loud);
    SlicerAudioProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    p.recordDir = dir.getChildFile ("wav");
    p.recordingsDir = dir.getChildFile ("samples");
    p.loadSampleFiles ({ loud });
    waitFor ([&] { return p.getActiveSample() != nullptr && ! p.isLoadingSamples(); });
    p.setParam ("play", 1.0f);
    juce::AudioBuffer<float> out;
    {
        // the sample rate changes while recording
        p.setRecSource (slicer::RecSource::Output);
        p.setRecThresholdDb (slicer::kRecThresholdOff);
        p.startRecording();
        p.startSampler();
        render (p, out, 20);
        p.prepareToPlay (48000.0, 512);
        p.endRecordingsOfAnotherRate();
        render (p, out, 20);
        check (p.isRecording() && p.isSamplerActive(), "prepared again at the same rate: the recordings go on");
        p.prepareToPlay (44100.0, 512);
        render (p, out, 20);                  // before anybody is told
        p.takeNews();
        const int before = p.getLibrary().size();
        p.endRecordingsOfAnotherRate();
        const auto news = p.takeNews();
        check (! p.isRecording() && ! p.isSamplerActive() && news.error.startsWith ("Sampling and Rec WAV stopped: the sample rate changed. Saved: slicer_"), "the sample rate changes: both end, told in red (" + news.error + ")");
        waitFor ([&] { return ! p.isLoadingSamples() && p.getLibrary().size() == before + 1; });
        bool right = p.getLibrary().size() == before + 1;
        for (const auto& f : { p.getRecordingFile(), p.getLibrary().getLast()->file })
        {
            std::unique_ptr<juce::AudioFormatReader> rd (juce::WavAudioFormat().createReaderFor (new juce::FileInputStream (f), true));
            right = right && rd != nullptr && (int) rd->sampleRate == 48000 && rd->lengthInSamples == 40 * 512;
        }
        check (right, "... with only what was played at their rate");
        p.setRecThresholdDb (-0.5f);
        p.setParam ("play", 0.0f);
        render (p, out, 100);
        p.startSampler();
        render (p, out, 4);
        p.prepareToPlay (48000.0, 512);
        p.endRecordingsOfAnotherRate();
        check (! p.isSamplerActive() && p.takeNews().error == "Sampling stopped: the sample rate changed.", "... also while it waits for Start at");
        p.setRecThresholdDb (slicer::kRecThresholdOff);
    }
    p.loadSampleFiles ({ loud }, 0, true);
    waitFor ([&] { return ! p.isLoadingSamples() && p.getLibrary().size() == 1; });
    p.setParam ("play", 1.0f);
    auto finite = [&]
    {
        render (p, out, 60);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < out.getNumSamples(); ++i)
                if (! std::isfinite (out.getSample (c, i))) return false;
        return true;
    };
    p.prepareToPlay (0.0, 512);
    check (finite(), "0 Hz: the output is finite");
    p.prepareToPlay (48000.0, 512);
    juce::StringArray bad;
    for (auto* q : p.getParameters())
    {
        if (dynamic_cast<juce::RangedAudioParameter*> (q) == nullptr) continue;
        const float was = q->getValue();
        q->setValueNotifyingHost (std::numeric_limits<float>::quiet_NaN());
        const bool ok = finite() && ! juce::JSON::toString (p.snapshotSession()).containsIgnoreCase ("nan");
        q->setValueNotifyingHost (was);
        if (! ok || ! finite() || out.getMagnitude (0, out.getNumSamples()) < 0.01f) bad.add (q->getName (50));
    }
    check (bad.isEmpty(), "a host that sends NaN to a parameter: the output is finite, and the sound comes back" + (bad.isEmpty() ? juce::String() : " (" + bad.joinIntoString (", ") + ")"));

    const auto broken = dir.getChildFile ("broken.wav");
    {
        juce::AudioBuffer<float> b (1, 24000);
        for (int i = 0; i < 24000; ++i) b.setSample (0, i, i % 100 == 0 ? std::numeric_limits<float>::infinity() : i % 100 == 1 ? std::numeric_limits<float>::quiet_NaN() : (i / 50) % 2 == 0 ? 1.0e30f : -1.0e30f);
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (broken);
        auto w = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (32)
                                                                 .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        w->writeFromAudioSampleBuffer (b, 0, 24000);
    }
    p.loadSampleFiles ({ broken });
    waitFor ([&] { return ! p.isLoadingSamples() && p.getLibrary().size() == 2 && p.getActiveIndex() == 1; });
    const bool ok = p.getActiveIndex() == 1 && finite();
    const float top = out.getMagnitude (0, out.getNumSamples());
    p.activateSample (0);
    render (p, out, 4000);
    check (ok && finite() && out.getMagnitude (0, out.getNumSamples()) > 0.01f, "a broken file with NaN, infinite and huge values: the output is finite, and then a normal one sounds");
    check (top <= 1.0f, "... and with the limiter it is never over 0 dBFS (" + juce::String (juce::Decibels::gainToDecibels (top), 3) + " dB)");
    dir.deleteRecursively();
}

/** The Grey node's detune: a tone from the first layer to the last, and the sessions of before. */
static void testDetune()
{
    std::cout << "Detune" << std::endl;
    SlicerAudioProcessor p;
    p.setParam ("pitchGrid", 0.0f);
    p.setParam ("node2y", 0.5f);
    auto last = [&] { return slicer::layerSemitones (p.getModelParams(), p.getLayerCount() - 1); };
    bool tone = true;
    for (int n = 2; n <= 8; ++n)
    {
        p.setParam ("layers", (float) n);
        p.setParam ("node2x", 1.0f);
        tone = tone && std::abs (last() - 2.0) < 1.0e-5;
        p.setParam ("node2x", 0.0f);
        tone = tone && std::abs (last() + 2.0) < 1.0e-5;
    }
    check (tone, "at the edges, the last layer is a tone over or under the first, with 2 to 8 layers");
    p.setParam ("layers", 1.0f);
    check (std::abs (last()) < 1.0e-9, "... and with one layer nothing changes");

    p.setParam ("layers", 5.0f);
    p.setParam ("node2x", 0.8f);
    const auto saved = juce::JSON::parse (juce::JSON::toString (p.snapshotSession()));
    p.setParam ("node2x", 0.1f);
    p.applySession (saved);
    check (std::abs (p.getParam ("node2x") - 0.8f) < 1.0e-5f, "a session brings its detune back");
    auto old = [&] (double stepSt)     // as v0.4.1 and the web app save it: 12 st per layer across the field
    {
        auto s = juce::JSON::parse (juce::JSON::toString (saved));
        s["nodes"][2].getDynamicObject()->setProperty ("x", 0.5 + stepSt / 12.0);
        p.applySession (s);
        return last();
    };
    check (std::abs (old (0.3) - 1.2) < 1.0e-5, "an old session with 0.3 st per layer sounds the same");
    check (std::abs (old (-6.0) + 2.0) < 1.0e-5, "... and one with 6 st per layer opens with a tone in all");
}

/** The four presets (ixi-juce-guide §5). */
static void testPresets (const juce::File& outDir)
{
    std::cout << "Presets" << std::endl;
    using P = SlicerAudioProcessor;
    const auto dir = outDir.getChildFile ("presets-test");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto wavFile = dir.getChildFile ("loud.wav");
    writeLoudWav (wavFile);
    juce::Image img (juce::Image::ARGB, 8, 8, true);
    const auto png = dir.getChildFile ("mine.png");
    { juce::FileOutputStream os (png); juce::PNGImageFormat().writeImageToStream (img, os); }

    P p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ixi::SessionRow* row = nullptr;
    std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* x = dynamic_cast<ixi::SessionRow*> (&c)) row = x; for (auto* ch : c.getChildren()) look (*ch); };
    look (*ed);
    if (row == nullptr) { check (false, "the session row is there"); return; }
    check (row->combo.getNumItems() == 4 && row->combo.getItemText (0) == "1 Calm" && p.store.selected.isEmpty(), "the list starts with the four presets, none selected");
    p.takeNews();
    row->combo.itemChosen (1);
    check (p.takeNews().text == "Preset \"1 Calm\" loaded. Load a sample to hear it.", "with nothing loaded, the message says so");

    p.loadSampleFiles ({ wavFile });
    p.loadFieldImage (png);
    waitFor ([&] { p.takeNewImage(); return p.getActiveSample() != nullptr && p.ui.image != nullptr; });
    p.setParam ("clipStart", 0.25f);
    p.setParam ("clipEnd", 0.75f);
    p.setParam ("play", 1.0f);
    juce::AudioBuffer<float> out;
    int k = 0;
    for (auto& [key, e] : p.store.sessions)
    {
        const auto text = juce::JSON::toString (e.data);
        check (e.preset && ! e.data.hasProperty ("samples") && ! e.data.hasProperty ("activeSample") && ! e.data.hasProperty ("image") && ! e.data.hasProperty ("clip")
                   && ! text.contains ("path") && ! text.contains ("\"name\""), key + ": a session without samples, image or paths");
        p.takeNews();
        row->combo.itemChosen (++k);
        const auto news = p.takeNews();
        const auto snap = p.snapshotSession();
        bool same = true;
        for (const auto& prop : e.data.getDynamicObject()->getProperties()) same = same && snap.hasProperty (prop.name);
        check (news.error.isEmpty() && news.text == "Preset \"" + key.dropLastCharacters (5) + "\" loaded." && same && snap["layerCount"] == e.data["layerCount"] && snap["pitchGrid"] == e.data["pitchGrid"], key + ": opens");
        check (p.getLibrary().size() == 1 && p.getActiveSample() != nullptr && p.ui.image != nullptr && p.ui.image->name == "mine.png"
                   && std::abs (p.getParam ("clipStart") - 0.25f) < 1.0e-3f && std::abs (p.getParam ("clipEnd") - 0.75f) < 1.0e-3f && p.isPlaying(),
               key + ": the sample, its region, the image and Play stay (" + (p.ui.image != nullptr ? p.ui.image->name : juce::String ("no image")) + ", " + juce::String (p.getParam ("clipStart"), 3) + " to " + juce::String (p.getParam ("clipEnd"), 3) + (p.isPlaying() ? ", playing)" : ", stopped)"));
        p.setParam ("limiter", 0.0f);   // with it on, no preset would ever go over
        const float peak = render (p, out, 40 * 48000 / 512);
        const double rms = juce::Decibels::gainToDecibels ((double) out.getRMSLevel (0, 0, out.getNumSamples()));
        check (peak > 0.05f && peak < 1.0f, key + ": 40 s of the loudest sample stay under 0 dBFS (peak " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + ", RMS " + juce::String (rms, 1) + ")");
        if (key.startsWith ("2"))
        {
            const auto mp = p.getModelParams();
            bool inTime = true;
            const double beat = computeSlice (mp, 0).L / getRate (mp, 0);
            juce::StringArray beats;
            for (int i = 0; i < p.getLayerCount(); ++i)
            {
                const double n = computeSlice (mp, i).L / getRate (mp, i) / beat;
                beats.add (juce::String (n, 2));
                inTime = inTime && std::abs (n - std::round (n)) < 0.02;
            }
            check (inTime, "2 Rhythm: the loops keep in time (" + beats.joinIntoString (", ") + ")");
        }
    }
    // the ones taken off the list do not come back; a normal session without an image still removes it
    p.store.remove (1);
    juce::MemoryBlock state;
    p.getStateInformation (state);
    P q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    check (q.store.displayNames() == juce::StringArray { "1 Calm", "3 Melody", "4 Extreme" }, "a preset taken off the list does not come back");
    P none;
    p.applySession (none.snapshotSession());
    check (p.ui.image == nullptr, "a normal session without an image still removes it");
}

/** Background image (ixi-juce-guide §3): the copy, the sessions, the state, the panel and the field. */
static void testBackgroundImage (const juce::File& outDir)
{
    using slicer::FieldImage;
    using P = SlicerAudioProcessor;
    auto dir = outDir.getChildFile ("images");
    dir.deleteRecursively();
    dir.createDirectory();
    auto write = [&] (const juce::Image& im, const juce::String& name)
    {
        auto f = dir.getChildFile (name);
        juce::FileOutputStream os (f);
        if (f.hasFileExtension ("png")) juce::PNGImageFormat().writeImageToStream (im, os);
        else { juce::JPEGImageFormat j; j.setQuality (0.95f); j.writeImageToStream (im, os); }
        return f;
    };
    auto near = [] (juce::Colour a, juce::Colour b, int by = 12)
    {
        return std::abs (a.getRed() - b.getRed()) <= by && std::abs (a.getGreen() - b.getGreen()) <= by && std::abs (a.getBlue() - b.getBlue()) <= by;
    };
    // left half red, right half blue
    auto halves = [] (int w, int h)
    {
        juce::Image im (juce::Image::RGB, w, h, true);
        juce::Graphics g (im);
        g.fillAll (juce::Colours::red);
        g.setColour (juce::Colours::blue);
        g.fillRect (w / 2, 0, w - w / 2, h);
        return im;
    };
    const auto wide = write (halves (4000, 1000), "wide.png");
    const auto copy = FieldImage::fromFile (wide);
    check (copy != nullptr && copy->image.getWidth() == ixi::BackImage::kMaxSide && copy->image.getHeight() == ixi::BackImage::kMaxSide / 4 && copy->data.isEmpty()
               && copy->name == "wide.png" && copy->path == wide.getFullPathName() && near (copy->image.getPixelAt (100, 200), juce::Colours::red)
               && near (copy->image.getPixelAt (3700, 200), juce::Colours::blue),
           "an image is kept in memory at 3840 px at most");
    {
        juce::Image holes (juce::Image::ARGB, 200, 100, true);
        holes.setPixelAt (10, 10, juce::Colours::red);
        const auto png = FieldImage::fromFile (write (holes, "holes.png"));
        check (png != nullptr && png->image.getPixelAt (50, 50).getAlpha() == 0, "a transparent one stays transparent");

        // thin lines, like a stave, survive a big reduction
        juce::Image stave (juce::Image::RGB, 400, 4000, false);
        {
            juce::Graphics g (stave);
            g.fillAll (juce::Colours::white);
            g.setColour (juce::Colours::black);
            for (int y = 20; y < 4000; y += 40) g.fillRect (0, y, 400, 2);
        }
        const auto small = ixi::BackImage::resample (stave, stave.getBounds().toDouble(), 40, 400);
        int seen = 0;
        for (int y = 2; y < 400; y += 4) if (std::min ({ small.getPixelAt (20, y - 1).getBrightness(), small.getPixelAt (20, y).getBrightness(), small.getPixelAt (20, y + 1).getBrightness() }) < 0.95f) ++seen;
        check (seen >= 98, "thin lines survive a reduction to a tenth (" + juce::String (seen) + " of 100)");

        // a phone photo: EXIF orientation 6 (turn it 90 degrees clockwise)
        juce::MemoryBlock jpg;
        write (halves (300, 200), "plain.jpg").loadFileAsData (jpg);
        const juce::uint8 exif[] = { 0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 1, 0x12, 0, 3, 0, 0, 0, 1, 0, 6, 0, 0, 0, 0, 0, 0 };
        jpg.insert (exif, sizeof (exif), 2);
        const auto turned = dir.getChildFile ("phone.jpg");
        turned.replaceWithData (jpg.getData(), jpg.getSize());
        const auto up = FieldImage::fromFile (turned);
        check (up != nullptr && up->image.getWidth() == 200 && up->image.getHeight() == 300 && near (up->image.getPixelAt (100, 40), juce::Colours::red)
                   && near (up->image.getPixelAt (100, 260), juce::Colours::blue), "a photo is turned as its EXIF says");
    }

    auto p = std::make_unique<P>();
    p->prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    ed->setSize (1280, 780);
    InspectorPanel* panel = nullptr;
    FieldComponent* field = nullptr;
    for (auto* c : ed->getChildren())
    {
        if (auto* x = dynamic_cast<InspectorPanel*> (c)) panel = x;
        if (auto* x = dynamic_cast<FieldComponent*> (c)) field = x;
    }
    std::function<juce::Component* (juce::Component&, const juce::String&)> find = [&] (juce::Component& c, const juce::String& start) -> juce::Component*
    {
        if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->isVisible() && b->getButtonText().startsWith (start)) return b;
        for (auto* ch : c.getChildren()) if (auto* f = find (*ch, start)) return f;
        return nullptr;
    };
    if (panel == nullptr || field == nullptr) { check (false, "the editor has a panel and a field"); return; }
    auto shoot = [&] { waitFor ([] { return false; }, 80); field->tick(); return field->createComponentSnapshot (field->getLocalBounds(), true, 1.0f); };
    check (find (*panel, "Load Image") != nullptr, "SETTINGS has Load Image");

    // dropped on the window
    auto* target = dynamic_cast<juce::FileDragAndDropTarget*> (ed.get());
    target->filesDropped ({ wide.getFullPathName() }, 10, 10);
    check (waitFor2 ([&] { p->takeNewImage(); return p->ui.image != nullptr; }) && p->getLibrary().isEmpty() && p->getStatus() == "Background image: wide.png"
               && std::abs (p->ui.imageAmount - 0.35f) < 1e-6f && ! p->ui.imageCrop, "an image dropped on the window is the background, at 35 % and stretched");
    panel->refresh();
    check (find (*panel, "wide.png") != nullptr && find (*panel, "Load Image") == nullptr && panel->fitsWithoutScrolling(), "the panel shows its name, Amount and Fit, and fits at 1280 x 780");
    {
        auto shot = outDir.getChildFile ("image.png");
        shot.deleteFile();
        juce::FileOutputStream os (shot);
        juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f), os);
    }

    // the field: an empty corner of it (guides off, no slices there)
    p->ui.guides = false;
    p->setParam ("node0x", 0.5f); p->setParam ("node1x", 0.1f);
    const int W = field->getWidth(), H = field->getHeight();
    auto at = [&] (const juce::Image& im, double x) { return im.getPixelAt ((int) (x * W), H - 3); };
    p->ui.imageAmount = 1.0f;
    auto im = shoot();
    int blueRows = 0;                // on the right, where no slice covers it
    for (int y = 0; y < H; ++y) blueRows += near (im.getPixelAt ((int) (0.98 * W), y), juce::Colours::blue) ? 1 : 0;
    check (near (at (im, 0.02), juce::Colours::red) && blueRows > H / 9, "the field shows the image at 100 %");
    p->ui.imageAmount = 0.35f;
    im = shoot();
    check (near (at (im, 0.02), p->ui.background.interpolatedWith (juce::Colours::red, 0.35f)), "... mixed with the background colour at 35 %");
    p->ui.imageAmount = 0.0f;
    im = shoot();
    check (near (at (im, 0.02), p->ui.background, 2), "... and not at all at 0 %");

    // Fit: green edges that Crop leaves out (the image is wider than the field)
    juce::Image edges = halves (1600, 400);
    { juce::Graphics g (edges); g.setColour (juce::Colours::lime); g.fillRect (0, 0, 160, 400); }
    p->loadFieldImage (write (edges, "edges.png"));
    check (waitFor2 ([&] { p->takeNewImage(); return p->ui.image != nullptr && p->ui.image->name == "edges.png"; }) && p->ui.imageAmount < 0.01f, "another image keeps Amount and Fit");
    p->ui.imageAmount = 1.0f;
    im = shoot();
    const bool stretched = near (at (im, 0.02), juce::Colours::lime);
    p->ui.imageCrop = true;
    im = shoot();
    check (stretched && near (at (im, 0.02), juce::Colours::red), "Stretch shows the whole image, Crop cuts its sides");

    // one that cannot be read leaves it
    auto bad = dir.getChildFile ("bad.png");
    bad.replaceWithText ("not an image");
    p->loadFieldImage (bad);
    check (waitFor2 ([&] { p->takeNewImage(); return p->getStatus() == "Could not read the image bad.png"; }) && p->ui.image->name == "edges.png", "a broken file leaves the image there was");
    {
        // a header that claims a huge size is refused before decoding
        juce::MemoryBlock png;
        wide.loadFileAsData (png);
        const juce::uint8 huge[] = { 0, 1, 0, 0, 0, 1, 0, 0 };
        png.copyFrom (huge, 16, 8);
        auto f = dir.getChildFile ("huge.png");
        f.replaceWithData (png.getData(), png.getSize());
        check (FieldImage::fromFile (f) == nullptr, "a header claiming a huge size is refused");
    }

    // sessions link the file, like the samples
    auto shown = [&] (P& x, const juce::String& name) { return waitFor2 ([&] { x.takeNewImage(); return x.ui.image != nullptr && x.ui.image->name == name && x.ui.image->image.isValid(); }); };
    auto parse = [] (const juce::var& v) { return juce::JSON::parse (juce::JSON::toString (v)); };
    const auto edgesFile = dir.getChildFile ("edges.png");
    p->ui.imageAmount = 0.5f;
    const auto session = p->snapshotSession();
    check (session["image"]["path"].toString() == edgesFile.getFullPathName() && session["image"]["name"].toString() == "edges.png"
               && session["image"]["fit"].toString() == "crop" && ! session["image"].hasProperty ("data") && juce::JSON::toString (session).length() < 10000,
           "a session links the image: path, name, Amount and Fit, and no picture");
    P q;
    check (q.applySession (parse (session)) && q.snapshotSession()["image"]["path"] == session["image"]["path"] && shown (q, "edges.png") && q.lastMissingSamples.isEmpty()
               && q.ui.imageCrop && std::abs (q.ui.imageAmount - 0.5f) < 1e-4f && ! q.getStatus().startsWith ("Background image"), "opening it reads the file, with its Amount and Fit");
    {
        const auto before = q.ui.image;
        check (q.applySession (parse (session)) && q.ui.image == before, "the same image is not read again");
    }

    // moved together with the session file
    auto there = dir.getChildFile ("moved");
    there.createDirectory();
    edgesFile.copyFileTo (there.getChildFile ("edges.png"));
    auto gone = parse (session);
    gone["image"].getDynamicObject()->setProperty ("path", "/nowhere/edges.png");
    q.resetToDefaults();
    check (q.applySession (gone, there.getChildFile ("s.json")) && shown (q, "edges.png") && q.ui.image->path == there.getChildFile ("edges.png").getFullPathName(),
           "an image that has moved is found next to the session file");

    // not found: the plain colour, and the link stays
    check (p->applySession (gone) && p->lastMissingSamples.contains ("edges.png") && p->ui.image != nullptr && ! p->ui.image->image.isValid()
               && p->snapshotSession()["image"]["path"].toString() == "/nowhere/edges.png" && p->snapshotSession()["image"]["fit"].toString() == "crop",
           "an image that is not there is reported, and its link stays in the session");
    panel->refresh();
    im = shoot();
    check (find (*panel, "edges.png") != nullptr && near (at (im, 0.02), p->ui.background, 2), "... the row shows its name and the field its plain colour");
    {
        auto unreadable = parse (session);
        unreadable["image"].getDynamicObject()->setProperty ("path", bad.getFullPathName());
        check (q.applySession (unreadable) && waitFor2 ([&] { return q.getStatus() == "Could not read the image bad.png"; }) && q.snapshotSession()["image"]["path"].toString() == bad.getFullPathName(),
               "a broken file in a session is reported, and its link stays");
    }

    // errors are told apart from the other messages
    {
        ixi::SessionRow* row = nullptr;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c) { if (auto* x = dynamic_cast<ixi::SessionRow*> (&c)) row = x; for (auto* ch : c.getChildren()) look (*ch); };
        look (*panel);
        p->store.sessions["gone.json"] = { {}, gone };
        p->store.sessions["good.json"] = { {}, session };
        p->takeNews();
        if (row != nullptr) { row->setSessions (p->store.displayNames(), -1); row->combo.itemChosen (5); }
        auto news = p->takeNews();
        check (row != nullptr && news.error == "Session \"gone\" loaded. Missing: edges.png." && news.text.isEmpty(), "a session with something missing is told as an error (" + news.error + ")");
        if (row != nullptr) row->combo.itemChosen (6);
        news = p->takeNews();
        check (news.error.isEmpty() && news.text == "Session \"good\" loaded.", "... and a whole one is not");
        p->postStatus ("Could not", true); p->postStatus ("then");
        news = p->takeNews();
        check (news.error == "Could not" && news.text == "then" && p->takeNews().error.isEmpty(), "a message just after an error does not hide it");
        p->loadSampleFiles ({ bad });
        juce::String seen;
        waitFor ([&] { seen += p->takeNews().error; return seen.isNotEmpty(); });
        check (seen.startsWith ("Could not read \"bad.png\""), "a sample that cannot be read is an error");
        p->store.sessions.clear();
        p->store.selected = {};
    }

    // plugin state
    p->applySession (session);
    check (shown (*p, "edges.png"), "the image is back");
    p->store.sessions["a.json"] = { {}, session };
    juce::MemoryBlock state;
    p->getStateInformation (state);
    P w;
    w.setStateInformation (state.getData(), (int) state.getSize());
    check (state.getSize() < 40000 && shown (w, "edges.png") && w.store.sessions.size() == 5 && w.store.sessions["a.json"].data["image"]["path"] == session["image"]["path"],
           "the state links it too (" + juce::String ((int) state.getSize()) + " bytes)");
    p->store.sessions.clear();

    // sessions of the first builds carried a copy of the image
    {
        juce::MemoryOutputStream png;
        juce::PNGImageFormat().writeImageToStream (halves (64, 32), png);
        const auto data = "data:image/png;base64," + juce::Base64::toBase64 (png.getData(), png.getDataSize());
        auto old = [&] (bool withData)
        {
            auto v = parse (session);
            auto* o = new juce::DynamicObject();
            o->setProperty ("name", "old.png"); o->setProperty ("id", "abc-1"); o->setProperty ("amount", 0.7); o->setProperty ("fit", "crop");
            if (withData) o->setProperty ("data", data);
            v.getDynamicObject()->setProperty ("image", juce::var (o));
            return v;
        };
        auto shows = [&] (P& x) { return x.ui.image != nullptr && x.ui.image->name == "old.png" && x.ui.image->image.getWidth() == 64 && x.ui.imageCrop && std::abs (x.ui.imageAmount - 0.7f) < 1e-4f; };
        check (q.applySession (old (true)) && shows (q), "a session with a copy inside still opens");
        const auto again = q.snapshotSession()["image"];
        check (again["data"].toString() == data && ! again.hasProperty ("path"), "... and keeps it when it is saved again");
        juce::MemoryBlock mb;
        q.getStateInformation (mb);
        P x;
        x.setStateInformation (mb.getData(), (int) mb.getSize());
        check (shows (x), "... and in the state");
        auto broken = old (true);
        broken["image"].getDynamicObject()->setProperty ("data", "data:image/png;base64,AAAA");
        check (q.applySession (broken) && q.ui.image == nullptr && q.lastMissingSamples.contains ("old.png"), "a broken copy is reported");

        // their state: the copies after the XML, each one once
        juce::Array<juce::var> list;
        auto* item = new juce::DynamicObject();
        item->setProperty ("key", "old.json"); item->setProperty ("file", ""); item->setProperty ("data", old (false));
        list.add (juce::var (item));
        juce::XmlElement xml ("SlicerState");
        xml.setAttribute ("session", juce::JSON::toString (old (false), true));
        xml.setAttribute ("sessions", juce::JSON::toString (juce::var (list), true));
        xml.setAttribute ("selectedSession", "old.json");
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (xml, block);
        {
            juce::MemoryOutputStream os (block, true);
            os.writeInt (0x31676d49); os.writeInt (1); os.writeString ("abc-1"); os.writeString (data);
        }
        P y;
        y.setStateInformation (block.getData(), (int) block.getSize());
        check (shows (y) && y.store.sessions["old.json"].data["image"]["data"].toString() == data && y.store.selected == "old.json", "a state of those builds opens with its images");
        P z;
        z.setStateInformation (block.getData(), (int) block.getSize() - 100);
        check (z.store.sessions.size() == 5, "... also when it is cut short");
    }

    // remove, reset
    p->resetToDefaults();
    panel->refresh();
    check (p->ui.image == nullptr && find (*panel, "Load Image") != nullptr && ! p->snapshotSession().hasProperty ("image"), "reset to default removes it");
    p->loadFieldImage (wide);
    p->resetToDefaults();          // while it is being read
    waitFor ([] { return false; }, 400);
    p->takeNewImage();
    check (p->ui.image == nullptr, "an image read too late, after a reset, does not come back");
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[2]) == "--bench")
        return runBenchmark (juce::File (argv[1]), argc > 3 ? juce::String (argv[3]).getFloatValue() : 0.0f,
                             argc > 4 ? juce::String (argv[4]).getIntValue() : 30);
    const juce::File outDir = argc > 1 ? juce::File (argv[1]) : juce::File::getCurrentWorkingDirectory();
    outDir.createDirectory();

    SlicerAudioProcessor::startWithSound = false;   // on only in testSoundInside
    std::cout << "State of v0.4.1" << std::endl;
    testOldState (outDir);
    testLimiterAndEditor (outDir);
    testDetune();
    testRecordingsAndNaN (outDir);
    testSoundInside (outDir);
    testResetCards();
    testLayerColours();

    auto proc = std::make_unique<SlicerAudioProcessor>();
    proc->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> out;

    std::cout << "Engine" << std::endl;
    check (render (*proc, out, 20) <= 0.0f, "silent with no sample");

    const auto wavFile = writeTestWav (outDir);
    proc->loadSampleFiles ({ wavFile });
    waitFor ([&] { return proc->getActiveSample() != nullptr && ! proc->isLoadingSamples(); });
    check (proc->getActiveSample() != nullptr, "sample loaded and activated");
    check (proc->getActiveSample() != nullptr && proc->getActiveSample()->peaks.size() == 900, "900 overview peaks");

    proc->setParam ("play", 1.0f);
    const float peak = render (*proc, out, 400);    // ~4.3 s
    check (peak > 0.01f && peak < 1.5f, "audible output when playing (peak " + juce::String (peak, 3) + ")");
    check (out.getMagnitude (1, 0, out.getNumSamples()) > 0.01f, "right channel has signal");
    check (! out.hasBeenCleared(), "buffer not cleared");
    bool finite = true;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < out.getNumSamples(); ++i)
            finite = finite && std::isfinite (out.getSample (ch, i));
    check (finite, "no NaN/Inf in output");

    {   // save what the engine plays so it can be auditioned
        auto f = outDir.getChildFile ("slicer_render.wav");
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (16));
        w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
    }

    for (int i = 0; i < 8; ++i) proc->setParam (SlicerAudioProcessor::muteId (i), 1.0f);
    render (*proc, out, 40);
    check (render (*proc, out, 20) < 1e-4f, "all layers muted -> silence");
    for (int i = 0; i < 8; ++i) proc->setParam (SlicerAudioProcessor::muteId (i), 0.0f);

    proc->setParam ("reverse", 1.0f);
    check (render (*proc, out, 100) > 0.01f, "reverse playback produces audio");
    proc->setParam ("reverse", 0.0f);

    proc->setParam ("layers", 3.0f);
    check (proc->getLayerCount() == 3, "layer count param");
    check (std::abs (proc->boxes[0].x.load() - 0.16f) < 1e-6f, "boxes reset to initial layout on layer change");
    check (render (*proc, out, 50) > 0.01f, "3 layers still play");

    {   // Region moved away from the playheads: they jump into the new loop on mouse-up
        proc->setParam ("clipStart", 0.0f);  proc->setParam ("clipEnd", 0.2f);
        render (*proc, out, 50);
        proc->setParam ("clipEnd", 1.0f);    proc->setParam ("clipStart", 0.8f);
        render (*proc, out, 1);
        bool before = false;
        for (int i = 0; i < 3; ++i) before = before || proc->playheadFile[(size_t) i].load() < 0.75f;
        proc->relocateVoicesIntoLoop();
        render (*proc, out, 4);
        bool inside = true;
        for (int i = 0; i < 3; ++i) inside = inside && proc->playheadFile[(size_t) i].load() >= 0.79f;
        check (before && inside, "relocate moves playheads into the new region");
        proc->setParam ("clipStart", 0.0f);  proc->setParam ("clipEnd", 1.0f);
    }

    {   // White node moved away from the playheads: they follow on their own, without a mouse-up
        render (*proc, out, 50);
        const float oldX = proc->getParam ("node0x");
        proc->setParam ("node0x", 0.0f);
        render (*proc, out, 20);
        proc->setParam ("node0x", 0.9f);
        render (*proc, out, 1);
        bool before = false;
        for (int i = 0; i < 3; ++i) before = before || proc->playheadFile[(size_t) i].load() < 0.6f;
        render (*proc, out, 12);   // > 40 ms
        bool inside = true;
        for (int i = 0; i < 3; ++i)
        {
            const auto s = slicer::computeSlice (proc->getModelParams(), i);
            const float ph = proc->playheadFile[(size_t) i].load();
            inside = inside && ph >= (float) s.st - 1e-3f && ph <= (float) (s.st + s.L) + 1e-3f;
        }
        check (before && inside, "playheads follow the slice when a control node moves");
        proc->setParam ("node0x", oldX);
    }

    proc->setParam ("boxSpeed", 1.0f);
    const float x0 = proc->boxes[1].x.load();
    render (*proc, out, 200);
    check (std::abs (proc->boxes[1].x.load() - x0) > 1e-4f, "box motion moves boxes");
    proc->setParam ("boxSpeed", 0.0f);

    proc->setParam ("play", 0.0f);
    render (*proc, out, 10);
    check (render (*proc, out, 10) < 1e-5f, "stop fades to silence");

    std::cout << "Model" << std::endl;
    {
        auto mp = proc->getModelParams();
        mp.nodes[2] = { 0.5f, 0.5f };
        check (std::abs (slicer::getRate (mp, 0) - 1.0) < 1e-9, "grey node at centre = 1.00x");
        mp.nodes[2].y = 0.0f;
        check (std::abs (slicer::getRate (mp, 0) - std::pow (2.0, mp.pitchT / 12.0)) < 1e-9, "grey node at top = pitchMax");
        check (std::abs (slicer::semitonesToNormY (mp, slicer::normYToSemitones (mp, 0.8)) - 0.8) < 1e-9, "pitch mapping round-trips");

        // Pitch grids
        mp.pitchB = -12; mp.pitchT = 12;
        mp.nodes[2] = { 0.875f, (float) slicer::semitonesToNormY (mp, 2.0) };   // base +2 st, spread +1.5 st
        mp.layers = 2;
        mp.grid = slicer::PitchGrid::Off;
        check (std::abs (slicer::layerSemitones (mp, 1) - 3.5) < 1e-6, "grid off: layer 1 = base + spread (3.5 st)");
        mp.grid = slicer::PitchGrid::Scale; mp.scale = 1;   // Major
        auto inScale = [] (double st, int scale)
        {
            bool found = false;
            ixi::forEachScaleNote (scale, st - 1.0, st + 1.0, [&] (double note, bool) { found = found || std::abs (note - st) < 1e-9; });
            return found;
        };
        bool allInScale = true;
        for (int i = 0; i < slicer::kMaxLayers; ++i)
        {
            const double st = slicer::layerSemitones (mp, i);
            allInScale = allInScale && inScale (st, 1);
        }
        check (allInScale, "scale grid: every layer plays a note of the scale");
        check (std::abs (slicer::layerSemitones (mp, 0) - 2.0) < 1e-9 && std::abs (slicer::layerSemitones (mp, 2) - 5.0) < 1e-9,
               "scale grid: Major from +2 st by +1.5 st gives 2, ..., 5");
        check (std::abs (slicer::snapToScale (1.4, 6)) < 1e-9 && std::abs (slicer::snapToScale (1.6, 6) - 3.0) < 1e-9, "minor pentatonic snaps to the nearest note");
        check (std::abs (slicer::snapToScale (-1.0, 1) + 1.0) < 1e-9, "scale grid works below the sample's pitch");
        check (slicer::kNumScales == 16 && juce::String (slicer::kScales[6].id) == "minpenta" && juce::String (slicer::kScales[8].id) == "whole"
                   && juce::String (slicer::kScales[9].id) == "phrygian" && juce::String (slicer::kScales[15].id) == "diminished", "sixteen scales, the new ones after the old ones");
        {
            auto pelog = mp;
            pelog.scale = 12;
            pelog.nodes[2] = { 0.5f, 0.5f };
            pelog.nodes[2].y = (float) slicer::snapGreyNodeY (pelog, slicer::semitonesToNormY (pelog, 1.0), 700.0);
            check (std::abs (slicer::normYToSemitones (pelog, pelog.nodes[2].y) - 1.2) < 1e-4 && std::abs (slicer::layerSemitones (pelog, 0) - 1.2) < 1e-9,
                   "Pelog: its notes lie between semitones, for the Grey node and for what sounds");
            bool all = true;
            for (int sc = 0; sc < slicer::kNumScales; ++sc)
                for (double st = -36; st <= 36; st += 0.37) all = all && inScale (slicer::snapToScale (st, sc), sc) && std::abs (slicer::snapToScale (st, sc) - st) <= 2.5;
            check (all, "every scale: any pitch lands on its nearest note");
        }
        mp.grid = slicer::PitchGrid::Harmonic;
        // -12..+12: harmonics of -12 st are -12, 0, +7.02, +12 (h1..h4)
        check (slicer::harmonicCount (mp) == 4, "harmonic grid: 4 harmonics fit in -12..+12");
        check (std::abs (slicer::layerSemitones (mp, 2) - 12.0 * std::log2 (1.5)) < 1e-9, "harmonic grid: 5 st snaps to h3 (+7.02 st)");
        mp.pitchB = -36; mp.pitchT = 36;
        check (slicer::harmonicCount (mp) == 64, "harmonic grid: 64 harmonics fit in -36..+36");

        // Pitch numbers: at least 3 in view in any Pitch Range (ixi-juce-guide §3, shared with SpinDrum)
        {
            auto pp = mp;
            auto stepFor = [&] (int b, int t, double h) { pp.pitchB = b; pp.pitchT = t; return slicer::pitchLabelStepCents (pp, h); };
            check (stepFor (-12, 12, 700) == 600, "pitch numbers: -12..+12 every 6 st (-6, 0, +6)");
            check (stepFor (-36, 36, 700) == 1200, "pitch numbers: -36..+36 every octave");
            check (stepFor (-2, 2, 700) == 100, "pitch numbers: -2..+2 every semitone");
            check (stepFor (-1, 1, 700) == 50, "pitch numbers: -1..+1 every 0.5 st");
            check (stepFor (0, 1, 700) == 10, "pitch numbers: 0..+1 every 0.1 st");

            // Every range through 0 st (the field shows it whole): at least 3 numbers; same-sign ranges
            // (one half squeezed): never two numbers closer than the minimum gap.
            int fewest = 99; juce::String worst;
            double closest = 1e9;
            for (const double h : { 300.0, 500.0, 740.0 })
                for (int b = -36; b <= 36; ++b)
                    for (int t = b + 1; t <= 36; ++t)
                    {
                        pp.pitchB = b; pp.pitchT = t;
                        int n = 0; double lastY = 1e9;
                        slicer::forEachPitchLabel (pp, h, [&] (int, double y) { ++n; closest = std::min (closest, lastY - y); lastY = y; });
                        if (b <= 0 && t >= 0 && n < fewest)
                        {
                            fewest = n;
                            worst = juce::String (b) + ".." + juce::String (t) + " at " + juce::String (h) + " px";
                        }
                    }
            check (fewest >= 3, "pitch numbers: at least 3 in every range through 0 st (fewest " + juce::String (fewest) + ", " + worst + ")");
            check (closest >= 12.0, "pitch numbers: never closer than 12 px (closest " + juce::String (closest, 1) + " px)");
        }
    }

    std::cout << "Sessions & state" << std::endl;
    proc->setParam ("node0x", 0.123f);
    proc->setParam ("pitchMax", 7.0f);
    proc->setParam (SlicerAudioProcessor::muteId (1), 1.0f);
    proc->ui.locks[1][0] = true;
    proc->ui.background = juce::Colour (0xff112233);
    proc->setParam ("pitchGrid", 2.0f);
    proc->setParam ("scale", 3.0f);
    const auto json = juce::JSON::toString (proc->snapshotSession());
    outDir.getChildFile ("session.json").replaceWithText (json);

    auto proc2 = std::make_unique<SlicerAudioProcessor>();
    check (proc2->applySession (juce::JSON::parse (json)), "session JSON applies");
    check (proc2->getLayerCount() == 3, "layerCount restored");
    check (std::abs (proc2->getParam ("node0x") - 0.123f) < 1e-4f, "node restored");
    check (juce::roundToInt (proc2->getParam ("pitchMax")) == 7, "pitch range restored");
    check (proc2->isMuted (1) && ! proc2->isMuted (0), "mutes restored from boxes[].m");
    check (proc2->ui.locks[1][0], "axis locks restored");
    check (proc2->ui.background == juce::Colour (0xff112233), "background restored");
    check (proc2->getModelParams().grid == slicer::PitchGrid::Scale && proc2->getModelParams().scale == 3, "pitch grid and scale restored");
    {
        auto old = juce::JSON::parse (json);
        old.getDynamicObject()->removeProperty ("pitchGrid");
        old.getDynamicObject()->setProperty ("snapGrid", true);
        auto proc3 = std::make_unique<SlicerAudioProcessor>();
        proc3->applySession (old);
        check (proc3->getModelParams().grid == slicer::PitchGrid::Cents, "older sessions: snapGrid true -> Cents grid");
    }
    proc->setParam ("pitchGrid", 0.0f);
    check (std::abs (proc2->boxes[2].y.load() - proc->boxes[2].y.load()) < 1e-6f, "box positions restored");

    // A session written by the web version (subset of fields, 3-digit colour)
    const char* webSession = R"({"app":"Slicer","version":2,"layerCount":2,
        "boxes":[{"x":0.1,"y":0.2,"m":false,"vx":0.3,"vy":-0.2},{"x":0.9,"y":0.7,"m":true,"vx":0.1,"vy":0.4}],
        "nodes":[{"x":0.5,"y":0.5},{"x":0.3,"y":0.6},{"x":0.5,"y":0.25}],
        "clip":{"start":0.2,"end":0.6},"pitch":{"b":-24,"c":0,"t":24,"micro":true},
        "reverse":true,"bounce":false,"auto":{"box":0.4},"master":0.5,"bgColor":"#abc","guides":false})";
    check (proc2->applySession (juce::JSON::parse (webSession)), "web-version session applies");
    check (proc2->getLayerCount() == 2 && proc2->isMuted (1), "web session layers + mute");
    check (proc2->getParam ("reverse") > 0.5f && proc2->getParam ("bounce") < 0.5f, "web session switches");
    check (std::abs (proc2->getParam ("masterDb") - slicer::gainToDb (0.5f)) < 0.06f, "master gain -> dB");
    check (proc2->ui.background == juce::Colour (0xffaabbcc) && ! proc2->ui.guides, "short hex colour + guides");
    check (! proc2->applySession (juce::JSON::parse ("{\"foo\":1}")), "invalid session rejected");

    juce::MemoryBlock state;
    proc->getStateInformation (state);
    auto proc3 = std::make_unique<SlicerAudioProcessor>();
    proc3->setStateInformation (state.getData(), (int) state.getSize());
    waitFor ([&] { return proc3->getActiveSample() != nullptr && ! proc3->isLoadingSamples(); });
    check (proc3->getActiveSample() != nullptr && proc3->getActiveSample()->file == wavFile, "plugin state reloads the sample library");
    check (std::abs (proc3->getParam ("node0x") - 0.123f) < 1e-4f, "plugin state restores parameters");

    {   // Sessions carry the loaded samples
        const auto snap = proc->snapshotSession();
        const auto* smp = snap["samples"].getArray();
        check (smp != nullptr && smp->size() == 1 && (*smp)[0]["path"].toString() == wavFile.getFullPathName()
                   && (int) snap["activeSample"] == 0, "session lists the loaded samples");

        auto fresh = std::make_unique<SlicerAudioProcessor>();
        check (fresh->applySession (snap), "session with samples applies");
        waitFor ([&] { return fresh->getActiveSample() != nullptr && ! fresh->isLoadingSamples(); });
        check (fresh->getActiveSample() != nullptr && fresh->getActiveSample()->file == wavFile, "session reloads its samples");

        const int libVersion = fresh->libraryVersion.load();
        fresh->applySession (snap);
        check (fresh->libraryVersion.load() == libVersion && ! fresh->isLoadingSamples(),
               "same samples already loaded -> no reload (instant switching)");

        // Session moved to another folder together with its sample: found by name
        auto moved = outDir.getChildFile ("moved");
        moved.createDirectory();
        wavFile.copyFileTo (moved.getChildFile (wavFile.getFileName()));
        auto relocated = juce::JSON::parse (juce::JSON::toString (snap));
        (*relocated["samples"].getArray())[0].getDynamicObject()->setProperty ("path", "/no/such/dir/" + wavFile.getFileName());
        auto other = std::make_unique<SlicerAudioProcessor>();
        other->applySession (relocated, moved.getChildFile ("s.json"));
        waitFor ([&] { return other->getActiveSample() != nullptr && ! other->isLoadingSamples(); });
        check (other->getActiveSample() != nullptr && other->getActiveSample()->file == moved.getChildFile (wavFile.getFileName())
                   && other->lastMissingSamples.isEmpty(), "missing sample found next to the session file");

        // Switching to a session with other samples keeps playing (or stopped): the old sample
        // plays on while the new ones load, then the library is swapped in one go.
        {
            auto movedSnap = juce::JSON::parse (juce::JSON::toString (snap));
            (*movedSnap["samples"].getArray())[0].getDynamicObject()->setProperty (
                "path", moved.getChildFile (wavFile.getFileName()).getFullPathName());
            fresh->setParam ("play", 1.0f);
            fresh->applySession (movedSnap);
            const bool oldStillActive = fresh->getActiveSample() != nullptr && fresh->getActiveSample()->file == wavFile;
            waitFor ([&] { return ! fresh->isLoadingSamples(); });
            check (fresh->isPlaying() && oldStillActive && fresh->getLibrary().size() == 1
                       && fresh->getActiveSample() != nullptr
                       && fresh->getActiveSample()->file == moved.getChildFile (wavFile.getFileName()),
                   "switching session while playing keeps playing");
            fresh->setParam ("play", 0.0f);
            fresh->applySession (snap);
            waitFor ([&] { return ! fresh->isLoadingSamples(); });
            check (! fresh->isPlaying() && fresh->getActiveSample() != nullptr && fresh->getActiveSample()->file == wavFile,
                   "switching session while stopped stays stopped");
        }

        (*relocated["samples"].getArray())[0].getDynamicObject()->setProperty ("name", "gone.wav");
        auto none = std::make_unique<SlicerAudioProcessor>();
        none->applySession (relocated, outDir.getChildFile ("elsewhere/s.json"));
        check (none->lastMissingSamples.size() == 1 && none->lastMissingSamples[0] == "gone.wav" && none->getLibrary().isEmpty(),
               "missing samples are reported, nothing loaded");

        // The session list is saved with the plugin / app state
        {
            const juce::ScopedLock sl (proc->store.lock);
            proc->store.sessions["a.json"] = { outDir.getChildFile ("a.json"), snap };
            proc->store.sessions["b.json"] = { outDir.getChildFile ("b.json"), juce::JSON::parse (webSession) };
            proc->store.selected = "b.json";
        }
        juce::MemoryBlock st;
        proc->getStateInformation (st);
        auto restored = std::make_unique<SlicerAudioProcessor>();
        const int sv = restored->sessionsVersion.load();
        restored->setStateInformation (st.getData(), (int) st.getSize());
        check (restored->store.sessions.size() == 6 && restored->store.selected == "b.json"
                   && restored->store.sessions["a.json"].file == outDir.getChildFile ("a.json")
                   && SlicerAudioProcessor::isSessionObject (restored->store.sessions["b.json"].data)
                   && restored->sessionsVersion.load() != sv, "session list survives save / restore of the state");
        waitFor ([&] { return ! restored->isLoadingSamples(); });
        {
            auto otherApp = juce::JSON::parse (webSession);
            otherApp.getDynamicObject()->setProperty ("app", "Lauki");
            check (! SlicerAudioProcessor::isSessionObject (otherApp) && ! restored->applySession (otherApp),
                   "sessions of another app are refused");
        }
        {
            // The session list: picking the current session again must reload it too.
            ixi::ReselectComboBox combo;
            combo.addItem ("a", 1); combo.addItem ("b", 2);
            combo.setSelectedId (1, juce::dontSendNotification);
            int changes = 0, reselects = 0;
            combo.onChange   = [&] { ++changes; };
            combo.onReselect = [&] { ++reselects; };
            combo.itemChosen (1);   // same item
            combo.itemChosen (0);   // dismissed
            combo.itemChosen (2);   // another item
            check (reselects == 1 && changes == 1 && combo.getSelectedId() == 2,
                   "session list: choosing the current item again fires");
        }

        {
            // the common session code (ixi-juce-guide §5), as the panel uses it
            auto& st2 = proc->store;
            check (st2.displayNames() == juce::StringArray { "1 Calm", "2 Rhythm", "3 Melody", "4 Extreme", "a", "b" } && st2.selectedIndex() == 5, "the session menu shows the names without .json");
            proc->setParam ("layers", 6.0f);
            check (st2.select (5) == "Session \"b\" loaded." && st2.selected == "b.json", "picking a session applies it");
            check (st2.isSessionObject (proc->snapshotSession()) && ! st2.isSessionObject (juce::JSON::parse ("{\"app\":\"Slicer\"}")), "only whole Slicer sessions are taken");
            auto copy = std::make_unique<SlicerAudioProcessor>();
            copy->setStateInformation (st.getData(), (int) st.getSize());
            check (copy->store.remove (5) == "Removed \"b\" from the list (the file is kept)." && copy->store.selected.isEmpty() && copy->store.sessions.size() == 5,
                   "x takes the selected session off the list");
            auto good = outDir.getChildFile ("import-ok.json"), other = outDir.getChildFile ("import-other.json");
            good.replaceWithText (juce::JSON::toString (proc->snapshotSession()));
            other.replaceWithText ("{\"app\":\"Lauki\",\"boxes\":[],\"nodes\":[]}");
            int index = -1;
            const auto fine = copy->store.importFiles ({ good }, index);
            check (fine == "Imported 1 session." && ! copy->store.messageIsError && copy->store.keyAt (index) == "import-ok.json", "importing a session");
            const auto mixed = copy->store.importFiles ({ other, good }, index);
            check (mixed == "Imported 1 session. Not Slicer sessions: import-other.json." && copy->store.messageIsError, "... and another app's file is told as an error");
        }

        // Reset to default: parameters and view back to defaults, samples and session list kept
        proc->resetToDefaults();
        check (std::abs (proc->getParam ("node0x") - 0.5f) < 0.2f && proc->getParam ("node0x") != 0.123f
                   && juce::roundToInt (proc->getParam ("pitchMax")) == 12 && ! proc->isMuted (1)
                   && ! proc->ui.locks[1][0] && proc->ui.background == juce::Colour (0xffe5e7eb)
                   && proc->getLayerCount() == 8, "reset to default restores parameters and view");
        check (proc->getActiveSample() != nullptr && proc->store.sessions.size() == 6 && proc->isPlaying() == (proc->getParam ("play") > 0.5f),
               "reset keeps samples and the session list");
    }

    std::cout << "Sampling" << std::endl;
    {
        // SAMPLING card (same as Lauki's). Outside the Standalone the input bus starts disabled.
        auto sp = std::make_unique<SlicerAudioProcessor>();
        const auto recDir = outDir.getChildFile ("recordings");
        recDir.deleteRecursively();
        sp->recordingsDir = recDir;
        sp->prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> blk (2, 512);
        juce::MidiBuffer midi;
        juce::int64 phase = 0;
        auto renderInput = [&] (int blocks, float amp)
        {
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < blk.getNumSamples(); ++i, ++phase)
                {
                    const float v = amp * std::sin (2.0f * juce::MathConstants<float>::pi * 220.0f * (float) phase / 48000.0f);
                    blk.setSample (0, i, v); blk.setSample (1, i, v);
                }
                sp->processBlock (blk, midi);
            }
        };
        auto libSize = [&] { return sp->getLibrary().size(); };
        auto waitLoaded = [&] (int n) { waitFor ([&] { return libSize() == n && ! sp->isLoadingSamples() && sp->getActiveSample() != nullptr; }); };

        auto* inBus = sp->getBus (true, 0);
        check (inBus != nullptr && ! inBus->isEnabled() && sp->getTotalNumInputChannels() == 0,
               "plugin: the input bus exists and starts disabled");
        renderInput (1, 0.5f);
        sp->setRecSource (slicer::RecSource::Input1);
        sp->startSampler();
        check (! sp->isSamplerActive() && sp->getStatus().startsWith ("No audio input"),
               "no input: an input source refuses to start (" + sp->getStatus() + ")");

        sp->releaseResources();
        check (inBus != nullptr && inBus->enable (true) && sp->getTotalNumInputChannels() == 2, "the host can enable a stereo input");
        sp->prepareToPlay (48000.0, 512);
        renderInput (1, 0.0f);   // the recorder learns how many inputs there are
        sp->setRecSource (slicer::RecSource::Input12);
        sp->setRecThresholdDb (-30.0f);
        sp->startSampler();
        check (sp->recorder.getState() == slicer::SampleRecorder::State::Waiting, "with Start at: Sample waits for the signal");
        renderInput (10, 0.001f);   // -60 dB: below Start at
        check (sp->recorder.getState() == slicer::SampleRecorder::State::Waiting && sp->recorder.recordedSeconds() < 1.0e-9,
               "quiet input: still waiting, nothing written");
        renderInput (47, 0.5f);     // ~0.5 s of sound
        check (sp->recorder.getState() == slicer::SampleRecorder::State::Recording, "the signal crosses Start at: recording");
        {
            float l = 0, r = 0; sp->recorder.takePeaks (l, r);
            check (l > 0.4f && l < 0.6f, "the meter reads the input (" + juce::String (l, 2) + ")");
        }
        check (blk.getMagnitude (0, 512) < 1.0e-6f, "the input does not reach the output");
        sp->stopSampler();
        check (! sp->isSamplerActive(), "stopped");
        waitLoaded (1);
        if (auto s = sp->getActiveSample())
        {
            check (s->file == recDir.getChildFile ("rec-001.wav") && s->name == "rec-001.wav",
                   "saved as recordings/rec-001.wav and made the active sample: " + s->file.getFullPathName());
            check (s->buffer.getNumChannels() == 2 && std::abs (s->getDurationSeconds() - 47 * 512 / 48000.0) < 0.02,
                   "stereo, starts at the crossing (+pre-roll): " + juce::String (s->getDurationSeconds(), 3) + " s");
            std::unique_ptr<juce::AudioFormatReader> rd (juce::WavAudioFormat().createReaderFor (new juce::FileInputStream (s->file), true));
            check (rd != nullptr && rd->usesFloatingPointData && rd->bitsPerSample == 32, "32-bit float WAV");
        }
        else check (false, "the recording is loaded");

        sp->setRecThresholdDb (slicer::kRecThresholdOff);
        sp->setRecSource (slicer::RecSource::Input2);
        sp->startSampler();
        check (sp->recorder.getState() == slicer::SampleRecorder::State::Recording, "Start at off: samples at once");
        sp->setRecSource (slicer::RecSource::Output);
        check (sp->recSource() == slicer::RecSource::Input2, "the source is fixed while sampling");
        renderInput (20, 0.25f);
        sp->stopSampler();
        waitLoaded (2);
        check (sp->getActiveSample() != nullptr && sp->getActiveSample()->name == "rec-002.wav"
                   && sp->getActiveSample()->buffer.getNumChannels() == 1, "Input 2 gives a mono rec-002");

        // Slicer's own output (rec-002 playing)
        sp->setParam ("play", 1.0f);
        renderInput (20, 0.0f);
        sp->setRecSource (slicer::RecSource::Output);
        sp->startSampler();
        renderInput (60, 0.0f);
        sp->stopSampler();
        sp->setParam ("play", 0.0f);
        renderInput (10, 0.0f);
        waitLoaded (3);
        if (auto s = sp->getActiveSample())
            check (s->name == "rec-003.wav" && s->buffer.getNumChannels() == 2 && s->buffer.getMagnitude (0, 0, s->buffer.getNumSamples()) > 0.05f,
                   "Slicer output sampled in stereo, with the sound that was playing");

        // "Make it the active sample" off: only added to the list
        sp->recMakeActive = false;
        sp->setRecThresholdDb (slicer::kRecThresholdOff);
        sp->setRecSource (slicer::RecSource::Input1);
        sp->startSampler();
        renderInput (10, 0.3f);
        sp->stopSampler();
        waitFor ([&] { return libSize() == 4 && ! sp->isLoadingSamples(); });
        check (libSize() == 4 && sp->getActiveSample() != nullptr && sp->getActiveSample()->name == "rec-003.wav"
                   && sp->getLibrary()[3]->name == "rec-004.wav" && sp->getStatus() == "\"rec-004.wav\" added to the samples.",
               "Make it the active sample off: only added to the list (" + sp->getStatus() + ")");
        sp->removeSample (3);
        recDir.getChildFile ("rec-004.wav").deleteFile();
        sp->recMakeActive = true;

        // Start at never reached
        sp->setRecSource (slicer::RecSource::Input12);
        sp->setRecThresholdDb (-30.0f);
        sp->startSampler();
        renderInput (10, 0.0f);
        sp->stopSampler();
        check (! sp->isLoadingSamples() && libSize() == 3 && sp->getStatus().startsWith ("Nothing recorded")
                   && ! recDir.getChildFile ("rec-004.wav").exists(), "nothing recorded: told, no file, nothing loaded");

        // the 1 minute limit: writing stops at 60 s, then the timer stops it and loads it
        sp->setRecThresholdDb (slicer::kRecThresholdOff);
        sp->startSampler();
        for (int i = 0; i < 120 && ! sp->recorder.reachedLimit(); ++i)
        {
            renderInput (60, 0.1f);          // ~0.64 s per round, so the writer thread keeps up
            juce::Thread::sleep (15);
        }
        check (std::abs (sp->recorder.recordedSeconds() - slicer::kRecMaxSeconds) < 0.001,
               "sampling stops writing at the limit (" + juce::String (sp->recorder.recordedSeconds(), 3) + " s)");
        sp->checkSamplerLimit();
        waitLoaded (4);
        check (! sp->isSamplerActive() && sp->getActiveSample() != nullptr
                   && std::abs (sp->getActiveSample()->getDurationSeconds() - slicer::kRecMaxSeconds) < 0.001,
               "at the limit it stops by itself and loads the sample");

        // Gain: one value per source, applied before the meter and to what is written
        {
            check (std::abs (sp->recorder.gainDb[(int) slicer::RecSource::Output].load() - 10.0f) < 1e-4f
                       && std::abs (sp->recorder.gainDb[(int) slicer::RecSource::InputPlusOutput].load() - 10.0f) < 1e-4f
                       && std::abs (sp->recorder.gainDb[(int) slicer::RecSource::Input1].load()) < 1e-4f,
                   "Gain defaults: 0 dB for the inputs, +10 dB for the sources with Slicer's output");
            sp->setRecSource (slicer::RecSource::Input1);
            sp->setRecGainDb (6.0f);
            float l = 0, r = 0;
            sp->recorder.takePeaks (l, r);
            renderInput (4, 0.1f);
            sp->recorder.takePeaks (l, r);
            check (std::abs (l - 0.1f * juce::Decibels::decibelsToGain (6.0f)) < 0.002f, "the meter shows the level with the Gain (" + juce::String (l, 3) + ")");
            sp->setRecThresholdDb (-16.0f);      // 0.1 = -20 dB: only the Gain takes it over Start at
            sp->startSampler();
            renderInput (10, 0.1f);
            check (sp->recorder.getState() == slicer::SampleRecorder::State::Recording, "Start at works on the level with the Gain");
            const auto file = recDir.getChildFile ("rec-005.wav");
            sp->recMakeActive = false;
            sp->stopSampler();
            waitFor ([&] { return ! sp->isLoadingSamples() && libSize() == 5; });
            const float recorded = libSize() == 5 ? sp->getLibrary()[4]->buffer.getMagnitude (0, 0, sp->getLibrary()[4]->buffer.getNumSamples()) : 0.0f;
            check (std::abs (recorded - 0.1f * juce::Decibels::decibelsToGain (6.0f)) < 0.002f, "the recording has the Gain (" + juce::String (recorded, 3) + ")");
            sp->removeSample (4);
            file.deleteFile();
            sp->recMakeActive = true;
            sp->setRecThresholdDb (slicer::kRecThresholdOff);
        }

        // shared rule (ixi-juce-guide §6): sampling the output into the layer that plays it, four times in a row,
        // keeps the level within 1 dB
        {
            const int n = 2 * 48000;
            juce::AudioBuffer<float> chord (2, n);
            for (int i = 0; i < n; ++i)
            {
                const double w = juce::MathConstants<double>::twoPi * i / 48000.0;
                const float v = (float) (0.2 * (std::sin (w * 220) + std::sin (w * 277) + std::sin (w * 330)));
                chord.setSample (0, i, v);
                chord.setSample (1, i, v);
            }
            const auto file = outDir.getChildFile ("chord.wav");
            file.deleteFile();
            {
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (file);
                auto w = juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (2).withBitsPerSample (24));
                w->writeFromAudioSampleBuffer (chord, 0, n);
            }
            auto lp = std::make_unique<SlicerAudioProcessor>();
            lp->recordingsDir = outDir.getChildFile ("gain-recordings");
            lp->recordingsDir.deleteRecursively();
            lp->prepareToPlay (48000.0, 512);
            lp->loadSampleFiles ({ file });
            waitFor ([&] { return lp->getActiveSample() != nullptr && ! lp->isLoadingSamples(); });
            lp->setParam ("layers", 1.0f);
            lp->boxes[0].x = 0.5f;
            lp->boxes[0].y = 0.0f;
            lp->setRecSource (slicer::RecSource::Output);
            lp->setParam ("play", 1.0f);
            auto rmsDb = [&]
            {
                const auto s = lp->getActiveSample();
                return s != nullptr ? juce::Decibels::gainToDecibels (s->buffer.getRMSLevel (0, 0, s->buffer.getNumSamples())) : -100.0f;
            };
            const float first = rmsDb();
            juce::AudioBuffer<float> o;
            bool allLoaded = true;
            for (int pass = 0; pass < 4; ++pass)
            {
                render (*lp, o, 40);
                lp->startSampler();
                for (int k = 0; k < 7; ++k) { render (*lp, o, 30); juce::Thread::sleep (8); }   // the writer thread keeps up
                const auto before = lp->getActiveSample();
                lp->stopSampler();
                waitFor ([&] { return ! lp->isLoadingSamples() && lp->getActiveSample() != before; });
                allLoaded = allLoaded && lp->getActiveSample() != before;
            }
            const float last = rmsDb();
            check (allLoaded && std::abs (last - first) < 1.0f, "Slicer output sampled four times in a row keeps its level ("
                       + juce::String (first, 1) + " -> " + juce::String (last, 1) + " dB)");
            lp->setParam ("play", 0.0f);
            lp->recordingsDir.deleteRecursively();
        }

        // the card's settings are in the plugin state, not in sessions
        sp->setRecSource (slicer::RecSource::Input2);
        sp->setRecThresholdDb (-20.0f);
        sp->setRecGainDb (-3.5f);
        sp->recMakeActive = false;
        juce::MemoryBlock st;
        sp->getStateInformation (st);
        auto back = std::make_unique<SlicerAudioProcessor>();
        back->setStateInformation (st.getData(), (int) st.getSize());
        check (back->recSource() == slicer::RecSource::Input2 && std::abs (back->recThresholdDb() + 20.0f) < 1e-4f
                   && ! back->recMakeActive, "source, Start at and Make it the active sample survive save / restore of the state");
        check (std::abs (back->recGainDb() + 3.5f) < 1e-4f
                   && std::abs (back->recorder.gainDb[(int) slicer::RecSource::Input1].load() - 6.0f) < 1e-4f
                   && std::abs (back->recorder.gainDb[(int) slicer::RecSource::Output].load() - 10.0f) < 1e-4f,
               "the Gain of every source survives save / restore of the state");
        {
            SlicerAudioProcessor a, b;
            check (a.cardOpen == std::array<bool, 5> { true, true, false, false, true } && a.cardOrder.isEmpty(), "first time: SAMPLING and SESSIONS closed, the rest open");
            a.cardOpen = { false, true, true, true, false };
            a.cardOrder = { "sampling", "samples", "layers", "sessions", "settings" };
            juce::MemoryBlock foldState;
            a.getStateInformation (foldState);
            b.setStateInformation (foldState.getData(), (int) foldState.getSize());
            check (b.cardOpen == a.cardOpen && b.cardOrder == a.cardOrder, "the open cards and their order survive save / restore of the state");
            const auto js = juce::JSON::toString (a.snapshotSession());
            check (! js.contains ("openS") && ! js.contains ("cardOrder"), "sessions do not carry them");
        }
        check (! sp->snapshotSession().hasProperty ("recSource"), "sessions do not carry the sampling settings");
        waitFor ([&] { return ! back->isLoadingSamples(); });

        // the card while sampling, at the default window size
        sp->recMakeActive = true;
        sp->setRecSource (slicer::RecSource::Output);
        sp->setRecThresholdDb (-24.0f);
        sp->setParam ("play", 1.0f);
        sp->startSampler();
        renderInput (40, 0.0f);
        std::unique_ptr<juce::AudioProcessorEditor> ed (sp->createEditor());
        ed->setSize (1280, 780);
        InspectorPanel* panel = nullptr;
        for (auto* c : ed->getChildren())
            if ((panel = dynamic_cast<InspectorPanel*> (c)) != nullptr) break;
        testFoldingCards (*sp, panel, outDir);
        testMovingCards (*sp, *ed, panel, outDir);
        sp->cardOpen = { true, true, true, false, false };
        if (panel != nullptr) panel->refresh();
        check (panel != nullptr && panel->fitsWithoutScrolling(), "the right panel fits at the default size (1280 x 780) with SAMPLING open");
        if (panel != nullptr) { renderInput (4, 0.0f); panel->tickSampler(); }
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        auto shot = outDir.getChildFile ("sampling.png");
        shot.deleteFile();
        juce::FileOutputStream fos (shot);
        juce::PNGImageFormat().writeImageToStream (img, fos);
        ed.reset();
        sp->stopSampler();
        waitFor ([&] { return ! sp->isLoadingSamples() && libSize() == 5; });

        // delete (one sample) next to delete all
        {
            sp->activateSample (4);
            sp->setParam ("play", 1.0f);
            const auto active = sp->getActiveSample();
            sp->removeSample (0);
            check (libSize() == 4 && sp->getActiveSample() == active && sp->getActiveIndex() == 3
                       && sp->getStatus() == "Deleted \"rec-001.wav\" from the library.",
                   "delete: another sample goes, the active one stays (" + sp->getStatus() + ")");
            sp->removeSample (3);
            check (libSize() == 3 && sp->getActiveIndex() == 2 && sp->getActiveSample() != active && sp->isPlaying(),
                   "delete the active sample: the previous one takes over and keeps playing");
            check (recDir.getChildFile ("rec-001.wav").existsAsFile(), "delete keeps the file on disk");
            for (int i = 0; i < 3; ++i) sp->removeSample (0);
            renderInput (4, 0.0f);
            check (libSize() == 0 && sp->getActiveSample() == nullptr && ! sp->isPlaying(), "delete the last one: empty, stopped");
        }
    }

    std::cout << "Robustness" << std::endl;
    {
        auto rp = std::make_unique<SlicerAudioProcessor>();
        rp->prepareToPlay (48000.0, 512);
        rp->loadSampleFiles ({ wavFile });
        waitFor ([&] { return rp->getActiveSample() != nullptr && ! rp->isLoadingSamples(); });
        juce::AudioBuffer<float> rout;

        // Rec WAV: 24-bit stereo (ixi-juce-guide §3), straight to the folder (Music/Slicer), no dialog, as the
        // other ixi apps; nothing written = the empty file is deleted
        const auto recDir = outDir.getChildFile ("rec-wav");
        recDir.deleteRecursively();
        rp->recordDir = recDir;
        check (rp->startRecording() && rp->isRecording(), "Rec WAV starts");
        const auto emptyFile = rp->getRecordingFile();
        check (emptyFile.getParentDirectory() == recDir && emptyFile.getFileName().matchesWildcard ("slicer_????_??_??_??_??_??.wav", false),
               "Rec WAV writes straight to the folder as slicer_YYYY_MM_DD_HH_MM_SS.wav (" + emptyFile.getFileName() + ")");
        check (rp->stopRecording() == 0 && ! rp->isRecording() && ! emptyFile.existsAsFile(),
               "Rec WAV stopped with no audio processed: 0 frames, the empty file is deleted (the editor says \"Nothing was recorded\")");
        rp->setParam ("play", 1.0f);
        rp->startRecording();
        render (*rp, rout, 20);
        const auto recFile = rp->getRecordingFile();
        check (rp->stopRecording() == 20 * 512, "Rec WAV counts the frames it wrote (" + juce::String (rp->getRecordedFrames()) + ")");
        {
            std::unique_ptr<juce::AudioFormatReader> rd (juce::WavAudioFormat().createReaderFor (new juce::FileInputStream (recFile), true));
            check (rd != nullptr && rd->bitsPerSample == 24 && ! rd->usesFloatingPointData && rd->numChannels == 2
                       && rd->lengthInSamples == 20 * 512, "Rec WAV file: 24-bit stereo with every frame, kept in the folder");
        }
        {
            juce::String err;
            const bool started = rp->startRecording (&err);
            const auto second = rp->getRecordingFile();
            check (started && second != recFile && recFile.existsAsFile(),
                   "Rec WAV: a second recording never overwrites the first (" + second.getFileName() + ")");
            rp->stopRecording();
        }
        recDir.deleteRecursively();

        // a host bypass gives silence: the input (open for the SAMPLING card) never reaches the output
        {
            auto bp = std::make_unique<SlicerAudioProcessor>();
            bp->getBus (true, 0)->enable (true);
            bp->prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> b (2, 512);
            for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (b.getWritePointer (ch), 0.5f, 512);
            juce::MidiBuffer m;
            bp->processBlockBypassed (b, m);
            check (b.getMagnitude (0, 512) < 1.0e-9f, "bypassed by the host: silence, the input does not pass through");
        }

        // mono output with a stereo input: the buffer has two channels but the host hears the first one only,
        // so Slicer must render the mono downmix there. One layer panned hard right: in stereo its left is silent.
        {
            auto mp = std::make_unique<SlicerAudioProcessor>();
            juce::AudioProcessor::BusesLayout layout;
            layout.inputBuses.add (juce::AudioChannelSet::stereo());
            layout.outputBuses.add (juce::AudioChannelSet::mono());
            const bool laidOut = mp->setBusesLayout (layout);
            mp->prepareToPlay (48000.0, 512);
            mp->loadSampleFiles ({ wavFile });
            waitFor ([&] { return mp->getActiveSample() != nullptr && ! mp->isLoadingSamples(); });
            mp->setParam ("layers", 1.0f);
            mp->boxes[0].x.store (1.0f);
            mp->boxes[0].y.store (0.5f);
            mp->setParam ("play", 1.0f);
            juce::AudioBuffer<float> mout;
            render (*mp, mout, 20);
            const float monoPeak = mout.getMagnitude (0, 0, mout.getNumSamples());   // render() measures both channels
            check (laidOut && mp->getTotalNumOutputChannels() == 1 && monoPeak > 0.01f,
                   "mono output + stereo input: the mono downmix is on the channel the host hears (peak "
                       + juce::String (monoPeak, 3) + ")");
        }

        // a file whose header claims hours (here a FLAC saying 9 h) is refused, not allocated
        {
            auto broken = outDir.getChildFile ("broken_header.flac");
            broken.deleteFile();
            {
                juce::AudioBuffer<float> b (1, 4410);
                b.clear();
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream> (broken);
                auto w = juce::FlacAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (44100)
                                                                                                    .withNumChannels (1)
                                                                                                    .withBitsPerSample (16));
                if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
            juce::MemoryBlock bytes;
            broken.loadFileAsData (bytes);
            auto* d = static_cast<juce::uint8*> (bytes.getData());
            const bool isFlac = bytes.getSize() > 26 && std::memcmp (d, "fLaC", 4) == 0 && (d[4] & 0x7f) == 0;   // STREAMINFO first
            if (isFlac)
            {
                // STREAMINFO total samples: the low 4 bits of byte 21 and bytes 22-25 (big-endian)
                const juce::uint32 total = 1500000000u;
                d[21] = (juce::uint8) (d[21] & 0xf0);
                for (int i = 0; i < 4; ++i) d[22 + i] = (juce::uint8) (total >> (24 - 8 * i));
                broken.replaceWithData (bytes.getData(), bytes.getSize());
            }
            const int before = rp->getLibrary().size();
            rp->loadSampleFiles ({ broken });
            waitFor ([&] { return ! rp->isLoadingSamples(); });
            check (isFlac && rp->getLibrary().size() == before && rp->getStatus().contains ("too long"),
                   "a header claiming hours is refused (" + rp->getStatus() + ")");
            broken.deleteFile();
        }

        // opening Help (H) in the middle of a node drag closes the host gesture the drag opened
        {
            struct Gestures : juce::AudioProcessorListener
            {
                int begins = 0, ends = 0;
                void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
                void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
                void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++begins; }
                void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override   { ++ends; }
            } gestures;
            rp->setParam ("node0x", 0.2f); rp->setParam ("node0y", 0.2f);
            rp->setParam ("node1x", 0.8f); rp->setParam ("node1y", 0.8f);
            rp->setParam ("node2x", 0.5f); rp->setParam ("node2y", 0.5f);
            std::unique_ptr<juce::AudioProcessorEditor> ed (rp->createEditor());
            ed->setSize (1280, 780);
            FieldComponent* field = nullptr;
            for (auto* c : ed->getChildren())
                if ((field = dynamic_cast<FieldComponent*> (c)) != nullptr) break;
            if (field != nullptr)
            {
                rp->addListener (&gestures);
                const juce::Point<float> at (0.2f * (float) field->getWidth(), 0.2f * (float) field->getHeight());
                const auto now = juce::Time::getCurrentTime();
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                          field, field, now, at, now, 1, false);
                field->mouseDown (e);
                const int begun = gestures.begins;
                ed->keyPressed (juce::KeyPress ('h', {}, 'h'));
                field->mouseUp (e);
                rp->removeListener (&gestures);
                check (begun == 2 && gestures.ends == 2, "Help opened mid-drag ends the node's host gestures ("
                           + juce::String (gestures.begins) + " begun, " + juce::String (gestures.ends) + " ended)");
            }
            else check (false, "the editor has a field");
        }
    }

    std::cout << "Background image" << std::endl;
    testPresets (outDir);
    testBackgroundImage (outDir);

    std::cout << "Editor" << std::endl;
    {
        proc->setParam ("layers", 8.0f);
        proc->setParam ("clipStart", 0.1f);
        proc->setParam ("clipEnd", 0.85f);
        proc->setParam ("play", 1.0f);
        render (*proc, out, 30);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
        ed->setSize (1360, 800);
        ixi::Toast* toast = nullptr;
        for (auto* c : ed->getChildren())
            if ((toast = dynamic_cast<ixi::Toast*> (c)) != nullptr) break;
        waitFor ([] { return false; }, 300);
        check (toast != nullptr && ! toast->isVisible(), "no toast when the editor opens");
        check (toast != nullptr && toast->getRight() <= 1360 - 290 - 16 + 1 && toast->getBottom() <= 800 - 16,
               "toast placed at the bottom right of the field (" + (toast ? toast->getBounds().toString() : juce::String()) + ")");
        render (*proc, out, 5);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
        auto shot = outDir.getChildFile ("editor.png");
        shot.deleteFile();
        juce::FileOutputStream fos (shot);
        juce::PNGImageFormat().writeImageToStream (img, fos);
        check (img.isValid(), "editor renders (" + shot.getFullPathName() + ")");

        for (auto [grid, name] : { std::pair { 2.0f, "grid-scale.png" }, std::pair { 3.0f, "grid-harmonic.png" } })
        {
            proc->setParam ("pitchGrid", grid);
            std::unique_ptr<juce::AudioProcessorEditor> ged (proc->createEditor());   // refreshes in its constructor
            ged->setSize (1360, 800);
            auto gimg = ged->createComponentSnapshot (ged->getLocalBounds(), true, 2.0f);
            auto gshot = outDir.getChildFile (name);
            gshot.deleteFile();
            juce::FileOutputStream gos (gshot);
            juce::PNGImageFormat().writeImageToStream (gimg, gos);
        }
        proc->setParam ("pitchGrid", 0.0f);

        // pitch numbers in narrow / uneven Pitch Ranges (at least 3 always in view, ixi-juce-guide §3)
        for (auto [lo, hi, name] : { std::tuple { -1.0f, 1.0f, "pitch-1.png" }, std::tuple { -2.0f, 5.0f, "pitch-2-5.png" } })
        {
            proc->setParam ("pitchMin", lo);
            proc->setParam ("pitchMax", hi);
            std::unique_ptr<juce::AudioProcessorEditor> ped (proc->createEditor());
            ped->setSize (1360, 800);
            auto pimg = ped->createComponentSnapshot (ped->getLocalBounds(), true, 2.0f);
            auto pshot = outDir.getChildFile (name);
            pshot.deleteFile();
            juce::FileOutputStream pos (pshot);
            juce::PNGImageFormat().writeImageToStream (pimg, pos);
        }
        proc->setParam ("pitchMin", -12.0f);
        proc->setParam ("pitchMax", 12.0f);

        {
            // no samples: the Sample menu reads "— Choose or import audio —" (ixi-juce-guide §3)
            auto ep = std::make_unique<SlicerAudioProcessor>();
            std::unique_ptr<juce::AudioProcessorEditor> eed (ep->createEditor());
            eed->setSize (1280, 780);
            bool emptyText = false;
            std::function<void (juce::Component&)> find = [&] (juce::Component& c)
            {
                if (auto* cb = dynamic_cast<juce::ComboBox*> (&c))
                    if (cb->getTextWhenNoChoicesAvailable() == juce::String::fromUTF8 ("\xe2\x80\x94 Choose or import audio \xe2\x80\x94"))
                        emptyText = true;
                for (auto* ch : c.getChildren()) find (*ch);
            };
            find (*eed);
            check (emptyText, "empty Sample menu: \"Choose or import audio\"");
            auto eimg = eed->createComponentSnapshot (eed->getLocalBounds(), true, 2.0f);
            auto eshot = outDir.getChildFile ("empty.png");
            eshot.deleteFile();
            juce::FileOutputStream eos (eshot);
            juce::PNGImageFormat().writeImageToStream (eimg, eos);
        }

        // full screen (V, F11): only the field; Esc comes back without touching the sound (ixi-juce-guide §3)
        {
            const juce::KeyPress v ('v', {}, 'v'), f11 (juce::KeyPress::F11Key), esc (juce::KeyPress::escapeKey), h ('h', {}, 'h');
            FieldComponent* field = nullptr;
            for (auto* c : ed->getChildren())
                if (auto* f = dynamic_cast<FieldComponent*> (c)) field = f;
            auto visible = [&]
            {
                int n = 0;
                for (auto* c : ed->getChildren())
                    if (c->isVisible() && c != field && c != toast && c != ed->resizableCorner.get()
                        && dynamic_cast<juce::TooltipWindow*> (c) == nullptr) ++n;
                return n;
            };
            const auto normal = field->getBounds();
            const int controls = visible();
            const bool wasPlaying = proc->isPlaying();
            ed->keyPressed (v);
            check (field->getBounds() == ed->getLocalBounds() && visible() == 0 && controls > 5, "V: only the field, it fills the editor");
            auto fimg = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            auto fshot = outDir.getChildFile ("full.png");
            fshot.deleteFile();
            juce::FileOutputStream fsos (fshot);
            juce::PNGImageFormat().writeImageToStream (fimg, fsos);
            ed->keyPressed (h);
            ed->keyPressed (esc);
            const bool stillFull = field->getBounds() == ed->getLocalBounds();
            ed->keyPressed (esc);
            check (stillFull && field->getBounds() == normal && visible() == controls, "Esc closes Help first, then leaves full screen");
            // Esc then clears the selection, one thing with each press
            auto& box = proc->boxes[2];
            const float bx = box.x, by = box.y;
            box.x = 0.3f;
            box.y = 0.5f;
            const float at = 0.3f * (float) field->getWidth();
            field->mouseDown (mouseAt (*field, at, at));
            const int whileDown = field->getNumSelected();
            ed->keyPressed (esc);
            const bool kept = field->getNumSelected() == whileDown && ! field->isInteracting();
            field->mouseUp (mouseAt (*field, at, at));
            ed->keyPressed (v);
            ed->keyPressed (esc);
            const bool keptToo = field->getNumSelected() == whileDown && field->getBounds() == normal;
            const bool cleared = ed->keyPressed (esc) && field->getNumSelected() == 0;
            check (whileDown == 1 && kept && keptToo && cleared && ! ed->keyPressed (esc), "Esc cancels the drag, then leaves full screen, then clears the selection, then nothing");
            box.x = bx;
            box.y = by;
            check (wasPlaying && proc->isPlaying(), "Esc does not stop the sound");
            ed->keyPressed (f11);
            const bool in = field->getBounds() == ed->getLocalBounds();
            ed->keyPressed (f11);
            check (in && field->getBounds() == normal, "F11 goes in and out");
        }

        ed->keyPressed (juce::KeyPress ('h', juce::ModifierKeys(), 'h'));
        auto helpImg = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto helpShot = outDir.getChildFile ("help.png");
        helpShot.deleteFile();
        juce::FileOutputStream hos (helpShot);
        juce::PNGImageFormat().writeImageToStream (helpImg, hos);
        check (helpImg.isValid(), "help overlay renders");
        ed.reset();
    }

    // Last: these run the message loop, which can only be done once per process. One loop for both:
    // the idle check goes first and the host thread test starts when it has finished.
    {
        // Idle = no repaints: a sample loaded, not playing, not recording, Box speed 0, the engine running.
        // Nothing moves on the screen, so the editor must not paint at all.
        auto idleProc = std::make_unique<SlicerAudioProcessor>();
        idleProc->prepareToPlay (48000.0, 256);
        idleProc->loadSampleFiles ({ wavFile });
        waitFor ([&] { return idleProc->getActiveSample() != nullptr && ! idleProc->isLoadingSamples(); });
        idleProc->setParam ("play", 0.0f);
        idleProc->setParam ("boxSpeed", 0.0f);
        std::unique_ptr<PaintProbe> probe;
        {
            auto* ed = idleProc->createEditor();
            ed->setSize (1280, 780);
            probe = std::make_unique<PaintProbe> (ed);
        }
        probe->addToDesktop (0);
        probe->setVisible (true);
        int openingPaints = 0, idlePaints = -1, changePaints = 0;
        juce::String idleReport;

        // A host (the LV2 wrapper on Linux, many DAWs) calls setState / getState from its own
        // thread while our message thread runs the editor and the timers on the same data.
        juce::MemoryBlock stateA, stateB;
        proc->setParam ("layers", 8.0f);
        proc->getStateInformation (stateA);
        proc->setParam ("layers", 3.0f);
        proc->setParam ("play", 1.0f);
        proc->getStateInformation (stateB);

        std::unique_ptr<juce::AudioProcessorEditor> win;

        std::atomic<bool> done { false };
        std::atomic<int> badStates { 0 }, oldStates { 0 };
        std::thread host ([&]
        {
            juce::AudioBuffer<float> b (2, 256);
            juce::MidiBuffer m;

            // the idle editor, with the audio running (silence) as in real use
            auto runIdle = [&] (int ms)
            {
                const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
                while (juce::Time::getMillisecondCounterHiRes() < end)
                {
                    idleProc->processBlock (b, m);
                    juce::Thread::sleep (5);
                }
            };
            auto onMessageThread = [] (std::function<void()> f)
            {
                juce::WaitableEvent ran;
                juce::MessageManager::callAsync ([&] { f(); ran.signal(); });
                ran.wait (-1);
            };
            runIdle (1500);    // the window opens and settles
            onMessageThread ([&] { openingPaints = probe->total; probe->counting = true; });
            runIdle (3000);
            onMessageThread ([&]
            {
                idlePaints = probe->paints;
                idleReport = probe->report();
                idleProc->setParam ("masterDb", -20.0f);   // a visible change: the probe must see it
            });
            runIdle (400);
            onMessageThread ([&]
            {
                changePaints = probe->paints - idlePaints;
                probe.reset();
                win.reset (proc->createEditor());
                win->setSize (1360, 800);
                win->addToDesktop (0);
                win->setVisible (true);
            });

            for (int i = 0; i < 300; ++i)
            {
                const auto& st = (i % 2 == 0) ? stateA : stateB;
                proc->setStateInformation (st.getData(), (int) st.getSize());
                for (int k = 0; k < 4; ++k) proc->processBlock (b, m);
                juce::MemoryBlock back;
                proc->getStateInformation (back);
                if (back.getSize() < 100) ++badStates;
                // what comes back is what was just given, also while it is still being applied
                if (auto xml = juce::AudioProcessor::getXmlFromBinary (back.getData(), (int) back.getSize()))
                    if ((int) juce::JSON::parse (xml->getStringAttribute ("session"))["layerCount"] != (i % 2 == 0 ? 8 : 3)) ++oldStates;
                juce::Thread::sleep (1);
            }
            proc->postStatus ("Session \"drums\" loaded. Missing: kick.wav.", true);
            proc->postStatus ("Loading \"snare.wav\".");   // at once: it must not hide the error
            juce::Thread::sleep (400);   // the editor picks it up at its next tick
            done = true;
            juce::MessageManager::callAsync ([] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        });
        juce::Timer::callAfterDelay (120000, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        juce::MessageManager::getInstance()->runDispatchLoop();
        host.join();

        std::cout << "Idle" << std::endl;
        check (openingPaints > 0 && changePaints > 0, "the paint probe works (" + juce::String (openingPaints)
                   + " paints on opening, " + juce::String (changePaints) + " after a change)");
        check (idlePaints == 0, "idle = no repaints (" + juce::String (idlePaints) + " paints in 3 s)" + idleReport);

        std::cout << "Host thread" << std::endl;
        check (done.load(), "300 set/get state calls from a host thread while the editor runs");
        check (badStates == 0, "the state always comes back");
        check (oldStates == 0, "... and it is always the last one given (" + juce::String (oldStates.load()) + " of 300 were old)");
        check ((int) proc->getParam ("layers") == 3, "the last state set wins");
        ixi::Toast* toast = nullptr;
        for (auto* c : win->getChildren())
            if ((toast = dynamic_cast<ixi::Toast*> (c)) != nullptr) break;
        check (toast != nullptr && toast->isVisible() && toast->text == "Session \"drums\" loaded. Missing: kick.wav.",
               "messages show as a toast (" + (toast ? toast->text : juce::String()) + ")");
        check (toast != nullptr && toast->isError(), "an error is red, and the message after it waits");
        if (toast != nullptr)
        {
            const auto shot = win->createComponentSnapshot (win->getLocalBounds(), true, 2.0f);
            juce::File png = outDir.getChildFile ("toast.png");
            png.deleteFile();
            juce::FileOutputStream os (png);
            juce::PNGImageFormat().writeImageToStream (shot, os);
        }
        win.reset();
    }

    std::cout << (failures == 0 ? "ALL TESTS PASSED" : juce::String (failures) + " FAILURE(S)") << std::endl;
    return failures == 0 ? 0 : 1;
}
