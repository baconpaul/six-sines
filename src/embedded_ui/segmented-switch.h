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

#ifndef BACONPAUL_SIX_SINES_EMBEDDED_UI_SEGMENTED_SWITCH_H
#define BACONPAUL_SIX_SINES_EMBEDDED_UI_SEGMENTED_SWITCH_H

#include <functional>
#include <string>
#include <vector>

#include "tiny-pixel/tiny-pixel.h"

namespace baconpaul::six_sines::embedded_ui
{
// a labelled row of choices; Adjust steps the selection
struct SegmentedSwitch : tpx::Component
{
    SegmentedSwitch();

    void setLabel(std::string l);
    void setOptions(std::vector<std::string> o);
    // from the model, so it never fires onChange
    void setSelected(int index);
    int selected() const { return sel; }

    std::function<void(int)> onChange;

    void paint(tpx::Canvas &c) override;
    bool onInput(const tpx::InputEvent &e) override;

  private:
    std::string label;
    std::vector<std::string> options;
    int sel{0};
};
} // namespace baconpaul::six_sines::embedded_ui

#endif // BACONPAUL_SIX_SINES_EMBEDDED_UI_SEGMENTED_SWITCH_H
