#pragma once

#include <JuceHeader.h>
#include <juce_dsp/juce_dsp.h>
#include <zqsfx_ui/audio/ActivityFlag.h>
#include "DSP/HPSSProcessor.h"
#include "Parameters/ParameterDefinitions.h"

class UnravelAudioProcessor : public juce::AudioProcessor
{
public:
    UnravelAudioProcessor();
    ~UnravelAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    // Host "forget everything" (VST3 setProcessing(false), AU Reset): transport stop, relocate,
    // offline-render start. Clears the STFT rings, the mask history, the delay line, the
    // brightness filter and the smoothers so no old audio can come out afterwards.
    // Can arrive on any thread, so it only raises a flag; the next processBlock (or
    // processBlockBypassed) does the clearing on the audio thread, allocation-free.
    void reset() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    // Host bypass virtual. JUCE's default zeros output channels beyond the
    // input count and does NOT route through any compensating delay. With
    // ~43 ms of reported PDC latency (fftSize = 2048 samples), the default
    // would put the bypassed track 2048 samples early relative to parallel
    // routes, breaking phase alignment. Route through the in-plugin
    // latency-matched delay line so the bypassed signal stays aligned with
    // what other plugins on parallel sends produce. See REVIEW-AUDIO.md C3.
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }

    // Editor-size persistence. The editor reports its current size here from
    // resized() (message thread). Storing it on the processor — rather than
    // writing apvts.state on every drag tick — keeps the APVTS ValueTree
    // untouched during resizing, so hosts like Pro Tools don't flag the
    // session "modified" mid-drag. getStateInformation() injects the live size
    // into the copied state at save time, so the current size is always
    // persisted (even while the editor is open) and survives close/reopen.
    // Atomics because, while both calls are normally on the message thread,
    // some hosts call getStateInformation off it. 0 = "not set this session".
    void setEditorSize (int w, int h) noexcept { editorWidth_.store (w, std::memory_order_relaxed);
                                                 editorHeight_.store (h, std::memory_order_relaxed); }
    int  getEditorWidth()  const noexcept { return editorWidth_.load (std::memory_order_relaxed); }
    int  getEditorHeight() const noexcept { return editorHeight_.load (std::memory_order_relaxed); }

    // Request an audio-thread snap of gain smoothers + brightness smoother /
    // IIR to current APVTS values on the next processBlock. Implemented as
    // an atomic flag because SmoothedValue and IIR::Filter::reset() are
    // not safe to mutate from the message thread while processBlock runs.
    void requestParameterStateSnap() noexcept;

    // === Undo (message thread) — APVTS parameter edits are undoable; the
    // editor maps Cmd-Z / Shift-Cmd-Z here.
    juce::UndoManager& getUndoManager() noexcept { return undoManager_; }

    // === A/B compare (message thread only). Two full-state slots; toggling
    // stores the current state into the active slot and recalls the other
    // (first toggle to an empty slot copies the current state = no change).
    bool isSlotB() const noexcept { return currentSlotIsB_.load(std::memory_order_relaxed); }
    void toggleAB();

    // === Presets (message thread only). Sets every parameter to `plainValues` (a parameter
    // missing from the set goes to its default) as ONE undo step, stamps "presetName", and
    // asks the audio thread to snap its smoothers. Built-in and user presets both come here.
    void applyPreset (const juce::NamedValueSet& plainValues, const juce::String& presetName);

    // Resting displays (zqsfx_ui House): the audio thread notes each block's input peak here;
    // the spectrum and meters read it to stop animating after 2 s of silence.
    zqsfx::ui::ActivityFlag activity;

    // === Metering (audio thread writes; UI reads; relaxed atomics). The
    // per-stream values are relayed from channel 0's HPSS inside processBlock
    // so the UI never touches channelProcessors (which prepareToPlay rebuilds).
    float getOutputRms()     const noexcept { return outputRms_.load(std::memory_order_relaxed); }
    float getOutputPeak()    const noexcept { return outputPeak_.load(std::memory_order_relaxed); }
    float getMeterTonal()    const noexcept { return meterTonal_.load(std::memory_order_relaxed); }
    float getMeterNoise()    const noexcept { return meterNoise_.load(std::memory_order_relaxed); }
    float getMeterTransient()const noexcept { return meterTransient_.load(std::memory_order_relaxed); }
    bool  consumeLimiterEngaged() noexcept  { return limiterEngaged_.exchange(false, std::memory_order_relaxed); }

private:
    juce::UndoManager undoManager_;   // declared before apvts (apvts holds a pointer to it)
    juce::AudioProcessorValueTreeState apvts;
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    
    // New DSP pipeline using HPSS algorithm
    static constexpr int numBins = 1025; // 2048/2 + 1 for real FFT
    
    // Per-channel HPSS processor
    std::vector<std::unique_ptr<HPSSProcessor>> channelProcessors;

    // Per-stream gain smoothers live inside each HPSSProcessor and are
    // advanced per-frame inside its processBlock().

    // Current parameter values (updated once per block)
    float currentTonalGain = 1.0f;
    float currentNoisyGain = 1.0f;
    float currentTransientGain = 1.0f;
    float currentSeparation = 0.75f;
    float currentFocus = 0.0f;
    float currentSpectralFloor = 0.0f;  // Default OFF

    // Wet/dry mix (1 = fully wet). Smoothed per sample during ramps; the dry
    // signal is each channel's latency-aligned delay line (readDelayedDry).
    std::atomic<float>* mixParam_ = nullptr;
    juce::SmoothedValue<float> mixSmoother_;
    std::vector<float> dryScratch_;     // sized maxBlockSize in prepareToPlay
    std::vector<float> mixScratch_;     // per-sample mix curve while ramping

    // A/B slots (message thread; also read by getStateInformation, which some hosts call off
    // the message thread, hence the lock: never taken on the audio thread). Saved with the
    // session as an "ABSlots" child of the state copy, never in the live apvts.state, so user
    // presets (copies of apvts.state) carry no slots and slots never nest.
    juce::ValueTree slotA_, slotB_;
    std::atomic<bool> currentSlotIsB_ { false };
    juce::CriticalSection abLock_;   // held only while reading/writing the slot trees, never across host calls
    static constexpr const char* kABSlotsType = "ABSlots";
    // Which slot the live state belongs to, stamped on the tree each toggle installs. A save reads
    // it from the same copy as the parameter values, so the two can never disagree, even if a
    // host saves in the middle of a toggle.
    static constexpr const char* kActiveSlotProp = "abActiveSlot";
    // Bumped by every session restore; a toggle that overlapped one drops its own result.
    uint32_t stateGeneration_ = 0;   // guarded by abLock_
    // Removes every ABSlots child (a 1.6.0 round trip can leave one inside the state or a slot).
    static void stripABSlots(juce::ValueTree& tree);

    // Meters (post-everything output + relayed per-stream levels; audio
    // thread writes, relaxed)
    std::atomic<float> outputRms_      { 0.0f };
    std::atomic<float> outputPeak_     { 0.0f };
    std::atomic<float> meterTonal_     { 0.0f };
    std::atomic<float> meterNoise_     { 0.0f };
    std::atomic<float> meterTransient_ { 0.0f };
    std::atomic<bool>  limiterEngaged_ { false };

    // Solo/Mute state (per stream)
    bool soloTonal = false;
    bool soloNoise = false;
    bool soloTransient = false;
    bool muteTonal = false;
    bool muteNoise = false;
    bool muteTransient = false;

    double currentSampleRate = 48000.0;
    int currentBlockSize = 512;

    // Brightness filter (high shelf for post-processing)
    static constexpr float kBrightnessFrequency = 4000.0f;
    static constexpr float kBrightnessQ = 0.707f;
    static constexpr float kBrightnessMinDb = -12.0f;
    static constexpr float kBrightnessMaxDb = 12.0f;
    static constexpr float kBrightnessStepDb = 0.1f;
    static constexpr int kBrightnessTableSize = 241; // (24 dB / 0.1 dB) + 1, spans -12..+12 inclusive
    std::array<juce::dsp::IIR::Filter<float>, 2> brightnessFilters_;
    std::atomic<float>* brightnessParam_ = nullptr;
    juce::SmoothedValue<float> brightnessGainSmoother_;
    // Precomputed high-shelf coefficients (built off the audio thread in prepareToPlay).
    // processBlock only selects from this table — no coefficient allocation on the audio thread.
    std::vector<juce::dsp::IIR::Coefficients<float>::Ptr> brightnessCoeffTable_;

    void updateParameters() noexcept;
    void updateOutputMeter(const juce::AudioBuffer<float>& buffer,
                           int numChannels, int numSamples) noexcept;
    void rebuildBrightnessTable(double sampleRate);
    int brightnessTableIndex(float gainDb) const noexcept;

    // Audio-thread side of the message-thread snap request. Picks up
    // snapRequested_ in processBlock and applies the snap to smoothers and
    // brightness IIR state in the audio thread, so the work is RT-safe and
    // can't race processBlock's reads.
    void applyParameterStateSnapOnAudioThread() noexcept;

    // Message-thread → audio-thread snap request. release on the writer side
    // pairs with acquire on the audio-thread exchange in processBlock so the
    // new APVTS values (already published via replaceState) are visible to
    // the snap path.
    std::atomic<bool> snapRequested_ { false };

    // reset() -> audio thread (see reset()). Same handshake as snapRequested_.
    std::atomic<bool> resetRequested_ { false };
    void applyPendingResetOnAudioThread() noexcept;

    // Live editor size reported by the editor's resized() (see setEditorSize).
    // 0 means the editor hasn't reported a size this session, so
    // getStateInformation() leaves any previously-restored value untouched.
    std::atomic<int> editorWidth_  { 0 };
    std::atomic<int> editorHeight_ { 0 };

    // Spectrum snapshot (seqlock: single audio-thread writer, single UI-thread reader).
    // Even sequence = stable, odd = write in progress. Writer is wait-free (two atomic
    // stores around a copy); reader retries on a torn read.
    std::vector<float> snapMagnitudes_;
    std::vector<float> snapTonalMask_;
    std::vector<float> snapTransientMask_;
    std::vector<float> snapNoiseMask_;
    std::atomic<uint32_t> snapSeq_ { 0 };
    bool lastPublishedBypassed_ = false;   // audio thread only: gates the one-shot bypass publish
    std::atomic<float> effectiveTransientDb_ { 0.0f };  // post-knee transient gain for the UI
    void publishSpectrumSnapshot(bool bypassed) noexcept;

public:
    /** Effective transient gain in dB after the pad-corner knee and solo/mute
        (what the audio actually uses; the fader shows the raw setting). */
    float getEffectiveTransientDb() const noexcept
    {
        return effectiveTransientDb_.load(std::memory_order_relaxed);
    }

private:

public:
    // Spectrum visualization (thread-safe snapshot).
    // The audio thread publishes the latest analysis frame via a seqlock; the UI
    // copies a consistent snapshot into its own buffers. The UI never touches the
    // live DSP buffers, so there is no data race or dangling-pointer risk.
    // Returns false if no snapshot is available yet (e.g. before prepareToPlay).
    bool readSpectrumSnapshot(std::vector<float>& magnitudes,
                              std::vector<float>& tonalMask,
                              std::vector<float>& transientMask,
                              std::vector<float>& noiseMask) const;
    int getNumBins() const noexcept;
    
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UnravelAudioProcessor)
};