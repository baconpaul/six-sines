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

#include "segmented-switch.h"

#include <algorithm>

namespace baconpaul::six_sines::embedded_ui
{
SegmentedSwitch::SegmentedSwitch() { setFocusable(true); }

void SegmentedSwitch::setLabel(std::string l)
{
    label = std::move(l);
    repaint();
}

void SegmentedSwitch::setOptions(std::vector<std::string> o)
{
    options = std::move(o);
    sel = std::clamp(sel, 0, std::max(0, (int)options.size() - 1));
    repaint();
}

void SegmentedSwitch::setSelected(int index)
{
    auto s = std::clamp(index, 0, std::max(0, (int)options.size() - 1));
    if (s == sel)
        return;
    sel = s;
    repaint();
}

bool SegmentedSwitch::onInput(const tpx::InputEvent &e)
{
    if (e.key != tpx::Input::Adjust)
        return false;
    auto s = std::clamp(sel + (e.delta > 0 ? 1 : -1), 0, std::max(0, (int)options.size() - 1));
    if (s != sel)
    {
        sel = s;
        repaint();
        if (onChange)
            onChange(sel);
    }
    // consumed at the ends too, so editing never moves focus
    return true;
}

void SegmentedSwitch::paint(tpx::Canvas &c)
{
    auto *r = root();
    if (!r || options.empty())
        return;
    const auto &t = r->theme();
    auto *lf = t.fontSmall ? t.fontSmall : t.font;
    auto *vf = t.fontValue ? t.fontValue : lf;
    const int w = bounds().w, h = bounds().h;
    const int lrow = lf ? lf->lineHeight() + 4 : 0;

    if (lf)
        c.drawText(*lf, tpx::Rect{0, 0, w, lrow}, label, t.txt1, tpx::Align::Centre);

    const float segW = float(w - 8) / float(options.size());
    const tpx::RectF box{4.f, float(lrow), float(w - 8), float(h - lrow - 4)};
    c.fillRoundedRect(box, t.radius, t.bg2);
    for (size_t i = 0; i < options.size(); ++i)
    {
        const float x = box.x + segW * float(i);
        const bool on = (int)i == sel;
        if (on)
            c.fillRoundedRect({x + 2.f, box.y + 2.f, segW - 4.f, box.h - 4.f}, t.radius - 2.f,
                              t.accL);
        if (vf)
            c.drawText(*vf, tpx::Rect{int(x), int(box.y), int(segW), int(box.h)}, options[i],
                       on ? t.bg0 : t.txt1, tpx::Align::Centre);
    }
    c.strokeRoundedRect(box, t.radius, 1.f, t.line);
}
} // namespace baconpaul::six_sines::embedded_ui
