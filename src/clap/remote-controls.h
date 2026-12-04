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

#ifndef BACONPAUL_SIX_SINES_CLAP_REMOTE_CONTROLS_H
#define BACONPAUL_SIX_SINES_CLAP_REMOTE_CONTROLS_H

#include <array>
#include <string>
#include <vector>

#include <clap/clap.h>

#include "synth/patch.h"

namespace baconpaul::six_sines
{
struct RemotePage
{
    std::string section, page;
    std::array<clap_id, CLAP_REMOTE_CONTROLS_COUNT> params;
};

std::vector<RemotePage> buildRemotePages(const Patch &patch);
} // namespace baconpaul::six_sines

#endif // BACONPAUL_SIX_SINES_CLAP_REMOTE_CONTROLS_H
