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

#include "PluginProcessor.h"
#include <BinaryData.h>
#include "PluginEditor.h"

using namespace slicer;

namespace
{
const NodePos kInitBoxes[kMaxLayers] = {
    { .16f, .85f }, { .49f, .69f }, { .39f, .31f }, { .58f, .58f },
    { .31f, .85f }, { .47f, .75f }, { .78f, .25f }, { .17f, .18f }
};
const NodePos kInitNodes[3] = { { .38f, .15f }, { .25f, .83f }, { .50f, .50f } };

float rnd (juce::Random& r) { return r.nextFloat() * 2.0f - 1.0f; }

juce::String toHex (juce::Colour c) { return "#" + c.toDisplayString (false).toLowerCase(); }

/** "#rrggbb" or "#rgb"; anything else leaves `c` as it is and returns false. */
bool fromHex (const juce::var& v, juce::Colour& c)
{
    if (! v.isString()) return false;
    auto hex = v.toString().trim().toLowerCase().removeCharacters ("#");
    if (hex.length() == 3)
        hex = juce::String::charToString (hex[0]) + hex[0] + hex[1] + hex[1] + hex[2] + hex[2];
    if (hex.length() != 6 || ! hex.containsOnly ("0123456789abcdef")) return false;
    c = juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) hex.getHexValue32()));
    return true;
}

/** Port of randRGB(): saturated colours away from white, black and grey. */
juce::Colour randomLayerColour (juce::Random& r)
{
    for (int attempt = 0; attempt < 32; ++attempt)
    {
        const float c[3] = { r.nextFloat(), r.nextFloat(), r.nextFloat() };
        const float mx = std::max ({ c[0], c[1], c[2] }), mn = std::min ({ c[0], c[1], c[2] });
        const float sat = mx - mn, lum = (mx + mn) * 0.5f;
        if (sat >= 0.55f && lum >= 0.22f && lum <= 0.78f)
            return juce::Colour::fromFloatRGBA (c[0], c[1], c[2], 1.0f);
    }
    const float hi = 0.75f + r.nextFloat() * 0.25f, lo = r.nextFloat() * 0.2f;
    const float mid = lo + (hi - lo) * (0.2f + r.nextFloat() * 0.6f);
    const float perm[6][3] = { { hi, mid, lo }, { hi, lo, mid }, { mid, hi, lo }, { lo, hi, mid }, { mid, lo, hi }, { lo, mid, hi } };
    const auto& p = perm[r.nextInt (6)];
    return juce::Colour::fromFloatRGBA (p[0], p[1], p[2], 1.0f);
}

std::vector<float> buildPeaks (const juce::AudioBuffer<float>& b)
{
    constexpr int P = 900;
    std::vector<float> pk (P, 0.0f);
    const int len = b.getNumSamples();
    const float* d = b.getReadPointer (0);
    const int step = std::max (1, len / P);
    for (int p = 0; p < P; ++p)
    {
        float m = 0.0f;
        for (int i = p * step; i < std::min (len, (p + 1) * step); i += 8)
            m = std::max (m, std::abs (d[i]));
        pk[(size_t) p] = m;
    }
    const float mx = std::max (0.001f, *std::max_element (pk.begin(), pk.end()));
    for (auto& v : pk) v /= mx;
    return pk;
}

void atomicMax (std::atomic<float>& a, float v)
{
    float cur = a.load();
    while (v > cur && ! a.compare_exchange_weak (cur, v)) {}
}

bool isNumber (const juce::var& v)                     { return v.isDouble() || v.isInt() || v.isInt64(); }
} // namespace

//==============================================================================
// Audio input for the SAMPLING card (same as Lauki). The Standalone opens the sound card's inputs; in a
// plugin the input bus starts disabled and the host may enable it (otherwise only Slicer's own output can
// be sampled). The AU (an instrument, aumu) gets no input: auval and most AU hosts expect none.
juce::AudioProcessor::BusesProperties SlicerAudioProcessor::makeBuses()
{
    auto buses = BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    const auto wrapper = juce::PluginHostType::getPluginLoadedAs();
    if (wrapper == wrapperType_AudioUnit) return buses;
    return buses.withInput ("Input", juce::AudioChannelSet::stereo(), wrapper == wrapperType_Standalone);
}

SlicerAudioProcessor::SlicerAudioProcessor()
    : AudioProcessor (makeBuses()),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    formatManager.registerBasicFormats();
    store.snapshot   = [this] { return snapshotSession(); };
    store.apply      = [this] (const juce::var& session, const juce::File& file) { return applySession (session, file); };
    store.looksValid = [] (const juce::var& v) { return isSessionObject (v); };
    store.addPreset ("1 Calm.json",    BinaryData::_1_Calm_json,    BinaryData::_1_Calm_jsonSize);
    store.addPreset ("2 Rhythm.json",  BinaryData::_2_Rhythm_json,  BinaryData::_2_Rhythm_jsonSize);
    store.addPreset ("3 Melody.json",  BinaryData::_3_Melody_json,  BinaryData::_3_Melody_jsonSize);
    store.addPreset ("4 Extreme.json", BinaryData::_4_Extreme_json, BinaryData::_4_Extreme_jsonSize);
    for (int n = 0; n < 3; ++n)
    {
        raw.nodeX[n] = apvts.getRawParameterValue (nodeXId (n));
        raw.nodeY[n] = apvts.getRawParameterValue (nodeYId (n));
    }
    for (int i = 0; i < kMaxLayers; ++i)
        raw.mute[i] = apvts.getRawParameterValue (muteId (i));
    raw.clipStart = apvts.getRawParameterValue ("clipStart");
    raw.clipEnd   = apvts.getRawParameterValue ("clipEnd");
    raw.pitchMin  = apvts.getRawParameterValue ("pitchMin");
    raw.pitchMax  = apvts.getRawParameterValue ("pitchMax");
    raw.layers    = apvts.getRawParameterValue ("layers");
    raw.play      = apvts.getRawParameterValue ("play");
    raw.reverse   = apvts.getRawParameterValue ("reverse");
    raw.bounce    = apvts.getRawParameterValue ("bounce");
    raw.pitchGrid = apvts.getRawParameterValue ("pitchGrid");
    raw.scale     = apvts.getRawParameterValue ("scale");
    raw.boxSpeed  = apvts.getRawParameterValue ("boxSpeed");
    raw.masterDb  = apvts.getRawParameterValue ("masterDb");
    raw.invertPan = apvts.getRawParameterValue ("invertPan");
    raw.limiter   = apvts.getRawParameterValue ("limiter");
    apvts.addParameterListener ("layers", this);

    juce::Random r;
    for (int i = 0; i < 3; ++i) { nodeVel[i][0] = rnd (r); nodeVel[i][1] = rnd (r); }

    rebuildBoxes (kMaxLayers, nullptr);
    regenerateLayerColours();
    writerThread.startThread();
    if (startWithSound) addBuiltInSound();
    refreshStateCache();
    startTimer (1000);
}

SlicerAudioProcessor::~SlicerAudioProcessor()
{
    destructionLock = ixi::TimedMessageLock::ifNeeded();   // held until the last member is destroyed
    cancelPendingUpdate();
    stopTimer();
    apvts.removeParameterListener ("layers", this);
    loaderPool.removeAllJobs (true, 10000);
    cancelPendingUpdate();   // an image that was just read
    recorder.stop();   // a recording in progress stays on disk; it is not loaded any more
    stopRecording();
    writerThread.stopThread (2000);
}

juce::AudioProcessorValueTreeState::ParameterLayout SlicerAudioProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    auto pid = [] (const String& id) { return ParameterID { id, 1 }; };
    auto f01 = [&] (const String& id, const String& name, float def)
    {
        return std::make_unique<AudioParameterFloat> (pid (id), name, NormalisableRange<float> (0.0f, 1.0f, 0.0f), def);
    };

    layout.add (std::make_unique<AudioParameterFloat> (pid ("masterDb"), "Master Volume",
                                                       NormalisableRange<float> (-60.0f, 6.0f, 0.1f), -3.1f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<AudioParameterBool> (pid ("play"), "Play", false));
    layout.add (std::make_unique<AudioParameterBool> (pid ("reverse"), "Reverse", false));
    layout.add (std::make_unique<AudioParameterBool> (pid ("invertPan"), "Invert Pan", false));
    layout.add (std::make_unique<AudioParameterBool> (pid ("bounce"), "Bounce (off = Warp)", true));
    layout.add (std::make_unique<AudioParameterChoice> (pid ("pitchGrid"), "Pitch Grid",
                                                        StringArray { "Off", "Cents", "Scale", "Harmonic" }, 0));
    {
        StringArray names;
        for (const auto& sc : kScales) names.add (sc.name);
        layout.add (std::make_unique<AudioParameterChoice> (pid ("scale"), "Scale", names, kDefaultScale));
    }
    layout.add (std::make_unique<AudioParameterFloat> (pid ("boxSpeed"), "Box Speed", NormalisableRange<float> (0.0f, 1.0f, 0.0f), 0.0f));
    layout.add (std::make_unique<AudioParameterInt> (pid ("layers"), "Layers", kMinLayers, kMaxLayers, kMaxLayers));
    layout.add (std::make_unique<AudioParameterFloat> (pid ("clipStart"), "Region Start", NormalisableRange<float> (0.0f, 1.0f, 0.001f), 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (pid ("clipEnd"), "Region End", NormalisableRange<float> (0.0f, 1.0f, 0.001f), 1.0f));
    layout.add (std::make_unique<AudioParameterInt> (pid ("pitchMin"), "Pitch Range Bottom", -36, 36, -12));
    layout.add (std::make_unique<AudioParameterInt> (pid ("pitchMax"), "Pitch Range Top", -36, 36, 12));

    const char* nodeNames[3] = { "White (Start)", "Black (Length)", "Grey (Pitch)" };
    for (int n = 0; n < 3; ++n)
    {
        layout.add (f01 (nodeXId (n), String (nodeNames[n]) + " X", kInitNodes[n].x));
        layout.add (f01 (nodeYId (n), String (nodeNames[n]) + " Y", kInitNodes[n].y));
    }
    for (int i = 0; i < kMaxLayers; ++i)
        layout.add (std::make_unique<AudioParameterBool> (pid (muteId (i)), "Mute Layer " + String (i), false));

    layout.add (std::make_unique<AudioParameterBool> (pid ("limiter"), "Limiter", true));   // the last one: the others keep their place
    return layout;
}

//==============================================================================
/** A parameter that a host sets to NaN counts as its default: a glide that takes a NaN in never comes back (ixi-juce-guide §10). */
static float finiteOr (const std::atomic<float>* v, float fallback)
{
    const float x = v->load();
    return std::isfinite (x) ? x : fallback;
}

float SlicerAudioProcessor::getParam (const juce::String& id) const
{
    if (auto* v = apvts.getRawParameterValue (id))
    {
        const float x = v->load();
        if (std::isfinite (x)) return x;
        const auto* p = apvts.getParameter (id);
        return p->convertFrom0to1 (p->getDefaultValue());
    }
    jassertfalse;
    return 0.0f;
}

void SlicerAudioProcessor::setParam (const juce::String& id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
    {
        const float norm = p->convertTo0to1 (plainValue);
        if (std::abs (norm - p->getValue()) < 1e-7f) return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (norm);
        p->endChangeGesture();
    }
}

void SlicerAudioProcessor::beginGesture (const juce::String& id)  { if (auto* p = apvts.getParameter (id)) p->beginChangeGesture(); }
void SlicerAudioProcessor::endGesture (const juce::String& id)    { if (auto* p = apvts.getParameter (id)) p->endChangeGesture(); }

void SlicerAudioProcessor::setParamInGesture (const juce::String& id, float plainValue)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
}

ModelParams SlicerAudioProcessor::getModelParams() const
{
    ModelParams mp;
    for (int n = 0; n < 3; ++n)
    {
        mp.nodes[n].x = finiteOr (raw.nodeX[n], kInitNodes[n].x);
        mp.nodes[n].y = finiteOr (raw.nodeY[n], kInitNodes[n].y);
    }
    mp.clipStart = finiteOr (raw.clipStart, 0.0f);
    mp.clipEnd   = finiteOr (raw.clipEnd, 1.0f);
    mp.pitchB    = std::round (finiteOr (raw.pitchMin, -12.0f));
    mp.pitchT    = std::round (finiteOr (raw.pitchMax, 12.0f));
    mp.micro     = micro.load();
    mp.grid      = (PitchGrid) clampv ((int) std::round (finiteOr (raw.pitchGrid, 0.0f)), 0, 3);
    mp.scale     = clampv ((int) std::round (finiteOr (raw.scale, (float) kDefaultScale)), 0, kNumScales - 1);
    mp.layers    = getLayerCount();
    return mp;
}

int  SlicerAudioProcessor::getLayerCount() const       { return clampv ((int) std::round (finiteOr (raw.layers, (float) kMaxLayers)), kMinLayers, kMaxLayers); }
bool SlicerAudioProcessor::isMuted (int layer) const   { return raw.mute[layer]->load() > 0.5f; }

//==============================================================================
void SlicerAudioProcessor::parameterChanged (const juce::String& id, float newValue)
{
    if (id == "layers" && std::isfinite (newValue))
    {
        const int n = clampv ((int) std::round (newValue), kMinLayers, kMaxLayers);
        if (builtLayerCount.load() != n)
        {
            rebuildBoxes (n, nullptr);
            requestRestart();
        }
    }
}

void SlicerAudioProcessor::rebuildBoxes (int count, const juce::Array<juce::var>* custom)
{
    juce::Random r;
    for (int i = 0; i < kMaxLayers; ++i)
    {
        auto& b = boxes[(size_t) i];
        const juce::var src = (custom != nullptr && i < custom->size()) ? (*custom)[i] : juce::var();
        const bool hasCustom = src.isObject();

        float x = hasCustom ? (isNumber (src["x"]) ? (float) clampv ((double) src["x"], 0.0, 1.0) : r.nextFloat())
                            : kInitBoxes[i].x;
        double y = hasCustom ? (isNumber (src["y"]) ? clampv ((double) src["y"], 0.0, 1.0) : 0.3 + 0.4 * r.nextDouble())
                             : (double) kInitBoxes[i].y;
        b.x.store (x);
        b.y.store ((float) y);
        b.vx.store (hasCustom && isNumber (src["vx"]) ? (float) (double) src["vx"] : rnd (r));
        b.vy.store (hasCustom && isNumber (src["vy"]) ? (float) (double) src["vy"] : rnd (r));
    }
    builtLayerCount.store (count);
    ++layoutVersion;
}

void SlicerAudioProcessor::regenerateLayerColours()
{
    auto& r = juce::Random::getSystemRandom();
    ui.layerColours.clear();
    for (int i = 0; i < kMaxLayers; ++i)
        ui.layerColours.push_back (randomLayerColour (r));
    coloursVersion = layoutVersion.load();
}

void SlicerAudioProcessor::toggleMute (int layer)
{
    if (layer < 0 || layer >= getLayerCount()) return;
    const bool m = ! isMuted (layer);
    setParam (muteId (layer), m ? 1.0f : 0.0f);
    postStatus ("Layer " + juce::String (layer) + (m ? " muted." : " active."));
}

void SlicerAudioProcessor::randomizeBoxes()
{
    auto& r = juce::Random::getSystemRandom();
    for (auto& b : boxes)
    {
        b.x.store (r.nextFloat());
        b.y.store ((float) (0.15 + r.nextDouble() * 0.7));
        b.vx.store (rnd (r));
        b.vy.store (rnd (r));
    }
}

bool SlicerAudioProcessor::randomizeControlNode (int node)
{
    auto& r = juce::Random::getSystemRandom();
    bool changed = false;
    if (! ui.locks[node][0]) { setParam (nodeXId (node), r.nextFloat()); changed = true; }
    if (! ui.locks[node][1])
    {
        double ny = r.nextDouble();
        if (node == 2)
            ny = snapGreyNodeY (getModelParams(), ny, canvasHeight.load());
        setParam (nodeYId (node), (float) ny);
        changed = true;
    }
    return changed;
}

void SlicerAudioProcessor::randomizeBoxVelocity (int layer)
{
    auto& r = juce::Random::getSystemRandom();
    boxes[(size_t) layer].vx.store (rnd (r));
    boxes[(size_t) layer].vy.store (rnd (r));
}

void SlicerAudioProcessor::applySnapToMovablePoints()
{
    const auto mp = getModelParams();
    if (mp.grid != PitchGrid::Off && ! ui.locks[2][1])
        setParam (nodeYId (2), (float) snapGreyNodeY (mp, mp.nodes[2].y, canvasHeight.load()));
}

//==============================================================================
void SlicerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sampleRate = sampleRate > 0 ? sampleRate : 44100.0;
    const bool another = ! juce::exactlyEqual (hostSampleRate.exchange (sampleRate), sampleRate);
    recorder.prepare (hostSampleRate, samplesPerBlock);
    if (another && (isRecording() || recorder.rateChanged())) triggerAsyncUpdate();   // maybe not the message thread
    masterGainSmoothed = dbToGain (getParam ("masterDb"));
    limiter.prepare (hostSampleRate);
    setLatencySamples (ixi::Limiter::latency (hostSampleRate));   // the same with the limiter off
    requestRestart();
}

bool SlicerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono())
        && (in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void SlicerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    lastProcessMs.store (juce::Time::getMillisecondCounterHiRes());

    const int numSamples = buffer.getNumSamples();
    recorder.captureInput (buffer, getTotalNumInputChannels(), numSamples);   // the input is never sent to the output
    buffer.clear();
    bool restart = restartRequested.exchange (false);
    const bool relocate = relocateRequested.exchange (false);

    // Pick up a newly activated sample without blocking.
    {
        const juce::SpinLock::ScopedTryLockType tl (sampleSwapLock);
        if (tl.isLocked() && pendingSampleChanged)
        {
            audioSample = pendingSample;   // the previous one is still referenced by the library / graveyard
            pendingSampleChanged = false;
            restart = true;
        }
    }

    const auto mp       = getModelParams();
    const int layers    = getLayerCount();
    const bool playing  = isPlaying();
    const bool reverse  = raw.reverse->load() > 0.5f;
    const bool bounce   = raw.bounce->load() > 0.5f;

    if (reverse != lastReverse) { lastReverse = reverse; restart = true; }
    if (playing && ! wasPlaying) restart = true;
    if (! playing && wasPlaying) fadeSamplesLeft = (int) (0.03 * hostSampleRate);
    wasPlaying = playing;

    // Automatic box motion (runs even with the editor closed).
    const float speed = finiteOr (raw.boxSpeed, 0.0f);
    if (speed > 0.0f)
    {
        const double dt = std::min (0.1, numSamples / hostSampleRate);
        for (int i = 0; i < layers; ++i)
        {
            auto& b = boxes[(size_t) i];
            float x = b.x.load(), y = b.y.load(), vx = b.vx.load(), vy = b.vy.load();
            stepAxis (x, vx, vx * speed * dt * 0.12, bounce);
            stepAxis (y, vy, vy * speed * dt * 0.12, bounce);
            b.x.store (x); b.y.store (y); b.vx.store (vx); b.vy.store (vy);
        }
    }

    const bool fading = ! playing && fadeSamplesLeft > 0;
    if (audioSample != nullptr && (playing || fading))
    {
        renderVoices (buffer, *audioSample, mp, layers, reverse, restart, fading, relocate);
        voicesActive.store (true);
        if (fading) fadeSamplesLeft -= numSamples;
    }
    else
    {
        voicesActive.store (false);
    }

    // Master gain (setTargetAtTime-like smoothing, tau = 15 ms) + metering, on the output channels
    // only (the buffer has max(in, out) channels: a mono output with a stereo input has two).
    const int numOut = outputChannels (buffer);
    float* outs[2] = { buffer.getWritePointer (0), numOut > 1 ? buffer.getWritePointer (1) : nullptr };
    const double target = dbToGain (finiteOr (raw.masterDb, -3.1f));
    if (std::abs (target - masterGainSmoothed) < 1.0e-6)
    {
        masterGainSmoothed = target;                       // settled: one vectorised multiply per channel
        for (int ch = 0; ch < numOut; ++ch)
            juce::FloatVectorOperations::multiply (outs[ch], (float) target, numSamples);
    }
    else
    {
        const double a = 1.0 - std::exp (-1.0 / (0.015 * hostSampleRate));
        for (int s = 0; s < numSamples; ++s)
        {
            masterGainSmoothed += (target - masterGainSmoothed) * a;
            const float g = (float) masterGainSmoothed;
            for (int ch = 0; ch < numOut; ++ch) outs[ch][s] *= g;
        }
    }
    limiter.on.store (raw.limiter->load (std::memory_order_relaxed) >= 0.5f, std::memory_order_relaxed);
    limiter.process (outs[0], outs[1], numSamples);        // before the meters, SAMPLING and Rec WAV

    const float pkL = buffer.getMagnitude (0, 0, numSamples);
    atomicMax (peakL, pkL);
    atomicMax (peakR, numOut > 1 ? buffer.getMagnitude (1, 0, numSamples) : pkL);
    recorder.process (outs[0], outs[1], numSamples);

    // Rec WAV (stereo file; a mono output is written to both channels)
    if (recording.load (std::memory_order_relaxed) && juce::exactlyEqual (recordingRate.load(), hostSampleRate.load()))   // or it would play at another pitch
    {
        const juce::SpinLock::ScopedTryLockType lock (writerLock);
        if (lock.isLocked() && threadedWriter != nullptr)
        {
            const float* chans[2] = { outs[0], outs[1] != nullptr ? outs[1] : outs[0] };
            if (threadedWriter->write (chans, numSamples)) recordedFrames.fetch_add (numSamples, std::memory_order_relaxed);
        }
    }
}

int SlicerAudioProcessor::outputChannels (const juce::AudioBuffer<float>& buffer) const
{
    return juce::jlimit (1, 2, std::min (buffer.getNumChannels(), getTotalNumOutputChannels()));
}

void SlicerAudioProcessor::renderVoices (juce::AudioBuffer<float>& out, const SampleData& smp, const ModelParams& mp,
                                         int layers, bool reverse, bool restart, bool fadingOut, bool relocate)
{
    const int N = smp.buffer.getNumSamples();
    if (N < 2) return;

    const int numOut = outputChannels (out);
    float* outL = out.getWritePointer (0);
    float* outR = numOut > 1 ? out.getWritePointer (1) : nullptr;
    const float* srcL = smp.buffer.getReadPointer (0);
    const float* srcR = smp.buffer.getNumChannels() > 1 ? smp.buffer.getReadPointer (1) : nullptr;

    const double sr = hostSampleRate;
    const double aRate = 1.0 - std::exp (-1.0 / (0.020 * sr));
    const double aGain = 1.0 - std::exp (-1.0 / ((fadingOut ? 0.005 : 0.030) * sr));
    const double aPan  = 1.0 - std::exp (-1.0 / (0.030 * sr));
    const double srcRatio = smp.sampleRate / sr;
    const double panSign = raw.invertPan->load() > 0.5f ? -1.0 : 1.0;
    const int numSamples = out.getNumSamples();
    const int jumpF = std::max (1, (int) (0.005 * sr));   // 5 ms out + 5 ms in
    // A playhead left outside its loop (the slice moved: control node dragged, randomised,
    // automated, session switched...) jumps into it once it has been out for this long. The
    // short wait avoids a stream of jumps while a node is being dragged.
    const int outsideHoldF = (int) (0.040 * sr);

    auto read = [N, reverse] (const float* d, double pos) -> float
    {
        int i0 = (int) pos;
        const float fr = (float) (pos - i0);
        i0 = clampv (i0, 0, N - 1);
        const int i1 = std::min (i0 + 1, N - 1);
        const float a = reverse ? d[N - 1 - i0] : d[i0];
        const float b = reverse ? d[N - 1 - i1] : d[i1];
        return a + (b - a) * fr;
    };

    for (int i = 0; i < layers; ++i)
    {
        auto& v = voices[(size_t) i];
        const auto s = computeSlice (mp, i);
        // Loop points in the (possibly reversed) buffer, in samples.
        const double ls = (reverse ? (1.0 - (s.st + s.L)) : s.st) * N;
        double le       = (reverse ? (1.0 - s.st) : (s.st + s.L)) * N;
        le = std::max (le, ls + 1.0);
        const double len = le - ls;

        const auto& b = boxes[(size_t) i];
        const double targetRate = getRate (mp, i);
        const double targetGain = fadingOut ? 0.0 : layerGain (b.y.load(), isMuted (i));
        const double targetPan  = clampv ((b.x.load() * 2.0 - 1.0) * panSign, -1.0, 1.0);

        if (restart)
        {
            v.pos  = ls;
            v.gain = 0.0;
            v.rate = targetRate;
            v.pan  = targetPan;
            v.jump = 0;
            v.outside = 0;
        }
        else if (v.jump == 0 && (v.pos < ls || v.pos >= le))
        {
            v.outside += numSamples;
            if (relocate || v.outside >= outsideHoldF)
            {
                v.jump = 2 * jumpF;
                v.outside = 0;
            }
        }
        else
        {
            v.outside = 0;
        }

        // Pan law (Web Audio StereoPannerNode) as a 2x2 matrix. The trig is evaluated only at
        // the start and end of the block; the smoothed pan is interpolated linearly in between.
        struct PanM { float ll, rl, lr, rr; };   // outL = inL*ll + inR*rl ; outR = inR*rr + inL*lr
        const bool stereoIn = srcR != nullptr;
        auto panMatrix = [stereoIn] (double pan) -> PanM
        {
            constexpr double hp = juce::MathConstants<double>::halfPi;
            if (! stereoIn)
            {
                const double x = (pan + 1.0) * 0.5 * hp;
                return { (float) std::cos (x), 0.0f, (float) std::sin (x), 0.0f };
            }
            if (pan <= 0.0)
            {
                const double x = (pan + 1.0) * hp;
                return { 1.0f, (float) std::cos (x), 0.0f, (float) std::sin (x) };
            }
            const double x = pan * hp;
            return { (float) std::cos (x), 0.0f, (float) std::sin (x), 1.0f };
        };
        const double panEnd = targetPan + (v.pan - targetPan) * std::pow (1.0 - aPan, (double) numSamples);
        const auto m0 = panMatrix (v.pan), m1 = panMatrix (panEnd);
        v.pan = panEnd;
        const float invN = 1.0f / (float) numSamples;

        for (int n = 0; n < numSamples; ++n)
        {
            v.rate += (targetRate - v.rate) * aRate;
            v.gain += (targetGain - v.gain) * aGain;

            const float t = (float) n * invN;
            const float ll = m0.ll + (m1.ll - m0.ll) * t, rl = m0.rl + (m1.rl - m0.rl) * t;
            const float lr = m0.lr + (m1.lr - m0.lr) * t, rr = m0.rr + (m1.rr - m0.rr) * t;

            const float inL = read (srcL, v.pos);
            const float inR = stereoIn ? read (srcR, v.pos) : 0.0f;
            const float l = inL * ll + inR * rl;
            const float r = inR * rr + inL * lr;

            float g = (float) v.gain;
            if (v.jump > 0)
            {
                if (v.jump == jumpF) v.pos = ls;                    // silent point: move into the loop
                g *= (float) std::abs (v.jump - jumpF) / (float) jumpF;
                --v.jump;
            }
            if (outR != nullptr) { outL[n] += l * g; outR[n] += r * g; }
            else                 { outL[n] += 0.5f * (l + r) * g; }

            // AudioBufferSourceNode loop semantics: wrap when reaching loopEnd.
            v.pos += v.rate * srcRatio;
            if (v.pos >= le)
                v.pos = ls + std::fmod (v.pos - le, len);
        }

        const double fileFrac = v.pos / N;
        playheadFile[(size_t) i].store ((float) (reverse ? 1.0 - fileFrac : fileFrac));
    }
}

//==============================================================================
// Library
static const char* const kBuiltInName = "snake";            // written in the sessions: never change it after a release
static const char* const kBuiltInPath = "builtin:snake";

/** The whole file as float; nullptr if `exiting`. May throw std::bad_alloc. */
static SampleData::Ptr decodeSample (juce::AudioFormatReader& reader, const std::function<bool()>& exiting)
{
    SampleData::Ptr sd = new SampleData();
    const int len = (int) reader.lengthInSamples;
    const int ch  = reader.numChannels > 1 ? 2 : 1;
    sd->buffer.setSize (ch, len);
    constexpr int chunk = 1 << 20;
    for (int pos = 0; pos < len; pos += chunk)
    {
        if (exiting()) return nullptr;
        reader.read (&sd->buffer, pos, std::min (chunk, len - pos), pos, true, ch > 1);
    }
    if (exiting()) return nullptr;
    for (int c = 0; c < ch; ++c)   // a broken float file may have NaN or infinite values: silence there
        for (auto *x = sd->buffer.getWritePointer (c), *end = x + len; x != end; ++x)
            if (! std::isfinite (*x)) *x = 0.0f;
    sd->sampleRate = reader.sampleRate > 0 ? reader.sampleRate : 44100.0;
    sd->peaks = buildPeaks (sd->buffer);
    return sd;
}

static std::unique_ptr<juce::AudioFormatReader> builtInReader (juce::AudioFormatManager& formats)
{
    return std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (
        std::make_unique<juce::MemoryInputStream> (BinaryData::snake_flac, (size_t) BinaryData::snake_flacSize, false)));
}

juce::File SlicerAudioProcessor::builtInFile()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("slicer-inside").getChildFile (kBuiltInName);
}

juce::String SlicerAudioProcessor::samplePath (const SampleData& s) { return isBuiltIn (s.file) ? juce::String (kBuiltInPath) : s.file.getFullPathName(); }

void SlicerAudioProcessor::addBuiltInSound()   // constructor: nothing else runs yet
{
    const auto reader = builtInReader (formatManager);
    if (reader == nullptr) { jassertfalse; return; }
    auto sd = decodeSample (*reader, [] { return false; });
    sd->name = kBuiltInName;
    sd->file = builtInFile();
    library.add (sd);
    activeSample = pendingSample = sd;
    activeIndex = 0;
    pendingSampleChanged = true;
}

/** Takes it off without a message and without stopping: for a state that does not have it. */
void SlicerAudioProcessor::removeBuiltInSound()
{
    int at = -1, active = -1;
    {
        const juce::ScopedLock sl (libraryLock);
        for (int i = 0; i < library.size(); ++i) if (isBuiltIn (library[i]->file)) at = i;
        if (at < 0) return;
        graveyard.add (library[at]);          // the audio thread may still play it
        library.remove (at);
        active = library.isEmpty() ? -1 : juce::jlimit (0, library.size() - 1, activeIndex > at ? activeIndex - 1 : (int) activeIndex);
        activeIndex = active;
        activeSample = active >= 0 ? library[active] : nullptr;
        const juce::SpinLock::ScopedLockType swap (sampleSwapLock);
        pendingSample = activeSample;
        pendingSampleChanged = true;
    }
    ++libraryVersion;
}

void SlicerAudioProcessor::loadSampleFiles (const juce::Array<juce::File>& files, int activateIndexAfterLoad, bool replaceLibrary)
{
    if (files.isEmpty()) return;
    ++pendingLoads;

    loaderPool.addJob ([this, files, activateIndexAfterLoad, replaceLibrary]
    {
        // The processor is being destroyed (removeAllJobs): stop between files and between chunks.
        auto exiting = [] { auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob(); return job != nullptr && job->shouldExit(); };
        int lastIndex = -1, activateLoaded = -1;
        juce::ReferenceCountedArray<SampleData> loaded;   // replaceLibrary: the new library, swapped in at the end
        for (int fi = 0; fi < files.size() && ! exiting(); ++fi)
        {
            const auto& f = files.getReference (fi);
            const auto name = f.getFileName();
            postStatus ("Loading \"" + name + juce::String::fromUTF8 ("\"\xe2\x80\xa6"));
            auto reader = isBuiltIn (f) ? builtInReader (formatManager) : std::unique_ptr<juce::AudioFormatReader> (formatManager.createReaderFor (f));
            if (reader == nullptr || reader->lengthInSamples < 2)
            {
                postStatus ("Could not read \"" + f.getFileName() + "\". Try wav, aiff, flac, mp3 or ogg.", true);
                continue;
            }
            // The whole file is decoded into memory (float): a long recording takes gigabytes, and the
            // length comes from the header, which a damaged FLAC or Ogg file can get wrong. Refuse
            // what is too long instead of trying to allocate it.
            const double fileRate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
            if ((double) reader->lengthInSamples > kMaxSampleMinutes * 60.0 * fileRate
                || reader->lengthInSamples > std::numeric_limits<int>::max())
            {
                postStatus ("\"" + f.getFileName() + "\" is too long (or damaged): samples can be up to "
                            + juce::String (kMaxSampleMinutes) + " minutes.", true);
                continue;
            }

            SampleData::Ptr sd;
            try
            {
                sd = decodeSample (*reader, exiting);
            }
            catch (const std::bad_alloc&)
            {
                postStatus ("Not enough memory to load \"" + name + "\".", true);
                continue;
            }
            if (sd == nullptr) break;   // exiting
            sd->name = name;
            sd->file = f;

            if (replaceLibrary)
            {
                loaded.add (sd);
                if (fi == activateIndexAfterLoad) activateLoaded = loaded.size() - 1;
                continue;
            }
            {
                const juce::ScopedLock sl (libraryLock);
                library.add (sd);
                lastIndex = library.size() - 1;
            }
            ++libraryVersion;
        }

        if (exiting())
        {
            --pendingLoads;
            return;
        }
        if (replaceLibrary)
        {
            // The old samples keep playing while the new ones load; then they are swapped in one go
            // (the play state is left alone, so switching sessions mid-performance does not stop).
            if (! loaded.isEmpty())
            {
                {
                    const juce::ScopedLock sl (libraryLock);
                    graveyard.addArray (library);
                    library = loaded;
                }
                ++libraryVersion;
                activateSample (activateLoaded >= 0 ? activateLoaded : 0);
            }
        }
        else if (activateIndexAfterLoad == kKeepActiveSample && lastIndex >= 0 && getActiveIndex() >= 0)
            postStatus ("\"" + files.getLast().getFileName() + "\" added to the samples.");
        else if (activateIndexAfterLoad >= 0)  activateSample (activateIndexAfterLoad);
        else if (lastIndex >= 0)               activateSample (lastIndex);
        --pendingLoads;
    });
}

void SlicerAudioProcessor::activateSample (int index)
{
    SampleData::Ptr s;
    {
        const juce::ScopedLock sl (libraryLock);
        if (juce::isPositiveAndBelow (index, library.size()))
        {
            s = library[index];
            activeIndex = index;
        }
        else
        {
            activeIndex = -1;
        }
        activeSample = s;
    }
    {
        const juce::SpinLock::ScopedLockType sl (sampleSwapLock);
        pendingSample = s;
        pendingSampleChanged = true;
    }
    ++libraryVersion;

    if (s != nullptr)
        postStatus ("\"" + s->name + "\"" + juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (s->getDurationSeconds(), 1) + " s");
    else
        postStatus ("No sample loaded.");
}

void SlicerAudioProcessor::clearLibrary()
{
    {
        const juce::ScopedLock sl (libraryLock);
        graveyard.addArray (library);
        library.clear();
        activeSample = nullptr;
        activeIndex = -1;
    }
    {
        const juce::SpinLock::ScopedLockType sl (sampleSwapLock);
        pendingSample = nullptr;
        pendingSampleChanged = true;
    }
    setParam ("play", 0.0f);
    ++libraryVersion;
}

void SlicerAudioProcessor::removeSample (int index)
{
    juce::String name;
    int newActive = -1;
    bool wasActive = false, nowEmpty = false;
    {
        const juce::ScopedLock sl (libraryLock);
        if (! juce::isPositiveAndBelow (index, library.size())) return;
        name = library[index]->name;
        graveyard.add (library[index]);      // the audio thread may still play it
        library.remove (index);
        wasActive = index == activeIndex;
        if (wasActive)            newActive = library.isEmpty() ? -1 : std::min (index, library.size() - 1);
        else if (index < activeIndex) --activeIndex;
        nowEmpty = library.isEmpty();
    }
    if (nowEmpty)                 clearLibrary();
    else if (wasActive)           activateSample (newActive);
    else                          ++libraryVersion;
    postStatus ("Deleted \"" + name + "\" from the library.");
}

juce::ReferenceCountedArray<SampleData> SlicerAudioProcessor::getLibrary() const
{
    const juce::ScopedLock sl (libraryLock);
    return library;
}

int SlicerAudioProcessor::getActiveIndex() const
{
    const juce::ScopedLock sl (libraryLock);
    return activeIndex;
}

SampleData::Ptr SlicerAudioProcessor::getActiveSample() const
{
    const juce::ScopedLock sl (libraryLock);
    return activeSample;
}

void SlicerAudioProcessor::timerCallback()
{
    // Free samples that nobody (including the audio thread) references any more.
    juce::ReferenceCountedArray<SampleData> toFree;   // freed outside the lock
    {
        const juce::ScopedLock sl (libraryLock);         // the loader thread adds to it
        for (int i = graveyard.size(); --i >= 0;)
            if (graveyard.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
                toFree.add (graveyard.removeAndReturn (i));
    }

    endRecordingsOfAnotherRate();
    checkSamplerLimit();
    refreshStateCache();
}

void SlicerAudioProcessor::refreshStateCache()
{
    juce::MemoryBlock mb;
    writeState (mb);
    const juce::ScopedLock sl (stateCacheLock);
    stateCache = std::move (mb);
}

void SlicerAudioProcessor::handleAsyncUpdate()
{
    takeNewImage();

    endRecordingsOfAnotherRate();

    juce::MemoryBlock mb;
    juce::uint32 mine;
    {
        const juce::ScopedLock sl (stateCacheLock);
        if (! hasPendingState) return;
        mb = pendingState;   // a copy: until the cache is new, getState needs it
        mine = stateCounter;
    }
    readState (mb.getData(), (int) mb.getSize());
    refreshStateCache();
    forgetPendingState (mine);
}

void SlicerAudioProcessor::forgetPendingState (juce::uint32 applied)
{
    const juce::ScopedLock sl (stateCacheLock);
    if (applied != stateCounter) return;   // another state came meanwhile, with its own async update
    hasPendingState = false;
    pendingState.reset();
}

//==============================================================================
// Background image
void SlicerAudioProcessor::setFieldImage (std::shared_ptr<const slicer::FieldImage> image, float amount, bool crop)
{
    ++imageTicket;
    ui.image = std::move (image);
    ui.imageAmount = ui.image != nullptr ? juce::jlimit (0.0f, 1.0f, amount) : ixi::BackImage::kDefaultAmount;
    ui.imageCrop = ui.image != nullptr && crop;
}

void SlicerAudioProcessor::loadFieldImage (const juce::File& file, bool fromSession)
{
    const int ticket = ++imageTicket;
    loaderPool.addJob ([this, file, ticket, fromSession]
    {
        auto image = slicer::FieldImage::fromFile (file);
        if (image == nullptr)
        {
            postStatus ("Could not read the image " + file.getFileName(), true);
            return;
        }
        {
            const juce::ScopedLock sl (newImageLock);
            newImage = std::move (image);
            newImageTicket = ticket;
            newImageFromSession = fromSession;
        }
        triggerAsyncUpdate();
    });
}

void SlicerAudioProcessor::takeNewImage()
{
    std::shared_ptr<const slicer::FieldImage> image;
    bool fromSession = false;
    {
        const juce::ScopedLock sl (newImageLock);
        fromSession = newImageFromSession;
        if (newImageTicket == imageTicket.load()) image = std::move (newImage);
        newImage = nullptr;
    }
    if (image != nullptr)
    {
        setFieldImage (image, ui.imageAmount, ui.imageCrop);
        if (! fromSession) postStatus ("Background image: " + image->name);
    }
}

void SlicerAudioProcessor::removeFieldImage()
{
    setFieldImage (nullptr, 0.0f, false);
    postStatus ("Background image removed");
}

// The first builds with background images (never released) put a copy of each image after the XML of the state: magic, count,
// then id and data of each. Still read, so that their sessions open.
static constexpr int kImagesMagic = 0x31676d49;   // "Img1"

static std::map<juce::String, juce::String> readImages (const void* state, int size)
{
    std::map<juce::String, juce::String> images;
    if (size <= 8) return images;
    const auto xmlLength = (juce::int64) juce::ByteOrder::littleEndianInt (static_cast<const char*> (state) + 4);
    if (8 + xmlLength + 1 + 8 > size) return images;
    juce::MemoryInputStream in (state, (size_t) size, false);
    in.setPosition (8 + xmlLength + 1);
    if (in.readInt() != kImagesMagic) return images;
    for (int n = in.readInt(); n > 0 && ! in.isExhausted(); --n)
    {
        const auto id = in.readString();
        images[id] = in.readString();
    }
    return images;
}

/** Gives a session of such a state the data of its image back. */
static void restoreImageData (juce::var& session, const std::map<juce::String, juce::String>& images)
{
    const auto im = session["image"];
    if (! im.isObject() || im.hasProperty ("path") || im.hasProperty ("data")) return;
    const auto it = images.find (im["id"].toString());
    if (it != images.end()) im.getDynamicObject()->setProperty ("data", it->second);
    else session.getDynamicObject()->removeProperty ("image");
}

//==============================================================================
void SlicerAudioProcessor::postStatus (const juce::String& text, bool isError)
{
    {
        const juce::ScopedLock sl (statusLock);
        statusText = text;
        statusIsError = isError;
        if (isError) newError = text;
    }
    ++statusSerial;
}

SlicerAudioProcessor::News SlicerAudioProcessor::takeNews()
{
    const juce::ScopedLock sl (statusLock);
    return { std::exchange (newError, {}), statusIsError ? juce::String() : statusText };
}

juce::String SlicerAudioProcessor::getStatus() const
{
    const juce::ScopedLock sl (statusLock);
    return statusText;
}

//==============================================================================
// Sessions
bool SlicerAudioProcessor::isSessionObject (const juce::var& v)
{
    // Sessions of other apps (e.g. Lauki) are refused: they say so in "app".
    const auto app = v.isObject() ? v["app"] : juce::var();
    if (app.isString() && ! app.toString().equalsIgnoreCase ("Slicer")) return false;
    return v.isObject() && v["boxes"].isArray() && v["nodes"].isArray();
}

juce::var SlicerAudioProcessor::snapshotSession() const
{
    using juce::var;
    auto obj = [] { return var (new juce::DynamicObject()); };
    auto set = [] (var& o, const char* k, const var& v) { o.getDynamicObject()->setProperty (k, v); };

    var s = obj();
    set (s, "app", "Slicer");
    set (s, "version", 2);
    const int n = getLayerCount();
    set (s, "layerCount", n);

    juce::Array<var> bx;
    for (int i = 0; i < n; ++i)
    {
        const auto& b = boxes[(size_t) i];
        var o = obj();
        set (o, "x", b.x.load()); set (o, "y", b.y.load()); set (o, "m", isMuted (i));
        set (o, "vx", b.vx.load()); set (o, "vy", b.vy.load());
        if ((size_t) i < ui.layerColours.size()) set (o, "color", toHex (ui.layerColours[(size_t) i]));   // native-only
        bx.add (o);
    }
    set (s, "boxes", bx);

    juce::Array<var> nodes, locks;
    for (int i = 0; i < 3; ++i)
    {
        var o = obj();
        set (o, "x", i == 2 ? greyXToSession (getModelParams()) : (double) getParam (nodeXId (i))); set (o, "y", getParam (nodeYId (i)));
        set (o, "vx", nodeVel[i][0]); set (o, "vy", nodeVel[i][1]);
        nodes.add (o);
        var l = obj();
        set (l, "x", ui.locks[i][0]); set (l, "y", ui.locks[i][1]);
        locks.add (l);
    }
    set (s, "nodes", nodes);
    set (s, "lockNodeAxes", locks);

    var clip = obj();
    set (clip, "start", getParam ("clipStart")); set (clip, "end", getParam ("clipEnd"));
    set (s, "clip", clip);

    var pitch = obj();
    set (pitch, "b", (int) std::round (getParam ("pitchMin")));
    set (pitch, "c", 0);
    set (pitch, "t", (int) std::round (getParam ("pitchMax")));
    set (pitch, "micro", micro.load());
    set (s, "pitch", pitch);

    set (s, "reverse",   getParam ("reverse") > 0.5f);
    set (s, "invertPan", getParam ("invertPan") > 0.5f);
    set (s, "bounce",    getParam ("bounce") > 0.5f);
    var autoObj = obj();
    set (autoObj, "box", getParam ("boxSpeed"));
    set (s, "auto", autoObj);
    const float db = getParam ("masterDb");
    set (s, "master", dbToGain (db));
    set (s, "masterDb", db);
    set (s, "limiter", getParam ("limiter") > 0.5f);              // native-only
    set (s, "bgColor", toHex (ui.background));
    const auto mpNow = getModelParams();
    static const char* gridIds[] = { "off", "cents", "scale", "harmonic" };
    set (s, "snapGrid", mpNow.grid == PitchGrid::Cents);          // the web app's cent snap
    set (s, "pitchGrid", gridIds[(int) mpNow.grid]);              // native-only
    set (s, "scale", kScales[mpNow.scale].id);
    set (s, "guides", ui.guides);
    if (ui.image != nullptr)
    {
        var im = obj();                                           // a link, like the samples (ixi-juce-guide §3)
        if (ui.image->data.isEmpty()) set (im, "path", ui.image->path);
        else                          set (im, "data", ui.image->data);   // from an old session: it keeps its copy
        set (im, "name", ui.image->name);
        set (im, "amount", ui.imageAmount);
        set (im, "fit", ui.imageCrop ? "crop" : "stretch");
        set (s, "image", im);
    }

    // native-only: the loaded samples (the web version can't reopen local files by path)
    juce::Array<var> samples;
    for (auto* sd : getLibrary())
    {
        var o = obj();
        set (o, "path", samplePath (*sd));
        set (o, "name", sd->file.getFileName());
        samples.add (o);
    }
    set (s, "samples", samples);
    set (s, "activeSample", getActiveIndex());
    return s;
}

bool SlicerAudioProcessor::applySession (const juce::var& o, const juce::File& sessionFile)
{
    if (! isSessionObject (o)) return false;

    const auto* boxArr = o["boxes"].getArray();
    const int count = isNumber (o["layerCount"]) ? clampv ((int) std::round ((double) o["layerCount"]), kMinLayers, kMaxLayers)
                                                 : clampv (boxArr->size() > 0 ? boxArr->size() : kMaxLayers, kMinLayers, kMaxLayers);

    // Mark the count as built first so the "layers" listener doesn't reset the boxes to defaults.
    builtLayerCount.store (count);
    setParam ("layers", (float) count);
    rebuildBoxes (count, boxArr);
    for (int i = 0; i < kMaxLayers; ++i)
    {
        const bool m = i < boxArr->size() && (bool) (*boxArr)[i]["m"];
        setParam (muteId (i), m ? 1.0f : 0.0f);
    }

    if (const auto* nodes = o["nodes"].getArray())
        for (int i = 0; i < std::min (3, nodes->size()); ++i)
        {
            const auto& n = (*nodes)[i];
            if (isNumber (n["x"])) setParam (nodeXId (i), (float) (i == 2 ? greyXFromSession ((double) n["x"], count) : clampv ((double) n["x"], 0.0, 1.0)));
            if (isNumber (n["y"])) setParam (nodeYId (i), (float) clampv ((double) n["y"], 0.0, 1.0));
            if (isNumber (n["vx"])) nodeVel[i][0] = (float) (double) n["vx"];
            if (isNumber (n["vy"])) nodeVel[i][1] = (float) (double) n["vy"];
        }

    if (const auto* locks = o["lockNodeAxes"].getArray())
        for (int i = 0; i < std::min (3, locks->size()); ++i)
            if ((*locks)[i].isObject())
            {
                ui.locks[i][0] = (bool) (*locks)[i]["x"];
                ui.locks[i][1] = (bool) (*locks)[i]["y"];
            }

    const auto clip = o["clip"];
    if (isNumber (clip["start"]) && isNumber (clip["end"]))
    {
        const double cs = clampv ((double) clip["start"], 0.0, 1.0 - kMinClipSpan);
        const double ce = clampv ((double) clip["end"], cs + kMinClipSpan, 1.0);
        setParam ("clipStart", (float) cs);
        setParam ("clipEnd", (float) ce);
    }

    const auto pitch = o["pitch"];
    if (pitch.isObject())
    {
        if (isNumber (pitch["b"])) setParam ("pitchMin", (float) clampv (std::round ((double) pitch["b"]), -36.0, 36.0));
        if (isNumber (pitch["t"])) setParam ("pitchMax", (float) clampv (std::round ((double) pitch["t"]), -36.0, 36.0));
        if (pitch["micro"].isBool()) micro.store ((bool) pitch["micro"]);
    }

    auto setBool = [this, &o] (const char* key, const char* param)
    {
        if (o[key].isBool()) setParam (param, (bool) o[key] ? 1.0f : 0.0f);
    };
    setBool ("reverse", "reverse");
    setBool ("invertPan", "invertPan");
    setBool ("bounce", "bounce");
    setParam ("limiter", o["limiter"].isBool() && ! (bool) o["limiter"] ? 0.0f : 1.0f);   // a session without it: on
    {
        static const char* gridIds[] = { "off", "cents", "scale", "harmonic" };
        int grid = -1;
        if (o["pitchGrid"].isString())
            for (int g = 0; g < 4; ++g)
                if (o["pitchGrid"].toString() == gridIds[g]) grid = g;
        if (grid < 0 && o["snapGrid"].isBool()) grid = (bool) o["snapGrid"] ? 1 : 0;   // web / older sessions
        if (grid >= 0) setParam ("pitchGrid", (float) grid);
        if (o["scale"].isString())
            for (int i = 0; i < kNumScales; ++i)
                if (o["scale"].toString() == kScales[i].id) setParam ("scale", (float) i);
    }

    if (isNumber (o["auto"]["box"])) setParam ("boxSpeed", (float) clampv ((double) o["auto"]["box"], 0.0, 1.0));
    if (isNumber (o["masterDb"]))     setParam ("masterDb", (float) clampv ((double) o["masterDb"], -60.0, 6.0));
    else if (isNumber (o["master"]))  setParam ("masterDb", gainToDb ((float) (double) o["master"]));

    fromHex (o["bgColor"], ui.background);
    if (o["guides"].isBool()) ui.guides = (bool) o["guides"];

    regenerateLayerColours();             // for the layers without a colour: presets and older sessions
    for (int i = 0; i < std::min (boxArr->size(), kMaxLayers); ++i)
        fromHex (boxArr->getReference (i)["color"], ui.layerColours[(size_t) i]);
    requestRestart();
    applySessionSamples (o, sessionFile);

    applySessionImage (o, sessionFile);
    return true;
}

void SlicerAudioProcessor::applySessionImage (const juce::var& o, const juce::File& sessionFile)
{
    using slicer::FieldImage;
    const auto im = o["image"];
    if (! im.isObject() && ! o.hasProperty ("samples")) return;      // a preset: the user's image stays (ixi-juce-guide §5)
    if (! im.isObject()) { setFieldImage (nullptr, 0.0f, false); return; }
    const float amount = isNumber (im["amount"]) ? (float) (double) im["amount"] : ixi::BackImage::kDefaultAmount;
    const bool crop = im["fit"].toString() == "crop";

    if (const auto data = im["data"].toString(); data.isNotEmpty() && im["path"].toString().isEmpty())
    {
        const auto copy = ui.image != nullptr && ui.image->data == data ? ui.image : FieldImage::fromData (im["name"].toString(), data);
        if (copy == nullptr) lastMissingSamples.add (im["name"].toString());
        setFieldImage (copy, amount, crop);
        return;
    }
    juce::String name;
    const auto file = ixi::SessionStore::resolveFile (im, sessionFile, name);
    if (file == juce::File())
    {
        // the link stays, so that saving again does not lose it
        if (name.isNotEmpty()) lastMissingSamples.add (name);
        setFieldImage (name.isNotEmpty() ? FieldImage::link (name, im["path"].toString()) : nullptr, amount, crop);
        return;
    }
    if (ui.image != nullptr && ui.image->image.isValid() && ui.image->id == FieldImage::idOf (file))
    {
        setFieldImage (ui.image, amount, crop);      // already there: switching sessions stays instant
        return;
    }
    setFieldImage (FieldImage::link (file.getFileName(), file.getFullPathName()), amount, crop);
    loadFieldImage (file, true);
}

void SlicerAudioProcessor::applySessionSamples (const juce::var& o, const juce::File& sessionFile)
{
    // as ixi::SessionStore::resolveSamples, with the sound inside the app
    int activate = -1;
    juce::Array<juce::File> files;
    lastMissingSamples.clear();
    const auto list = o["samples"];   // keep the var alive while iterating
    if (const auto* arr = list.getArray())
        for (int i = 0; i < arr->size(); ++i)
        {
            juce::String name;
            const auto f = (*arr)[i]["path"].toString() == kBuiltInPath ? builtInFile() : ixi::SessionStore::resolveFile ((*arr)[i], sessionFile, name);
            if (f == juce::File()) { if (name.isNotEmpty()) lastMissingSamples.add (name); continue; }
            if (i == (int) o.getProperty ("activeSample", 0)) activate = files.size();
            files.add (f);
        }
    if (activate < 0) activate = 0;
    if (files.isEmpty())
        return;                                   // e.g. web sessions: keep the current samples

    // Same files already loaded: just pick the active one, so switching sessions stays instant.
    const auto lib = getLibrary();
    bool same = ! isLoadingSamples() && lib.size() == files.size();
    for (int i = 0; same && i < files.size(); ++i)
        same = lib[i]->file == files[i];
    if (same)
    {
        if (getActiveIndex() != activate) activateSample (activate);
        return;
    }
    loadSampleFiles (files, activate, true);   // replaces the library once loaded; keeps playing / stopped
}

void SlicerAudioProcessor::resetToDefaults()
{
    auto* layersParam = apvts.getParameter ("layers");
    const int defaultLayers = clampv ((int) std::round (layersParam->convertFrom0to1 (layersParam->getDefaultValue())),
                                      kMinLayers, kMaxLayers);
    builtLayerCount.store (defaultLayers);       // the boxes are rebuilt below, not by the listener

    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID() != "play")
            {
                rp->beginChangeGesture();
                rp->setValueNotifyingHost (rp->getDefaultValue());
                rp->endChangeGesture();
            }

    ui = UiState{};
    ++imageTicket;
    micro.store (true);
    rebuildBoxes (defaultLayers, nullptr);
    regenerateLayerColours();
    requestRestart();
}

//==============================================================================
// Recording
juce::String SlicerAudioProcessor::makeWavFileName (juce::Time t)
{
    return "slicer_" + t.formatted ("%Y_%m_%d_%H_%M_%S") + ".wav";
}

bool SlicerAudioProcessor::startRecording (juce::String* error)
{
    auto fail = [error] (const juce::String& why) { if (error != nullptr) *error = why; return false; };
    if (isRecording()) return fail ("already recording");

    const auto dir = recordDir != juce::File() ? recordDir
                                               : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Slicer");
    if (! dir.createDirectory())
        return fail ("cannot create " + dir.getFullPathName());
    recordingFile = dir.getChildFile (makeWavFileName (juce::Time::getCurrentTime())).getNonexistentSibling();

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (recordingFile);
    if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return fail ("cannot write " + recordingFile.getFullPathName());

    // 24-bit stereo, same as Lauki (ixi-juce-guide §3)
    const double rate = hostSampleRate;
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                   .withSampleRate (rate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));
    if (writer == nullptr)
        return fail ("cannot create the WAV writer");

    auto tw = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), writerThread, 65536);
    {
        const juce::SpinLock::ScopedLockType lock (writerLock);
        threadedWriter = std::move (tw);
    }
    recordedFrames = 0;
    recordingRate = rate;
    recording = true;
    return true;
}

juce::int64 SlicerAudioProcessor::stopRecording()
{
    const bool wasRecording = recording.exchange (false);
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> old;
    {
        const juce::SpinLock::ScopedLockType lock (writerLock);
        old = std::move (threadedWriter);
    }
    old.reset();   // flushes and closes the file
    const auto frames = recordedFrames.load();
    if (wasRecording && frames == 0)
        recordingFile.deleteFile();   // e.g. the audio engine was suspended: no empty WAV left behind
    return frames;
}

//==============================================================================
// SAMPLING card
juce::File SlicerAudioProcessor::recordingsFolder() const
{
    if (recordingsDir != juce::File()) return recordingsDir;
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Slicer").getChildFile ("recordings");
}

juce::File SlicerAudioProcessor::nextRecordingFile() const
{
    // rec-001.wav, rec-002.wav...: one more than the highest number in the folder
    int highest = 0;
    for (const auto& f : recordingsFolder().findChildFiles (juce::File::findFiles, false, "rec-*.wav"))
        highest = std::max (highest, f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("rec-", false, false).getIntValue());
    return recordingsFolder().getChildFile ("rec-" + juce::String (highest + 1).paddedLeft ('0', 3) + ".wav").getNonexistentSibling();
}

void SlicerAudioProcessor::setRecSource (slicer::RecSource src)
{
    if (isSamplerActive()) return;
    recorder.source = juce::jlimit (0, slicer::kNumRecSources - 1, (int) src);
    ++samplerVersion;
}

void SlicerAudioProcessor::setRecThresholdDb (float db)
{
    recorder.thresholdDb = juce::jlimit (slicer::kRecThresholdOff, 0.0f, db);
    ++samplerVersion;
}

void SlicerAudioProcessor::setRecGainDb (float db)
{
    recorder.gainDb[(int) recSource()] = juce::jlimit (slicer::kRecGainMinDb, slicer::kRecGainMaxDb, std::round (db * 10.0f) / 10.0f);
    ++samplerVersion;
}

void SlicerAudioProcessor::toggleSampler()
{
    if (isSamplerActive()) stopSampler(); else startSampler();
}

void SlicerAudioProcessor::startSampler()
{
    using slicer::RecSource;
    const auto src = recSource();
    if (src != RecSource::Output && recorder.numInputs() == 0)
    {
        const juce::String msg ("No audio input: enable one in Options > Audio/MIDI Settings (in a plugin, give Slicer an input in the host)");
        if (src != RecSource::InputPlusOutput) { postStatus (msg + ", or sample the Slicer output.", true); return; }
        postStatus (msg + ": sampling the Slicer output only.");
    }
    juce::String error;
    if (! recorder.start (nextRecordingFile(), error)) { postStatus ("Cannot sample: " + error + ".", true); return; }
    ++samplerVersion;
}

void SlicerAudioProcessor::stopSampler (bool rateChanged)
{
    const bool wasWaiting = recorder.getState() == slicer::SampleRecorder::State::Waiting;
    const juce::File f = recorder.stop();
    ++samplerVersion;
    if (f.existsAsFile())
        // added to the library like a loaded file; made the active sample if the card says so
        loadSampleFiles ({ f }, recMakeActive ? -1 : kKeepActiveSample);
    else if (wasWaiting && ! rateChanged)
        postStatus ("Nothing recorded: the signal never reached the Start at level.");
}

/** The sound card or the project changed: what is being recorded ends there, or the file would go on at another pitch (ixi-juce-guide §6). */
void SlicerAudioProcessor::endRecordingsOfAnotherRate()
{
    const bool sampler = recorder.rateChanged();
    const bool wav = isRecording() && ! juce::exactlyEqual (recordingRate.load(), hostSampleRate.load());
    if (! sampler && ! wav) return;
    juce::String msg = juce::String (sampler && wav ? "Sampling and Rec WAV" : sampler ? "Sampling" : "Rec WAV") + " stopped: the sample rate changed.";
    if (sampler) stopSampler (true);
    if (wav && stopRecording() > 0) msg << " Saved: " << getRecordingFile().getFileName() << ".";
    postStatus (msg, true);
}

void SlicerAudioProcessor::checkSamplerLimit()
{
    if (recorder.reachedLimit() && isSamplerActive())
    {
        stopSampler();
        postStatus ("Sampling stopped at the " + juce::String ((int) slicer::kRecMaxSeconds) + " s limit.");
    }
}

//==============================================================================
// Plugin state = session JSON + sample library file paths
static const char* const kFoldIds[] = { "openSamples", "openLayers", "openSampling", "openSessions", "openSettings" };   // FoldCard order

void SlicerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    const auto mmLock = ixi::TimedMessageLock::ifNeeded();
    if (mmLock == nullptr || mmLock->isLocked())
    {
        {
            // A setState that is still waiting for the message thread is the newest state.
            const juce::ScopedLock sl (stateCacheLock);
            if (hasPendingState) { destData = pendingState; return; }
        }
        writeState (destData);
        return;
    }
    const juce::ScopedLock sl (stateCacheLock);
    destData = hasPendingState ? pendingState : stateCache;
}

void SlicerAudioProcessor::writeState (juce::MemoryBlock& destData)
{
    juce::ValueTree state ("SlicerState");
    state.setProperty ("version", 2, nullptr);
    state.setProperty ("session", juce::JSON::toString (snapshotSession(), true), nullptr);   // includes the samples

    // version 1 keys, so older builds still find their samples
    juce::StringArray paths;
    for (auto* s : getLibrary())
        paths.add (samplePath (*s));
    state.setProperty ("samples", paths.joinIntoString ("\n"), nullptr);
    state.setProperty ("activeSample", getActiveIndex(), nullptr);
    // SAMPLING card settings: plugin state only, not sessions (same as Lauki)
    state.setProperty ("recSource", slicer::kRecSourceIds[(int) recSource()], nullptr);
    state.setProperty ("recThreshold", recThresholdDb(), nullptr);
    for (int i = 0; i < slicer::kNumRecSources; ++i)
        state.setProperty ("recGain_" + juce::String (slicer::kRecSourceIds[i]), recorder.gainDb[i].load(), nullptr);
    state.setProperty ("recMakeActive", recMakeActive, nullptr);
    for (int i = 0; i < kNumFoldCards; ++i)
        state.setProperty (kFoldIds[i], cardOpen[(size_t) i], nullptr);
    if (! cardOrder.isEmpty()) state.setProperty ("cardOrder", cardOrder.joinIntoString (","), nullptr);

    store.toState (state);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SlicerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto mmLock = ixi::TimedMessageLock::ifNeeded();
    if (mmLock == nullptr || mmLock->isLocked())
    {
        juce::uint32 mine;
        {
            // pending while it is applied, here too: another thread that asks meanwhile must not get the old cache
            const juce::ScopedLock sl (stateCacheLock);
            mine = ++stateCounter;
            pendingState.replaceAll (data, (size_t) sizeInBytes);
            hasPendingState = true;
        }
        readState (data, sizeInBytes);
        refreshStateCache();
        forgetPendingState (mine);
        return;
    }
    {
        const juce::ScopedLock sl (stateCacheLock);
        ++stateCounter;
        pendingState.replaceAll (data, (size_t) sizeInBytes);
        hasPendingState = true;
    }
    triggerAsyncUpdate();
}

void SlicerAudioProcessor::readState (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.hasType ("SlicerState")) return;

    const auto images = readImages (data, sizeInBytes);
    auto session = juce::JSON::parse (state["session"].toString());
    restoreImageData (session, images);
    if (isSessionObject (session) && ! session.hasProperty ("samples") && state.hasProperty ("samples"))
    {
        // version 1 state: the samples were stored next to the session
        juce::Array<juce::var> list;
        for (auto& p : juce::StringArray::fromLines (state["samples"].toString()))
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("path", p);
            list.add (juce::var (o));
        }
        session.getDynamicObject()->setProperty ("samples", list);
        session.getDynamicObject()->setProperty ("activeSample", (int) state.getProperty ("activeSample", 0));
    }
    {
        // the sound inside the app is only for the first start: a state without it (deleted, or older) does not get it
        bool has = false;
        const auto list = session["samples"];
        if (const auto* arr = list.getArray()) for (const auto& e : *arr) has = has || e["path"].toString() == kBuiltInPath;
        if (! has) removeBuiltInSound();
    }
    applySession (session);

    if (! isSamplerActive())
    {
        const auto id = state.getProperty ("recSource", slicer::kRecSourceIds[(int) slicer::RecSource::Input12]).toString();
        for (int i = 0; i < slicer::kNumRecSources; ++i)
            if (id == slicer::kRecSourceIds[i]) recorder.source = i;
    }
    recorder.thresholdDb = juce::jlimit (slicer::kRecThresholdOff, 0.0f,
                                         (float) (double) state.getProperty ("recThreshold", slicer::kRecThresholdOff));
    for (int i = 0; i < slicer::kNumRecSources; ++i)
        recorder.gainDb[i] = juce::jlimit (slicer::kRecGainMinDb, slicer::kRecGainMaxDb,
                                           (float) (double) state.getProperty ("recGain_" + juce::String (slicer::kRecSourceIds[i]),
                                                                               slicer::kRecGainDefaultDb[i]));
    recMakeActive = (bool) state.getProperty ("recMakeActive", true);
    for (int i = 0; i < kNumFoldCards; ++i)
        cardOpen[(size_t) i] = (bool) state.getProperty (kFoldIds[i], kFirstOpen[(size_t) i]);
    cardOrder = juce::StringArray::fromTokens (state.getProperty ("cardOrder").toString(), ",", {});
    ++samplerVersion;

    if (state.hasProperty ("sessions"))
    {
        if (! images.empty())
        {
            auto list = juce::JSON::parse (state["sessions"].toString());
            if (auto* items = list.getArray())
                for (auto& item : *items)
                    if (auto stored = item["data"]; stored.isObject()) restoreImageData (stored, images);   // the same object as in the list
            state.setProperty ("sessions", juce::JSON::toString (list, true), nullptr);
        }
        store.fromState (state);
        ++sessionsVersion;
    }
}

//==============================================================================
juce::AudioProcessorEditor* SlicerAudioProcessor::createEditor()
{
    return new SlicerAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SlicerAudioProcessor();
}
