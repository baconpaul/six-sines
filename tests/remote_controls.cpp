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

#include "catch2/catch2.hpp"

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "clap/clap.h"
#include "clap/ext/remote-controls.h"
#include "configuration.h"
#include "synth/patch.h"

using namespace baconpaul::six_sines;

namespace baconpaul::six_sines
{
extern const clap_plugin *makePlugin(const clap_host *h, bool multiOut);
extern const Patch *getPatchFromPlugin(const clap_plugin_t *plugin);
} // namespace baconpaul::six_sines

namespace
{
struct RemoteDriver
{
    clap_host_t host{};
    const clap_plugin *plugin{nullptr};
    const Patch *patch{nullptr};
    const clap_plugin_remote_controls_t *rc{nullptr};

    explicit RemoteDriver(bool multiOut)
    {
        host.clap_version = CLAP_VERSION;
        host.name = "Six Sines Test Host";
        host.vendor = "Test";
        host.url = "";
        host.version = "0";
        host.get_extension = [](const clap_host_t *, const char *) -> const void *
        { return nullptr; };
        host.request_restart = [](const clap_host_t *) {};
        host.request_process = [](const clap_host_t *) {};
        host.request_callback = [](const clap_host_t *) {};

        plugin = makePlugin(&host, multiOut);
        plugin->init(plugin);
        patch = getPatchFromPlugin(plugin);
        rc = static_cast<const clap_plugin_remote_controls_t *>(
            plugin->get_extension(plugin, CLAP_EXT_REMOTE_CONTROLS));
    }
    ~RemoteDriver() { plugin->destroy(plugin); }

    clap_remote_controls_page_t page(uint32_t i)
    {
        clap_remote_controls_page_t p{};
        REQUIRE(rc->get(plugin, i, &p));
        return p;
    }
};
} // namespace

TEST_CASE("Remote control pages match the agreed layout", "[clap][remote]")
{
    for (bool multiOut : {false, true})
    {
        DYNAMIC_SECTION("multiOut " << multiOut)
        {
            RemoteDriver d(multiOut);
            REQUIRE(d.rc);
            REQUIRE(d.rc->count(d.plugin) == 13);

            std::vector<std::pair<std::string, std::string>> names = {
                {"Main", "Main"},       {"Ratios", "Ratio"},
                {"Ratios", "Active"},   {"Mixer", "Level"},
                {"Mixer", "Active"},    {"Mixer", "Solo"},
                {"Matrix", "Mod A"},    {"Matrix", "Mod A Active"},
                {"Matrix", "Mod B"},    {"Matrix", "Mod B Active"},
                {"Matrix", "Feedback"}, {"Matrix", "Feedback Active"},
                {"Voicing", "Voicing"}};

            const auto &p = *d.patch;
            std::set<clap_id> seen;
            std::vector<clap_remote_controls_page_t> pages;
            for (uint32_t i = 0; i < 13; ++i)
            {
                INFO("page " << i);
                auto pg = d.page(i);
                REQUIRE(pg.page_id == i);
                REQUIRE(std::string(pg.section_name) == names[i].first);
                REQUIRE(std::string(pg.page_name) == names[i].second);
                for (auto id : pg.param_ids)
                {
                    if (id == CLAP_INVALID_ID)
                        continue;
                    INFO("param id " << id);
                    REQUIRE(p.paramMap.count(id) == 1);
                    REQUIRE(seen.insert(id).second);
                }
                pages.push_back(pg);
            }

            REQUIRE(pages[0].param_ids[0] == p.output.level.meta.id);
            REQUIRE(pages[0].param_ids[1] == p.output.pan.meta.id);
            REQUIRE(pages[0].param_ids[7] == p.output.release.meta.id);
            REQUIRE(pages[1].param_ids[5] == p.sourceNodes[5].ratio.meta.id);
            REQUIRE(pages[1].param_ids[6] == CLAP_INVALID_ID);
            REQUIRE(pages[4].param_ids[0] == p.mixerNodes[0].active.meta.id);
            REQUIRE(pages[5].param_ids[2] == p.mixerNodes[2].solo.meta.id);
            REQUIRE(pages[6].param_ids[7] == p.matrixNodes[7].level.meta.id);
            REQUIRE(pages[9].param_ids[6] == p.matrixNodes[14].active.meta.id);
            REQUIRE(pages[9].param_ids[7] == CLAP_INVALID_ID);
            REQUIRE(pages[10].param_ids[0] == p.selfNodes[0].fbLevel.meta.id);
            REQUIRE(pages[12].param_ids[4] == p.output.portaTime.meta.id);
            REQUIRE(pages[12].param_ids[5] == CLAP_INVALID_ID);
        }
    }
}

TEST_CASE("Remote control page past the end is refused", "[clap][remote]")
{
    RemoteDriver d(false);
    REQUIRE(d.rc);
    clap_remote_controls_page_t pg{};
    REQUIRE_FALSE(d.rc->get(d.plugin, 13, &pg));
}
