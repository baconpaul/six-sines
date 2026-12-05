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

#include "embedded-editor.h"

#include <algorithm>
#include <iterator>
#include <string>
#include <tuple>

#include "tiny-pixel/default_font.h"

namespace baconpaul::six_sines::embedded_ui
{
namespace
{
tpx::Font regular(float px)
{
    auto d = tpx::fonts::jetbrainsMonoRegular();
    return tpx::Font(d.data(), d.size(), px);
}

tpx::Font bold(float px)
{
    auto d = tpx::fonts::jetbrainsMonoBold();
    return tpx::Font(d.data(), d.size(), px);
}

float normalised(const Param &p, float v)
{
    auto range = p.meta.maxVal - p.meta.minVal;
    if (range <= 0)
        return 0;
    return std::clamp((v - p.meta.minVal) / range, 0.f, 1.f);
}

float denormalised(const Param &p, float v01)
{
    return p.meta.minVal + std::clamp(v01, 0.f, 1.f) * (p.meta.maxVal - p.meta.minVal);
}

// the oversampling switch's segments, in order; -1 follows the patch
constexpr int oversamplingStrategies[] = {SR_1X, SR_2X, -1};
constexpr int blockSizes[] = {EBS_8, EBS_16, EBS_32, -1};
} // namespace

EmbeddedEditor::EmbeddedEditor(MainThreadPatchController &c, Synth::MainDawState &dawState,
                               const clap_host_t *host, int width, int height)
    : controller(c), presetManager(host),
      presets(presetManager, c.patch(), c.mainToAudioQueue(), dawState), font(regular(15)),
      fontBold(bold(22)), fontSmall(regular(12)), fontValue(bold(13)), rt(width, height)
{
    auto &t = rt.theme();
    t.font = &font;
    t.fontBold = &fontBold;
    t.fontSmall = &fontSmall;
    t.fontValue = &fontValue;

    title.setText("Six Sines");
    title.setStyle(tpx::Label::Style::Bold);
    title.setBounds({16, 8, width - 32, 36});
    rt.addChild(&title);

    const int jogW = 36;
    prevPreset.setGlyph("<");
    prevPreset.setBounds({16, 44, jogW, jogW});
    prevPreset.onPress = [this]() { jogPreset(-1); };
    rt.addChild(&prevPreset);

    patchName.setTone(tpx::Label::Tone::Secondary);
    patchName.setAlign(tpx::Align::Centre);
    patchName.setBounds({16 + jogW + 8, 48, width - 32 - 2 * (jogW + 8), 28});
    rt.addChild(&patchName);

    nextPreset.setGlyph(">");
    nextPreset.setBounds({width - 16 - jogW, 44, jogW, jogW});
    nextPreset.onPress = [this]() { jogPreset(1); };
    rt.addChild(&nextPreset);

    // the shoulder buttons jog too
    for (auto [hint, text, x] :
         {std::tuple{&prevHint, "L2", 16}, std::tuple{&nextHint, "R2", width - 16 - jogW}})
    {
        hint->setText(text);
        hint->setStyle(tpx::Label::Style::Small);
        hint->setTone(tpx::Label::Tone::Dim);
        hint->setAlign(tpx::Align::Centre);
        hint->setBounds({x, 44 + jogW + 2, jogW, 16});
        rt.addChild(hint);
    }

    presets.restoreSelectionFromSession(controller.patch().name);
    presetManager.onPresetLoaded = [this](const auto &loaded)
    {
        presets.setStateForLoadedPreset(loaded);
        controller.notifyPatchReplaced(subscription.id());
        // the controller doesn't echo to us
        patchReplaced(subscription.id());
    };

    auto &patch = controller.patch();
    bind(knobs[0], patch.output.level, "Main Level");
    bind(knobs[1], patch.sourceNodes[0].ratio, "Op 1 Ratio");

    const int kw = 120, kh = 160, gap = 40;
    auto x0 = (width - (2 * kw + gap)) / 2;
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        knobs[i].knob.setBounds({x0 + int(i) * (kw + gap), 120, kw, kh});
        rt.addChild(&knobs[i].knob);
    }
    oversampling.setLabel("Oversampling");
    oversampling.setOptions({"1x", "2x", "Patch"});
    const int sw = 2 * kw + gap;
    oversampling.setBounds({(width - sw) / 2, 300, sw, 64});
    oversampling.onChange = [this](int index)
    { controller.setForcedSampleRateStrategy(subscription.id(), oversamplingStrategies[index]); };
    rt.addChild(&oversampling);

    blockSize.setLabel("Block Size");
    blockSize.setOptions({"8", "16", "32", "Patch"});
    blockSize.setBounds({(width - sw) / 2, 384, sw, 64});
    blockSize.onChange = [this](int index)
    { controller.setForcedEngineBlockSize(subscription.id(), blockSizes[index]); };
    rt.addChild(&blockSize);

    rt.setFocus(&knobs[0].knob);

    refreshName();
    refreshOversampling();
    refreshBlockSize();
    rt.onNeedsFrame = [this]()
    {
        if (onNeedsFrame)
            onNeedsFrame();
    };

    subscription = controller.subscribe(*this);
}

EmbeddedEditor::~EmbeddedEditor() { subscription.reset(); }

void EmbeddedEditor::bind(BoundKnob &b, Param &p, const char *label)
{
    b.param = &p;
    auto &k = b.knob;
    k.setLabel(label);
    k.setDefault(normalised(p, p.meta.defaultVal));
    k.formatValue = [&p](float v01)
    { return p.meta.valueToString(denormalised(p, v01)).value_or(""); };
    k.onChange = [this, &b](float v01) { edit(b, v01); };
    refreshKnob(b);
}

void EmbeddedEditor::refreshKnob(BoundKnob &b)
{
    b.knob.setValue(normalised(*b.param, b.param->value));
}

void EmbeddedEditor::refreshName()
{
    auto &patch = controller.patch();
    std::string n = patch.name;
    if (patch.dirty)
        n += " *";
    if (n != patchName.text())
        patchName.setText(n);
}

void EmbeddedEditor::edit(BoundKnob &b, float v01)
{
    auto id = b.param->meta.id;
    auto sid = subscription.id();
    controller.beginEdit(sid, id);
    controller.setParam(sid, id, denormalised(*b.param, v01));
    controller.endEdit(sid, id);
    // the controller dirtied the patch but doesn't echo to us
    refreshName();
}

void EmbeddedEditor::paramChanged(uint32_t paramId, float, MainThreadPatchController::sourceId_t)
{
    for (auto &b : knobs)
        if (b.param->meta.id == paramId)
            refreshKnob(b);
}

void EmbeddedEditor::patchReplaced(MainThreadPatchController::sourceId_t from)
{
    // someone else loaded it, so place it in the list the way they recorded it
    if (from != subscription.id())
        presets.restoreSelectionFromSession(controller.patch().name);
    for (auto &b : knobs)
        refreshKnob(b);
    refreshName();
}

void EmbeddedEditor::jogPreset(int dir) { presets.jog(dir); }

void EmbeddedEditor::metaChanged(MainThreadPatchController::sourceId_t) { refreshName(); }

void EmbeddedEditor::forcedSampleRateStrategyChanged(MainThreadPatchController::sourceId_t)
{
    refreshOversampling();
}

void EmbeddedEditor::refreshOversampling()
{
    auto f = controller.forcedSampleRateStrategy();
    for (int i = 0; i < (int)std::size(oversamplingStrategies); ++i)
        if (oversamplingStrategies[i] == f)
            oversampling.setSelected(i);
}

void EmbeddedEditor::forcedEngineBlockSizeChanged(MainThreadPatchController::sourceId_t)
{
    refreshBlockSize();
}

void EmbeddedEditor::refreshBlockSize()
{
    auto f = controller.forcedEngineBlockSize();
    for (int i = 0; i < (int)std::size(blockSizes); ++i)
        if (blockSizes[i] == f)
            blockSize.setSelected(i);
}
} // namespace baconpaul::six_sines::embedded_ui
