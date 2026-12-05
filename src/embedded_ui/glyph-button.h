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

#ifndef BACONPAUL_SIX_SINES_EMBEDDED_UI_GLYPH_BUTTON_H
#define BACONPAUL_SIX_SINES_EMBEDDED_UI_GLYPH_BUTTON_H

#include <functional>
#include <string>

#include "tiny-pixel/tiny-pixel.h"

namespace baconpaul::six_sines::embedded_ui
{
// a small square button showing one glyph; Edit presses it
struct GlyphButton : tpx::Component
{
    GlyphButton();

    void setGlyph(std::string g);
    const std::string &glyphText() const { return glyph; }

    std::function<void()> onPress;

    void paint(tpx::Canvas &c) override;
    bool onInput(const tpx::InputEvent &e) override;

  private:
    std::string glyph;
};
} // namespace baconpaul::six_sines::embedded_ui

#endif // BACONPAUL_SIX_SINES_EMBEDDED_UI_GLYPH_BUTTON_H
