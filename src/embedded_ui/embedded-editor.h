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

#ifndef BACONPAUL_SIX_SINES_EMBEDDED_UI_EMBEDDED_EDITOR_H
#define BACONPAUL_SIX_SINES_EMBEDDED_UI_EMBEDDED_EDITOR_H

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

#include <clap/clap.h>

#include "tiny-pixel/tiny-pixel.h"

#include "synth/main_thread_patch_controller.h"
#include "presets/preset-manager.h"
#include "ui/preset-data-binding.h"
#include "segmented-switch.h"
#include "glyph-button.h"

namespace baconpaul::six_sines::embedded_ui
{
// the device screen: one more view of patchMain, writing through the controller
struct EmbeddedEditor : MainThreadPatchController::Listener
{
    EmbeddedEditor(MainThreadPatchController &controller, Synth::MainDawState &dawState,
                   const clap_host_t *host, int width, int height);
    ~EmbeddedEditor() override;

    tpx::Root &root() { return rt; }

    // fired when something needs drawing
    std::function<void()> onNeedsFrame;

    // to the previous or next preset, wrapping
    void jogPreset(int dir);

    void paramChanged(uint32_t paramId, float value,
                      MainThreadPatchController::sourceId_t from) override;
    void patchReplaced(MainThreadPatchController::sourceId_t from) override;
    void metaChanged(MainThreadPatchController::sourceId_t from) override;
    void forcedSampleRateStrategyChanged(MainThreadPatchController::sourceId_t from) override;
    void forcedEngineBlockSizeChanged(MainThreadPatchController::sourceId_t from) override;

  private:
    struct BoundKnob
    {
        Param *param{nullptr};
        tpx::Knob knob;
    };

    void bind(BoundKnob &b, Param &p, const char *label);
    void refreshKnob(BoundKnob &b);
    void refreshName();
    void edit(BoundKnob &b, float v01);
    void refreshOversampling();
    void refreshBlockSize();

    MainThreadPatchController &controller;
    presets::PresetManager presetManager;
    ui::PresetDataBinding presets;

    // fonts outlive the root, which outlives the widgets
    tpx::Font font, fontBold, fontSmall, fontValue;
    tpx::Root rt;
    tpx::Label title, patchName;
    GlyphButton prevPreset, nextPreset;
    tpx::Label prevHint, nextHint;
    std::array<BoundKnob, 2> knobs;
    SegmentedSwitch oversampling, blockSize;

    // last, so it unsubscribes before anything it calls into goes
    MainThreadPatchController::Subscription subscription;
};
} // namespace baconpaul::six_sines::embedded_ui

#endif // BACONPAUL_SIX_SINES_EMBEDDED_UI_EMBEDDED_EDITOR_H
