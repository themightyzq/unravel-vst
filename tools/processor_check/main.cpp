// unravel_processor_check: drives the real UnravelAudioProcessor with no editor (ctest
// ProcessorBehaviour). Each section is one promise the 1.7.0 re-release makes:
//
//   1. Host bypass and the Bypass parameter both keep the reported 2048-sample delay, so a
//      bypassed track stays lined up with the rest of the session (House: "host bypass keeps the
//      plugin's delay"). Block sizes 64, 333 (not a power of two) and 1024.
//   2. After a host reset() no old audio comes out: loud tone in, reset, then
//      silence in -> silence out, from the very first sample. Also checked from the bypassed path.
//   3. Leaving bypass lets no old audio out: tone, bypass, a second of silence, un-bypass.
//   4. The A/B slots survive a session save and reload, and a 1.6.0-style session (no slots) still
//      loads with slot A active (N8).
//   5. Loading a preset, built-in or user, is ONE undo step that leaves earlier edits alone (N4).
//   6. The resting-display ActivityFlag counts loud blocks and ignores silent ones.
//
// UNRAVEL_PRESET_DIR (ctest ENVIRONMENT) keeps user presets in a throwaway folder; the update
// switches are set below too, although nothing here opens an editor.

#include "PluginProcessor.h"
#include "Presets/BuiltInPresets.h"
#include "Presets/UserPresets.h"
#include "Parameters/ParameterDefinitions.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

// POSIX setenv, or its Windows equivalent (the tools build on every CI platform).
static void setTestEnv (const char* name, const char* value, int)
{
   #if JUCE_WINDOWS
    _putenv_s (name, value);
   #else
    setenv (name, value, 1);
   #endif
}


namespace
{
    int failures = 0;

    void check (bool condition, const juce::String& what)
    {
        std::cout << (condition ? "pass: " : "FAIL: ") << what << std::endl;
        if (! condition)
            ++failures;
    }

    constexpr double kRate = 48000.0;
    constexpr int kLatency = 2048;

    float plain (UnravelAudioProcessor& p, const juce::String& id)
    {
        return p.getAPVTS().getRawParameterValue (id)->load();
    }

    void setPlain (UnravelAudioProcessor& p, const juce::String& id, float value)
    {
        auto* param = p.getAPVTS().getParameter (id);
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (value));
        param->endChangeGesture();
    }

    enum class Route { Process, HostBypass };

    // Runs `total` samples of `source(n)` through the processor in blocks of `block`, returning
    // channel 0 of the output.
    template <typename Source>
    std::vector<float> run (UnravelAudioProcessor& p, int total, int block, Source&& source,
                            Route route = Route::Process, long startSample = 0)
    {
        std::vector<float> out;
        out.reserve ((size_t) total);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        for (int done = 0; done < total; done += block)
        {
            const int n = juce::jmin (block, total - done);
            juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 2, n);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    view.setSample (ch, i, source (startSample + done + i));
            if (route == Route::HostBypass)
                p.processBlockBypassed (view, midi);
            else
                p.processBlock (view, midi);
            for (int i = 0; i < n; ++i)
                out.push_back (view.getSample (0, i));
        }
        return out;
    }

    float peakOf (const std::vector<float>& v, size_t from = 0, size_t to = SIZE_MAX)
    {
        float peak = 0.0f;
        for (size_t i = from; i < juce::jmin (to, v.size()); ++i)
            peak = juce::jmax (peak, std::abs (v[i]));
        return peak;
    }

    auto tone = [] (long n) { return 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * (double) n / kRate); };
    auto silence = [] (long) { return 0.0f; };

    // Non-unity gains, so the STFT reconstruction (not the bit-perfect delay line) makes the
    // output and its rings hold real old audio.
    void makeItProcess (UnravelAudioProcessor& p)
    {
        setPlain (p, ParameterIDs::noisyGain, -6.0f);
        setPlain (p, ParameterIDs::transientGain, -3.0f);
    }

    // ---- 1 ----------------------------------------------------------------------------
    void bypassKeepsDelay()
    {
        for (const int block : { 64, 333, 1024 })
            for (const bool hostRoute : { true, false })
            {
                UnravelAudioProcessor p;
                p.prepareToPlay (kRate, block);
                check (p.getLatencySamples() == kLatency,
                       "reported delay is " + juce::String (kLatency) + " samples (got " + juce::String (p.getLatencySamples()) + ")");
                if (! hostRoute)
                    setPlain (p, ParameterIDs::bypass, 1.0f);

                const int impulseAt = 100;
                auto out = run (p, 8192, block, [=] (long n) { return n == impulseAt ? 1.0f : 0.0f; },
                                hostRoute ? Route::HostBypass : Route::Process);

                size_t peakIndex = 0;
                for (size_t i = 0; i < out.size(); ++i)
                    if (std::abs (out[i]) > std::abs (out[peakIndex]))
                        peakIndex = i;

                const juce::String what = juce::String (hostRoute ? "host bypass" : "Bypass parameter")
                                        + " at block " + juce::String (block);
                check ((int) peakIndex == impulseAt + kLatency && std::abs (out[peakIndex] - 1.0f) < 1.0e-6f,
                       what + ": impulse comes out exactly " + juce::String (kLatency) + " samples late (got "
                           + juce::String ((int) peakIndex - impulseAt) + ", height " + juce::String (out[peakIndex]) + ")");
            }
    }

    // ---- 2 ----------------------------------------------------------------------------
    void resetClearsOldAudio()
    {
        for (const auto route : { Route::Process, Route::HostBypass })
        {
            UnravelAudioProcessor p;
            p.prepareToPlay (kRate, 512);
            makeItProcess (p);
            run (p, 48000, 512, tone, route);
            p.reset();
            auto after = run (p, 8192, 512, silence, route);
            const auto peak = peakOf (after);
            check (peak < 1.0e-6f,
                   juce::String (route == Route::Process ? "processing" : "host-bypassed")
                       + ": after reset(), silence in gives silence out (peak " + juce::String (peak, 8) + ")");
        }

        // Reset must not change the delay: an impulse after reset still lands 2048 late.
        UnravelAudioProcessor p;
        p.prepareToPlay (kRate, 256);
        run (p, 4096, 256, tone);
        p.reset();
        auto out = run (p, 8192, 256, [] (long n) { return n == 10 ? 1.0f : 0.0f; });
        size_t peakIndex = 0;
        for (size_t i = 0; i < out.size(); ++i)
            if (std::abs (out[i]) > std::abs (out[peakIndex]))
                peakIndex = i;
        check ((int) peakIndex == 10 + kLatency, "after reset() the delay is still " + juce::String (kLatency)
                                                     + " samples (got " + juce::String ((int) peakIndex - 10) + ")");
    }

    // ---- 3 ----------------------------------------------------------------------------
    void leavingBypassIsClean()
    {
        UnravelAudioProcessor p;
        p.prepareToPlay (kRate, 512);
        makeItProcess (p);
        run (p, 48000, 512, tone);
        setPlain (p, ParameterIDs::bypass, 1.0f);
        run (p, 48000, 512, silence);
        setPlain (p, ParameterIDs::bypass, 0.0f);
        auto after = run (p, 8192, 512, silence);
        const auto peak = peakOf (after);
        check (peak < 1.0e-6f, "leaving bypass after a second of silence lets no old tone out (peak "
                                   + juce::String (peak, 8) + ")");
    }

    // ---- 4 ----------------------------------------------------------------------------
    void abSurvivesSession()
    {
        UnravelAudioProcessor p;
        setPlain (p, ParameterIDs::separation, 30.0f);
        p.toggleAB();                                     // A stores 30; B starts as a copy
        setPlain (p, ParameterIDs::separation, 70.0f);    // B now 70

        juce::MemoryBlock saved;
        p.getStateInformation (saved);

        UnravelAudioProcessor reopened;
        reopened.setStateInformation (saved.getData(), (int) saved.getSize());
        check (reopened.isSlotB(), "reopened session is on slot B, as saved");
        check (std::abs (plain (reopened, ParameterIDs::separation) - 70.0f) < 0.01f, "reopened slot B has separation 70");
        check (! reopened.getAPVTS().state.getChildWithName ("ABSlots").isValid(),
               "the slots are not left inside the live state (so presets never carry them)");
        reopened.toggleAB();
        check (! reopened.isSlotB() && std::abs (plain (reopened, ParameterIDs::separation) - 30.0f) < 0.01f,
               "switching to A after reopening recalls A's separation 30 (got "
                   + juce::String (plain (reopened, ParameterIDs::separation)) + ")");

        // A second save/reload round keeps them too (slots do not nest or grow).
        juce::MemoryBlock again;
        reopened.getStateInformation (again);
        auto xml = juce::AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize());
        int abNodes = 0;
        if (xml != nullptr)
            for (auto* e : xml->getChildIterator())
                if (e->hasTagName ("ABSlots"))
                    ++abNodes;
        check (abNodes == 1, "a saved session holds exactly one ABSlots node (found " + juce::String (abNodes) + ")");
        bool nested = false;
        if (xml != nullptr)
            if (auto* ab = xml->getChildByName ("ABSlots"))
                for (auto* holder : ab->getChildIterator())
                    if (auto* slot = holder->getFirstChildElement())
                        nested = nested || slot->getChildByName ("ABSlots") != nullptr;
        check (! nested, "slots saved inside a session hold no slots of their own");

        // A 1.7.0 session that went through 1.6.0 and back: 1.6.0 kept the ABSlots node inside
        // its live state and copied it into its slots, then saved its own (stale) node first.
        {
            juce::MemoryBlock fresh;
            p.getStateInformation (fresh);   // p: slot B active, separation 70; A holds 30
            auto freshXml = juce::AudioProcessor::getXmlFromBinary (fresh.getData(), (int) fresh.getSize());
            auto tree = juce::ValueTree::fromXml (*freshXml);
            auto good = tree.getChildWithName ("ABSlots").createCopy();
            juce::ValueTree stale ("ABSlots");
            stale.setProperty ("active", "A", nullptr);
            juce::ValueTree staleA ("A");
            auto nestedSlot = tree.createCopy();          // a slot that itself holds an ABSlots
            staleA.appendChild (nestedSlot, nullptr);
            stale.appendChild (staleA, nullptr);
            tree.removeChild (tree.getChildWithName ("ABSlots"), nullptr);
            tree.appendChild (stale, nullptr);            // stale one first ...
            tree.appendChild (good, nullptr);             // ... the real save last
            juce::MemoryBlock mixed;
            juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), mixed);

            UnravelAudioProcessor roundTrip;
            roundTrip.setStateInformation (mixed.getData(), (int) mixed.getSize());
            check (roundTrip.isSlotB(), "after a 1.6.0 round trip the last-saved slots win (slot B active)");
            check (! roundTrip.getAPVTS().state.getChildWithName ("ABSlots").isValid(),
                   "after a 1.6.0 round trip no ABSlots is left in the live state");
            roundTrip.toggleAB();
            check (std::abs (plain (roundTrip, ParameterIDs::separation) - 30.0f) < 0.01f,
                   "after a 1.6.0 round trip slot A still recalls separation 30");
            check (! roundTrip.getAPVTS().state.getChildWithName ("ABSlots").isValid(),
                   "recalling a slot brings no ABSlots into the live state");
        }

        // A 1.6.0 session: parameters only, no ABSlots.
        juce::XmlElement old ("Parameters");
        auto* param = old.createNewChildElement ("PARAM");
        param->setAttribute ("id", ParameterIDs::separation);
        param->setAttribute ("value", 55.0);
        juce::MemoryBlock oldBlob;
        juce::AudioProcessor::copyXmlToBinary (old, oldBlob);
        UnravelAudioProcessor fromOld;
        fromOld.setStateInformation (oldBlob.getData(), (int) oldBlob.getSize());
        check (! fromOld.isSlotB() && std::abs (plain (fromOld, ParameterIDs::separation) - 55.0f) < 0.01f,
               "a 1.6.0-style session loads (separation 55, slot A)");
    }

    // ---- 5 ----------------------------------------------------------------------------
    void presetLoadIsOneUndoStep()
    {
        for (const bool userPreset : { false, true })
        {
            UnravelAudioProcessor p;
            auto& um = p.getUndoManager();

            // An earlier, separate edit that must survive the undo.
            um.beginNewTransaction();
            setPlain (p, ParameterIDs::separation, 50.0f);
            p.getAPVTS().copyState();   // flush, as the APVTS timer would
            um.beginNewTransaction();
            setPlain (p, ParameterIDs::brightness, 3.0f);
            p.getAPVTS().copyState();

            std::map<juce::String, float> before;
            for (auto* raw : p.getParameters())
                if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (raw))
                    before[r->getParameterID()] = plain (p, r->getParameterID());

            const auto* preset = BuiltInPresets::findByName ("Extract Tonal");
            const auto presetValues = BuiltInPresets::values (*preset);
            if (userPreset)
            {
                // Save the preset's values under a user name from a scratch processor, then load it.
                UnravelAudioProcessor scratch;
                scratch.applyPreset (presetValues, "scratch");
                check (UserPresets::save ("undo-check", scratch.getAPVTS(), true).wasOk(), "user preset saved");
                check (UserPresets::load ("undo-check", p).wasOk(), "user preset loaded");
            }
            else
            {
                p.applyPreset (presetValues, preset->name);
            }

            const juce::String kind = userPreset ? "user preset" : "built-in preset";
            check (std::abs (plain (p, ParameterIDs::noisyGain) + 60.0f) < 0.01f
                       && std::abs (plain (p, ParameterIDs::separation) - 90.0f) < 0.01f,
                   kind + ": the preset's values are in place");

            um.undo();
            bool allBack = true;
            juce::String firstWrong;
            for (const auto& [id, value] : before)
                if (std::abs (plain (p, id) - value) > 0.01f)
                {
                    allBack = false;
                    if (firstWrong.isEmpty())
                        firstWrong = id + " is " + juce::String (plain (p, id)) + ", was " + juce::String (value);
                }
            check (allBack, kind + ": one undo puts every parameter back as it was before the load"
                                + (firstWrong.isNotEmpty() ? " (" + firstWrong + ")" : juce::String()));
            check (std::abs (plain (p, ParameterIDs::separation) - 50.0f) < 0.01f,
                   kind + ": that undo does not also undo the earlier separation edit");


            um.redo();
            check (std::abs (plain (p, ParameterIDs::noisyGain) + 60.0f) < 0.01f,
                   kind + ": redo brings the whole preset back");

        }
        UserPresets::remove ("undo-check");

        // A preset load touches only the parameters it changes: a host in automation touch/write
        // mode then records only those lanes (not bypass and every other lane).
        struct GestureCounter : juce::AudioProcessorParameter::Listener
        {
            int gestures = 0;
            void parameterValueChanged (int, float) override {}
            void parameterGestureChanged (int, bool starting) override { if (starting) ++gestures; }
        } counter;
        UnravelAudioProcessor fresh;
        for (auto* raw : fresh.getParameters())
            raw->addListener (&counter);
        fresh.applyPreset (BuiltInPresets::values (*BuiltInPresets::findByName ("Default")), "Default");
        check (counter.gestures == 0, "loading Default on default settings touches no parameter (gestures: "
                                          + juce::String (counter.gestures) + ")");
        fresh.applyPreset (BuiltInPresets::values (*BuiltInPresets::findByName ("Tame Transients")), "Tame Transients");
        check (counter.gestures == 2, "loading Tame Transients after Default touches only the two it changes (gestures: "
                                          + juce::String (counter.gestures) + ")");
        for (auto* raw : fresh.getParameters())
            raw->removeListener (&counter);
    }

    // ---- 6 ----------------------------------------------------------------------------
    void activityFlagSeesLoudBlocksOnly()
    {
        UnravelAudioProcessor p;
        p.prepareToPlay (kRate, 512);
        const auto start = p.activity.loudBlockCount();
        run (p, 512 * 4, 512, silence);
        check (p.activity.loudBlockCount() == start, "silent blocks do not count as activity");
        run (p, 512 * 4, 512, tone);
        check (p.activity.loudBlockCount() == start + 4, "each loud block counts once (got "
                                                             + juce::String ((int) (p.activity.loudBlockCount() - start)) + " of 4)");
        run (p, 512 * 2, 512, tone, Route::HostBypass);
        check (p.activity.loudBlockCount() == start + 6, "host-bypassed loud blocks count too");
    }

    // ---- measurement, not a pass/fail ---------------------------------------------------
    // Time to process 20 s of stereo audio at 48 kHz, 512-sample blocks, with the streams
    // actually being separated (not the bit-perfect unity path). Printed for the README's
    // Known limitations; one core, this machine, this build type.
    void measureCpu()
    {
        UnravelAudioProcessor p;
        p.prepareToPlay (kRate, 512);
        makeItProcess (p);
        const int total = (int) kRate * 20;
        run (p, 48000, 512, tone);   // warm up
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        run (p, total, 512, [] (long n) { return 0.3f * (float) std::sin ((double) n * 0.0571) + 0.05f * (float) ((n * 7919) % 2000 - 1000) / 1000.0f; });
        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        std::cout << "measure: 20 s of stereo 48 kHz audio took " << juce::String (seconds, 3)
                  << " s = " << juce::String (100.0 * seconds / 20.0, 2) << " % of one core" << std::endl;
    }
}

int main()
{
    // Nothing here opens an editor, but keep the House update check off the network regardless.
    const auto updateDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("unravel_processor_check_updates");
    setTestEnv ("ZQSFX_UPDATE_URL", "off", 1);
    setTestEnv ("ZQSFX_UPDATE_SETTINGS_DIR", updateDir.getFullPathName().toRawUTF8(), 1);

    juce::ScopedJuceInitialiser_GUI gui;   // message thread for APVTS / UndoManager

    bypassKeepsDelay();
    resetClearsOldAudio();
    leavingBypassIsClean();
    abSurvivesSession();
    presetLoadIsOneUndoStep();
    activityFlagSeesLoudBlocksOnly();
    measureCpu();

    std::cout << (failures == 0 ? "ProcessorBehaviour: PASS" : "ProcessorBehaviour: FAIL (" + std::to_string (failures) + ")")
              << std::endl;
    return failures == 0 ? 0 : 1;
}
