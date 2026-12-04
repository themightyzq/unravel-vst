cmake_minimum_required(VERSION 3.22)

# Universal Binary for macOS (Soundminer compatibility)
# Must be set BEFORE project() to take effect
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build architectures for macOS")
    # Deployment target must be set BEFORE project() so the recorded
    # LC_BUILD_VERSION pins what users can install on. Without this, CI
    # binaries inherit the runner's SDK default (currently macOS 14+ on
    # macos-latest) and would refuse to load on older systems.
    #
    # 11.0 is the hard floor for Universal Binaries: arm64's minimum is
    # macOS 11 (Big Sur, the first arm64 OS), and a Universal Binary's
    # effective minos is the max of all slice minimums. Setting this lower
    # is silently overridden by the linker. If we ever drop the arm64
    # slice, this can be lowered to 10.13.
    # No FORCE — a developer passing -DCMAKE_OSX_DEPLOYMENT_TARGET=... should
    # be able to override this for local testing. CI uses the default.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

# 1.3.1: audit-fix pass — host-bypass PDC, preset-load snap, deployment
# target pinned, AU subtype identity changed (Unrv → UnRv). The AU identity
# change requires a version bump so Logic's (mfr, subtype, version) AU cache
# refreshes instead of colliding with the 1.3.0 entry.
# 1.4.0: first release since 1.1.0 (MIX, meters, A/B + undo, low-register
# isolation, house UI). Deployment target stays 11.0.
# 1.5.0: user presets, foreign-preset rejection, VST3 compatibility with
# pre-1.3.1 sessions.
# 1.7.0: re-release for the ZQ SFX Hub (audit 2026-11-18): zqsfx_ui v0.7.3 House wave (About
# box, update notice, typed values, resting displays), reset() clears stale audio, preset load
# is one undo step, preset Prev/Next, bigger window, A/B kept with the session, microphone
# permission, release zips keep the executable flag.
project(Unravel VERSION 1.7.0)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Add JUCE
add_subdirectory(JUCE)

# The ZQ SFX house UI (tokens, LookAndFeel, bound controls, embedded OFL fonts). Must
# come AFTER JUCE, so its own CMakeLists can detect the juce::juce_gui_basics target
# add_subdirectory(JUCE) just created and skip fetching its own copy of JUCE. Pinned
# by tag: bump deliberately, then re-run unravel_ui_snapshot and compare.
include(FetchContent)
FetchContent_Declare(zqsfx_ui
    GIT_REPOSITORY https://github.com/themightyzq/zqsfx_ui.git
    GIT_TAG v0.7.3
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(zqsfx_ui)

# Resolve COPY_PLUGIN_AFTER_BUILD before juce_add_plugin reads it.
# In CI the system plugin folder is unwritable (Windows requires admin) and
# uninteresting (CI uploads artefacts rather than installing).
if(DEFINED ENV{CI})
    set(UNRAVEL_COPY_PLUGIN_AFTER_BUILD FALSE)
else()
    set(UNRAVEL_COPY_PLUGIN_AFTER_BUILD TRUE)
endif()

# Define the plugin
juce_add_plugin(Unravel
    COMPANY_NAME "ZQ SFX"
    PLUGIN_MANUFACTURER_CODE ZQSF
    # AU subtype: 4 chars, at least one uppercase per Apple's AU spec.
    # The earlier "Unrv" was tolerated by auval but caused case-fold collisions
    # in some host AU caches on re-install. v1.3.x onward: "UnRv". This is an
    # AU identity change — old sessions referring to "Unrv" will not find the
    # plugin until resaved.
    PLUGIN_CODE UnRv
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Unravel"
    PLUGIN_NAME "Unravel"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    # EDITOR_WANTS_KEYBOARD_FOCUS drives the JucePlugin_EditorRequiresKeyboardFocus
    # define. When FALSE, the wrapper attaches the editor to the host window with
    # ComponentPeer::windowIgnoresKeyPresses (see juce_VSTWindowUtilities.h) and the
    # AU EditorCompHolder calls setWantsKeyboardFocus(false) — so key events never
    # reach any control and Tab/arrow-key navigation is impossible. TRUE lets the
    # editor receive keyboard focus so knobs, buttons, the combo and the XY pad are
    # keyboard-operable (backlog D-8/R10 accessibility).
    #
    # Host-interop caveat: with focus enabled the plugin window can capture keys
    # (e.g. Space, arrows) that some hosts otherwise route to transport/edit while
    # the editor is focused. In practice this only happens while a Unravel control
    # is focused; clicking back into the host arrangement returns keys to the host.
    # This is the standard trade-off for any keyboard-accessible plugin UI.
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    # COPY_PLUGIN_AFTER_BUILD installs to the system plugin folder after a
    # local build. Enabled for developer ergonomics; suppressed in CI where
    # the system path is unwritable on Windows (admin required) and
    # uninteresting on all platforms (CI uploads artefacts, doesn't install).
    # JUCE evaluates this argument at configure time, so a generator
    # expression won't gate the post-build step — use a plain bool.
    COPY_PLUGIN_AFTER_BUILD ${UNRAVEL_COPY_PLUGIN_AFTER_BUILD}
    # VST3 subcategories must use Steinberg SDK names so hosts can route
    # correctly. "Spectral" is non-standard; HPSS source separation is closest
    # to Restoration, and brightness adds an EQ stage.
    VST3_CATEGORIES "Fx" "Restoration" "EQ"
    COMPANY_WEBSITE "https://www.zq-sfx.com"
    COMPANY_EMAIL "connect@zq-sfx.com"
    COMPANY_COPYRIGHT "Copyright (c) 2026 ZQ SFX"
    # The Standalone takes live input; without these macOS never asks for the microphone and
    # the input stays silent (audit X1).
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Unravel processes live audio input."
    BUNDLE_ID "com.zqsfx.unravel"
    PLUGIN_DESCRIPTION "Spectral decomposition plugin for tonal/noise separation"
)

# Generate JuceHeader.h
juce_generate_juce_header(Unravel)

# Add source files
target_sources(Unravel
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/DSP/STFTProcessor.cpp
        Source/DSP/STFTProcessor.h
        Source/DSP/MagPhaseFrame.cpp
        Source/DSP/MagPhaseFrame.h
        Source/DSP/MaskEstimator.cpp
        Source/DSP/MaskEstimator.h
        Source/DSP/LowFreqPartialTracker.cpp
        Source/DSP/LowFreqPartialTracker.h
        Source/DSP/HarmonicMaskDetector.cpp
        Source/DSP/HarmonicMaskDetector.h
        Source/GUI/MeterRail.h
        Source/DSP/MaskReconciler.cpp
        Source/DSP/MaskReconciler.h
        Source/DSP/HPSSProcessor.cpp
        Source/DSP/HPSSProcessor.h
        Source/GUI/CustomLookAndFeel.cpp
        Source/GUI/CustomLookAndFeel.h
        Source/GUI/XYPad.cpp
        Source/GUI/XYPad.h
        Source/GUI/SpectrumDisplay.cpp
        Source/GUI/SpectrumDisplay.h
        Source/GUI/Theme.h
        Source/Parameters/ParameterDefinitions.h
        Source/Presets/UserPresets.cpp
        Source/Presets/UserPresets.h
        Source/Presets/BuiltInPresets.h
)

# Add binary data (empty for now)
# juce_add_binary_data(UnravelData
#     SOURCES
#     # Add any images or resources here
# )

# Link libraries (matching HyperPrism pattern for Soundminer compatibility)
target_link_libraries(Unravel
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_plugin_client
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        zqsfx::ui
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Plugin-specific compile definitions (matching HyperPrism exactly)
target_compile_definitions(Unravel
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        # v1.3.1 changed the plugin code from Unrv to UnRv; declare the old VST3 class ID as
        # compatible so hosts that support IPluginCompatibility (Cubase, Nuendo) substitute it.
        "JUCE_VST3_COMPATIBLE_CLASSES=VST3Interface::jucePluginId('ZQSF','Unrv')"
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_JACK=0
        JUCE_ALSA=0
)

# Set plugin binary output directory
set_target_properties(Unravel PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

# ---- UI snapshot tool (headless before/after render gate for the zqsfx_ui migration) ----
# pamplejuce pattern: link against the plugin's own shared-code target ("Unravel", produced by
# juce_add_plugin above) instead of recompiling PluginProcessor.cpp/PluginEditor.cpp a second
# time. juce_generate_juce_header(Unravel)'s generated JuceHeader.h is only added to Unravel's
# OWN include path as PRIVATE (see JUCEUtils.cmake), so it does not propagate through
# target_link_libraries; it is added back explicitly below via JUCE_GENERATED_SOURCES_DIRECTORY.
juce_add_console_app(unravel_ui_snapshot PRODUCT_NAME "unravel_ui_snapshot")
target_sources(unravel_ui_snapshot PRIVATE tools/ui_snapshot/main.cpp)
target_include_directories(unravel_ui_snapshot PRIVATE
    Source
    $<TARGET_PROPERTY:Unravel,JUCE_GENERATED_SOURCES_DIRECTORY>)
target_link_libraries(unravel_ui_snapshot PRIVATE
    Unravel
    zqsfx::ui
    juce::juce_audio_utils
    juce::juce_dsp)

# ---- User-preset round-trip check (ctest) ----
# Same pamplejuce pattern as unravel_ui_snapshot above: link the plugin's own shared-code
# target instead of recompiling PluginProcessor.cpp a second time. Constructs the processor
# directly (no dispatch loop needed -- see tools/ui_snapshot/main.cpp's determinism note) and
# exercises UserPresets::save/load/remove plus a getStateInformation/setStateInformation
# round-trip. UNRAVEL_PRESET_DIR (set on the test below) points it at a throwaway directory
# instead of a real user's preset library.
enable_testing()

juce_add_console_app(unravel_preset_check PRODUCT_NAME "unravel_preset_check")
target_sources(unravel_preset_check PRIVATE tools/preset_check/main.cpp)
target_include_directories(unravel_preset_check PRIVATE
    Source
    $<TARGET_PROPERTY:Unravel,JUCE_GENERATED_SOURCES_DIRECTORY>)
target_link_libraries(unravel_preset_check PRIVATE
    Unravel
    zqsfx::ui
    juce::juce_audio_utils
    juce::juce_dsp)

# Every test that can open the editor keeps the House update check off the network and out of
# the real ~/Library/Application Support/ZQ SFX/Updates (zqsfx_ui 0.7.1). The programs also set
# these themselves in main(), so running one by hand is just as safe.
set(UNRAVEL_TEST_UPDATE_ENV
    "ZQSFX_UPDATE_URL=off"
    "ZQSFX_UPDATE_SETTINGS_DIR=${CMAKE_BINARY_DIR}/test_output/update_settings")

add_test(NAME UserPresetsRoundTrip COMMAND unravel_preset_check)
set_tests_properties(UserPresetsRoundTrip PROPERTIES
    ENVIRONMENT "UNRAVEL_PRESET_DIR=${CMAKE_BINARY_DIR}/test_output/user_presets;${UNRAVEL_TEST_UPDATE_ENV}")

# ---- Editor controls check (ctest) ----
# Opens the real editor headlessly (same pattern as unravel_preset_check) and walks its
# children: every parameter-bound slider must be a zqsfx::ui::Dial (keyboard focus, focus ring,
# Shift+arrow fine step) and double-click must return it to the parameter's default. macOS only:
# the program reports a skip elsewhere (the Linux ctest step has no display server).
juce_add_console_app(unravel_editor_controls_check PRODUCT_NAME "unravel_editor_controls_check")
target_sources(unravel_editor_controls_check PRIVATE tools/editor_controls_check/main.cpp)
target_include_directories(unravel_editor_controls_check PRIVATE
    Source
    $<TARGET_PROPERTY:Unravel,JUCE_GENERATED_SOURCES_DIRECTORY>)
target_link_libraries(unravel_editor_controls_check PRIVATE
    Unravel
    zqsfx::ui
    juce::juce_audio_utils
    juce::juce_dsp)

add_test(NAME EditorControls COMMAND unravel_editor_controls_check)
set_tests_properties(EditorControls PROPERTIES
    ENVIRONMENT "UNRAVEL_PRESET_DIR=${CMAKE_BINARY_DIR}/test_output/editor_presets;${UNRAVEL_TEST_UPDATE_ENV}")

# ---- Processor behaviour check (ctest) ----
# Drives the real processor with no editor: host and parameter bypass keep the 2048-sample delay,
# reset() and leaving bypass let no old audio out, A/B slots survive a session save, a preset
# load is one undo step, and the resting-display activity flag sees loud blocks only.
juce_add_console_app(unravel_processor_check PRODUCT_NAME "unravel_processor_check")
target_sources(unravel_processor_check PRIVATE tools/processor_check/main.cpp)
target_include_directories(unravel_processor_check PRIVATE
    Source
    $<TARGET_PROPERTY:Unravel,JUCE_GENERATED_SOURCES_DIRECTORY>)
target_link_libraries(unravel_processor_check PRIVATE
    Unravel
    zqsfx::ui
    juce::juce_audio_utils
    juce::juce_dsp)

add_test(NAME ProcessorBehaviour COMMAND unravel_processor_check)
set_tests_properties(ProcessorBehaviour PROPERTIES
    ENVIRONMENT "UNRAVEL_PRESET_DIR=${CMAKE_BINARY_DIR}/test_output/processor_presets;${UNRAVEL_TEST_UPDATE_ENV}")

