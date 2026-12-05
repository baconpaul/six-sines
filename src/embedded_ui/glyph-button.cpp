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

#include "glyph-button.h"

namespace baconpaul::six_sines::embedded_ui
{
GlyphButton::GlyphButton() { setFocusable(true); }

void GlyphButton::setGlyph(std::string g)
{
    glyph = std::move(g);
    repaint();
}

bool GlyphButton::onInput(const tpx::InputEvent &e)
{
    if (e.key != tpx::Input::Edit || !e.pressed)
        return false;
    if (onPress)
        onPress();
    return true;
}

void GlyphButton::paint(tpx::Canvas &c)
{
    auto *r = root();
    if (!r)
        return;
    const auto &t = r->theme();
    auto *f = t.fontBold ? t.fontBold : t.font;
    const tpx::RectF box{0.f, 0.f, float(bounds().w), float(bounds().h)};
    c.fillRoundedRect(box, t.radius, t.bg2);
    c.strokeRoundedRect(box, t.radius, 1.f, t.line);
    if (f)
        c.drawText(*f, tpx::Rect{0, 0, bounds().w, bounds().h}, glyph, t.txt1, tpx::Align::Centre);
}
} // namespace baconpaul::six_sines::embedded_ui
