// SPDX-License-Identifier: GPL-3.0-or-later
// ixi audio template — Standalone on Linux with JACK (jackd, or PipeWire's pipewire-jack): the sound card of the system, until the user chooses one.
#pragma once

#include <JuceHeader.h>

#if JUCE_LINUX && JUCE_JACK
namespace ixi
{
/** Call it after making the StandalonePluginHolder, at every start.

    The first time on a machine (also over a setup saved by an older version), if a JACK server answers, the app moves to it: it is one client in qpwgraph,
    Helvum or Carla. PipeWire gives the default device of the system first in the list, and JUCE takes the first one. That one was saved as if the user had
    chosen it, so the app stayed for ever with the card that was the default that day (found by the owner in StockSynth, Dec 2026). Now what the app sets by
    itself is saved apart too: while the setup is still that one, each start takes the default of that moment. Another device or other channels in
    Audio/MIDI Settings make it the user's, and it is not touched any more. No server: ALSA, as JUCE does.

    The input is the default microphone. JACK's list of sources has too what the computer plays (monitors, other apps, and this app's own ALSA client, which
    JUCE has just opened): only devices that capture count, and with none there is no input. `numInputs`: those that the app declares, 0 for
    an app without inputs. */
inline void useSystemSoundCard (juce::AudioDeviceManager& dm, juce::PropertiesFile& settings, int numInputs)
{
    const bool first = ! settings.getBoolValue ("jackChecked", false);
    const auto saved = settings.getXmlValue ("audioSetup"), ours = settings.getXmlValue ("audioSetupByApp");
    auto sameCard = [] (const juce::XmlElement* a, const juce::XmlElement* b)   // the rest (MIDI, the server's rate and buffer) may change by itself
    {
        if (a == nullptr || b == nullptr) return false;
        for (auto* k : { "deviceType", "audioOutputDeviceName", "audioInputDeviceName", "audioDeviceInChans", "audioDeviceOutChans" })
            if (a->getStringAttribute (k) != b->getStringAttribute (k)) return false;
        return true;
    };
    if (! first && ! sameCard (saved.get(), ours.get())) return;   // the user's
    settings.setValue ("jackChecked", true);

    for (auto* type : dm.getAvailableDeviceTypes())
    {
        if (type->getTypeName() != "JACK") continue;
        type->scanForDevices();   // never starts a server
        // The first device of the list with ports of that name: "playback_FL" / "capture_FL" in PipeWire, "playback_1" / "capture_1" in jackd.
        auto firstWith = [type] (bool input, const char* port)
        {
            for (const auto& name : type->getDeviceNames (input))
                if (const std::unique_ptr<juce::AudioIODevice> d { type->createDevice (input ? juce::String() : name, input ? name : juce::String()) })
                    for (const auto& channel : input ? d->getInputChannelNames() : d->getOutputChannelNames())
                        if (channel.startsWith (port)) return name;
            return juce::String();
        };
        if (type->getDeviceNames (false).isEmpty()) break;
        auto out = firstWith (false, "playback_");
        if (out.isEmpty()) out = type->getDeviceNames (false)[0];
        const auto in = numInputs > 0 ? firstWith (true, "capture_") : juce::String();
        const bool already = dm.getCurrentAudioDeviceType() == "JACK";
        if (! already) dm.setCurrentAudioDeviceType ("JACK", true);
        auto setup = dm.getAudioDeviceSetup();
        if (! first && already && dm.getCurrentAudioDevice() != nullptr && setup.outputDeviceName == out && setup.inputDeviceName == in) break;
        setup.outputDeviceName = out;
        setup.inputDeviceName = in;
        setup.useDefaultInputChannels = setup.useDefaultOutputChannels = true;
        dm.setAudioDeviceSetup (setup, true);
        const auto now = dm.createStateXml();   // at once, in case this run does not quit cleanly
        settings.setValue ("audioSetup", now.get());
        settings.setValue ("audioSetupByApp", now.get());
        break;
    }
    settings.saveIfNeeded();
}
} // namespace ixi
#endif
