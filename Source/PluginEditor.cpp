#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters/ParameterDefinitions.h"
#include "Presets/UserPresets.h"
#include "Presets/BuiltInPresets.h"

UnravelAudioProcessorEditor::UnravelAudioProcessorEditor(UnravelAudioProcessor& p)
    : AudioProcessorEditor(&p), audioProcessor(p)
{
    // Apply the themed look to the whole editor (cascades to child controls).
    setLookAndFeel(&lookAndFeel);

    // XY Pad - main control
    xyPad = std::make_unique<XYPad>(audioProcessor.getAPVTS());
    xyPad->setTooltip("Mix Control: Drag to blend between Tonal (horizontal) and Noise (vertical) components. "
                      "Bottom-left = silence, Top-right = full mix of both. "
                      "Scroll to zoom, 1x button to reset zoom. Arrow keys for fine adjustment, Home to reset to 0dB.");
    addAndMakeVisible(xyPad.get());

    // Spectrum Display
    // The display rests (stops animating, shows the dim mark) while hidden or after 2 s of
    // silent input; the processor's ActivityFlag tells it when sound is flowing.
    spectrumDisplay = std::make_unique<SpectrumDisplay>(&audioProcessor.activity);
    spectrumDisplay->setSnapshotCallback(
        [this](std::vector<float>& mag,
               std::vector<float>& tonal,
               std::vector<float>& transient,
               std::vector<float>& noise)
        {
            return audioProcessor.readSpectrumSnapshot(mag, tonal, transient, noise);
        });
    spectrumDisplay->setSampleRate(audioProcessor.getSampleRate());
    spectrumDisplay->setTooltip("Spectrum Display: Shows the frequency content of your audio. "
                                "Sky blue = tonal, yellow = transient, purple = noise components. "
                                "Click LOG/LIN to switch between logarithmic and linear frequency scales.");
    addAndMakeVisible(spectrumDisplay.get());

    // Setup all UI sections
    setupHeader();
    setupKnobs();
    setupSoloMute();
    setupPresets();

    // Level meters (per-stream + output + limiter LED), fed from timerCallback.
    addAndMakeVisible(meterRail);

    // Spectrum scale toggle button. No per-instance buttonColourId/textColourOffId:
    // the house LookAndFeel's drawButtonBackground/drawButtonText always draw from
    // colour::btnText / colour::accent (hover) regardless of instance colours.
    scaleToggleButton.setButtonText("LOG");
    scaleToggleButton.setTooltip("Toggle spectrum display between logarithmic (LOG) and linear (LIN) frequency scale. "
                                  "LOG shows more detail in lower frequencies, LIN shows equal spacing.");
    scaleToggleButton.setHasFocusOutline(true);
    scaleToggleButton.setTitle("Spectrum frequency scale");
    scaleToggleButton.setDescription("Toggle logarithmic or linear frequency scale");
    scaleToggleButton.onClick = [this]() {
        bool newLogState = !spectrumDisplay->isLogScale();
        spectrumDisplay->setLogScale(newLogState);
        scaleToggleButton.setButtonText(newLogState ? "LOG" : "LIN");
    };
    addAndMakeVisible(scaleToggleButton);

    // === Keyboard focus traversal order (D-8/R10) ===
    // Explicit order gives a predictable Tab sequence that follows the visual
    // reading order (header -> XY pad + transient fader -> knob row -> per-stream
    // solo/mute footer -> spectrum scale toggle) instead of the undefined
    // child-add order. The XY pad is a single Tab stop; its internal zoom buttons
    // are intentionally kept out of the Tab order (see XYPad) so the pad reads as
    // one control. Every listed control also has setWantsKeyboardFocus(true)
    // (sliders) or inherits it (buttons/combo).
    int focusOrder = 1;
    bypassButton.setExplicitFocusOrder(focusOrder++);
    abButton.setExplicitFocusOrder(focusOrder++);
    presetPrevButton.setExplicitFocusOrder(focusOrder++);
    presetSelector.setExplicitFocusOrder(focusOrder++);
    presetNextButton.setExplicitFocusOrder(focusOrder++);
    xyPad->setExplicitFocusOrder(focusOrder++);
    transientGainSlider.setExplicitFocusOrder(focusOrder++);
    separationKnob.setExplicitFocusOrder(focusOrder++);
    focusKnob.setExplicitFocusOrder(focusOrder++);
    floorKnob.setExplicitFocusOrder(focusOrder++);
    brightnessKnob.setExplicitFocusOrder(focusOrder++);
    mixKnob.setExplicitFocusOrder(focusOrder++);
    soloTonalButton.setExplicitFocusOrder(focusOrder++);
    muteTonalButton.setExplicitFocusOrder(focusOrder++);
    soloNoiseButton.setExplicitFocusOrder(focusOrder++);
    muteNoiseButton.setExplicitFocusOrder(focusOrder++);
    soloTransientButton.setExplicitFocusOrder(focusOrder++);
    muteTransientButton.setExplicitFocusOrder(focusOrder++);
    scaleToggleButton.setExplicitFocusOrder(focusOrder++);

    // Window configuration
    setResizable(true, true);
    setResizeLimits(minWidth, minHeight, maxWidth, maxHeight);
    // Restore the last editor size. Prefer the processor's live size (set if
    // the editor was opened earlier this session), so close/reopen restores
    // the current size; otherwise fall back to the persisted state, then the
    // default. The processor is the source of truth during a session because
    // resized() reports there rather than to the (host-watched) ValueTree.
    auto& state = audioProcessor.getAPVTS().state;
    const int liveW = audioProcessor.getEditorWidth();
    const int liveH = audioProcessor.getEditorHeight();
    const int storedW = liveW > 0 ? liveW : static_cast<int>(state.getProperty("editorWidth",  defaultWidth));
    const int storedH = liveH > 0 ? liveH : static_cast<int>(state.getProperty("editorHeight", defaultHeight));
    setSize(juce::jlimit(minWidth, maxWidth, storedW), juce::jlimit(minHeight, maxHeight, storedH));

    // Watch for whole-state replacements (UserPresets::load(), toggleAB(), and -- the one case
    // none of the editor's own call sites can see directly -- a host calling
    // setStateInformation()) so the current-preset label resyncs instead of going stale.
    state.addListener(this);
    syncPresetLabelToCurrentState();

    startTimerHz(30);
}

UnravelAudioProcessorEditor::~UnravelAudioProcessorEditor()
{
    stopTimer();
    audioProcessor.getAPVTS().state.removeListener(this);
    // No size persistence here: resized() reports the live size to the
    // processor on every layout, and getStateInformation() stamps it into the
    // saved state. Writing the ValueTree from the destructor would dirty the
    // host session on window close for no benefit.
    // Detach the LookAndFeel before any child component is destroyed.
    setLookAndFeel(nullptr);
}

void UnravelAudioProcessorEditor::setupHeader()
{
    // Title ("UNRAVEL"): hand-drawn in drawBackground(), not a juce::Label — see the
    // titleBounds member comment for why.

    // Bypass button. No per-instance buttonColourId/buttonOnColourId/textColourOffId/
    // textColourOnId: the house LookAndFeel's drawButtonBackground/drawButtonText
    // always draw an "on" TextButton as an colour::accent fill + colour::accentInk
    // text regardless of instance colours (style guide section 6: "Active toggle is
    // an accent fill with accentInk text" — the one house meaning for "engaged"; see
    // docs/ui_migration_report.md for how this affects Bypass/Solo/Mute).
    bypassButton.setButtonText("BYPASS");
    bypassButton.setClickingTogglesState(true);
    bypassButton.setTooltip("Bypass: Turn off all processing and pass audio through unchanged. "
                            "Use this to compare processed vs original sound.");
    // Accessibility: TextButton already wants keyboard focus by default; add the
    // focus ring and a screen-reader name (D-8/R10).
    bypassButton.setHasFocusOutline(true);
    bypassButton.setTitle("Bypass");
    bypassButton.setDescription("Bypass all processing");
    addAndMakeVisible(bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::bypass, bypassButton);

    // A/B compare: label shows the ACTIVE slot; clicking stores the current
    // settings into it and switches to the other slot. Not a real toggle (its text,
    // not its toggle state, carries the A/B meaning), so it always draws in the
    // house's off/gradient state regardless of colour ids — none set here now.
    abButton.setButtonText(audioProcessor.isSlotB() ? "B" : "A");
    abButton.setTooltip("A/B compare: stores the current settings in the active slot "
                        "and switches to the other. The first press copies the current "
                        "sound over, so tweak, then toggle to compare. Cmd-Z undoes "
                        "control edits (switching A/B resets the undo history).");
    abButton.setHasFocusOutline(true);
    abButton.setTitle("A B compare");
    abButton.setDescription("Toggle between two setting slots");
    abButton.onClick = [this]
    {
        audioProcessor.toggleAB();
        abButton.setButtonText(audioProcessor.isSlotB() ? "B" : "A");
    };
    addAndMakeVisible(abButton);

    // Company mark, far right of the header (opposite "UNRAVEL") — also the
    // About-box trigger (style guide section 5). LogoMark already sets its own
    // tooltip/title/description ("About Unravel") from the productName ctor arg.
    logo.onClick = [this] { showAboutBox(); };
    addAndMakeVisible(logo);

    // House Update notice: checks the Hub's version file at most once a day, in the background,
    // and badges the logo when a newer Unravel exists. Never downloads anything. Tests switch it
    // off with ZQSFX_UPDATE_URL=off (zqsfx_ui 0.7.1).
    updateNotice = std::make_unique<zqsfx::ui::UpdateNotice>(logo, "unravel", JucePlugin_VersionString);
}

zqsfx::ui::AboutInfo UnravelAudioProcessorEditor::makeAboutInfo()
{
    zqsfx::ui::AboutInfo info;
    info.productName = "Unravel";
    info.version     = JucePlugin_VersionString;   // from CMakeLists.txt project(... VERSION ...)
    // The old AlertWindow box's credit lines; company, licence and contact are the House
    // box's own rows now.
    info.credits     = { "Built with JUCE.",
                         "Fonts: Barlow Condensed, VT323, IBM Plex Mono (SIL OFL).",
                         "Knobs: CC0 designs from the g200kg KnobGallery." };
    info.sourceUrl   = "https://github.com/themightyzq/unravel-vst";
    info.processor   = &audioProcessor;   // the "Delay:" row, read live (2048 samples)
    info.productId   = "unravel";         // the box's own Update panel
    return info;
}

void UnravelAudioProcessorEditor::showAboutBox()
{
    // The House About box (zqsfx_ui): one card over the editor; Escape, Close or a click
    // outside closes it and focus returns to the logo.
    if (updateNotice != nullptr)
        updateNotice->refresh();
    zqsfx::ui::AboutBox::show(*this, makeAboutInfo(), &logo);
}

void UnravelAudioProcessorEditor::setupKnobs()
{
    // Rotary knobs now come from the house LookAndFeel: filmstrip art picked by dial
    // size, no per-slider fill/outline/thumb colour consulted at all (drawRotarySlider
    // / drawVectorKnob use fixed house tokens only), so the old rotarySliderFillColourId
    // / rotarySliderOutlineColourId / thumbColourId / textBox*ColourId sets are gone —
    // dead code once CustomLookAndFeel stopped overriding drawRotarySlider/drawLabel.
    auto setupKnob = [this](zqsfx::ui::Dial& knob, juce::Label& label,
                            const juce::String& name, const juce::String& tooltip) {
        knob.setSliderStyle(juce::Slider::RotaryVerticalDrag);
        knob.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 60, 16);
        knob.setTooltip(tooltip);
        // Accessibility: the knob is a zqsfx::ui::Dial, which already takes keyboard focus
        // (a Tab stop; arrow keys, Shift+arrow fine step) and shows the focus ring. The
        // Slider's built-in AccessibilityValueInterface announces the value from its
        // APVTS-driven text box. setTitle/setDescription give the screen reader a stable
        // name and help text (D-8/R10, house accessibility floor item 1).
        knob.setTitle(name);
        knob.setDescription(tooltip);
        addAndMakeVisible(knob);

        label.setText(name, juce::dontSendNotification);
        label.setFont(juce::FontOptions(Theme::fontLabel).withStyle("Bold"));
        label.setColour(juce::Label::textColourId, textBright);
        label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);
    };

    setupKnob(separationKnob, separationLabel, "SEPARATION",
              "Separation Strength: How much to split tonal from noise. "
              "Low = subtle, blended. High = dramatic, isolated components.");
    setupKnob(focusKnob, focusLabel, "FOCUS",
              "Detection Bias: Shifts what counts as 'tonal' vs 'noise'. "
              "Negative = more goes to tonal. Positive = more goes to noise. Zero = balanced.");
    setupKnob(floorKnob, floorLabel, "FLOOR",
              "Noise Floor: Cleans up quiet residue in each component. "
              "Zero = natural sound. Higher = harder cutoff, more isolation but less natural. "
              "Note: pushing the XY pad near a corner automatically lifts the effective "
              "floor so the corner can reach full isolation - the knob shows your manual "
              "value; the floor used by the algorithm is max(this, pad asymmetry).");
    setupKnob(brightnessKnob, brightnessLabel, "BRIGHT",
              "Brightness: High shelf filter for adjusting treble after separation. "
              "Negative = darker, Positive = brighter. Zero = no change.");
    setupKnob(mixKnob, mixLabel, "MIX",
              "Wet/Dry Mix: blends the processed sound with the latency-aligned "
              "original. 100% = fully processed; lower values are phase-coherent "
              "parallel processing (no comb filtering).");

    separationAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::separation, separationKnob);
    focusAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::focus, focusKnob);
    floorAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::spectralFloor, floorKnob);
    brightnessAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::brightness, brightnessKnob);
    mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::mix, mixKnob);

    // Double-click returns each knob to its parameter's default; must follow the attachments,
    // which give the sliders their ranges.
    auto& apvts = audioProcessor.getAPVTS();
    zqsfx::ui::setDoubleClickDefault(separationKnob, apvts, ParameterIDs::separation);
    zqsfx::ui::setDoubleClickDefault(focusKnob, apvts, ParameterIDs::focus);
    zqsfx::ui::setDoubleClickDefault(floorKnob, apvts, ParameterIDs::spectralFloor);
    zqsfx::ui::setDoubleClickDefault(brightnessKnob, apvts, ParameterIDs::brightness);
    zqsfx::ui::setDoubleClickDefault(mixKnob, apvts, ParameterIDs::mix);
}

void UnravelAudioProcessorEditor::setupSoloMute()
{
    // No per-instance buttonColourId/buttonOnColourId/textColourOffId/textColourOnId:
    // the house LookAndFeel always draws an "on" TextButton as an colour::accent fill
    // with colour::accentInk text, so a lit SOLO and a lit MUTE now look the same
    // (both read as "engaged", the one house meaning for a lit toggle) — they stay
    // distinguishable by their own permanent "SOLO"/"MUTE" caption and position, per
    // section 3's "colour is never the only signal" (see ui_migration_report.md).
    auto setupButton = [this](juce::TextButton& btn, const juce::String& text,
                              const juce::String& tooltip, const juce::String& accessibleName) {
        btn.setButtonText(text);
        btn.setClickingTogglesState(true);
        btn.setTooltip(tooltip);
        // Accessibility: the on-screen text is just "SOLO"/"MUTE" and repeats
        // across three streams, so give each button a distinct screen-reader
        // name ("Solo Tonal", "Mute Noise", ...) plus the focus ring (D-8/R10).
        btn.setHasFocusOutline(true);
        btn.setTitle(accessibleName);
        btn.setDescription(tooltip);
        addAndMakeVisible(btn);
    };

    // Tonal section label
    tonalLabel.setText("TONAL", juce::dontSendNotification);
    tonalLabel.setFont(juce::FontOptions(Theme::fontLabel).withStyle("Bold"));
    tonalLabel.setColour(juce::Label::textColourId, tonalColor);
    tonalLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(tonalLabel);

    setupButton(soloTonalButton, "SOLO",
                "Solo Tonal: Listen to ONLY the tonal component (harmonics, melodies, sustained sounds). "
                "Great for checking what's being detected as tonal.",
                "Solo Tonal");
    setupButton(muteTonalButton, "MUTE",
                "Mute Tonal: Remove the tonal component from the output. "
                "You'll hear only the noise/texture portion of your audio.",
                "Mute Tonal");

    soloTonalAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::soloTonal, soloTonalButton);
    muteTonalAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::muteTonal, muteTonalButton);

    // Noise section label
    noiseLabel.setText("NOISE", juce::dontSendNotification);
    noiseLabel.setFont(juce::FontOptions(Theme::fontLabel).withStyle("Bold"));
    noiseLabel.setColour(juce::Label::textColourId, noiseColor);
    noiseLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(noiseLabel);

    setupButton(soloNoiseButton, "SOLO",
                "Solo Noise: Listen to ONLY the noise component (transients, textures, breath, ambience). "
                "Great for checking what's being detected as noise.",
                "Solo Noise");
    setupButton(muteNoiseButton, "MUTE",
                "Mute Noise: Remove the noise component from the output. "
                "You'll hear only the tonal/harmonic portion of your audio.",
                "Mute Noise");

    soloNoiseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::soloNoise, soloNoiseButton);
    muteNoiseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::muteNoise, muteNoiseButton);

    // Transient section label
    transientFooterLabel.setText("TRANS", juce::dontSendNotification);
    transientFooterLabel.setFont(juce::FontOptions(Theme::fontLabel).withStyle("Bold"));
    transientFooterLabel.setColour(juce::Label::textColourId, Theme::transient);
    transientFooterLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(transientFooterLabel);

    setupButton(soloTransientButton, "SOLO",
                "Solo Transient: listen to ONLY the transient component (drum hits, plosives, attacks). "
                "Great for checking what's being detected as a transient.",
                "Solo Transient");
    setupButton(muteTransientButton, "MUTE",
                "Mute Transient: remove the transient component from the output. "
                "You'll hear only the tonal + noise (sustained) content.",
                "Mute Transient");

    soloTransientAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::soloTransient, soloTransientButton);
    muteTransientAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::muteTransient, muteTransientButton);

    // Transient gain — vertical fader between the XY pad and the right edge. Only
    // trackColourId survives: CustomLookAndFeel::drawLinearSlider reads it for the
    // fill colour (the meaning-carrying transient hue); backgroundColourId/
    // thumbColourId/textBox*ColourId are dead now (the track/thumb are drawn from
    // fixed house tokens, and the textbox routes through the house drawLabel's
    // Slider-branch, which ignores textBox*ColourId entirely).
    const juce::String transientTooltip =
        "Transient gain: how much of the impulsive content (drum hits, "
        "plosives, attacks) passes through. Pull down to soften attacks; "
        "push up to emphasize them. Note: as the XY pad nears a corner, "
        "the transient stream is scaled down with it (silent at the "
        "exact corner) - pull the pad back toward center to restore it.";
    transientGainSlider.setSliderStyle(juce::Slider::LinearVertical);
    transientGainSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 44, 14);
    transientGainSlider.setColour(juce::Slider::trackColourId, Theme::transient);
    transientGainSlider.setTooltip(transientTooltip);
    // Accessibility: a zqsfx::ui::Dial already takes keyboard focus and draws the focus ring;
    // name it for the screen reader (D-8/R10).
    transientGainSlider.setTitle("Transient Gain");
    transientGainSlider.setDescription(transientTooltip);
    addAndMakeVisible(transientGainSlider);

    // Effective-gain readout: the pad-corner knee can pull the audible
    // transient gain below the fader's setting; this small label surfaces the
    // difference so the fader never silently lies (REVIEW-UX finding 1).
    transientEffLabel.setText("", juce::dontSendNotification);
    transientEffLabel.setFont(juce::FontOptions(Theme::fontSmall));
    transientEffLabel.setColour(juce::Label::textColourId, Theme::transient.withAlpha(0.85f));
    transientEffLabel.setJustificationType(juce::Justification::centred);
    transientEffLabel.setTooltip("The transient gain actually in effect - the XY pad scales the "
                                 "transient stream down as it nears a corner, and Solo/Mute can "
                                 "silence it entirely.");
    addAndMakeVisible(transientEffLabel);

    transientGainLabel.setText("TRANS", juce::dontSendNotification);
    transientGainLabel.setFont(juce::FontOptions(Theme::fontSmall).withStyle("Bold"));
    transientGainLabel.setColour(juce::Label::textColourId, Theme::transient);
    transientGainLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(transientGainLabel);

    transientGainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.getAPVTS(), ParameterIDs::transientGain, transientGainSlider);
    zqsfx::ui::setDoubleClickDefault(transientGainSlider, audioProcessor.getAPVTS(), ParameterIDs::transientGain);
}

void UnravelAudioProcessorEditor::setupPresets()
{
    // Current-preset indicator (see the presetLabel member comment). Small-label style,
    // matching transientEffLabel below: dim/tinted text, no background, non-interactive.
    presetLabel.setJustificationType(juce::Justification::centred);
    presetLabel.setFont(juce::FontOptions(Theme::fontSmall));
    presetLabel.setColour(juce::Label::textColourId, Theme::textDim);
    presetLabel.setInterceptsMouseClicks(false, false);
    presetLabel.setTooltip("The currently loaded preset. Clears once you change a control, "
                           "since the sound no longer matches what was loaded or saved.");
    presetLabel.setTitle("Current preset");
    presetLabel.setDescription("Name of the currently loaded or saved preset, if unchanged");
    addAndMakeVisible(presetLabel);

    // Preset dropdown. This acts as an action menu, not a "current state" indicator: it shows
    // "Presets" when idle and resets after every action, so it can never falsely claim to
    // reflect controls the user has since moved. See refreshPresetMenuItems() for the built-in
    // + user-preset + Save/Rename/Delete/Reveal item list.
    presetSelector.setTextWhenNothingSelected("Presets");
    presetSelector.setSelectedId(0, juce::dontSendNotification);
    // No per-instance backgroundColourId/textColourId/outlineColourId/arrowColourId:
    // the house LookAndFeel's drawComboBox always draws the LCD-dropdown treatment
    // (colour::lcdBg/lcdBorder/lcdText/lcdDim) regardless of instance colours.
    presetSelector.setTooltip("Presets: load a built-in starting point or one of your saved "
                              "presets (this sets ALL controls), or save/rename/delete a preset "
                              "of your own. 'Default' resets to neutral.");
    // Accessibility: ComboBox wants keyboard focus by default; add the focus ring
    // and a screen-reader name. Enter/arrow keys open and step the menu (D-8/R10).
    presetSelector.setHasFocusOutline(true);
    presetSelector.setTitle("Preset");
    presetSelector.setDescription("Load, save, rename, or delete a preset");
    presetSelector.onChange = [this]() { handlePresetMenuSelection(); };
    addAndMakeVisible(presetSelector);

    // Previous / next preset (N6): step through the menu's presets in order without opening it.
    const auto setupStep = [this](juce::TextButton& b, int delta, const juce::String& title,
                                  const juce::String& tip)
    {
        b.setTooltip(tip);
        b.setTitle(title);
        b.setDescription(tip);
        b.setHasFocusOutline(true);
        b.onClick = [this, delta] { stepPreset(delta); };
        addAndMakeVisible(b);
    };
    setupStep(presetPrevButton, -1, "Previous preset",
              "Previous preset: load the one before the current preset in the menu.");
    setupStep(presetNextButton, +1, "Next preset",
              "Next preset: load the one after the current preset in the menu.");

    refreshPresetMenuItems();
}

void UnravelAudioProcessorEditor::refreshPresetMenuItems()
{
    presetSelector.clear(juce::dontSendNotification);

    // BuiltInPresets::all is in menu order; headings go before the first preset of each group.
    for (const auto& preset : BuiltInPresets::all)
    {
        if (preset.menuId == 1) presetSelector.addSectionHeading("General");
        if (preset.menuId == 2) presetSelector.addSectionHeading("Isolate");
        if (preset.menuId == 5) presetSelector.addSectionHeading("By material");
        presetSelector.addItem(preset.name, preset.menuId);
    }

    userPresetNames_ = UserPresets::scan();
    if (! userPresetNames_.isEmpty())
    {
        presetSelector.addSeparator();
        presetSelector.addSectionHeading("User Presets");
        for (int i = 0; i < userPresetNames_.size(); ++i)
            presetSelector.addItem(userPresetNames_[i], userPresetIdBase + i);
    }

    presetSelector.addSeparator();
    presetSelector.addItem("Save preset...", savePresetItemId);
    presetSelector.addItem("Rename preset...", renamePresetItemId);
    presetSelector.addItem("Delete preset...", deletePresetItemId);
    presetSelector.setItemEnabled(renamePresetItemId, ! userPresetNames_.isEmpty());
    presetSelector.setItemEnabled(deletePresetItemId, ! userPresetNames_.isEmpty());
    presetSelector.addItem("Reveal preset folder", revealPresetItemId);

    // clear() resets the text/selection to nothing; keep the idle placeholder rather than
    // leaving the combo showing whatever the just-cleared list happened to leave selected.
    presetSelector.setTextWhenNothingSelected("Presets");
    presetSelector.setSelectedId(0, juce::dontSendNotification);
}

void UnravelAudioProcessorEditor::handlePresetMenuSelection()
{
    const int id = presetSelector.getSelectedId();
    // Reset to the "Presets" placeholder immediately (no notification -> no re-entry) --
    // every branch below is a one-shot action, never a "currently selected" state.
    presetSelector.setSelectedId(0, juce::dontSendNotification);

    if (BuiltInPresets::findByMenuId(id) != nullptr)
    {
        loadBuiltInPreset(id);
        return;
    }

    switch (id)
    {
        case savePresetItemId:   showSavePresetDialog();   return;
        case renamePresetItemId: showRenamePresetDialog(); return;
        case deletePresetItemId: showDeletePresetDialog(); return;
        case revealPresetItemId: revealPresetFolder();     return;
        default: break;
    }

    if (id >= userPresetIdBase && id < userPresetIdBase + userPresetNames_.size())
        loadPresetByName(userPresetNames_[id - userPresetIdBase]);
}

juce::StringArray UnravelAudioProcessorEditor::presetStepOrder() const
{
    juce::StringArray names;
    for (const auto& preset : BuiltInPresets::all)
        names.add(preset.name);
    names.addArray(userPresetNames_);
    return names;
}

void UnravelAudioProcessorEditor::stepPreset(int delta)
{
    // Pick up presets saved or deleted in Finder (or another instance) since the menu was built.
    refreshPresetMenuItems();
    const auto names = presetStepOrder();
    if (names.isEmpty())
        return;

    // From the current preset; with none (or an edited one), Next starts at the first and
    // Previous at the last. A user preset with a built-in's name resolves to the built-in.
    const int current = names.indexOf(presetLabel.getText());
    const int count = names.size();
    const int next = current < 0 ? (delta > 0 ? 0 : count - 1)
                                 : ((current + delta) % count + count) % count;
    loadPresetByName(names[next]);
}

void UnravelAudioProcessorEditor::loadPresetByName(const juce::String& name)
{
    if (const auto* builtIn = BuiltInPresets::findByName(name))
    {
        loadBuiltInPreset(builtIn->menuId);
        return;
    }

    auto result = UserPresets::load(name, audioProcessor);
    if (result.wasOk())
        capturePresetSnapshot(name);
    else
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            "Load Preset Failed", result.getErrorMessage(), "OK", this);
}

void UnravelAudioProcessorEditor::showSavePresetDialog()
{
    auto* aw = new juce::AlertWindow("Save Preset",
        "Save the current control settings as a new preset.",
        juce::MessageBoxIconType::NoIcon, this);
    aw->addTextEditor("name", presetLabel.getText(), "Name:");
    aw->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<UnravelAudioProcessorEditor> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeThis, aw](int result)
        {
            if (result != 1 || safeThis == nullptr)
                return;

            const auto name = aw->getTextEditorContents("name").trim();
            if (name.isEmpty())
                return;

            if (UserPresets::scan().contains(name, true))
            {
                auto* confirm = new juce::AlertWindow("Overwrite Preset?",
                    "A preset named \"" + name + "\" already exists. Overwrite it?",
                    juce::MessageBoxIconType::WarningIcon, safeThis.getComponent());
                confirm->addButton("Overwrite", 1, juce::KeyPress(juce::KeyPress::returnKey));
                confirm->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                confirm->enterModalState(true, juce::ModalCallbackFunction::create(
                    [safeThis, name](int confirmResult)
                    {
                        if (confirmResult == 1 && safeThis != nullptr)
                            safeThis->doSavePreset(name, true);
                    }), true);
            }
            else
            {
                safeThis->doSavePreset(name, false);
            }
        }), true);
}

void UnravelAudioProcessorEditor::doSavePreset(const juce::String& name, bool overwrite)
{
    auto result = UserPresets::save(name, audioProcessor.getAPVTS(), overwrite);
    if (result.wasOk())
    {
        capturePresetSnapshot(name);
        refreshPresetMenuItems();
    }
    else
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
            "Save Preset Failed", result.getErrorMessage(), "OK", this);
    }
}

void UnravelAudioProcessorEditor::showRenamePresetDialog()
{
    const auto names = UserPresets::scan();
    if (names.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
            "Rename Preset", "There are no user presets to rename.", "OK", this);
        return;
    }

    juce::PopupMenu menu;
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i]);

    juce::Component::SafePointer<UnravelAudioProcessorEditor> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetSelector),
        [safeThis, names](int chosen)
        {
            if (chosen <= 0 || safeThis == nullptr)
                return;
            safeThis->promptRenamePreset(names[chosen - 1]);
        });
}

void UnravelAudioProcessorEditor::promptRenamePreset(const juce::String& oldName)
{
    auto* aw = new juce::AlertWindow("Rename Preset",
        "Rename \"" + oldName + "\" to:",
        juce::MessageBoxIconType::NoIcon, this);
    aw->addTextEditor("name", oldName, "New name:");
    aw->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<UnravelAudioProcessorEditor> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeThis, aw, oldName](int result)
        {
            if (result != 1 || safeThis == nullptr)
                return;

            const auto newName = aw->getTextEditorContents("name").trim();
            if (newName.isEmpty() || newName == oldName)
                return;

            auto renameResult = UserPresets::rename(oldName, newName);
            if (renameResult.wasOk())
            {
                // If the renamed preset is the one currently shown as active (unedited since
                // it loaded), keep the label in sync with its new name.
                if (safeThis->presetLabel.getText() == oldName)
                    safeThis->capturePresetSnapshot(newName);
                safeThis->refreshPresetMenuItems();
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    "Rename Preset Failed", renameResult.getErrorMessage(), "OK", safeThis.getComponent());
            }
        }), true);
}

void UnravelAudioProcessorEditor::showDeletePresetDialog()
{
    const auto names = UserPresets::scan();
    if (names.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
            "Delete Preset", "There are no user presets to delete.", "OK", this);
        return;
    }

    juce::PopupMenu menu;
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i]);

    juce::Component::SafePointer<UnravelAudioProcessorEditor> safeThis(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetSelector),
        [safeThis, names](int chosen)
        {
            if (chosen <= 0 || safeThis == nullptr)
                return;
            safeThis->promptDeletePreset(names[chosen - 1]);
        });
}

void UnravelAudioProcessorEditor::promptDeletePreset(const juce::String& name)
{
    auto* aw = new juce::AlertWindow("Delete Preset",
        "Permanently delete \"" + name + "\"? This cannot be undone.",
        juce::MessageBoxIconType::WarningIcon, this);
    aw->addButton("Delete", 1, juce::KeyPress(juce::KeyPress::returnKey));
    aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<UnravelAudioProcessorEditor> safeThis(this);
    aw->enterModalState(true, juce::ModalCallbackFunction::create(
        [safeThis, name](int result)
        {
            if (result != 1 || safeThis == nullptr)
                return;

            auto removeResult = UserPresets::remove(name);
            if (removeResult.wasOk())
            {
                if (safeThis->presetLabel.getText() == name)
                {
                    safeThis->audioProcessor.getAPVTS().state.setProperty("presetName", "", nullptr);
                    safeThis->presetLabel.setText("", juce::dontSendNotification);
                    safeThis->presetSnapshot_ = juce::ValueTree();
                }
                safeThis->refreshPresetMenuItems();
            }
            else
            {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    "Delete Preset Failed", removeResult.getErrorMessage(), "OK", safeThis.getComponent());
            }
        }), true);
}

void UnravelAudioProcessorEditor::revealPresetFolder()
{
    auto dir = UserPresets::getPresetDirectory();
    if (! dir.isDirectory())
        dir.createDirectory();
    dir.revealToUser();
}

void UnravelAudioProcessorEditor::capturePresetSnapshot(const juce::String& name)
{
    audioProcessor.getAPVTS().state.setProperty("presetName", name, nullptr);
    syncPresetLabelToCurrentState();
}

void UnravelAudioProcessorEditor::syncPresetLabelToCurrentState()
{
    auto& apvts = audioProcessor.getAPVTS();
    const auto name = apvts.state.getProperty("presetName", "").toString();
    presetLabel.setText(name, juce::dontSendNotification);

    // copyState() already returns a detached deep copy (it flushes live parameter values into
    // a fresh ValueTree via createCopy() -- see AudioProcessorValueTreeState::copyState()), so
    // this is a real, independent snapshot to compare future state against, not a reference
    // that would silently track live edits.
    presetSnapshot_ = name.isEmpty() ? juce::ValueTree() : apvts.copyState();
}

void UnravelAudioProcessorEditor::updatePresetDirtyState()
{
    if (! presetSnapshot_.isValid())
        return; // no active preset identity to protect

    auto& apvts = audioProcessor.getAPVTS();
    if (! apvts.copyState().isEquivalentTo(presetSnapshot_))
    {
        // Something changed since the preset was loaded/saved (a control was moved, or host
        // automation wrote a parameter): the name no longer describes the current sound, so
        // stop claiming it (the H7 defect this feature must not reintroduce — see TODO.md).
        apvts.state.setProperty("presetName", "", nullptr);
        presetLabel.setText("", juce::dontSendNotification);
        presetSnapshot_ = juce::ValueTree();
    }
}

void UnravelAudioProcessorEditor::valueTreeRedirected(juce::ValueTree&)
{
    // replaceState() fires this on whatever thread called it, and some hosts restore state off
    // the message thread; components are only touched on the message thread.
    const auto refresh = [](UnravelAudioProcessorEditor& ed)
    {
        ed.syncPresetLabelToCurrentState();
        // A session reload also restores the A/B slots (N8); show the active one.
        ed.abButton.setButtonText(ed.audioProcessor.isSlotB() ? "B" : "A");
    };

    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        refresh(*this);
        return;
    }

    // Copy the member made on the message thread: building a SafePointer here, on a host thread,
    // could race the lazy creation of the editor's weak-reference master.
    auto safeThis = selfRef_;
    juce::MessageManager::callAsync([safeThis, refresh]
    {
        if (safeThis != nullptr)
            refresh(*safeThis);
    });
}

void UnravelAudioProcessorEditor::loadBuiltInPreset(int menuId)
{
    const auto* preset = BuiltInPresets::findByMenuId(menuId);
    if (preset == nullptr)
        return;

    // The processor sets every parameter as one undo step (gesture-wrapped, so automation
    // write/touch records it), snaps the smoothers and stamps "presetName". The XY pad follows
    // the tonal/noise parameters on its own.
    audioProcessor.applyPreset(BuiltInPresets::values(*preset), preset->name);
    capturePresetSnapshot(preset->name);
}

void UnravelAudioProcessorEditor::paint(juce::Graphics& g)
{
    drawBackground(g);
    drawSectionDividers(g);
}

void UnravelAudioProcessorEditor::drawBackground(juce::Graphics& g)
{
    // Editor chrome: the house chassis gradient (style guide section 5 / Phase1 item
    // 5), not a flat fill.
    g.setGradientFill(zqsfx::ui::gradients::chassis(getLocalBounds().toFloat()));
    g.fillAll();

    // "UNRAVEL" wordmark: hand-drawn, bespoke bold treatment (see the titleBounds
    // member comment for why this stays off the house silk font), logoBright per
    // Tokens.h ("wordmark") — never accent, which means "active" and nothing else.
    g.setFont(juce::FontOptions(Theme::fontTitle).withStyle("Bold"));
    g.setColour(zqsfx::ui::colour::logoBright);
    g.drawText("UNRAVEL", titleBounds, juce::Justification::centredLeft, false);
}

void UnravelAudioProcessorEditor::drawSectionDividers(juce::Graphics& g)
{
    // Hairlines: colour::ruleTitle (style guide: "outlines -> ruleTitle/panelBorder"),
    // not Theme::bgLight (== panelTop, a panel FACE colour, not a hairline colour).
    g.setColour(zqsfx::ui::colour::ruleTitle);

    auto bounds = getLocalBounds();

    // Line below header
    g.drawHorizontalLine(headerHeight, 0, static_cast<float>(bounds.getWidth()));

    // Line below spectrum
    g.drawHorizontalLine(headerHeight + currentSpectrumHeight(), 0, static_cast<float>(bounds.getWidth()));

    // Line above knobs (below XY pad)
    int knobTop = bounds.getHeight() - soloMuteHeight - currentKnobAreaHeight();
    g.drawHorizontalLine(knobTop, 0, static_cast<float>(bounds.getWidth()));

    // Line above solo/mute bar
    g.drawHorizontalLine(bounds.getHeight() - soloMuteHeight, 0, static_cast<float>(bounds.getWidth()));
}

void UnravelAudioProcessorEditor::resized()
{
    auto bounds = getLocalBounds();

    const int padding = Theme::pad;

    // === HEADER ===
    auto header = bounds.removeFromTop(headerHeight).reduced(padding, 0);
    // Justification::centredLeft in drawBackground() centers the wordmark vertically
    // within the full header slice, so titleBounds needs no manual top-trim.
    titleBounds = header.removeFromLeft(90);

    // Company mark at the FAR right of the header (opposite the wordmark, style guide
    // section 5), reserved before Bypass/A-B so it's always the rightmost element even
    // at the minimum window width. Never shrinks (Phase1 item 6: shrink the title
    // before the logo if the header is ever tight).
    auto logoArea = header.removeFromRight(36);
    logo.setBounds(logoArea.withSizeKeepingCentre(28, 28));

    // Right side: Bypass button (wide enough that "BYPASS" isn't clipped)
    // with the A/B slot toggle beside it.
    auto headerRight = header.removeFromRight(108);
    bypassButton.setBounds(headerRight.removeFromRight(64).reduced(2, 8));
    abButton.setBounds(headerRight.removeFromRight(36).reduced(2, 8));

    // Center: Preset dropdown, with the current-preset name in a sliver underneath —
    // width capped so wide windows don't balloon it into a 400+ px bar (D2-4).
    auto presetArea = header.reduced(20, 4);
    if (presetArea.getWidth() > 240)
        presetArea = presetArea.withSizeKeepingCentre(240, presetArea.getHeight());
    {
        auto presetRow = presetArea.removeFromTop(24);
        presetPrevButton.setBounds(presetRow.removeFromLeft(24));
        presetNextButton.setBounds(presetRow.removeFromRight(24));
        presetSelector.setBounds(presetRow.reduced(2, 0));
    }
    presetLabel.setBounds(presetArea);

    // === SPECTRUM DISPLAY === (grows with the window — see currentSpectrumHeight)
    auto spectrumArea = bounds.removeFromTop(currentSpectrumHeight()).reduced(padding, 4);
    spectrumDisplay->setBounds(spectrumArea);

    // LOG/LIN lives ON the spectrum it controls (D2-5: it used to sit in the
    // footer, five sections away, styled like part of the TRANS group). Placed
    // left of the right-edge dB labels (18 pt, up to about 50 px wide, see
    // SpectrumDisplay::drawLabels); added after the display so it z-orders
    // above it.
    scaleToggleButton.setBounds(spectrumArea.getRight() - 112, spectrumArea.getY() + 3, 40, 18);

    // === FOOTER BAR (per-stream Solo/Mute) ===
    auto footerBar = bounds.removeFromBottom(soloMuteHeight).reduced(padding, 6);
    // JUCE's resize grip is an 18x18 corner component pinned to the editor's bottom-right
    // (AudioProcessorEditor::resized). Keep footer controls clear of it, with a 2 px gap.
    constexpr int resizeGripClearance = 20;
    footerBar.removeFromRight(resizeGripClearance - padding);

    // Three compact groups: TONAL | NOISE | TRANS  (each label 42 + S 44 + M 44 = 130).
    // Width budget at the 480px min: 480 - 2*padding(10) - scaleToggle(48) = 412.
    // 3 groups * 130 + 2 inter-group gaps * 6 = 402, leaving 10px of slack.
    // Anything wider than 130 per group will start clipping into the scale toggle
    // at the minimum window size — bump the resize limits first if a 4th group
    // is ever added.
    const auto layoutGroup = [](juce::Rectangle<int>& bar, juce::Label& label,
                                juce::TextButton& solo, juce::TextButton& mute)
    {
        auto group = bar.removeFromLeft(130);
        label.setBounds(group.removeFromLeft(42).reduced(0, 8));
        solo.setBounds(group.removeFromLeft(44).reduced(0, 5));
        mute.setBounds(group.removeFromLeft(44).reduced(0, 5));
    };

    layoutGroup(footerBar, tonalLabel,            soloTonalButton,     muteTonalButton);
    footerBar.removeFromLeft(6);
    layoutGroup(footerBar, noiseLabel,            soloNoiseButton,     muteNoiseButton);
    footerBar.removeFromLeft(6);
    layoutGroup(footerBar, transientFooterLabel,  soloTransientButton, muteTransientButton);

    // === KNOB AREA === (five knobs: SEPARATION / FOCUS / FLOOR / BRIGHT / MIX)
    auto knobArea = bounds.removeFromBottom(currentKnobAreaHeight()).reduced(padding, 4);
    const int knobWidth = knobArea.getWidth() / 5;

    const auto layoutKnob = [&knobArea, knobWidth](juce::Label& label, juce::Slider& knob,
                                                   bool last = false)
    {
        auto area = last ? knobArea : knobArea.removeFromLeft(knobWidth);
        label.setBounds(area.removeFromTop(16));
        knob.setBounds(area.reduced(4, 0));
    };
    layoutKnob(separationLabel, separationKnob);
    layoutKnob(focusLabel,      focusKnob);
    layoutKnob(floorLabel,      floorKnob);
    layoutKnob(brightnessLabel, brightnessKnob);
    layoutKnob(mixLabel,        mixKnob, true);

    // === XY PAD + METER RAIL + TRANSIENT FADER ===
    // The XY pad covers Tonal × Noise (the two streams a user wants to play
    // with continuously). The Transient stream gets a dedicated vertical fader
    // on the right; the meter rail sits between pad and fader.
    bounds = bounds.reduced(padding);
    const int transientColW = 48;
    const int meterColW     = 46;
    const int colGap        = 8;

    auto transientCol = bounds.removeFromRight(transientColW);
    transientGainLabel.setBounds(transientCol.removeFromTop(16));
    transientEffLabel.setBounds(transientCol.removeFromBottom(14));
    transientGainSlider.setBounds(transientCol);

    bounds.removeFromRight(colGap);
    auto meterCol = bounds.removeFromRight(meterColW);
    meterRail.setBounds(meterCol.reduced(0, 16));

    bounds.removeFromRight(colGap);
    xyPad->setBounds(bounds);

    // Report the current size to the processor (a plain atomic member, NOT the
    // APVTS ValueTree) so drag-resizing doesn't dirty the host session.
    // getStateInformation() stamps this into the saved state at save time.
    audioProcessor.setEditorSize(getWidth(), getHeight());
}

bool UnravelAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    // Cmd-Z / Shift-Cmd-Z (Ctrl on Windows/Linux): undo/redo parameter edits.
    // APVTS routes attachment edits through the processor's UndoManager.
    const auto noShift = juce::ModifierKeys::commandModifier;
    const auto withShift = juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier;

    // Return true even when there is nothing to undo/redo: the plugin owns
    // the chord while its editor is focused — forwarding it would trigger the
    // HOST's undo, which is far more destructive than a no-op.
    // After either, check at once (not at the next timer tick) whether the values still match the
    // loaded preset, and clear its name if not. Never re-stamps a name.
    if (key == juce::KeyPress('z', noShift, 0))
    {
        audioProcessor.getUndoManager().undo();
        updatePresetDirtyState();
        return true;
    }
    if (key == juce::KeyPress('z', withShift, 0))
    {
        audioProcessor.getUndoManager().redo();
        updatePresetDirtyState();
        return true;
    }

    return juce::AudioProcessorEditor::keyPressed(key);
}

void UnravelAudioProcessorEditor::timerCallback()
{
    // Standalone only: seed keyboard focus once the editor is actually on
    // screen so Tab traversal has a visible starting point (REVIEW-DESIGN
    // D2-2 — with no initially-focused component, Tab had nowhere to start
    // and the focus rings never appeared). Done from the timer because the
    // editor is added to its window before the window is shown, so no
    // hierarchy callback fires at the moment it becomes visible. In a DAW we
    // deliberately do NOT steal focus on open — the host owns the keyboard
    // (Space = transport!) until the user clicks into the editor; a click
    // focuses that control and Tab works from there.
    if (juce::JUCEApplicationBase::isStandaloneApp() && isShowing())
    {
        // Idempotent, not one-shot: when the standalone window becomes key,
        // macOS gives keyboard focus to the DocumentWindow ITSELF (verified
        // by instrumentation — not to any control), so Tab traversal has no
        // useful starting point and the focus rings never appear. Seed the
        // first control whenever focus is nowhere or parked on the top-level
        // window. Never steals from a real control (e.g. the wrapper's
        // Settings button or wherever the user has tabbed to).
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (focused == nullptr || focused == getTopLevelComponent())
            if (auto* peer = getPeer(); peer != nullptr && peer->isFocused())
                bypassButton.grabKeyboardFocus();
    }

    spectrumDisplay->setSampleRate(audioProcessor.getSampleRate());

    // Feed the meter rail from the processor's relayed atomics. (Per-stream
    // bars and the limiter LED reflect channel 0 — a compact mono-ized meter,
    // not a per-channel pair; the output bar covers both channels.)
    meterRail.setLevels(audioProcessor.getMeterTonal(), audioProcessor.getMeterNoise(),
                        audioProcessor.getMeterTransient(),
                        audioProcessor.getOutputRms(), audioProcessor.getOutputPeak(),
                        audioProcessor.consumeLimiterEngaged());

    // Demarcate undo transactions ~once per second. Host automation reaches
    // the APVTS tree via a message-thread flush that never opens a new
    // transaction on its own, so without this the single open transaction
    // grows without bound for the session (UndoManager only prunes inside
    // beginNewTransaction) and one Cmd-Z would revert everything. UI gestures
    // still open their own (finer) transactions at gesture start.
    if (++undoDemarcationTick_ >= 30)
    {
        undoDemarcationTick_ = 0;
        audioProcessor.getUndoManager().beginNewTransaction();
    }

    // Current-preset label: check a few times a second (not every 30 Hz tick) whether the
    // live state has diverged from the last loaded/saved preset, and clear the name if so.
    if (++presetDirtyCheckTick_ >= 6)
    {
        presetDirtyCheckTick_ = 0;
        updatePresetDirtyState();
    }

    // Surface the post-knee effective transient gain when it meaningfully
    // differs from the fader's setting (pad near a corner, or solo/mute).
    const float setDb = (float) transientGainSlider.getValue();
    const float effDb = audioProcessor.getEffectiveTransientDb();
    juce::String text;
    if (std::abs(effDb - setDb) > 0.5f)
        text = (effDb <= -59.5f) ? juce::String("eff -inf")
                                 : "eff " + juce::String(effDb, 1) + " dB";
    if (text != transientEffLabel.getText())
        transientEffLabel.setText(text, juce::dontSendNotification);
}
