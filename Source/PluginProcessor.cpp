#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

UnravelAudioProcessor::UnravelAudioProcessor()
     : AudioProcessor(BusesProperties()
                      .withInput("Input", juce::AudioChannelSet::stereo(), true)
                      .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
       apvts(*this, &undoManager_, "Parameters", createParameterLayout())
{
    // Pre-size the spectrum snapshot once (bin count is fixed) so prepareToPlay
    // never reallocates the storage the UI reader points at.
    snapMagnitudes_.assign(static_cast<size_t>(numBins), 0.0f);
    snapTonalMask_.assign(static_cast<size_t>(numBins), 0.0f);
    snapTransientMask_.assign(static_cast<size_t>(numBins), 0.0f);
    snapNoiseMask_.assign(static_cast<size_t>(numBins), 0.0f);
}

UnravelAudioProcessor::~UnravelAudioProcessor()
{
}

juce::AudioProcessorValueTreeState::ParameterLayout UnravelAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // The gain readouts show "-inf" at the bottom of the range; read it (and "-inf dB") back as
    // -60 so typing a readout gives the same value. Anything else is a number with optional "dB".
    const auto gainFromText = [](const juce::String& text)
    {
        const auto t = text.trim();
        if (t.startsWithIgnoreCase("-inf"))
            return -60.0f;
        return t.getFloatValue();
    };
    
    // Bypass parameter
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::bypass,
        "Bypass",
        false
    ));

    // Solo/Mute parameters
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::soloTonal,
        "Solo Tonal",
        false
    ));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::soloNoise,
        "Solo Noise",
        false
    ));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::muteTonal,
        "Mute Tonal",
        false
    ));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::muteNoise,
        "Mute Noise",
        false
    ));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::soloTransient,
        "Solo Transient",
        false
    ));
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        ParameterIDs::muteTransient,
        "Mute Transient",
        false
    ));

    // Tonal Gain: -60 to +12 dB. Skew 1.71 puts -12 dB at half travel and
    // unity (~0 dB) around 3/4, matching a mixing-fader taper — the linear
    // taper wasted the bottom third of the knob on -60..-40 dB.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::tonalGain,
        "Tonal Gain",
        juce::NormalisableRange<float>(-60.0f, 12.0f, 0.1f, 1.71f),
        0.0f, // Default: 0 dB (unity gain)
        "dB",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) { 
            if (value <= -60.0f) return juce::String("-inf");
            return juce::String(value, 1) + " dB"; 
        },
        gainFromText
    ));
    
    // Noise Gain: -60 to +12 dB, fader taper (see Tonal Gain)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::noisyGain,
        "Noise Gain",
        juce::NormalisableRange<float>(-60.0f, 12.0f, 0.1f, 1.71f),
        0.0f, // Default: 0 dB (unity gain)
        "dB",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) {
            if (value <= -60.0f) return juce::String("-inf");
            return juce::String(value, 1) + " dB";
        },
        gainFromText
    ));

    // Transient Gain: -60 to +12 dB, fader taper (see Tonal Gain)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::transientGain,
        "Transient Gain",
        juce::NormalisableRange<float>(-60.0f, 12.0f, 0.1f, 1.71f),
        0.0f, // Default: 0 dB (unity gain — let transients through unchanged)
        "dB",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) {
            if (value <= -60.0f) return juce::String("-inf");
            return juce::String(value, 1) + " dB";
        },
        gainFromText
    ));

    // Separation Amount: 0-100% (how aggressively to separate)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::separation,
        "Separation",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        85.0f, // Default: 85% separation — high enough that dragging the XY
               // pad to a corner produces an obvious isolation effect on
               // first use (the previous 75% was gentle enough that the
               // pad alone felt weak vs the Extract presets at 90%). Still
               // below the Extract presets so they retain their character.
        "%",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) { return juce::String(static_cast<int>(value)) + "%"; }
    ));

    // Focus: -100 to +100 (tonal bias vs noise bias)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::focus,
        "Focus",
        juce::NormalisableRange<float>(-100.0f, 100.0f, 1.0f),
        0.0f, // Default: neutral
        "",
        juce::AudioProcessorParameter::genericParameter,
        // 1.7.0: every value shows its number ("Tonal 5", not "Neutral", from -10 to +10), and
        // the text reads back, so typing a readout into the knob gives the same value.
        [](float value, int) {
            const int v = juce::roundToInt(value);
            if (v < 0) return "Tonal " + juce::String(-v);
            if (v > 0) return "Noise " + juce::String(v);
            return juce::String("Neutral");
        },
        [](const juce::String& text) {
            const auto t = text.trim();
            const float n = std::abs(t.retainCharacters("0123456789.").getFloatValue());
            if (t.startsWithIgnoreCase("tonal")) return -n;
            if (t.startsWithIgnoreCase("noise")) return n;
            if (t.startsWithIgnoreCase("neutral")) return 0.0f;
            return t.getFloatValue();   // a plain number, e.g. "-40"
        }
    ));

    // Spectral Floor: 0-100% (extreme isolation gating - default OFF)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::spectralFloor,
        "Floor",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        0.0f, // Default: OFF (no floor)
        "%",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) {
            if (value <= 0.0f) return juce::String("OFF");
            return juce::String(static_cast<int>(value)) + "%";
        },
        [](const juce::String& text) {
            return text.trim().equalsIgnoreCase("off") ? 0.0f : text.getFloatValue();
        }
    ));

    // Brightness: High shelf filter for post-processing treble adjustment
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::brightness,
        "Brightness",
        juce::NormalisableRange<float>(-12.0f, 12.0f, 0.1f),
        0.0f, // Default: 0 dB (unity/bypass)
        "dB",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) {
            if (std::abs(value) < 0.1f) return juce::String("0 dB");
            return juce::String(value, 1) + " dB";
        }
    ));

    // Mix: wet/dry blend. Dry is the latency-aligned input (the same delay
    // line the bypass/unity paths use), so any blend stays phase-coherent.
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        ParameterIDs::mix,
        "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 1.0f),
        100.0f, // Default: fully wet (existing behavior)
        "%",
        juce::AudioProcessorParameter::genericParameter,
        [](float value, int) { return juce::String(static_cast<int>(value)) + "%"; }
    ));

    return { params.begin(), params.end() };
}

const juce::String UnravelAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool UnravelAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool UnravelAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool UnravelAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double UnravelAudioProcessor::getTailLengthSeconds() const
{
    // After input goes silent the STFT overlap-add keeps producing output for
    // one analysis window past the last input — i.e. ~`fftSize` samples (the
    // tight tail is `fftSize - hopSize`; using `fftSize` overshoots by one hop,
    // which is harmless and keeps offline renders from truncating the last frame).
    if (!channelProcessors.empty() && channelProcessors[0] && currentSampleRate > 0.0)
    {
        const int fftSize = channelProcessors[0]->getFftSize();
        if (fftSize > 0)
            return static_cast<double>(fftSize) / currentSampleRate;
    }

    // Fallback before prepareToPlay: high-quality config (2048) ≈ 43ms at 48k.
    return 2048.0 / 48000.0;
}

juce::AudioProcessorParameter* UnravelAudioProcessor::getBypassParameter() const
{
    // Tell the host which parameter is the bypass, so the host's generic bypass
    // maps to our Bypass control (we implement the actual bypass in processBlock).
    return apvts.getParameter(ParameterIDs::bypass);
}

int UnravelAudioProcessor::getNumPrograms()
{
    return 1;
}

int UnravelAudioProcessor::getCurrentProgram()
{
    return 0;
}

void UnravelAudioProcessor::setCurrentProgram (int index)
{
    juce::ignoreUnused(index);
}

const juce::String UnravelAudioProcessor::getProgramName (int index)
{
    juce::ignoreUnused(index);
    return {};
}

void UnravelAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
    juce::ignoreUnused(index, newName);
}

void UnravelAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    currentBlockSize = samplesPerBlock;
    
    const int numInputChannels = getTotalNumInputChannels();
    
    // Initialize HPSS processors
    channelProcessors.clear();

    for (int ch = 0; ch < numInputChannels; ++ch)
    {
        auto processor = std::make_unique<HPSSProcessor>(false); // High-quality mode (2048/512); built once here
        processor->prepare(sampleRate, samplesPerBlock);
        channelProcessors.push_back(std::move(processor));
    }
    
    // (Per-stream gain smoothers live inside each HPSSProcessor; reset
    // there in HPSSProcessor::prepare() above. No processor-level smoothers
    // to set up here.)

    // Initialize brightness filter (post-processing high shelf)
    brightnessParam_ = apvts.getRawParameterValue(ParameterIDs::brightness);
    const float initialBrightness = brightnessParam_ != nullptr ? brightnessParam_->load() : 0.0f;
    brightnessGainSmoother_.reset(sampleRate, 0.02);  // 20ms ramp
    brightnessGainSmoother_.setCurrentAndTargetValue(initialBrightness);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<uint32_t>(samplesPerBlock);
    spec.numChannels = 1;

    for (auto& filter : brightnessFilters_)
        filter.prepare(spec);

    // Build the high-shelf coefficient table once (allocates here, never on the audio thread)
    // and point the filters at the entry matching the current parameter value.
    rebuildBrightnessTable(sampleRate);
    // Enforce the invariant the audio-thread snap path relies on: every entry
    // in brightnessCoeffTable_ must be order-2, so juce::dsp::IIR::Filter::reset()
    // can be called from the audio thread (via applyParameterStateSnapOnAudioThread)
    // without triggering its conditional state-resize allocation.
    for ([[maybe_unused]] const auto& coeffs : brightnessCoeffTable_)
    {
        jassert(coeffs != nullptr);
        jassert(coeffs->getFilterOrder() == 2);
    }
    for (auto& filter : brightnessFilters_)
    {
        filter.coefficients = brightnessCoeffTable_[static_cast<size_t>(brightnessTableIndex(initialBrightness))];
        // reset() AFTER assigning the order-2 coefficients so the filter's cached order is
        // synced here (off the audio thread). Otherwise the first processSample() would see the
        // order change and reallocate filter state on the audio thread. All table entries are
        // order-2 high shelves, so the per-block coefficient swaps in processBlock never realloc.
        filter.reset();
    }

    // Wet/dry mix: parameter pointer, 20 ms smoother, and the dry/curve
    // scratch buffers (allocated here, never on the audio thread).
    mixParam_ = apvts.getRawParameterValue(ParameterIDs::mix);
    mixSmoother_.reset(sampleRate, 0.02);
    mixSmoother_.setCurrentAndTargetValue(mixParam_ != nullptr ? mixParam_->load() / 100.0f : 1.0f);
    // max(1,...): a degenerate prepare(sr, 0) would make the blend's sub-chunk
    // loop spin forever (same guard HPSSProcessor::prepare applies).
    dryScratch_.assign(static_cast<size_t>(std::max(1, samplesPerBlock)), 0.0f);
    mixScratch_.assign(static_cast<size_t>(std::max(1, samplesPerBlock)), 0.0f);

    // Snapshot vectors are construct-only: sized once in the ctor to numBins,
    // never reallocated, so the UI reader iterates by .size() without sync.
    // Only zero contents here; storage identity is stable.
    [[maybe_unused]] const int snapBins = (!channelProcessors.empty() && channelProcessors[0])
        ? channelProcessors[0]->getNumBins() : numBins;
    jassert(snapBins == numBins);
    jassert(snapMagnitudes_.size() == static_cast<size_t>(numBins));
    std::fill(snapMagnitudes_.begin(),    snapMagnitudes_.end(),    0.0f);
    std::fill(snapTonalMask_.begin(),     snapTonalMask_.end(),     0.0f);
    std::fill(snapTransientMask_.begin(), snapTransientMask_.end(), 0.0f);
    std::fill(snapNoiseMask_.begin(),     snapNoiseMask_.end(),     0.0f);
    snapSeq_.store(0, std::memory_order_release);

    // Report latency to host for proper delay compensation
    if (!channelProcessors.empty() && channelProcessors[0])
    {
        setLatencySamples(channelProcessors[0]->getLatencyInSamples());
    }

    updateParameters();

    // Seed the per-stream gain smoothers to the resolved parameter values.
    // Freshly-constructed smoothers sit at 0, so without this every
    // prepareToPlay started with a ~20 ms fade-in from silence and dropped
    // content at the very start of offline bounces (REVIEW-QA QA-H2). Seeding
    // also lets the unity passthrough engage from the first block.
    for (auto& processor : channelProcessors)
        if (processor)
            processor->snapGainSmoothers(currentTonalGain, currentNoisyGain, currentTransientGain);
}

void UnravelAudioProcessor::releaseResources()
{
    channelProcessors.clear();
}

void UnravelAudioProcessor::reset()
{
    // Any thread (VST3 calls this from setProcessing(false), AU from its Reset). Clearing here
    // would race a processBlock still running on another thread, so the audio thread does it.
    resetRequested_.store(true, std::memory_order_release);
}

void UnravelAudioProcessor::applyPendingResetOnAudioThread() noexcept
{
    // Audio thread. Every reset() below only fills pre-allocated storage (checked 2026-11-19:
    // STFTProcessor, MagPhaseFrame, MaskEstimator, LowFreqPartialTracker, the delay line), and
    // the STFT output ring is re-primed with its 2048 zeros, so the reported delay is unchanged.
    for (auto& processor : channelProcessors)
        if (processor)
        {
            processor->reset();
            // HPSSProcessor::reset() seeds its gains at unity; start from the real ones instead
            // so the first block after a reset doesn't ramp in over 20 ms.
            processor->snapGainSmoothers(currentTonalGain, currentNoisyGain, currentTransientGain);
        }

    for (auto& filter : brightnessFilters_)
        filter.reset();   // order-2 coefficients only (see prepareToPlay): no allocation
    if (brightnessParam_ != nullptr)
        brightnessGainSmoother_.setCurrentAndTargetValue(brightnessParam_->load());
    if (mixParam_ != nullptr)
        mixSmoother_.setCurrentAndTargetValue(juce::jlimit(0.0f, 1.0f, mixParam_->load() / 100.0f));

    // The display's last frame described audio that no longer exists.
    publishSpectrumSnapshot(true);
}

bool UnravelAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Input must match output; we support mono and stereo. The per-channel HPSS
    // pipeline (one processor per input channel) handles either case unchanged,
    // which lets the plugin load on mono tracks (e.g. dialogue editing).
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut)
        return false;

    return mainIn == juce::AudioChannelSet::mono()
        || mainIn == juce::AudioChannelSet::stereo();
}

void UnravelAudioProcessor::updateParameters() noexcept
{
    // Get parameter values from APVTS
    const float tonalGainDb     = apvts.getRawParameterValue(ParameterIDs::tonalGain)->load();
    const float noisyGainDb     = apvts.getRawParameterValue(ParameterIDs::noisyGain)->load();
    const float transientGainDb = apvts.getRawParameterValue(ParameterIDs::transientGain)->load();
    const float separationPercent = apvts.getRawParameterValue(ParameterIDs::separation)->load();
    const float focusValue = apvts.getRawParameterValue(ParameterIDs::focus)->load();
    const float spectralFloorPercent = apvts.getRawParameterValue(ParameterIDs::spectralFloor)->load();

    // Get per-stream solo/mute states (three streams)
    soloTonal     = apvts.getRawParameterValue(ParameterIDs::soloTonal)->load()     > 0.5f;
    soloNoise     = apvts.getRawParameterValue(ParameterIDs::soloNoise)->load()     > 0.5f;
    soloTransient = apvts.getRawParameterValue(ParameterIDs::soloTransient)->load() > 0.5f;
    muteTonal     = apvts.getRawParameterValue(ParameterIDs::muteTonal)->load()     > 0.5f;
    muteNoise     = apvts.getRawParameterValue(ParameterIDs::muteNoise)->load()     > 0.5f;
    muteTransient = apvts.getRawParameterValue(ParameterIDs::muteTransient)->load() > 0.5f;

    // Convert dB to linear gain (with -60dB treated as 0 gain)
    auto dbToLinear = [](float db) noexcept
    {
        return db <= -60.0f ? 0.0f : std::pow(10.0f, db / 20.0f);
    };
    float tonalGain     = dbToLinear(tonalGainDb);
    float noisyGain     = dbToLinear(noisyGainDb);
    float transientGain = dbToLinear(transientGainDb);

    // Solo / Mute matrix for three streams:
    //   - If any stream is soloed, streams that are NOT soloed are silenced.
    //     (Multiple solos co-exist: they all play; non-soloed streams are muted.)
    //   - Mute always overrides afterwards.
    const bool anySolo = soloTonal || soloNoise || soloTransient;
    if (anySolo)
    {
        if (! soloTonal)     tonalGain     = 0.0f;
        if (! soloNoise)     noisyGain     = 0.0f;
        if (! soloTransient) transientGain = 0.0f;
    }

    // Pad-corner transient scaling: pad axes only write tonal/noisy, so
    // unaddressed transient energy bleeds at the exact corners. Scale
    // transient toward silence only as the pad NEARS a corner — the old
    // proportional min() coupling rode every working move (a -20 dB de-noise
    // cut consonants ~10 dB with the TRANS slider reading 0; REVIEW-UX
    // finding 1). Knee: factor = 1 - (1-m)^16 with m = min(tonal, noisy, 1):
    //   m = 0.5  (-6 dB pad)   -> ~0 dB    (working moves leave transients alone)
    //   m = 0.1  (-20 dB pad)  -> -1.8 dB
    //   m = 0.03 (-30 dB pad)  -> -8 dB
    //   m = 0    (exact corner)-> silence  (original bleed-kill intent kept)
    // Same design family as the spectralFloor ^4 lift below. Solo wins.
    if (! anySolo)
    {
        const float m    = std::min({tonalGain, noisyGain, 1.0f});
        const float inv  = 1.0f - m;
        const float inv2 = inv * inv;
        const float inv4 = inv2 * inv2;
        const float inv8 = inv4 * inv4;
        transientGain *= 1.0f - inv8 * inv8;
    }

    if (muteTonal)     tonalGain     = 0.0f;
    if (muteNoise)     noisyGain     = 0.0f;
    if (muteTransient) transientGain = 0.0f;

    // Per-stream gain smoothing happens inside each HPSSProcessor; targets
    // are set from these values via processBlock's updateParameterSmoothing.
    currentTonalGain     = tonalGain;
    currentNoisyGain     = noisyGain;
    currentTransientGain = transientGain;

    // Publish the EFFECTIVE transient gain (post-knee, post-solo/mute) for the
    // UI: the fader shows the user's setting, which the pad coupling can pull
    // down — the editor surfaces the difference so the control never lies.
    effectiveTransientDb_.store(transientGain <= 1.0e-4f ? -60.0f
                                                         : 20.0f * std::log10(transientGain),
                                std::memory_order_relaxed);

    // Update separation parameters (0-100% -> 0-1, -100..+100 -> -1..+1)
    currentSeparation = separationPercent / 100.0f;
    currentFocus = focusValue / 100.0f;
    const float userSpectralFloor = spectralFloorPercent / 100.0f;

    // Pad asymmetry lifts spectralFloor as the pad approaches a corner —
    // pushing MaskEstimator's mask shape from soft toward harder per-bin
    // decisions so the user's "isolate this stream" intent translates into
    // actual silencing of the other streams (soft mask × gain alone only
    // reaches ~−14 dB attenuation on residual mask values).
    //
    // The shaping is intentionally non-linear: (1 − min/max)^4 stays near 0
    // for moderate asymmetry (so a −3 dB or even −12 dB nudge doesn't
    // silently override the user's FLOOR setting), then lifts sharply only
    // as one of the pad gains approaches zero. Skipped when a stream is
    // soloed — solo is explicit user intent (same exemption as the
    // transient-corner scaling above). Mute is NOT exempted: muting a
    // stream is itself "isolate the others," which is exactly what the
    // floor lift helps achieve.
    const float maxPadGain = std::max(currentTonalGain, currentNoisyGain);
    float cornerFactor = 0.0f;
    if (! anySolo && maxPadGain > 1e-9f)
    {
        const float asymmetry = 1.0f - std::min(currentTonalGain, currentNoisyGain) / maxPadGain;
        cornerFactor = asymmetry * asymmetry * asymmetry * asymmetry;  // ^4 shaping
    }
    currentSpectralFloor = std::max(userSpectralFloor, cornerFactor);

    // Apply separation/focus/floor to all channel processors.
    // Quality (FFT size) is fixed at construction in prepareToPlay, so nothing
    // here reallocates or changes latency on the audio thread.
    for (auto& processor : channelProcessors)
    {
        if (processor)
        {
            processor->setSeparation(currentSeparation);
            processor->setFocus(currentFocus);
            processor->setSpectralFloor(currentSpectralFloor);
        }
    }
}

// Replace NaN/Inf input samples with silence. Real-time safe: branch-per-sample
// only, and the branch never mispredicts on healthy audio.
static void scrubNonFinite (juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept
{
    for (int ch = 0; ch < numChannels; ++ch)
    {
        float* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            if (! std::isfinite (data[i]))
                data[i] = 0.0f;
    }
}

void UnravelAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;
    
    const auto totalNumInputChannels = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();
    
    // Clear unused output channels
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, numSamples);

    // Scrub non-finite input samples (REVIEW-QA QA-C1/C2): a single NaN/Inf
    // from a misbehaving upstream plugin would otherwise pass through the
    // unity delay line verbatim and latch permanently in the brightness IIR
    // state and the mask-estimator envelope recurrences — output stays NaN
    // until re-prepare. Replacing with 0 bounds the damage to the one sample.
    scrubNonFinite(buffer, totalNumInputChannels, numSamples);

    // Resting displays: note the INPUT peak (the spectrum shows the input's analysis, so it
    // stays awake even when every stream is muted). Lock-free counter, no allocation.
    activity.noteBlock(buffer);

    // Handle bypass with HPSS processor built-in bypass
    const bool isBypassed = apvts.getRawParameterValue(ParameterIDs::bypass)->load() > 0.5f;
    
    // Set bypass state on all processors
    for (auto& processor : channelProcessors)
    {
        if (processor)
            processor->setBypass(isBypassed);
    }
    
    // Update parameters once per block - this gets the current target values
    updateParameters();

    // A host reset() since the last block: clear all history now, before this block's audio
    // goes in (uses the gains updateParameters just resolved).
    if (resetRequested_.exchange(false, std::memory_order_acq_rel))
        applyPendingResetOnAudioThread();

    // Pick up any pending message-thread snap request now that the smoother
    // targets reflect the freshly-loaded APVTS values. acquire-exchange
    // pairs with the release-store in requestParameterStateSnap. Snap is
    // applied at most once per request (false → true once observed).
    if (snapRequested_.exchange(false, std::memory_order_acq_rel))
        applyParameterStateSnapOnAudioThread();

    // Process each channel with HPSS separation
    for (int channel = 0; channel < totalNumInputChannels; ++channel)
    {
        if (channel >= static_cast<int>(channelProcessors.size()))
        {
            // No processor (e.g. called after releaseResources): zero rather
            // than leak dry input at zero latency — matches the bypassed path.
            buffer.clear(channel, 0, numSamples);
            continue;
        }

        auto& processor = *channelProcessors[static_cast<size_t>(channel)];
        const float* inputData = buffer.getReadPointer(channel);
        float* outputData = buffer.getWritePointer(channel);

        // Process with HPSS using current gain values (updated in updateParameters).
        processor.processBlock(inputData, outputData,
                             numSamples,
                             currentTonalGain,
                             currentNoisyGain,
                             currentTransientGain);
    }

    // Relay channel-0's per-stream meter levels + limiter flag to the
    // processor-level atomics the UI reads (the UI must never touch
    // channelProcessors — prepareToPlay rebuilds that vector).
    if (!channelProcessors.empty() && channelProcessors[0])
    {
        auto& hpss = *channelProcessors[0];
        meterTonal_.store(hpss.getMeterTonal(), std::memory_order_relaxed);
        meterNoise_.store(hpss.getMeterNoise(), std::memory_order_relaxed);
        meterTransient_.store(hpss.getMeterTransient(), std::memory_order_relaxed);
        if (hpss.consumeLimiterEngaged())
            limiterEngaged_.store(true, std::memory_order_relaxed);
    }

    // Publish the latest analysis frame for the UI (lock-free; no UI access to
    // live buffers). Gated on an actual new STFT frame (or a bypass-state
    // change, so the display zeroes exactly once) — blocks smaller than the
    // hop would otherwise republish the same frame 2-8x per hop.
    const bool newAnalysisFrame = !channelProcessors.empty() && channelProcessors[0]
                                  && channelProcessors[0]->consumeAnalysisFrameUpdate();
    if (newAnalysisFrame || isBypassed != lastPublishedBypassed_)
    {
        publishSpectrumSnapshot(isBypassed);
        lastPublishedBypassed_ = isBypassed;
    }

    // Apply brightness filter (post-HPSS high shelf processing). Skipped while
    // the Bypass parameter is engaged so the param route agrees with the host
    // route (processBlockBypassed) — bypassed means the WHOLE plugin, EQ
    // included (REVIEW-QA QA-H1).
    if (!isBypassed && brightnessParam_ != nullptr)
    {
        brightnessGainSmoother_.setTargetValue(brightnessParam_->load());

        // Select precomputed coefficient sets from the table — no allocation,
        // no on/off threshold gating: a 0 dB high shelf is an identity filter,
        // so always processing is transparent and avoids the click the old
        // threshold produced.
        const int numBrightnessChannels = juce::jmin(totalNumInputChannels, 2);

        if (!brightnessGainSmoother_.isSmoothing())
        {
            // Steady state: one coefficient set for the whole block.
            const auto& coeffs = brightnessCoeffTable_[static_cast<size_t>(brightnessTableIndex(brightnessGainSmoother_.getCurrentValue()))];

            for (int channel = 0; channel < numBrightnessChannels; ++channel)
            {
                const auto ch = static_cast<size_t>(channel);
                brightnessFilters_[ch].coefficients = coeffs;
                auto* channelData = buffer.getWritePointer(channel);

                for (int i = 0; i < numSamples; ++i)
                    channelData[i] = brightnessFilters_[ch].processSample(channelData[i]);
            }
        }
        else
        {
            // Ramping: advance the 20ms smoother per sample and swap the
            // coefficient set at the exact sample where the table index
            // changes. Table steps are ~0.1 dB, so each swap is inaudible —
            // this removes the per-block staircase (zipper) under automation.
            float* channelData[2] = { nullptr, nullptr };
            for (int channel = 0; channel < numBrightnessChannels; ++channel)
                channelData[channel] = buffer.getWritePointer(channel);

            int currentIndex = -1;
            for (int i = 0; i < numSamples; ++i)
            {
                const int index = brightnessTableIndex(brightnessGainSmoother_.getNextValue());
                if (index != currentIndex)
                {
                    currentIndex = index;
                    for (int channel = 0; channel < numBrightnessChannels; ++channel)
                        brightnessFilters_[static_cast<size_t>(channel)].coefficients = brightnessCoeffTable_[static_cast<size_t>(index)];
                }

                for (int channel = 0; channel < numBrightnessChannels; ++channel)
                    channelData[channel][i] = brightnessFilters_[static_cast<size_t>(channel)].processSample(channelData[channel][i]);
            }
        }
    }

    // Wet/dry blend — wraps the WHOLE plugin (separation + brightness).
    // Dry is each channel's latency-aligned delay line, so any blend is
    // phase-coherent. Skipped while bypassed (output is already fully dry).
    if (mixParam_ != nullptr && !channelProcessors.empty())
    {
        mixSmoother_.setTargetValue(juce::jlimit(0.0f, 1.0f, mixParam_->load() / 100.0f));

        const bool fullyWet = ! mixSmoother_.isSmoothing()
                              && mixSmoother_.getCurrentValue() >= 0.9999f;
        if (isBypassed || fullyWet)
        {
            mixSmoother_.skip(numSamples);
        }
        else
        {
            // Blend in scratch-sized sub-chunks: the scratch buffers are sized
            // to the prepared block, and a spec-violating oversized host block
            // must not overrun them (same contract as HPSS's internal
            // chunking). tailOffset keeps each sub-chunk's dry window aligned.
            const int numMixChannels = juce::jmin(totalNumInputChannels,
                                                  static_cast<int>(channelProcessors.size()));
            const int cap = static_cast<int>(dryScratch_.size());

            for (int offset = 0; offset < numSamples; offset += cap)
            {
                const int chunk = juce::jmin(cap, numSamples - offset);
                const int tail  = numSamples - offset - chunk;

                // Per-sample mix curve for this sub-chunk (shared by channels).
                if (mixSmoother_.isSmoothing())
                    for (int i = 0; i < chunk; ++i)
                        mixScratch_[static_cast<size_t>(i)] = mixSmoother_.getNextValue();
                else
                    std::fill(mixScratch_.begin(), mixScratch_.begin() + chunk,
                              mixSmoother_.getCurrentValue());

                for (int channel = 0; channel < numMixChannels; ++channel)
                {
                    channelProcessors[static_cast<size_t>(channel)]->readDelayedDry(dryScratch_.data(), chunk, tail);
                    auto* wet = buffer.getWritePointer(channel) + offset;
                    for (int i = 0; i < chunk; ++i)
                    {
                        const float m = mixScratch_[static_cast<size_t>(i)];
                        wet[i] = wet[i] * m + dryScratch_[static_cast<size_t>(i)] * (1.0f - m);
                    }
                }
            }
        }
    }

    updateOutputMeter(buffer, totalNumInputChannels, numSamples);
}

void UnravelAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer,
                                                   juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const auto totalNumInputChannels  = getTotalNumInputChannels();
    const auto totalNumOutputChannels = getTotalNumOutputChannels();
    const int  numSamples             = buffer.getNumSamples();

    // Clear unused output channels.
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear(i, 0, numSamples);

    // Same non-finite scrub as processBlock: a NaN entering the delay line
    // here would replay on un-bypass and latch downstream state (QA-C1).
    scrubNonFinite(buffer, totalNumInputChannels, numSamples);
    activity.noteBlock(buffer);   // input peak, as in processBlock

    // A host reset() while bypassed still clears the history, so leaving bypass later lets no
    // pre-reset audio out of the delay line or the STFT rings.
    if (resetRequested_.exchange(false, std::memory_order_acq_rel))
        applyPendingResetOnAudioThread();

    // Route through HPSS's bypass delay so output stays PDC-aligned with
    // setLatencySamples (JUCE's default zeros output and breaks parallel routes).
    for (auto& processor : channelProcessors)
        if (processor) processor->setBypass(true);

    // Route input through the in-plugin bypass delay line on each channel.
    for (int channel = 0; channel < totalNumInputChannels; ++channel)
    {
        if (channel >= static_cast<int>(channelProcessors.size()))
        {
            // No processor for this channel (e.g. between releaseResources
            // and the next prepareToPlay). Zero the output rather than
            // leaving stale input in the buffer.
            buffer.clear(channel, 0, numSamples);
            continue;
        }

        auto& processor = *channelProcessors[static_cast<size_t>(channel)];
        const float* inputData  = buffer.getReadPointer(channel);
        float*       outputData = buffer.getWritePointer(channel);
        // Pass unity gains: HPSS's bypass path short-circuits to the delay
        // line regardless, but call it consistently with the active
        // processBlock so future maintenance doesn't drift.
        processor.processBlock(inputData, outputData, numSamples, 1.0f, 1.0f, 1.0f);
    }

    // Do NOT drain snapRequested_ here — bypass overwrites smoother targets
    // with 1.0, so the snap is deferred to the first un-bypassed processBlock.

    // Publish zero-valued snapshot so the UI reflects bypass state honestly
    // (once, on the transition into bypass — the zeros don't change after).
    if (!lastPublishedBypassed_)
    {
        publishSpectrumSnapshot(true);
        lastPublishedBypassed_ = true;
    }

    updateOutputMeter(buffer, totalNumInputChannels, numSamples);
}

void UnravelAudioProcessor::updateOutputMeter(const juce::AudioBuffer<float>& buffer,
                                              int numChannels, int numSamples) noexcept
{
    // Post-everything output level for the UI meter. Two ops per sample;
    // relaxed atomics, the UI applies smoothing/peak-hold.
    float peak = 0.0f;
    double sumSq = 0.0;
    const int channels = juce::jmin(numChannels, 2);

    for (int ch = 0; ch < channels; ++ch)
    {
        const float* d = buffer.getReadPointer(ch);
        for (int i = 0; i < numSamples; ++i)
        {
            peak = juce::jmax(peak, std::abs(d[i]));
            sumSq += static_cast<double>(d[i]) * d[i];
        }
    }

    outputPeak_.store(peak, std::memory_order_relaxed);
    outputRms_.store(static_cast<float>(std::sqrt(sumSq / juce::jmax(1, channels * numSamples))),
                     std::memory_order_relaxed);
}

void UnravelAudioProcessor::toggleAB()
{
    // Message thread only. Store the current full state into the active slot,
    // then recall the other; a never-visited slot mirrors the current state,
    // so the first toggle is audibly a no-op (standard A/B semantics).
    jassert(juce::MessageManager::getInstance()->isThisTheMessageThread());

    uint32_t generationAtStart;
    {
        const juce::ScopedLock sl(abLock_);
        generationAtStart = stateGeneration_;
    }

    auto current = apvts.copyState().createCopy();
    stripABSlots(current);
    juce::ValueTree next;
    {
        // Only the slot bookkeeping is under the lock: replaceState below calls into the host
        // (parameter notifications), and a host thread may be waiting in getStateInformation.
        const juce::ScopedLock sl(abLock_);
        if (stateGeneration_ != generationAtStart)
            return;   // a session restore landed while we copied the state: it wins
        const bool wasB = currentSlotIsB_.load(std::memory_order_relaxed);
        (wasB ? slotB_ : slotA_) = current;
        currentSlotIsB_.store(! wasB, std::memory_order_relaxed);

        auto& target = wasB ? slotA_ : slotB_;
        if (! target.isValid())
            target = current.createCopy();
        next = target.createCopy();
        next.setProperty(kActiveSlotProp, wasB ? "A" : "B", nullptr);
    }

    // A session restore that ran since the bookkeeping above has already installed its own state
    // and slots; installing `next` now would overwrite the restored sound.
    {
        const juce::ScopedLock sl(abLock_);
        if (stateGeneration_ != generationAtStart)
            return;
    }

    apvts.replaceState(next);
    requestParameterStateSnap();
}

void UnravelAudioProcessor::stripABSlots(juce::ValueTree& tree)
{
    for (int i = tree.getNumChildren(); --i >= 0;)
        if (tree.getChild(i).hasType(kABSlotsType))
            tree.removeChild(i, nullptr);
}

void UnravelAudioProcessor::applyPreset(const juce::NamedValueSet& plainValues,
                                        const juce::String& presetName)
{
    jassert(juce::MessageManager::getInstance()->isThisTheMessageThread());

    // Parameter writes reach the undoable ValueTree only when APVTS flushes them (its timer, or
    // copyState()). Flush first so edits made before the load stay in their own transaction,
    // open one transaction for the whole preset, flush the preset's values into it, then open a
    // fresh one so the next edit is a separate step: one Cmd-Z undoes the whole preset (N4).
    apvts.copyState();
    undoManager_.beginNewTransaction("Load preset " + presetName);

    for (auto* p : getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
        if (ranged == nullptr)
            continue;

        const auto* given = plainValues.getVarPointer(ranged->getParameterID());
        const float normalised = given != nullptr
            ? ranged->convertTo0to1(static_cast<float>(*given))
            : ranged->getDefaultValue();

        // Unchanged parameters are left alone, so a host in automation touch/write mode records
        // only the lanes the preset moves (not bypass and every other lane on every load).
        if (std::abs(ranged->getValue() - normalised) < 1.0e-6f)
            continue;

        // Gesture-wrapped so hosts in automation write/touch mode record the change.
        ranged->beginChangeGesture();
        ranged->setValueNotifyingHost(normalised);
        ranged->endChangeGesture();
    }

    // The name is not an undo step: after Cmd-Z the editor's dirty check sees the values no longer
    // match the preset and clears it. (Making the name undoable let a redo bring it back onto
    // edited values, the H7 defect the label must not reintroduce.)
    apvts.state.setProperty("presetName", presetName, nullptr);
    apvts.copyState();
    undoManager_.beginNewTransaction();

    // Snap smoothers and the brightness IIR on the next block (no 20 ms swoosh into the preset).
    requestParameterStateSnap();
}

// Note: The HPSSProcessor provides a much simpler and more efficient interface
// compared to the previous SinusoidalModelProcessor, with superior audio quality
// and dramatically reduced CPU usage through optimized HPSS algorithm.

bool UnravelAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* UnravelAudioProcessor::createEditor()
{
    return new UnravelAudioProcessorEditor (*this);
}

void UnravelAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();

    // Stamp the editor's current size into the copy at save time. The editor
    // reports its size to the processor (not the live ValueTree) during
    // resizing, so this is the only place the size reaches persisted state —
    // and it's always current here, even while the editor is open. If the
    // editor hasn't reported a size this session (== 0), leave whatever value
    // a prior load put in the state.
    const int w = editorWidth_.load (std::memory_order_relaxed);
    const int h = editorHeight_.load (std::memory_order_relaxed);
    if (w > 0 && h > 0)
    {
        state.setProperty ("editorWidth",  w, nullptr);
        state.setProperty ("editorHeight", h, nullptr);
    }

    // A/B slots ride along in the saved copy only (N8): <ABSlots active="A|B"><A .../><B .../>.
    stripABSlots (state);   // a 1.6.0 round trip can have left one in the live state
    {
        const juce::ScopedLock sl (abLock_);
        juce::ValueTree ab (kABSlotsType);
        // The active slot as recorded in this very copy of the live state (see kActiveSlotProp).
        ab.setProperty ("active", state.getProperty (kActiveSlotProp, "A"), nullptr);
        if (slotA_.isValid()) { juce::ValueTree a ("A"); a.appendChild (slotA_.createCopy(), nullptr); ab.appendChild (a, nullptr); }
        if (slotB_.isValid()) { juce::ValueTree b ("B"); b.appendChild (slotB_.createCopy(), nullptr); ab.appendChild (b, nullptr); }
        state.appendChild (ab, nullptr);
    }

    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void UnravelAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));

    if (xmlState.get() != nullptr && xmlState->hasTagName (apvts.state.getType()))
    {
        auto tree = juce::ValueTree::fromXml (*xmlState);

        // Take the A/B slots out before the tree becomes the live state (sessions from 1.6.0
        // and earlier have none: both slots start empty, slot A active, as before).
        // The LAST ABSlots is the one this save wrote (getStateInformation appends it after
        // everything else); any earlier one is left over from a 1.6.0 round trip.
        juce::ValueTree ab;
        for (const auto& child : tree)
            if (child.hasType (kABSlotsType))
                ab = child;
        stripABSlots (tree);

        const auto slotFrom = [&] (const char* name)
        {
            auto holder = ab.getChildWithName (name);
            auto slot = holder.isValid() ? holder.getChild (0) : juce::ValueTree();
            // Only a slot of the right type is a slot; anything else is dropped.
            if (! slot.hasType (apvts.state.getType()))
                return juce::ValueTree();
            auto copy = slot.createCopy();
            stripABSlots (copy);
            return copy;
        };

        {
            const juce::ScopedLock sl (abLock_);
            slotA_ = slotFrom ("A");
            slotB_ = slotFrom ("B");
            const bool activeB = ab.isValid() && ab.getProperty ("active").toString() == "B";
            currentSlotIsB_.store (activeB, std::memory_order_relaxed);
            ++stateGeneration_;
            tree.setProperty (kActiveSlotProp, activeB ? "B" : "A", nullptr);
        }

        apvts.replaceState (tree);
    }

    // Snap smoothers + brightness IIR to the loaded state on next processBlock
    // (avoids swoosh/click when transport is rolling at restore).
    requestParameterStateSnap();
}

void UnravelAudioProcessor::requestParameterStateSnap() noexcept
{
    // Release pairs with the audio thread's acquire-exchange in processBlock
    // so the APVTS values published by replaceState above are visible when
    // the snap is applied.
    snapRequested_.store(true, std::memory_order_release);
}

void UnravelAudioProcessor::applyParameterStateSnapOnAudioThread() noexcept
{
    // Audio-thread side of the snap. Callers (processBlock / processBlockBypassed)
    // are responsible for ensuring updateParameters() has run for this block
    // first so the currentXxx caches reflect the freshly-loaded APVTS values.

    // Snap each HPSSProcessor's INTERNAL gain smoothers — those are the ones
    // actually advanced per-frame in HPSSProcessor::processBlock. (The
    // PluginProcessor previously also carried three SmoothedValue members
    // with the same names; those were dead state from an earlier refactor
    // and have been removed.)
    for (auto& processor : channelProcessors)
        if (processor)
            processor->snapGainSmoothers(currentTonalGain,
                                          currentNoisyGain,
                                          currentTransientGain);

    if (brightnessParam_ != nullptr)
        brightnessGainSmoother_.setCurrentAndTargetValue(brightnessParam_->load());

    // brightnessFilters_[].reset() can reach a conditional malloc if the
    // filter's coefficient ORDER changed since prepare(). Enforced by the
    // jassert in prepareToPlay: every entry of brightnessCoeffTable_ is an
    // order-2 high shelf built by makeHighShelf, so the order is invariant
    // and reset() is allocation-free here.
    for (auto& filter : brightnessFilters_)
        filter.reset();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new UnravelAudioProcessor();
}

// =============================================================================
// Visualization Accessors
// =============================================================================

void UnravelAudioProcessor::publishSpectrumSnapshot(bool bypassed) noexcept
{
    // Audio thread: copy the latest analysis frame from channel 0 into the
    // published snapshot, guarded by a seqlock. Wait-free: two atomic stores
    // around a fixed-size copy, no allocation, no locks. `bypassed` is the same
    // value processBlock already loaded — passed in so the snapshot's state can't
    // disagree with what was actually processed this block.
    if (channelProcessors.empty() || !channelProcessors[0])
        return;

    const juce::Span<const float> mag       = bypassed ? juce::Span<const float>{} : channelProcessors[0]->getCurrentMagnitudes();
    const juce::Span<const float> tonal     = bypassed ? juce::Span<const float>{} : channelProcessors[0]->getCurrentTonalMask();
    const juce::Span<const float> transient = bypassed ? juce::Span<const float>{} : channelProcessors[0]->getCurrentTransientMask();
    const juce::Span<const float> noise     = bypassed ? juce::Span<const float>{} : channelProcessors[0]->getCurrentNoiseMask();

    const auto copyScaledOrZero = [](std::vector<float>& dst, juce::Span<const float> src, float scale)
    {
        const size_t n = dst.size();
        if (src.size() == n)
            for (size_t i = 0; i < n; ++i)
                dst[i] = src[i] * scale;
        else
            std::fill(dst.begin(), dst.end(), 0.0f);
    };

    // Publish the masks scaled by the audible stream gains (capped at unity
    // for display): a muted or attenuated stream thins/vanishes in the ribbon
    // instead of pulsing at full detection strength while contributing no
    // sound (REVIEW-DESIGN D2-6 — the display must not contradict the audio).
    const float tonalVis     = juce::jmin(currentTonalGain,     1.0f);
    const float transientVis = juce::jmin(currentTransientGain, 1.0f);
    const float noiseVis     = juce::jmin(currentNoisyGain,     1.0f);

    snapSeq_.fetch_add(1, std::memory_order_release);           // -> odd: write in progress
    std::atomic_thread_fence(std::memory_order_release);
    copyScaledOrZero(snapMagnitudes_, mag, 1.0f);
    copyScaledOrZero(snapTonalMask_, tonal, tonalVis);
    copyScaledOrZero(snapTransientMask_, transient, transientVis);
    copyScaledOrZero(snapNoiseMask_, noise, noiseVis);
    std::atomic_thread_fence(std::memory_order_release);
    snapSeq_.fetch_add(1, std::memory_order_release);           // -> even: stable
}

bool UnravelAudioProcessor::readSpectrumSnapshot(std::vector<float>& magnitudes,
                                                 std::vector<float>& tonalMask,
                                                 std::vector<float>& transientMask,
                                                 std::vector<float>& noiseMask) const
{
    const size_t n = snapMagnitudes_.size();
    if (n == 0)
        return false;

    magnitudes.resize(n);
    tonalMask.resize(n);
    transientMask.resize(n);
    noiseMask.resize(n);

    // Seqlock read: retry on a torn read or while a write is in progress.
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const uint32_t s1 = snapSeq_.load(std::memory_order_acquire);
        if (s1 & 1u)
            continue; // writer mid-update

        std::copy(snapMagnitudes_.begin(),     snapMagnitudes_.end(),     magnitudes.begin());
        std::copy(snapTonalMask_.begin(),      snapTonalMask_.end(),      tonalMask.begin());
        std::copy(snapTransientMask_.begin(),  snapTransientMask_.end(),  transientMask.begin());
        std::copy(snapNoiseMask_.begin(),      snapNoiseMask_.end(),      noiseMask.begin());

        std::atomic_thread_fence(std::memory_order_acquire);
        if (snapSeq_.load(std::memory_order_acquire) == s1)
            return true;
    }
    return false; // contended; caller keeps its previous frame
}

int UnravelAudioProcessor::getNumBins() const noexcept
{
    if (!channelProcessors.empty() && channelProcessors[0])
    {
        return channelProcessors[0]->getNumBins();
    }
    return 0;
}

void UnravelAudioProcessor::rebuildBrightnessTable(double sampleRate)
{
    // Precompute one high-shelf coefficient set per 0.1 dB step across the full
    // -12..+12 dB range. Called only from prepareToPlay (non-real-time).
    brightnessCoeffTable_.clear();
    brightnessCoeffTable_.reserve(kBrightnessTableSize);

    for (int i = 0; i < kBrightnessTableSize; ++i)
    {
        const float gainDb = kBrightnessMinDb + static_cast<float>(i) * kBrightnessStepDb;
        brightnessCoeffTable_.push_back(
            juce::dsp::IIR::Coefficients<float>::makeHighShelf(
                sampleRate,
                kBrightnessFrequency,
                kBrightnessQ,
                juce::Decibels::decibelsToGain(gainDb)));
    }
}

int UnravelAudioProcessor::brightnessTableIndex(float gainDb) const noexcept
{
    const int idx = static_cast<int>(std::round((gainDb - kBrightnessMinDb) / kBrightnessStepDb));
    return juce::jlimit(0, kBrightnessTableSize - 1, idx);
}