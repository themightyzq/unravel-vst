// unravel_editor_controls_check: opens the real editor headlessly (same link-against-Unravel
// pattern as unravel_preset_check and unravel_ui_snapshot) and walks every child, checking
// the house control behaviour of each parameter-bound slider:
//
//   1. it is a zqsfx::ui::Dial (keyboard focus, focus ring, Shift+arrow fine step),
//   2. it wants keyboard focus and shows a focus outline, drawn by the house LookAndFeel,
//   3. a double-click returns it to its PARAMETER's default (not a hand-copied constant),
//   4. it appears in the editor's keyboard-focus traversal (Tab reaches it),
//   5. it knows its parameter, so a typed value reaches the host as one gesture (zqsfx_ui 0.7).
//
// Then the 1.7.0 House wave: the logo opens the House About box (credits, source link, the
// 2048-sample delay row, the "unravel" update id); Previous / Next step through the presets in
// menu order and are proper controls; the window can grow to 1600 x 1200; the spectrum and the
// meter rail rest while the editor is not on screen.
//
// The update check is switched off (ZQSFX_UPDATE_URL=off) and pointed at a temp folder before the
// editor exists, so this never fetches anything or writes the real ZQ SFX/Updates folder.
//
// A slider is matched to its parameter by moving each parameter off its default and seeing
// which slider follows; a slider that follows no parameter is itself a failure. With plain
// juce::Slider members the Dial and double-click checks fail.
//
// macOS only: the CI ctest step on Linux has no display server (no xvfb), so the program
// reports a skip and returns 0 there, the way a GUI check has to.

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters/ParameterDefinitions.h"
#include <zqsfx_ui/zqsfx_ui.h>
#include "GUI/SpectrumDisplay.h"
#include "GUI/MeterRail.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

#if JUCE_MAC
namespace
{
    int failureCount = 0;
    int checksRun = 0;

    // SEPARATION, FOCUS, FLOOR, BRIGHT, MIX and the TRANS fader. A walk that finds fewer has
    // missed children.
    constexpr int EXPECTED_SLIDERS = 6;

    void check(bool condition, const juce::String& what)
    {
        ++checksRun;
        if (!condition)
        {
            std::cout << "FAIL: " << what << std::endl;
            ++failureCount;
        }
        else
        {
            std::cout << "pass: " << what << std::endl;
        }
    }

    void collectSliders(juce::Component& parent, std::vector<juce::Slider*>& out)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* slider = dynamic_cast<juce::Slider*>(child))
                out.push_back(slider);
            collectSliders(*child, out);
        }
    }

    template <typename T>
    void collect(juce::Component& parent, std::vector<T*>& out)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* t = dynamic_cast<T*>(child))
                out.push_back(t);
            collect(*child, out);
        }
    }

    juce::TextButton* buttonTitled(juce::Component& parent, const juce::String& title)
    {
        std::vector<juce::TextButton*> buttons;
        collect(parent, buttons);
        for (auto* b : buttons)
            if (b->getTitle() == title)
                return b;
        return nullptr;
    }

    juce::String nameOf(const juce::Slider& s)
    {
        return s.getTitle().isNotEmpty() ? s.getTitle() : juce::String("<untitled slider>");
    }
}
#endif

int main()
{
   #if JUCE_MAC
    const auto updateDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                               .getChildFile("unravel_editor_controls_check_updates");
    setenv("ZQSFX_UPDATE_URL", "off", 1);
    setenv("ZQSFX_UPDATE_SETTINGS_DIR", updateDir.getFullPathName().toRawUTF8(), 1);
    if (juce::SystemStats::getEnvironmentVariable("UNRAVEL_PRESET_DIR", {}).isEmpty())
        setenv("UNRAVEL_PRESET_DIR", juce::File::getSpecialLocation(juce::File::tempDirectory)
                                         .getChildFile("unravel_editor_controls_check_presets")
                                         .getFullPathName().toRawUTF8(), 1);

    juce::ScopedJuceInitialiser_GUI gui;
    {
        UnravelAudioProcessor processor;
        // A host prepares before opening the editor; the About box's delay row reads 0 otherwise.
        processor.prepareToPlay(48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        check(editor != nullptr, "editor was created");
        if (editor == nullptr)
            return 1;

        std::vector<juce::Slider*> sliders;
        collectSliders(*editor, sliders);
        check(static_cast<int>(sliders.size()) == EXPECTED_SLIDERS,
              "the editor tree holds " + juce::String(EXPECTED_SLIDERS) + " sliders (found "
                  + juce::String(static_cast<int>(sliders.size())) + ")");

        // Slider -> parameter, by moving each parameter off its default in turn.
        std::vector<juce::RangedAudioParameter*> boundTo(sliders.size(), nullptr);
        std::vector<int> matches(sliders.size(), 0);
        for (auto* base : processor.getParameters())
        {
            auto* param = dynamic_cast<juce::RangedAudioParameter*>(base);
            if (param == nullptr)
                continue;

            const float def = param->getDefaultValue();
            std::vector<double> before;
            for (auto* s : sliders)
                before.push_back(s->getValue());

            param->setValueNotifyingHost(def < 0.5f ? def + 0.4f : def - 0.4f);
            for (size_t i = 0; i < sliders.size(); ++i)
                if (std::abs(sliders[i]->getValue() - before[i]) > 1.0e-9)
                {
                    boundTo[i] = param;
                    ++matches[i];
                }
            param->setValueNotifyingHost(def);
        }

        int wordReadouts = 0;   // word readouts typed into a Type-a-value box, across every knob
        // Every slider in the plugin editor is parameter-bound, so every one must be matched.
        for (size_t i = 0; i < sliders.size(); ++i)
        {
            auto& s = *sliders[i];
            const auto name = nameOf(s);
            check(matches[i] == 1, name + ": bound to exactly one parameter");
            if (matches[i] != 1)
                continue;

            check(dynamic_cast<zqsfx::ui::Dial*>(&s) != nullptr, name + ": is a zqsfx::ui::Dial");
            check(s.getWantsKeyboardFocus(), name + ": wants keyboard focus");
            check(s.hasFocusOutline(), name + ": shows the focus outline");
            check(dynamic_cast<zqsfx::ui::LookAndFeel*>(&s.getLookAndFeel()) != nullptr,
                  name + ": its LookAndFeel is the house one (draws the focus ring)");
            check(s.isDoubleClickReturnEnabled(), name + ": double-click return is enabled");
            if (auto* dial = dynamic_cast<zqsfx::ui::Dial*>(&s))
                check(dial->valueEntry.hasParameter(),
                      name + ": knows its parameter, so a typed value reaches the host (setDoubleClickDefault)");

            // Typing the readout back gives the same value (SK4n saw "50" become 100 % when the
            // readout was formatted in the editor but parsed by the default reader). Typed text
            // goes through slider.getValueFromText, as ValueEntry does. Eleven points across the
            // range, both ends included ("-inf", "OFF", "Tonal 100", "Neutral", "Noise 100").
            {
                auto* param = boundTo[i];
                const double tolerance = juce::jmax(1.0e-3, param->getNormalisableRange().interval * 0.5 + 1.0e-3);
                juce::String firstWrong;
                // Plus two points just off the default, where a readout is most often rounded
                // to a word ("Neutral").
                std::vector<double> points;
                for (int k = 0; k <= 10; ++k)
                    points.push_back(param->convertFrom0to1(static_cast<float>(k) / 10.0f));
                const auto& range = param->getNormalisableRange();
                const double def = param->convertFrom0to1(param->getDefaultValue());
                const double step = juce::jmax(static_cast<double>(range.interval), (range.end - range.start) / 100.0) * 5.0;
                for (const double v : { def - step, def + step })
                    if (v >= range.start && v <= range.end)
                        points.push_back(range.snapToLegalValue(static_cast<float>(v)));
                for (const double v : points)
                {
                    const auto text = s.getTextFromValue(v);
                    const double back = s.getValueFromText(text);
                    if (std::abs(back - v) > tolerance && firstWrong.isEmpty())
                        firstWrong = "\"" + text + "\" reads back as " + juce::String(back, 3)
                                   + ", was " + juce::String(v, 3);
                }
                check(firstWrong.isEmpty(), name + ": typing its own readout gives the same value"
                                            + (firstWrong.isNotEmpty() ? " (" + firstWrong + ")" : juce::String()));

                // A word readout ("-inf", "OFF", "Neutral") typed into the Type-a-value box itself
                // lands on its value. The round trip above skips ValueEntry, which refused any
                // text without a digit until zqsfx_ui 0.7.2.
                if (auto* dial = dynamic_cast<zqsfx::ui::Dial*>(&s))
                {
                    const double before = s.getValue();
                    juce::String wordWrong;
                    for (const double v : points)
                    {
                        const auto text = s.getTextFromValue(v);
                        if (text.containsAnyOf("0123456789"))
                            continue;
                        ++wordReadouts;
                        // Start from the far end, so landing on v proves the text moved the knob.
                        const double away = std::abs(v - range.start) > std::abs(v - range.end) ? range.start
                                                                                                  : range.end;
                        s.setValue(away, juce::dontSendNotification);
                        const bool accepted = dial->valueEntry.applyText(text);
                        if ((!accepted || std::abs(s.getValue() - v) > tolerance) && wordWrong.isEmpty())
                            wordWrong = "\"" + text + "\" "
                                      + (accepted ? "lands on " + juce::String(s.getValue(), 3) + ", not "
                                                        + juce::String(v, 3)
                                                  : juce::String("is refused"));
                    }
                    s.setValue(before, juce::sendNotificationSync);
                    check(wordWrong.isEmpty(), name + ": the Type-a-value box accepts its word readouts"
                                               + (wordWrong.isNotEmpty() ? " (" + wordWrong + ")" : juce::String()));
                }
            }

            const double paramDefault = boundTo[i]->convertFrom0to1(boundTo[i]->getDefaultValue());
            check(std::abs(s.getDoubleClickReturnValue() - paramDefault) < 1.0e-4,
                  name + ": double-click returns to the parameter default ("
                      + juce::String(paramDefault, 3) + ", slider says "
                      + juce::String(s.getDoubleClickReturnValue(), 3) + ")");
        }

        // Unravel has word readouts ("-inf", "OFF", "Neutral"), so the word check above must have run.
        check(wordReadouts >= 3, "the Type-a-value word check covered at least 3 word readouts (saw "
                                     + juce::String(wordReadouts) + ")");

        // Tab reaches every visible, enabled slider.
        std::unique_ptr<juce::ComponentTraverser> traverser(editor->createKeyboardFocusTraverser());
        auto order = traverser->getAllComponents(editor.get());
        for (auto* s : sliders)
        {
            if (!s->isVisible() || !s->isEnabled())
                continue;
            check(std::find(order.begin(), order.end(), s) != order.end(),
                  nameOf(*s) + ": is in the keyboard-focus (Tab) order");
        }
        std::cout << "tab order:";
        for (auto* c : order)
        {
            const auto label = c->getTitle().isNotEmpty() ? c->getTitle() : juce::String(typeid(*c).name());
            std::cout << " [" << label.toStdString() << " y=" << c->getScreenY() - editor->getScreenY()
                      << " x=" << c->getScreenX() - editor->getScreenX() << "]";
        }
        std::cout << std::endl;

        auto* ed = dynamic_cast<UnravelAudioProcessorEditor*>(editor.get());
        check(ed != nullptr, "the editor is an UnravelAudioProcessorEditor");
        if (ed != nullptr)
        {
            // ---- House About box ----
            const auto info = ed->makeAboutInfo();
            check(info.productName == "Unravel" && info.version == JucePlugin_VersionString,
                  "About names Unravel " + info.version);
            check(info.processor == &processor, "About reads the delay from this processor");
            check(info.productId == "unravel", "About carries the \"unravel\" update id");
            check(info.credits.contains("Built with JUCE.")
                      && info.credits.contains("Fonts: Barlow Condensed, VT323, IBM Plex Mono (SIL OFL).")
                      && info.credits.contains("Knobs: CC0 designs from the g200kg KnobGallery."),
                  "About keeps the old box's credit lines");
            check(info.sourceUrl == "https://github.com/themightyzq/unravel-vst", "About links the source code");

            zqsfx::ui::LogoMark* logo = nullptr;
            for (auto* child : editor->getChildren())
                if (auto* m = dynamic_cast<zqsfx::ui::LogoMark*>(child))
                    logo = m;
            check(logo != nullptr, "the header holds the ZQ SFX mark");
            if (logo != nullptr && logo->onClick)
                logo->onClick();   // the mark's own handler (no message loop runs here)
            zqsfx::ui::AboutBox* box = nullptr;
            for (auto* child : editor->getChildren())
                if (auto* b = dynamic_cast<zqsfx::ui::AboutBox*>(child))
                    box = b;
            check(box != nullptr, "clicking the mark opens the House About box over the editor");
            if (box != nullptr)
            {
                std::vector<juce::Label*> labels;
                collect(*box, labels);
                bool delayRow = false;
                for (auto* l : labels)
                    delayRow = delayRow || l->getText().startsWith("Delay: 2048 samples");
                check(delayRow, "the About box shows \"Delay: 2048 samples ...\"");
                box->close();
            }

            // ---- Previous / Next preset ----
            auto* prev = buttonTitled(*editor, "Previous preset");
            auto* next = buttonTitled(*editor, "Next preset");
            check(prev != nullptr && next != nullptr, "Previous and Next preset buttons exist");
            if (prev != nullptr && next != nullptr)
            {
                for (auto* b : { prev, next })
                {
                    check(b->getWidth() >= 22 && b->getHeight() >= 22,
                          b->getTitle() + ": hit target at least 22 px (" + juce::String(b->getWidth()) + " x "
                              + juce::String(b->getHeight()) + ")");
                    check(b->getTooltip().isNotEmpty() && b->hasFocusOutline() && b->getWantsKeyboardFocus(),
                          b->getTitle() + ": has a tooltip, takes focus and shows the focus ring");
                    check(std::find(order.begin(), order.end(), b) != order.end(),
                          b->getTitle() + ": is in the Tab order");
                }

                auto& state = processor.getAPVTS().state;
                const auto name = [&state] { return state.getProperty("presetName").toString(); };
                next->onClick();
                check(name() == "Default", "Next with no preset loaded starts at the first preset (got \"" + name() + "\")");
                next->onClick();
                check(name() == "Gentle Separation", "Next steps in menu order (got \"" + name() + "\")");
                check(std::abs(processor.getAPVTS().getRawParameterValue(ParameterIDs::separation)->load() - 40.0f) < 0.01f,
                      "the stepped-to preset's values are in place");
                prev->onClick();
                prev->onClick();
                check(name() == "Transient Punch", "Previous wraps from the first preset to the last (got \"" + name() + "\")");

                // Undo / redo never leave a preset's name on a sound that is not that preset:
                // load a preset, move a knob, undo both, redo both (review finding B1).
                auto& um = processor.getUndoManager();
                auto* sep = processor.getAPVTS().getParameter(ParameterIDs::separation);
                um.beginNewTransaction();
                sep->beginChangeGesture();
                sep->setValueNotifyingHost(sep->convertTo0to1(33.0f));
                sep->endChangeGesture();
                processor.getAPVTS().copyState();   // flush, as the APVTS timer would
                um.beginNewTransaction();
                const auto cmdZ = juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0);
                const auto shiftCmdZ = juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
                ed->keyPressed(cmdZ);
                check(name().isEmpty() || std::abs(processor.getAPVTS().getRawParameterValue(ParameterIDs::separation)->load() - 80.0f) < 0.01f,
                      "after undoing a knob move the name is shown only if the sound is the preset again");
                ed->keyPressed(cmdZ);
                ed->keyPressed(shiftCmdZ);
                ed->keyPressed(shiftCmdZ);
                const bool tweaked = std::abs(processor.getAPVTS().getRawParameterValue(ParameterIDs::separation)->load() - 33.0f) < 0.01f;
                check(tweaked, "redo brings the knob move back (separation 33)");
                check(name().isEmpty(), "after redoing the knob move no preset name is claimed (got \"" + name() + "\")");
            }

            // ---- Bigger window (N8) ----
            auto* limits = editor->getConstrainer();
            check(limits != nullptr && limits->getMaximumWidth() >= 1600 && limits->getMaximumHeight() >= 1200,
                  "the window can grow to at least 1600 x 1200");
            editor->setSize(1600, 1200);
            check(editor->getWidth() == 1600 && editor->getHeight() == 1200, "setSize(1600, 1200) is kept");
            editor->setSize(480, 600);
            check(editor->getWidth() == 480 && editor->getHeight() == 600, "the 480 x 600 minimum still works");
            if (prev != nullptr && next != nullptr)
            {
                std::vector<juce::ComboBox*> combos;
                collect(*editor, combos);
                const bool overlap = ! combos.empty()
                    && (prev->getBounds().intersects(combos[0]->getBounds()) || next->getBounds().intersects(combos[0]->getBounds()));
                check(! overlap && combos[0]->getWidth() >= 100,
                      "at 480 px the preset menu keeps room beside Previous / Next (" + juce::String(combos.empty() ? 0 : combos[0]->getWidth()) + " px)");
            }

            // ---- Resting displays: not on screen here, so both rest after the first check ----
            std::vector<SpectrumDisplay*> spectra;
            std::vector<MeterRail*> rails;
            collect(*editor, spectra);
            collect(*editor, rails);
            check(spectra.size() == 1 && rails.size() == 1, "the editor has one spectrum display and one meter rail");
            for (auto* d : spectra) d->checkRestingNow();   // what its 4 Hz RestClock tick does
            for (auto* r : rails)   r->checkRestingNow();
            check(! spectra.empty() && spectra[0]->isResting(), "the spectrum rests while the editor is not on screen");
            check(! rails.empty() && rails[0]->isResting(), "the meter rail rests while the editor is not on screen");
        }
    }

    check(! updateDir.getChildFile("last-check").exists(), "the update check wrote nothing (it is switched off)");

    std::cout << "\n==== " << failureCount << " failure(s) in " << checksRun << " checks ====" << std::endl;
    return failureCount > 0 ? 1 : 0;
   #else
    std::cout << "skip: editor control checks run on macOS (no display server on the Linux ctest step)" << std::endl;
    return 0;
   #endif
}
