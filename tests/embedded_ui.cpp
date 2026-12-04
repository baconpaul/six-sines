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

#include <memory>
#include <set>
#include <vector>

#include <clap/clap.h>
#include <clap/ext/draft/embedded-hardware.h>

#include "synth/synth.h"
#include "synth/main_thread_patch_controller.h"
#include "embedded_ui/embedded-editor.h"

using namespace baconpaul::six_sines;
using embedded_ui::EmbeddedEditor;

namespace baconpaul::six_sines
{
extern const clap_plugin *makePlugin(const clap_host *h, bool multiOut);
} // namespace baconpaul::six_sines

namespace
{
struct Quiet : MainThreadPatchController::Listener
{
};

std::vector<Synth::MainToAudioMsg::Action> drainActions(Synth &s)
{
    std::vector<Synth::MainToAudioMsg::Action> res;
    auto m = s.mainToAudio.pop();
    while (m.has_value())
    {
        res.push_back(m->action);
        m = s.mainToAudio.pop();
    }
    return res;
}

float levelNormalised(const Patch &p)
{
    auto &l = p.output.level;
    return (l.value - l.meta.minVal) / (l.meta.maxVal - l.meta.minVal);
}

tpx::ValueControl *focusedControl(EmbeddedEditor &ed)
{
    return dynamic_cast<tpx::ValueControl *>(ed.root().focused());
}
} // namespace

TEST_CASE("the embedded editor draws its title", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    EmbeddedEditor ed(*synth->mainThreadPatchController, 640, 480);
    tpx::Image img(640, 480, 0);
    REQUIRE(ed.root().render(img.surface(), 0));

    std::set<uint32_t> titleColours;
    for (int y = 8; y < 44; ++y)
        for (int x = 16; x < 200; ++x)
            titleColours.insert(img.at(x, y));
    REQUIRE(titleColours.size() > 1);
}

TEST_CASE("the embedded editor follows edits made elsewhere", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    auto &ctrl = *synth->mainThreadPatchController;
    EmbeddedEditor ed(ctrl, 640, 480);
    int frames{0};
    ed.onNeedsFrame = [&frames]() { frames++; };
    tpx::Image img(640, 480, 0);
    ed.root().render(img.surface(), 0);

    Quiet other;
    auto otherSub = ctrl.subscribe(other);
    auto &level = synth->patchMain.output.level;
    auto target = level.meta.minVal + 0.25f * (level.meta.maxVal - level.meta.minVal);
    ctrl.setParam(otherSub.id(), level.meta.id, target);

    REQUIRE(frames > 0);
    REQUIRE(focusedControl(ed));
    REQUIRE(focusedControl(ed)->value() == Approx(0.25f).margin(1e-4));

    ed.root().render(img.surface(), 1);
    frames = 0;
    ctrl.notifyPatchReplaced(MainThreadPatchController::hostSource);
    ctrl.setName(otherSub.id(), "Somewhere Else");
    REQUIRE(frames > 0);
}

TEST_CASE("an edit on the device goes through the controller", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    auto &ctrl = *synth->mainThreadPatchController;
    auto &level = synth->patchMain.output.level;
    ctrl.applyHostValue(level.meta.id,
                        level.meta.minVal + 0.5f * (level.meta.maxVal - level.meta.minVal));

    EmbeddedEditor ed(ctrl, 640, 480);
    drainActions(*synth);
    synth->patchMain.dirty = false;

    auto before = levelNormalised(synth->patchMain);
    ed.root().input({tpx::Input::Edit, true});
    ed.root().input({tpx::Input::Right, true});
    ed.root().input({tpx::Input::Right, false});
    ed.root().input({tpx::Input::Edit, false});

    REQUIRE(levelNormalised(synth->patchMain) > before);
    REQUIRE(synth->patchMain.dirty);
    auto actions = drainActions(*synth);
    REQUIRE(actions.size() == 3);
    REQUIRE(actions[0] == Synth::MainToAudioMsg::BEGIN_EDIT);
    REQUIRE(actions[1] == Synth::MainToAudioMsg::SET_PARAM);
    REQUIRE(actions[2] == Synth::MainToAudioMsg::END_EDIT);
}

TEST_CASE("the embedded extension is inert in a host without it", "[embedded][clap]")
{
    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    host.name = "Six Sines Test Host";
    host.vendor = "Test";
    host.url = "";
    host.version = "0";
    host.get_extension = [](const clap_host_t *, const char *) -> const void * { return nullptr; };
    host.request_restart = [](const clap_host_t *) {};
    host.request_process = [](const clap_host_t *) {};
    host.request_callback = [](const clap_host_t *) {};

    auto *plugin = makePlugin(&host, false);
    REQUIRE(plugin->init(plugin));
    auto *eh = static_cast<const clap_plugin_embedded_hardware_t *>(
        plugin->get_extension(plugin, CLAP_EXT_EMBEDDED_HARDWARE));
    REQUIRE(eh);
    REQUIRE(eh->input_routing(plugin, 1, CLAP_EMBEDDED_HARDWARE_EVENT_BUTTON) == 0);

    clap_embedded_hardware_display_config_t config{};
    config.api = CLAP_EMBEDDED_HARDWARE_DISPLAY_API_PIXELS;
    config.width = 640;
    config.height = 480;
    REQUIRE_FALSE(eh->display_open(plugin, 1, &config));
    plugin->destroy(plugin);
}
