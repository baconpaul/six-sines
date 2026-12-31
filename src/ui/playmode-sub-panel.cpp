/*
 * Six Sines
 *
 * A synth with audio rate modulation.
 *
 * Copyright 2024-2025, Paul Walker and Various authors, as described in the github
 * transaction log.
 *
 * This source repo is released under the MIT license, but has
 * GPL3 dependencies, as such the combined work will be
 * released under GPL3.
 *
 * The source code and license are at https://github.com/baconpaul/six-sines
 */

#include "playmode-sub-panel.h"
#include "filesystem/import.h"
#include <cstdio>
#include <sst/jucegui/layouts/ListLayout.h>
#include "MtsEspClient.h"

namespace baconpaul::six_sines::ui
{
struct TuningModeJog
    : sst::jucegui::component_adapters::DiscreteToValueReference<jcmp::JogUpDownButton, int>
{
    using DiscreteToValueReference::DiscreteToValueReference;
    int getMin() const override { return TM_MTS; }
    int getMax() const override { return TM_SCL_KBM; }
    int getDefaultValue() const override { return TM_MTS; }
    std::string getValueAsStringFor(int i) const override
    {
        switch (i)
        {
        case TM_12TET:
            return "12-TET";
        case TM_SCL_KBM:
            return "SCL/KBM";
        default:
            return "MTS";
        }
    }
};

// A JogUpDownButton whose arrows / wheel step through a fixed set of values rather than
// every integer in the range. The popup menu is delegated to onShowPopup so the host panel
// can present just those choices.
struct SteppedJogButton : jcmp::JogUpDownButton
{
    std::vector<int> steps;
    std::function<void(const juce::ModifierKeys &)> onShowPopup{nullptr};

    int steppedJog(int cur, int dir) const
    {
        if (steps.empty())
            return cur;
        if (dir > 0)
        {
            for (auto s : steps)
                if (s > cur)
                    return s;
            return steps.back();
        }
        for (auto it = steps.rbegin(); it != steps.rend(); ++it)
            if (*it < cur)
                return *it;
        return steps.front();
    }

    void applyJog(int dir)
    {
        if (!data)
            return;
        onBeginEdit();
        data->setValueFromGUI(steppedJog(data->getValue(), dir));
        repaint();
        onEndEdit();
    }

    void mouseUp(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu())
            return;
        int dir = 0;
        if (leftButtonBound().contains(e.position.toInt()))
            dir = -1;
        if (rightButtonBound().contains(e.position.toInt()))
            dir = 1;
        if (dir != 0)
            applyJog(dir);
    }

    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &w) override
    {
        namespace jutil = sst::jucegui::util;
        auto steps =
            jutil::sensedSteps(wheelDetentAcc(jutil::valueDetents(e, w)), jutil::WheelSense::LIST);
        for (int i = 0; i < std::abs(steps); ++i)
            applyJog(steps > 0 ? 1 : -1);
        if (onWheelEditOccurred)
            onWheelEditOccurred();
    }

    void showPopup(const juce::ModifierKeys &m) override
    {
        if (onShowPopup)
            onShowPopup(m);
    }
};

PlayModeSubPanel::~PlayModeSubPanel() = default;

PlayModeSubPanel::PlayModeSubPanel(SixSinesEditor &e) : HasEditor(e)
{
    auto &on = editor.patchMainRef.output;

    createComponent(editor, *this, on.bendUp, bUp, bUpD);
    createComponent(editor, *this, on.bendDown, bDn, bDnD);
    bUpL = std::make_unique<jcmp::Label>();
    bUpL->setText("+");
    bDnL = std::make_unique<jcmp::Label>();
    bDnL->setText("-");
    bendTitle = std::make_unique<jcmp::RuledLabel>();
    bendTitle->setText("Bend");

    addAndMakeVisible(*bendTitle);
    addAndMakeVisible(*bUp);
    addAndMakeVisible(*bUpL);
    addAndMakeVisible(*bDn);
    addAndMakeVisible(*bDnL);

    playTitle = std::make_unique<jcmp::RuledLabel>();
    playTitle->setText("Play");
    addAndMakeVisible(*playTitle);

    createComponent(editor, *this, on.playMode, playMode, playModeD);
    playMode->direction = sst::jucegui::components::MultiSwitch::VERTICAL;
    addAndMakeVisible(*playMode);

    createComponent(editor, *this, on.portaTime, portaTime, portaTimeD);
    addAndMakeVisible(*portaTime);
    portaL = std::make_unique<jcmp::Label>();
    portaL->setText("Porta");
    addAndMakeVisible(*portaL);
    portaTime->setEnabled(false);
    portaL->setEnabled(false);

    portaContinuationButton = std::make_unique<jcmp::TextPushButton>();
    portaContinuationButton->setOnCallback(
        [w = juce::Component::SafePointer(this)]()
        {
            if (w)
            {
                w->showPortaContinuationMenu();
            }
        });
    setPortaContinuationLabel();

    editor.componentRefreshByID[on.portaContMode.meta.id] =
        [w = juce::Component::SafePointer(this)]()
    {
        if (w)
        {
            w->setPortaContinuationLabel();
        }
    };
    addAndMakeVisible(*portaContinuationButton);

    auto op = [w = juce::Component::SafePointer(this)]()
    {
        if (w)
            w->setEnabledState();
    };

    editor.componentRefreshByID[on.playMode.meta.id] = op;
    playModeD->onGuiSetValue = op;

    triggerButton = std::make_unique<jcmp::TextPushButton>();
    triggerButton->setOnCallback(
        [w = juce::Component::SafePointer(this)]()
        {
            if (w)
            {
                w->showTriggerButtonMenu();
            }
        });
    setTriggerButtonLabel();
    editor.componentRefreshByID[on.defaultTrigger.meta.id] =
        [w = juce::Component::SafePointer(this)]()
    {
        if (w)
        {
            w->setTriggerButtonLabel();
        }
    };
    addAndMakeVisible(*triggerButton);

    createComponent(editor, *this, on.pianoModeActive, pianoModeButton, pianoModeButtonD);
    pianoModeButton->setLabel("Piano Mode");
    addAndMakeVisible(*pianoModeButton);

    createComponent(editor, *this, on.unisonCount, uniCt, uniCtD);
    addAndMakeVisible(*uniCt);
    uniCtD->onGuiSetValue = op;

    uniCtL = std::make_unique<jcmp::Label>();
    uniCtL->setText("Voice");
    addAndMakeVisible(*uniCtL);

    createComponent(editor, *this, on.uniPhaseRand, uniRPhase, uniRPhaseDD);
    uniRPhase->setLabel("Rand Phase");
    addAndMakeVisible(*uniRPhase);

    createRescaledComponent(editor, *this, on.unisonSpread, uniSpread, uniSpreadD);
    addAndMakeVisible(*uniSpread);
    uniSpreadG = std::make_unique<jcmp::GlyphPainter>(jcmp::GlyphPainter::TUNING);
    addAndMakeVisible(*uniSpreadG);

    createComponent(editor, *this, on.unisonPan, uniPan, uniPanD);
    addAndMakeVisible(*uniPan);
    uniPanG = std::make_unique<jcmp::GlyphPainter>(jcmp::GlyphPainter::STEREO);
    addAndMakeVisible(*uniPanG);

    uniTitle = std::make_unique<jcmp::RuledLabel>();
    uniTitle->setText("Unison");
    addAndMakeVisible(*uniTitle);
    editor.componentRefreshByID[on.unisonCount.meta.id] = op;

    smoothingSectionTitle = std::make_unique<jcmp::RuledLabel>();
    smoothingSectionTitle->setText("MPE + Smoothing");
    smoothingSectionTitle->hasHamburger = true;
    smoothingSectionTitle->onHamburger = [w = juce::Component::SafePointer(this)]()
    {
        if (w)
            w->showSmoothingDefaultsMenu();
    };
    addAndMakeVisible(*smoothingSectionTitle);

    mpeRowLabel = std::make_unique<jcmp::Label>();
    mpeRowLabel->setText("MPE");
    mpeRowLabel->setJustification(juce::Justification::centredRight);
    addAndMakeVisible(*mpeRowLabel);

    mpeActiveButtonD = std::make_unique<decltype(mpeActiveButtonD)::element_type>(
        editor.dawStateMainRef.audio.mpeActive);
    mpeActiveButtonD->setLabel("MPE Active");
    mpeActiveButtonD->widget->setLabel("Active");
    mpeActiveButtonD->onValueChanged = [w = juce::Component::SafePointer(this), op](bool v)
    {
        if (!w)
            return;
        // The toggle wrote dawStateMainRef.audio.mpeActive directly (bound by reference); ship the
        // audio-relevant session state to the audio thread.
        w->editor.pushAudioDawState();
        op();
    };
    addAndMakeVisible(*mpeActiveButtonD->widget);

    mpeRangeEditor = std::make_unique<jcmp::TextEditor>();
    mpeRangeEditor->setMultiLine(false);
    mpeRangeEditor->setReturnKeyStartsNewLine(false);
    mpeRangeEditor->setJustification(juce::Justification::centred);
    mpeRangeEditor->setIndents(3, 1);
    mpeRangeEditor->setInputRestrictions(3, "0123456789");
    mpeRangeEditor->setTitle("MPE Bend Range");
    mpeRangeEditor->onReturnKey = [w = juce::Component::SafePointer(this)]()
    {
        if (w)
            w->commitMpeRangeEditor();
    };
    mpeRangeEditor->onFocusLost = [w = juce::Component::SafePointer(this)]()
    {
        if (w)
            w->commitMpeRangeEditor();
    };
    refreshMpeRangeEditor();
    addAndMakeVisible(*mpeRangeEditor);

    // Refresh widget visuals + dependent enabled-state when the session state changes (a load
    // fires patchReplaced, whose rebuild calls applyDawExtraState -> these listeners).
    editor.dawExtraStateRefreshListeners.push_back(
        [w = juce::Component::SafePointer(this)]()
        {
            if (!w)
                return;
            if (w->mpeActiveButtonD && w->mpeActiveButtonD->widget)
                w->mpeActiveButtonD->widget->repaint();
            w->refreshMpeRangeEditor();
            if (w->midiSmoothingSliderD && w->midiSmoothingSliderD->widget)
                w->midiSmoothingSliderD->widget->repaint();
            if (w->paramSmoothingSliderD && w->paramSmoothingSliderD->widget)
                w->paramSmoothingSliderD->widget->repaint();
            w->setEnabledState();
        });

    mpeRangeL = std::make_unique<jcmp::Label>();
    mpeRangeL->setText("Bend");
    mpeRangeL->setJustification(juce::Justification::centredRight);
    addAndMakeVisible(*mpeRangeL);

    // Builds a smoothing slider bound to a float in dawStateMainRef.audio. The slider is a real
    // HSliderFilled (fill + RMB value typein + set-to-default) reading/writing the float; every
    // GUI change ships the audio-relevant session state to the audio thread by value.
    auto makeSmoothingSlider =
        [this](std::unique_ptr<sst::jucegui::component_adapters::ContinuousToValueReference<
                   jcmp::HSliderFilled>> &slot,
               float &under, float mx, float def, const std::string &label)
    {
        slot = std::make_unique<typename std::decay_t<decltype(slot)>::element_type>(under);
        slot->setLabel(label);
        slot->setRange(0.f, mx, def);
        slot->valueToString = [](float v)
        {
            char b[32];
            if (v == (int)v)
                snprintf(b, sizeof(b), "%d ms", (int)v);
            else
                snprintf(b, sizeof(b), "%.1f ms", v);
            return std::string(b);
        };
        auto *wid = slot->widget.get();
        jdat::Continuous *src = slot.get();
        slot->onValueChanged = [w = juce::Component::SafePointer(this), src](float v)
        {
            if (!w)
                return;
            // The slider wrote the bound float in dawStateMainRef.audio; ship the whole audio
            // state.
            w->editor.pushAudioDawState();
            // Keep the live tooltip in sync while dragging.
            w->editor.updateTooltip(src);
        };
        wid->onPopupMenu = [w = juce::Component::SafePointer(this), wid](const juce::ModifierKeys &)
        {
            if (w)
                w->editor.popupMenuForContinuous(wid);
        };
        // Tooltip plumbing, mirroring createComponent: show on hover/drag, hide when done.
        auto showTip = [w = juce::Component::SafePointer(this), wid, src]()
        {
            if (!w)
                return;
            w->editor.updateTooltip(src);
            w->editor.showTooltipOn(wid);
        };
        auto hideTip = [w = juce::Component::SafePointer(this)]()
        {
            if (w)
                w->editor.hideTooltip();
        };
        wid->onIdleHover = showTip;
        wid->onBeginEdit = showTip;
        wid->onIdleHoverEnd = hideTip;
        wid->onEndEdit = hideTip;
        addAndMakeVisible(*wid);
    };

    smoothingRowLabel = std::make_unique<jcmp::Label>();
    smoothingRowLabel->setText("MIDI Smoothing");
    smoothingRowLabel->setJustification(juce::Justification::centredRight);
    addAndMakeVisible(*smoothingRowLabel);

    makeSmoothingSlider(midiSmoothingSliderD, editor.dawStateMainRef.audio.midiCCSmoothingTimeMs,
                        100.f, 25.f, "MIDI Smoothing");

    paramSmoothingRowLabel = std::make_unique<jcmp::Label>();
    paramSmoothingRowLabel->setText("Param Smoothing");
    paramSmoothingRowLabel->setJustification(juce::Justification::centredRight);
    addAndMakeVisible(*paramSmoothingRowLabel);

    makeSmoothingSlider(paramSmoothingSliderD,
                        editor.dawStateMainRef.audio.paramAutomationSmoothingTimeMs, 25.f, 2.f,
                        "Param Smoothing");

    tsposeTitle = std::make_unique<jcmp::RuledLabel>();
    tsposeTitle->setText("Octave");
    addAndMakeVisible(*tsposeTitle);

    createComponent(editor, *this, on.octTranspose, tsposeButton, tsposeButtonD);
    addAndMakeVisible(*tsposeButton);

    voiceLimitL = std::make_unique<jcmp::RuledLabel>();
    voiceLimitL->setText("Voices");
    addAndMakeVisible(*voiceLimitL);
    createComponent(editor, *this, on.polyLimit, voiceLimit, voiceLimitD);
    voiceLimit->steps = {4, 6, 8, 12, 16, 24, 32, 48, 64};
    voiceLimit->onShowPopup = [w = juce::Component::SafePointer(this)](const juce::ModifierKeys &)
    {
        if (w)
            w->showPolyLimitMenu();
    };
    addAndMakeVisible(*voiceLimit);

    tuningTitle = std::make_unique<jcmp::RuledLabel>();
    tuningTitle->setText("Tuning");
    addAndMakeVisible(*tuningTitle);

    tuningModeD = std::make_unique<TuningModeJog>(editor.dawStateMainRef.audio.tuningMode);
    tuningModeD->setLabel("Tuning Mode");
    addAndMakeVisible(*tuningModeD->widget);
    auto onTuning = [w = juce::Component::SafePointer(this)]()
    {
        if (w)
        {
            w->tuningModeD->widget->repaint();
            w->setEnabledState();
            w->updateTuningStatus(true);
        }
    };
    tuningModeD->onValueChanged = [w = juce::Component::SafePointer(this), onTuning](int)
    {
        if (!w)
            return;
        w->editor.pushAudioDawState();
        onTuning();
    };
    editor.dawExtraStateRefreshListeners.push_back(onTuning);

    tuningStatusLabel = std::make_unique<jcmp::Label>();
    tuningStatusLabel->setJustification(juce::Justification::centred);
    addAndMakeVisible(*tuningStatusLabel);

    sclKbmButton = std::make_unique<jcmp::TextPushButton>();
    sclKbmButton->setLabel("SCL/KBM");
    sclKbmButton->setOnCallback(
        [w = juce::Component::SafePointer(this)]()
        {
            if (w)
                w->editor.showTuningScreen();
        });
    addAndMakeVisible(*sclKbmButton);

    panicTitle = std::make_unique<jcmp::RuledLabel>();
    panicTitle->setText("Panic");
    panicButton = std::make_unique<jcmp::TextPushButton>();
    panicButton->setLabel("Sound Off");
    panicButton->setOnCallback(
        [this]() { editor.mainToAudio.push({Synth::MainToAudioMsg::PANIC_STOP_VOICES}); });
    addAndMakeVisible(*panicButton);
    addAndMakeVisible(*panicTitle);

    outputControlTitle = std::make_unique<jcmp::RuledLabel>();
    outputControlTitle->setText("Output Stage (Main)");
    addAndMakeVisible(*outputControlTitle);

    auto &out = editor.patchMainRef.output;
    createComponent(editor, *this, out.sampleRateStrategy, srStrat, srStratD);
    addChildComponent(*srStrat);
    createComponent(editor, *this, out.resampleEngine, rsEng, rsEngD);
    addAndMakeVisible(*rsEng);

    createComponent(editor, *this, out.forceSampleRate, forceRate, forceRateD);
    forceRate->direction = jcmp::MultiSwitch::HORIZONTAL;
    addAndMakeVisible(*forceRate);
    forceRateD->onGuiSetValue = op;
    editor.componentRefreshByID[out.forceSampleRate.meta.id] = op;

    createComponent(editor, *this, out.engineBlockSize, blockSize, blockSizeD);
    blockSize->direction = jcmp::MultiSwitch::HORIZONTAL;
    addChildComponent(*blockSize);

    createComponent(editor, *this, out.saturationType, satType, satTypeD);
    addAndMakeVisible(*satType);
    createComponent(editor, *this, out.saturationDrive, satDrive, satDriveD);
    addAndMakeVisible(*satDrive);
    createComponent(editor, *this, out.lowpass, lowpass, lowpassD);
    addAndMakeVisible(*lowpass);
    createComponent(editor, *this, out.bitRateAdjust, bitRate, bitRateD);
    addAndMakeVisible(*bitRate);
    createComponent(editor, *this, out.zohPreFilter, zohPreFilter, zohPreFilterD);
    zohPreFilter->setDrawMode(jcmp::ToggleButton::DrawMode::GLYPH);
    zohPreFilter->setGlyph(jcmp::GlyphPainter::POWER);
    addAndMakeVisible(*zohPreFilter);
    // Pre-Filter only applies when a ZOH rate is selected; grey it out otherwise.
    editor.componentRefreshByID[out.bitRateAdjust.meta.id] = op;
    bitRateD->onGuiSetValue = op;
    createComponent(editor, *this, out.bitDepthAdjust, bitDepth, bitDepthD);
    addAndMakeVisible(*bitDepth);
    createComponent(editor, *this, out.highpass, highpass, highpassD);
    addAndMakeVisible(*highpass);
    createComponent(editor, *this, out.outputGain, outGain, outGainD);
    addAndMakeVisible(*outGain);

    createComponent(editor, *this, out.ultrasonicFilter, ultrasonicFilter, ultrasonicFilterD);
    ultrasonicFilter->setDrawMode(jcmp::ToggleButton::DrawMode::LABELED);
    addAndMakeVisible(*ultrasonicFilter);
    setUltrasonicLabel();
    // The toggle text shows the host Nyquist, so refresh it when the rate changes.
    editor.onSampleRateChanged.push_back(
        [w = juce::Component::SafePointer(this)]()
        {
            if (w)
                w->setUltrasonicLabel();
        });

    createComponent(editor, *this, out.legacyDsp, legacyOutputDsp, legacyOutputDspD);
    legacyOutputDsp->setDrawMode(jcmp::ToggleButton::DrawMode::LABELED);
    legacyOutputDsp->setLabel("<= 1.2 dsp");
    addAndMakeVisible(*legacyOutputDsp);

    auto mkLabel = [this](auto &slot, const std::string &t,
                          juce::Justification j = juce::Justification::centredRight)
    {
        slot = std::make_unique<jcmp::Label>();
        slot->setText(t);
        slot->setJustification(j);
        addAndMakeVisible(*slot);
    };
    mkLabel(blockSizeLabel, "Block:");
    mkLabel(forceRateLabel, "O/S Strategy:");
    mkLabel(sampleRateLabel, "Sample Rate:");
    mkLabel(ultrasonicLabel, "Ultrasonic Filter:");
    mkLabel(saturationLabel, "Saturation:");
    mkLabel(lowpassLabel, "Low Pass:");
    mkLabel(bitRateLabel, "Sample Rate ZOH:");
    mkLabel(zohPreFilterLabel, "Pre-Filter", juce::Justification::centredLeft);
    mkLabel(bitDepthLabel, "Bit Depth:");
    mkLabel(highpassLabel, "High Pass:");
    mkLabel(outGainLabel, "Output:");
    mkLabel(downsamplerLabel, "Downsampler:");
    mkLabel(forcedRateLabel, "", juce::Justification::centredLeft);
    mkLabel(forcedBlockLabel, "", juce::Justification::centredLeft);

    uiSectionTitle = std::make_unique<jcmp::RuledLabel>();
    uiSectionTitle->setText("User Interface");
    addAndMakeVisible(*uiSectionTitle);

    mkLabel(zoomLabel, "Zoom:");
    mkLabel(themeLabel, "Theme:");

    zoomButton = std::make_unique<jcmp::TextPushButton>();
    zoomButton->setOnCallback(
        [w = juce::Component::SafePointer(this)]()
        {
            if (w)
                w->showZoomMenu();
        });
    setZoomButtonLabel();
    addAndMakeVisible(*zoomButton);

    themeButton = std::make_unique<jcmp::TextPushButton>();
    themeButton->setOnCallback(
        [w = juce::Component::SafePointer(this)]()
        {
            if (w)
                w->showThemeMenu();
        });
    setThemeButtonLabel();
    addAndMakeVisible(*themeButton);

    editThemeButton = std::make_unique<jcmp::TextPushButton>();
    editThemeButton->setLabel("Edit");
    editThemeButton->setOnCallback(
        [w = juce::Component::SafePointer(this)]()
        {
            if (!w)
                return;
            auto &ed = w->editor;
            if (ed.colorEditorWindow && ed.colorEditorWindow->isVisible())
            {
                ed.colorEditorWindow->toFront(true);
                return;
            }
            ed.openColorEditor();
        });
    addAndMakeVisible(*editThemeButton);

    setEnabledState();
    updateTuningStatus(true);
}

void PlayModeSubPanel::resized()
{
    namespace jlo = sst::jucegui::layouts;
    auto skinny = uicKnobSize + 30;

    // Top section: 4 columns, each split into a top sub-section and a bottom sub-section
    //   col1: Voices / Unison
    //   col2: Play (mode + triggers + porta)
    //   col3: Bend / Octave
    //   col4: Tuning / Panic
    // The two tallest columns (1 and 2) drive the row height.
    auto topRowHeight = uicTitleLabelInnerBox + 7 * uicLabelHeight + 7 * uicMargin;

    auto outer = jlo::VList().at(uicMargin, 0).withAutoGap(2 * uicMargin);

    auto topRow = jlo::HList().withHeight(topRowHeight).withAutoGap(2 * uicMargin);

    auto col1 = jlo::VList().withWidth(skinny).withAutoGap(uicMargin);
    col1.add(titleLabelGaplessLayout(voiceLimitL));
    col1.add(jlo::Component(*voiceLimit).withHeight(uicLabelHeight));
    col1.add(titleLabelGaplessLayout(uniTitle));
    col1.add(jlo::Component(*uniCt).withHeight(uicLabelHeight));
    col1.add(jlo::Component(*uniCtL).withHeight(uicLabelHeight));
    col1.add(jlo::Component(*uniRPhase).withHeight(uicLabelHeight));
    col1.add(sideLabelSlider(uniSpreadG, uniSpread));
    col1.add(sideLabelSlider(uniPanG, uniPan));
    topRow.add(col1);

    auto col2 = jlo::VList().withWidth(skinny).withAutoGap(uicMargin);
    col2.add(titleLabelGaplessLayout(playTitle));
    col2.add(jlo::Component(*playMode).withHeight(2 * uicLabelHeight + uicMargin));
    col2.add(jlo::Component(*triggerButton).withHeight(uicLabelHeight));
    col2.add(jlo::Component(*pianoModeButton).withHeight(uicLabelHeight));
    col2.add(jlo::Component(*portaL).withHeight(uicLabelHeight));
    col2.add(jlo::Component(*portaTime).withHeight(uicLabelHeight).insetBy(0, 2));
    col2.add(jlo::Component(*portaContinuationButton).withHeight(uicLabelHeight));
    topRow.add(col2);

    auto col3 = jlo::VList().withWidth(skinny).withAutoGap(uicMargin);
    col3.add(titleLabelGaplessLayout(bendTitle));
    col3.add(sideLabel(bUpL, bUp));
    col3.add(sideLabel(bDnL, bDn));
    col3.add(titleLabelGaplessLayout(tsposeTitle));
    col3.add(jlo::Component(*tsposeButton).withHeight(uicLabelHeight));
    topRow.add(col3);

    auto col4 = jlo::VList().withWidth(skinny).withAutoGap(uicMargin);
    col4.add(titleLabelGaplessLayout(tuningTitle));
    col4.add(jlo::Component(*tuningModeD->widget).withHeight(uicLabelHeight));
    col4.add(jlo::Component(*tuningStatusLabel).withHeight(uicLabelHeight));
    col4.add(jlo::Component(*sclKbmButton).withHeight(uicLabelHeight));
    col4.add(titleLabelGaplessLayout(panicTitle));
    col4.add(jlo::Component(*panicButton).withHeight(uicLabelHeight));
    topRow.add(col4);

    outer.add(topRow);

    auto fullWidth = getWidth() - 2 * uicMargin;

    // "MPE + Smoothing" section: full-width title with three rows underneath.
    outer.add(titleLabelGaplessLayout(smoothingSectionTitle).withWidth(fullWidth));

    auto smoothingColHeight = 3 * uicLabelHeight + 2 * uicMargin;
    auto smoothingCol =
        jlo::VList().withWidth(fullWidth).withHeight(smoothingColHeight).withAutoGap(uicMargin);
    int labelW = fullWidth / 3;

    auto mpeRow = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
    mpeRow.add(jlo::Component(*mpeRowLabel).withWidth(labelW));
    mpeRow.add(jlo::Component(*mpeActiveButtonD->widget).withWidth(uicSubPanelColumnWidth * 1.5));
    mpeRow.add(jlo::Component(*mpeRangeL).withWidth(uicLabelHeight * 2));
    mpeRow.add(jlo::Component(*mpeRangeEditor).expandToFill());
    smoothingCol.add(mpeRow);

    auto smRow = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
    smRow.add(jlo::Component(*smoothingRowLabel).withWidth(labelW));
    smRow.add(jlo::Component(*midiSmoothingSliderD->widget).expandToFill().insetBy(0, 2));
    smoothingCol.add(smRow);

    auto psRow = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
    psRow.add(jlo::Component(*paramSmoothingRowLabel).withWidth(labelW));
    psRow.add(jlo::Component(*paramSmoothingSliderD->widget).expandToFill().insetBy(0, 2));
    smoothingCol.add(psRow);

    outer.add(smoothingCol);

    outer.add(titleLabelGaplessLayout(outputControlTitle).withWidth(fullWidth));

    // Output signal path. Each row is "Label : [control(s)]". Saturation row also
    // gets a drive HSlider following the type jog. Future revision will add
    // arrow connectors between stages.
    // Explicit height (9 rows) so the outer VList reserves space and the section below
    // is placed beneath it rather than overlapping.
    auto pathColHeight = 10 * uicLabelHeight + 9 * uicMargin;
    auto pathCol =
        jlo::VList().withWidth(fullWidth).withHeight(pathColHeight).withAutoGap(uicMargin);

    auto stageRow = [&](auto &lbl, auto &c1, juce::Component *c2 = nullptr)
    {
        auto row = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
        row.add(jlo::Component(*lbl).withWidth(labelW));
        if (c2)
        {
            // Split the right side: jog on the left (skinny), slider fills the rest
            row.add(jlo::Component(*c1).withWidth(uicSubPanelColumnWidth * 1.5));
            row.add(jlo::Component(*c2).expandToFill());
        }
        else
        {
            row.add(jlo::Component(*c1).expandToFill());
        }
        return row;
    };

    {
        auto blockLabelW = 3 * uicLabelHeight;
        auto switchW = (fullWidth - labelW - blockLabelW - 3 * uicMargin) / 2;
        auto row = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
        row.add(jlo::Component(*forceRateLabel).withWidth(labelW));
        row.add(jlo::Component(*forceRate).withWidth(switchW));
        row.add(jlo::Component(*blockSizeLabel).withWidth(blockLabelW));
        row.add(jlo::Component(*blockSize).expandToFill());
        pathCol.add(row);
    }
    pathCol.add(stageRow(sampleRateLabel, srStrat));
    pathCol.add(stageRow(ultrasonicLabel, ultrasonicFilter));
    pathCol.add(stageRow(saturationLabel, satType, satDrive.get()));
    {
        // Sample Rate ZOH row: jog on the left, then a checkbox toggle + label.
        auto row = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
        row.add(jlo::Component(*bitRateLabel).withWidth(labelW));
        row.add(jlo::Component(*bitRate).withWidth(uicSubPanelColumnWidth * 1.5));
        row.add(jlo::Component(*zohPreFilter).withWidth(uicLabelHeight));
        row.add(jlo::Component(*zohPreFilterLabel).expandToFill());
        pathCol.add(row);
    }
    pathCol.add(stageRow(bitDepthLabel, bitDepth));
    pathCol.add(stageRow(lowpassLabel, lowpass));
    pathCol.add(stageRow(highpassLabel, highpass));
    {
        // Output row: gain slider, then the legacy output toggle
        auto row = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
        row.add(jlo::Component(*outGainLabel).withWidth(labelW));
        row.add(jlo::Component(*outGain).expandToFill());
        row.add(jlo::Component(*legacyOutputDsp).withWidth(uicSubPanelColumnWidth));
        pathCol.add(row);
    }
    pathCol.add(stageRow(downsamplerLabel, rsEng));

    outer.add(pathCol);

    // "User Interface" section: zoom selector stacked above a theme selector + theme-editor button.
    outer.add(titleLabelGaplessLayout(uiSectionTitle).withWidth(fullWidth));

    auto uiCol = jlo::VList()
                     .withWidth(fullWidth)
                     .withHeight(2 * uicLabelHeight + uicMargin)
                     .withAutoGap(uicMargin);

    auto zoomRow = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
    zoomRow.add(jlo::Component(*zoomLabel).withWidth(labelW));
    zoomRow.add(jlo::Component(*zoomButton).expandToFill());
    uiCol.add(zoomRow);

    auto themeRow = jlo::HList().withHeight(uicLabelHeight).withAutoGap(uicMargin);
    themeRow.add(jlo::Component(*themeLabel).withWidth(labelW));
    themeRow.add(jlo::Component(*themeButton).expandToFill());
    themeRow.add(jlo::Component(*editThemeButton).withWidth(uicSubPanelColumnWidth));
    uiCol.add(themeRow);

    outer.add(uiCol);

    outer.doLayout();
    // takes the strategy's place when the instance is forced
    forcedRateLabel->setBounds(srStrat->getBounds());
    forcedBlockLabel->setBounds(blockSize->getBounds());
}

void PlayModeSubPanel::setUltrasonicLabel()
{
    auto nyq = editor.hostSR * 0.5f;
    char txt[32];
    if (nyq > 0)
        snprintf(txt, sizeof(txt), "@ %g kHz", nyq / 1000.f);
    else
        snprintf(txt, sizeof(txt), "On");
    ultrasonicFilter->setLabel(txt);
    ultrasonicFilter->repaint();
}

void PlayModeSubPanel::setTriggerButtonLabel()
{
    auto v = (int)std::round(editor.patchMainRef.output.defaultTrigger.value);
    switch (v)
    {
    case KEY_PRESS:
        triggerButton->setLabel("On Key");
        break;
    default:
    case NEW_GATE:
        triggerButton->setLabel("On Str/Rel");
        break;
    }
}

void PlayModeSubPanel::showTriggerButtonMenu()
{
    auto tmv = (int)std::round(editor.patchMainRef.output.defaultTrigger.value);

    auto genSet = [w = juce::Component::SafePointer(this)](int nv)
    {
        auto that = w;
        return [nv, that]()
        {
            auto &p = that->editor.patchMainRef.output.defaultTrigger;
            that->editor.setAndSendParamValue(p, nv);
            that->setTriggerButtonLabel();
        };
    };
    auto p = juce::PopupMenu();
    p.addSectionHeader("Default Trigger Mode");
    p.addSeparator();
    for (int g : {(int)TriggerMode::KEY_PRESS, (int)TriggerMode::NEW_GATE})
    {
        p.addItem(TriggerModeName[g], true, tmv == g, genSet(g));
    }
    p.addSeparator();
    auto rpo = editor.patchMainRef.output.rephaseOnRetrigger;
    auto rnp = editor.patchMainRef.output.uniPhaseRand;
    auto uc = (int)editor.patchMainRef.output.unisonCount.value;
    p.addItem("Reset Phase on Retrigger", !rnp || (uc == 1), rpo,
              [rpo, w = juce::Component::SafePointer(this)]()
              {
                  if (!w)
                      return;
                  w->editor.setAndSendParamValue(w->editor.patchMainRef.output.rephaseOnRetrigger,
                                                 !rpo);
              });

    p.addSeparator();
    auto atfl = editor.patchMainRef.output.attackFloorOnRetrig;
    p.addItem("Attack Floored on Retrigger", true, atfl,
              [atfl, w = juce::Component::SafePointer(this)]()
              {
                  if (!w)
                      return;
                  w->editor.setAndSendParamValue(w->editor.patchMainRef.output.attackFloorOnRetrig,
                                                 !atfl);
              });

    p.showMenuAsync(juce::PopupMenu::Options().withParentComponent(&this->editor),
                    makeMenuAccessibleButtonCB(triggerButton.get()));
}

void PlayModeSubPanel::setPortaContinuationLabel()
{
    auto v = (int)std::round(editor.patchMainRef.output.portaContMode.value);
    switch (v)
    {
    case 0:
        portaContinuationButton->setLabel("Reset");
        break;
    case 1:
        portaContinuationButton->setLabel("Pause");
        break;
    case 2:
        portaContinuationButton->setLabel("Continue");
        break;
    }
}

void PlayModeSubPanel::showPortaContinuationMenu()
{
    auto tmv = (int)std::round(editor.patchMainRef.output.portaContMode.value);

    auto genSet = [w = juce::Component::SafePointer(this)](int nv)
    {
        auto that = w;
        return [nv, that]()
        {
            auto &p = that->editor.patchMainRef.output.portaContMode;
            that->editor.setAndSendParamValue(p, nv);
            that->setPortaContinuationLabel();
        };
    };
    auto p = juce::PopupMenu();
    p.addSectionHeader("Portamento Continuation");
    p.addSeparator();
    p.addItem("Reset after Release", true, tmv == 0, genSet(0));
    p.addItem("Pause after Release", true, tmv == 1, genSet(1));
    p.addItem("Continue after Release", true, tmv == 2, genSet(2));

    p.showMenuAsync(juce::PopupMenu::Options().withParentComponent(&this->editor),
                    makeMenuAccessibleButtonCB(portaContinuationButton.get()));
}

void PlayModeSubPanel::showSmoothingDefaultsMenu()
{
    auto p = juce::PopupMenu();
    p.addSectionHeader("MPE + Smoothing");
    p.addSeparator();
    p.addItem("Save as MPE/Smoothing Defaults",
              [w = juce::Component::SafePointer(this)]()
              {
                  if (!w || !w->editor.defaultsProvider)
                      return;
                  auto &des = w->editor.dawStateMainRef.audio;
                  auto *dp = w->editor.defaultsProvider;
                  dp->updateUserDefaultValue(Defaults::defaultMPEBend, des.mpeBendRange);
                  dp->updateUserDefaultValue(Defaults::defaultMIDISmoothing,
                                             std::to_string(des.midiCCSmoothingTimeMs));
                  dp->updateUserDefaultValue(Defaults::defaultParamSmoothing,
                                             std::to_string(des.paramAutomationSmoothingTimeMs));
              });
    p.showMenuAsync(juce::PopupMenu::Options().withParentComponent(&this->editor));
}

void PlayModeSubPanel::setZoomButtonLabel()
{
    auto pct = (int)std::round(editor.zoomFactor * 100);
    zoomButton->setLabel(std::to_string(pct) + "%");
}

void PlayModeSubPanel::showZoomMenu()
{
    auto p = juce::PopupMenu();
    p.addSectionHeader("Zoom Level");
    p.addSeparator();
    for (auto scale : {75, 90, 100, 110, 125, 150, 175, 200})
    {
        auto isCur = std::fabs(editor.zoomFactor * 100 - scale) < 2;
        p.addItem("Zoom " + std::to_string(scale) + "%", true, isCur,
                  [s = scale, w = juce::Component::SafePointer(this)]()
                  {
                      if (!w)
                          return;
                      w->editor.setZoomFactor(s * 0.01);
                      w->setZoomButtonLabel();
                  });
    }
    p.showMenuAsync(juce::PopupMenu::Options().withParentComponent(&this->editor),
                    makeMenuAccessibleButtonCB(zoomButton.get()));
}

void PlayModeSubPanel::setThemeButtonLabel()
{
    std::string disp{"Dark"};
    if (editor.defaultsProvider)
    {
        auto stored = editor.defaultsProvider->getUserDefaultValue(Defaults::themePath,
                                                                   std::string("factory:Dark"));
        auto sentinel = std::string(SixSinesEditor::factoryThemeSentinel);
        if (stored.rfind(sentinel, 0) == 0)
            disp = stored.substr(sentinel.size());
        else
            disp = fs::path(stored).stem().u8string();
    }
    themeButton->setLabel(disp);
}

void PlayModeSubPanel::showThemeMenu()
{
    auto p = juce::PopupMenu();
    p.addSectionHeader("Theme");
    p.addSeparator();
    if (editor.uiThemeManager && editor.defaultsProvider)
    {
        auto stored = editor.defaultsProvider->getUserDefaultValue(Defaults::themePath,
                                                                   std::string("factory:Dark"));
        auto sentinel = std::string(SixSinesEditor::factoryThemeSentinel);
        for (auto &ft : editor.uiThemeManager->factoryThemes)
        {
            auto isCur = (stored == sentinel + ft.name);
            p.addItem(ft.name, true, isCur,
                      [w = juce::Component::SafePointer(this), skin = ft.skin, name = ft.name]()
                      {
                          if (!w)
                              return;
                          w->editor.applyTheme(
                              skin, std::string(SixSinesEditor::factoryThemeSentinel) + name);
                          w->setThemeButtonLabel();
                      });
            if (ft.name == "Light")
                p.addSeparator();
        }

        editor.uiThemeManager->rescanUserThemes();
        if (!editor.uiThemeManager->userThemes.empty())
        {
            p.addSeparator();
            for (auto &path : editor.uiThemeManager->userThemes)
            {
                auto name = path.stem().u8string();
                auto isCur = (stored == path.u8string());
                p.addItem(name, true, isCur,
                          [w = juce::Component::SafePointer(this), path]()
                          {
                              if (!w || !w->editor.uiThemeManager)
                                  return;
                              w->editor.applyTheme(
                                  w->editor.uiThemeManager->loadThemeFromPath(path),
                                  path.u8string());
                              w->setThemeButtonLabel();
                          });
            }
        }
    }
    p.showMenuAsync(juce::PopupMenu::Options().withParentComponent(&this->editor),
                    makeMenuAccessibleButtonCB(themeButton.get()));
}

void PlayModeSubPanel::setEnabledState()
{
    auto vm = editor.patchMainRef.output.playMode.value;
    auto en = vm > 0.5;
    portaL->setEnabled(en);
    portaTime->setEnabled(en);
    portaContinuationButton->setEnabled(en);
    pianoModeButton->setEnabled(!en);

    auto uc = editor.patchMainRef.output.unisonCount.value;
    uniSpread->setEnabled(uc > 1.5);
    uniSpreadG->setEnabled(uc > 1.5);
    uniPan->setEnabled(uc > 1.5);
    uniPanG->setEnabled(uc > 1.5);
    uniRPhase->setEnabled(uc > 1.5);
    if (uc < 1.5)
        uniCtL->setText("Voice");
    else
        uniCtL->setText("Voices");

    auto brOn = editor.patchMainRef.output.bitRateAdjust.value > 0.5;
    zohPreFilter->setEnabled(brOn);
    zohPreFilterLabel->setEnabled(brOn);

    // a 2x or 1x engine has no oversampled rate or resampler; a forced instance ignores the patch
    auto instanceForced = editor.controller.forcedSampleRateStrategy();
    auto forced = instanceForced >= 0 ||
                  (int)std::round(editor.patchMainRef.output.forceSampleRate.value) != FSR_HI;
    forceRate->setEnabled(instanceForced < 0);
    forceRateLabel->setEnabled(instanceForced < 0);
    srStrat->setVisible(instanceForced < 0);
    forcedRateLabel->setVisible(instanceForced >= 0);
    if (instanceForced >= 0)
        forcedRateLabel->setText(std::string(instanceForced == SR_2X ? "2x Host" : "1x Host") +
                                 (instanceForced == forcedSampleRateStrategyDefault
                                      ? " (build forced)"
                                      : " (forced on device)"));
    srStrat->setEnabled(!forced);
    sampleRateLabel->setEnabled(!forced);
    rsEng->setEnabled(!forced);
    downsamplerLabel->setEnabled(!forced);

    auto blockForced = editor.controller.forcedEngineBlockSize();
    blockSize->setVisible(blockForced < 0);
    forcedBlockLabel->setVisible(blockForced >= 0);
    if (blockForced >= 0)
        forcedBlockLabel->setText(std::string(blockForced == EBS_32   ? "32"
                                              : blockForced == EBS_16 ? "16"
                                                                      : "8") +
                                  " (forced on device)");

    sclKbmButton->setEnabled(editor.dawStateMainRef.audio.tuningMode == TM_SCL_KBM);

    auto me = editor.dawStateMainRef.audio.mpeActive;
    mpeRangeEditor->setEnabled(me);
    mpeRangeL->setEnabled(me);

    repaint();
}

void PlayModeSubPanel::showPolyLimitMenu()
{
    auto p = juce::PopupMenu();
    p.addSectionHeader("Voice Limit");
    p.addSeparator();
    auto currentLimit = (int)std::round(editor.patchMainRef.output.polyLimit.value);
    for (auto lim : voiceLimit->steps)
    {
        p.addItem(std::to_string(lim), true, lim == currentLimit,
                  [w = juce::Component::SafePointer(this), lim]()
                  {
                      if (!w)
                          return;
                      w->editor.setAndSendParamValue(w->editor.patchMainRef.output.polyLimit, lim);
                  });
    }
    p.showMenuAsync(juce::PopupMenu::Options().withParentComponent(&editor));
}

void PlayModeSubPanel::updateTuningStatus(bool force)
{
    if (!force && ++tuningIdleCount < 50)
        return;
    tuningIdleCount = 0;

    auto mode = editor.dawStateMainRef.audio.tuningMode;
    std::string text;
    bool live{false};
    switch (mode)
    {
    case TM_12TET:
        text = "12-TET";
        live = true;
        break;
    case TM_SCL_KBM:
    {
        const auto &m = editor.dawStateMainRef.main;
        if (m.sclText != cachedSclText || m.kbmText != cachedKbmText)
        {
            cachedSclText = m.sclText;
            cachedKbmText = m.kbmText;
            cachedSclName = sclKbmDisplayName(m.sclText, m.kbmText);
        }
        live = !cachedSclName.empty();
        text = live ? cachedSclName : "No SCL/KBM";
    }
    break;
    default:
    {
        auto *cli = editor.mtsClient;
        live = cli && MTS_HasSource(cli);
        if (live && MTS_SourceIsBypassed(cli))
        {
            live = false;
            text = "MTS Bypassed";
        }
        else if (live)
        {
            const char *name = MTS_GetScaleName(cli);
            text = (name && *name) ? std::string(name) : std::string("Connected");
        }
        else
        {
            text = "No MTS";
        }
    }
    break;
    }

    if (force || text != tuningStatusLabel->getText() || live != tuningStatusLabel->isEnabled())
    {
        tuningStatusLabel->setEnabled(live);
        tuningStatusLabel->setText(text);
    }
}

void PlayModeSubPanel::refreshMpeRangeEditor()
{
    auto v = editor.dawStateMainRef.audio.mpeBendRange;
    mpeRangeEditor->setAllText(std::to_string(v));
}

void PlayModeSubPanel::commitMpeRangeEditor()
{
    auto txt = mpeRangeEditor->getText().trim();
    int v = txt.isEmpty() ? editor.dawStateMainRef.audio.mpeBendRange : txt.getIntValue();
    v = std::clamp(v, 1, 96);
    editor.dawStateMainRef.audio.mpeBendRange = v;
    editor.pushAudioDawState();
    refreshMpeRangeEditor();
}

} // namespace baconpaul::six_sines::ui
