#pragma once

#include <JuceHeader.h>
#include "../Parameters/ParameterDefinitions.h"

/**
 * The factory presets, in menu order. Moved out of PluginEditor (1.7.0) so the processor can
 * apply one as a single undo step (UnravelAudioProcessor::applyPreset) and the processor test
 * can load them without an editor.
 *
 * A preset defines the whole sound, so values() names every parameter: the wet/dry mix goes
 * back to 100 % and solo, mute and bypass are cleared, so the preset plays as intended instead
 * of inheriting stale state (same behaviour as 1.6.0).
 */
namespace BuiltInPresets
{
    struct Preset
    {
        int menuId;            // combo item id (1..8), stable: the editor's menu uses it
        const char* name;
        float tonalDb, noiseDb, transientDb, separation, focus, floor, brightnessDb;
    };

    // Extract Tonal / Extract Noise also mute the Transient stream: isolating a sustained stream
    // means you don't want drum hits or plosives leaking through.
    inline constexpr Preset all[] = {
        { 1, "Default",             0.0f,    0.0f,   0.0f, 85.0f,   0.0f,  0.0f, 0.0f }, // neutral; separation matches the parameter default
        { 4, "Gentle Separation",   0.0f,   -6.0f,   0.0f, 40.0f,   0.0f,  0.0f, 0.0f }, // mild de-noise at soft separation
        { 2, "Extract Tonal",       0.0f,  -60.0f, -60.0f, 90.0f, -50.0f, 30.0f, 0.0f }, // mute noise + transient
        { 3, "Extract Noise",     -60.0f,    0.0f, -60.0f, 90.0f,  50.0f, 30.0f, 0.0f }, // mute tonal + transient
        { 5, "Dialogue De-noise",   0.0f,  -20.0f,  -3.0f, 80.0f, -20.0f, 10.0f, 0.0f }, // voice intact, room/hiss down, consonants kept
        { 6, "Ambience Rescue",   -15.0f,    0.0f,   0.0f, 85.0f,  30.0f, 10.0f, 0.0f }, // drop tonal (music/hum), keep the ambient bed
        { 7, "Tame Transients",     0.0f,    0.0f, -24.0f, 75.0f,   0.0f,  0.0f, 0.0f }, // soften clicks/hits, body untouched
        { 8, "Transient Punch",     0.0f,   -6.0f,   6.0f, 80.0f,   0.0f,  0.0f, 0.0f }, // hits forward, bed slightly back
    };

    inline const Preset* findByMenuId (int menuId) noexcept
    {
        for (const auto& p : all)
            if (p.menuId == menuId)
                return &p;
        return nullptr;
    }

    inline const Preset* findByName (const juce::String& name) noexcept
    {
        for (const auto& p : all)
            if (name == p.name)
                return &p;
        return nullptr;
    }

    // Every parameter's plain (unnormalised) value for this preset.
    inline juce::NamedValueSet values (const Preset& p)
    {
        juce::NamedValueSet v;
        v.set (ParameterIDs::tonalGain,     p.tonalDb);
        v.set (ParameterIDs::noisyGain,     p.noiseDb);
        v.set (ParameterIDs::transientGain, p.transientDb);
        v.set (ParameterIDs::separation,    p.separation);
        v.set (ParameterIDs::focus,         p.focus);
        v.set (ParameterIDs::spectralFloor, p.floor);
        v.set (ParameterIDs::brightness,    p.brightnessDb);
        v.set (ParameterIDs::mix,           100.0f);
        v.set (ParameterIDs::soloTonal,     0.0f);
        v.set (ParameterIDs::soloNoise,     0.0f);
        v.set (ParameterIDs::soloTransient, 0.0f);
        v.set (ParameterIDs::muteTonal,     0.0f);
        v.set (ParameterIDs::muteNoise,     0.0f);
        v.set (ParameterIDs::muteTransient, 0.0f);
        v.set (ParameterIDs::bypass,        0.0f);
        return v;
    }
}
