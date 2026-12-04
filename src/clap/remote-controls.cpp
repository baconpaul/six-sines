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

#include "remote-controls.h"

#include <initializer_list>

namespace baconpaul::six_sines
{
std::vector<RemotePage> buildRemotePages(const Patch &patch)
{
    std::vector<RemotePage> res;

    auto add =
        [&](const char *section, const char *page, std::initializer_list<const Param *> params)
    {
        RemotePage rp;
        rp.section = section;
        rp.page = page;
        rp.params.fill(CLAP_INVALID_ID);
        size_t i{0};
        for (auto *p : params)
            rp.params[i++] = p->meta.id;
        res.push_back(rp);
    };

    auto addNodes = [&](const char *section, const char *page, const auto &nodes, size_t from,
                        size_t to, auto member)
    {
        RemotePage rp;
        rp.section = section;
        rp.page = page;
        rp.params.fill(CLAP_INVALID_ID);
        for (size_t i = from; i < to; ++i)
            rp.params[i - from] = (nodes[i].*member).meta.id;
        res.push_back(rp);
    };

    const auto &o = patch.output;
    add("Main", "Main",
        {&o.level, &o.pan, &o.delay, &o.attack, &o.hold, &o.decay, &o.sustain, &o.release});

    using SN = Patch::SourceNode;
    addNodes("Ratios", "Ratio", patch.sourceNodes, 0, numOps, &SN::ratio);
    addNodes("Ratios", "Active", patch.sourceNodes, 0, numOps, &SN::active);

    using XN = Patch::MixerNode;
    addNodes("Mixer", "Level", patch.mixerNodes, 0, numOps, &XN::level);
    addNodes("Mixer", "Active", patch.mixerNodes, 0, numOps, &XN::active);
    addNodes("Mixer", "Solo", patch.mixerNodes, 0, numOps, &XN::solo);

    static constexpr size_t modASize{CLAP_REMOTE_CONTROLS_COUNT};
    static_assert(matrixSize - modASize <= CLAP_REMOTE_CONTROLS_COUNT);
    using MN = Patch::MatrixNode;
    addNodes("Matrix", "Mod A", patch.matrixNodes, 0, modASize, &MN::level);
    addNodes("Matrix", "Mod A Active", patch.matrixNodes, 0, modASize, &MN::active);
    addNodes("Matrix", "Mod B", patch.matrixNodes, modASize, matrixSize, &MN::level);
    addNodes("Matrix", "Mod B Active", patch.matrixNodes, modASize, matrixSize, &MN::active);

    using FN = Patch::SelfNode;
    addNodes("Matrix", "Feedback", patch.selfNodes, 0, numOps, &FN::fbLevel);
    addNodes("Matrix", "Feedback Active", patch.selfNodes, 0, numOps, &FN::active);

    add("Voicing", "Voicing",
        {&o.unisonCount, &o.unisonSpread, &o.uniPhaseRand, &o.unisonPan, &o.portaTime});

    return res;
}
} // namespace baconpaul::six_sines
