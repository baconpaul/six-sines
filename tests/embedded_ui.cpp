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

#include <cstring>
#include <memory>
#include <set>
#include <vector>

#include <clap/clap.h>
#include <clap/ext/draft/embedded-hardware.h>
#include <clap/ext/event-registry.h>

#include "synth/synth.h"
#include "synth/main_thread_patch_controller.h"
#include "embedded_ui/embedded-editor.h"
#include "embedded_ui/embedded-hardware.h"
#include "presets/preset-manager.h"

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

void press(EmbeddedEditor &ed, tpx::Input k)
{
    ed.root().input({k, true});
    ed.root().input({k, false});
}

void adjust(EmbeddedEditor &ed, tpx::Input dir)
{
    ed.root().input({tpx::Input::Edit, true});
    press(ed, dir);
    ed.root().input({tpx::Input::Edit, false});
}

clap_host_t testHost(const void *(*getExtension)(const clap_host_t *, const char *))
{
    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    host.name = "Six Sines Test Host";
    host.vendor = "Test";
    host.url = "";
    host.version = "0";
    host.get_extension = getExtension;
    host.request_restart = [](const clap_host_t *) {};
    host.request_process = [](const clap_host_t *) {};
    host.request_callback = [](const clap_host_t *) {};
    return host;
}

// offers the extension and grants the event space, with no devices
const void *hardwareHostExtension(const clap_host_t *, const char *id)
{
    static const clap_host_embedded_hardware_t hw = []()
    {
        clap_host_embedded_hardware_t r{};
        r.count_devices = [](const clap_host_t *) -> uint32_t { return 0; };
        return r;
    }();
    static const clap_host_event_registry_t reg{
        [](const clap_host_t *, const char *, uint16_t *space)
        {
            *space = 0x5151;
            return true;
        }};
    if (strcmp(id, CLAP_EXT_EMBEDDED_HARDWARE) == 0)
        return &hw;
    if (strcmp(id, CLAP_EXT_EVENT_REGISTRY) == 0)
        return &reg;
    return nullptr;
}
} // namespace

TEST_CASE("the embedded editor draws its title", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    EmbeddedEditor ed(*synth->mainThreadPatchController, synth->dawStateMain.main, nullptr, 640,
                      480);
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
    EmbeddedEditor ed(ctrl, synth->dawStateMain.main, nullptr, 640, 480);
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

    EmbeddedEditor ed(ctrl, synth->dawStateMain.main, nullptr, 640, 480);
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

TEST_CASE("the oversampling switch sets the instance's forced rate", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    auto &ctrl = *synth->mainThreadPatchController;
    ctrl.setForcedSampleRateStrategy(MainThreadPatchController::hostSource, -1);
    EmbeddedEditor ed(ctrl, synth->dawStateMain.main, nullptr, 640, 480);
    drainActions(*synth);

    struct Watch : MainThreadPatchController::Listener
    {
        int heard{0};
        void forcedSampleRateStrategyChanged(MainThreadPatchController::sourceId_t) override
        {
            heard++;
        }
    } watch;
    auto watchSub = ctrl.subscribe(watch);

    press(ed, tpx::Input::Down);
    auto *sw = dynamic_cast<embedded_ui::SegmentedSwitch *>(ed.root().focused());
    REQUIRE(sw);
    REQUIRE(sw->selected() == 2);

    // patch, then 2x, then 1x, then it stops
    for (int i = 0; i < 3; ++i)
        adjust(ed, tpx::Input::Left);
    REQUIRE(ctrl.forcedSampleRateStrategy() == SR_1X);
    REQUIRE(watch.heard == 2);
    auto actions = drainActions(*synth);
    REQUIRE(actions.size() == 2);
    REQUIRE(actions[0] == Synth::MainToAudioMsg::SET_FORCED_SAMPLE_RATE_STRATEGY);
    REQUIRE(actions[1] == Synth::MainToAudioMsg::SET_FORCED_SAMPLE_RATE_STRATEGY);
    // an instance setting, so the patch stays clean
    REQUIRE_FALSE(synth->patchMain.dirty);

    // and it follows a change made elsewhere
    int frames{0};
    ed.onNeedsFrame = [&frames]() { frames++; };
    tpx::Image img(640, 480, 0);
    ed.root().render(img.surface(), 0);
    ctrl.setForcedSampleRateStrategy(watchSub.id(), SR_2X);
    REQUIRE(sw->selected() == 1);
    REQUIRE(frames > 0);
}

TEST_CASE("a hardware host starts the engine at 1x and 32 only on arm linux", "[embedded]")
{
    auto lean = embedded_ui::hardwareHostDefaultsToLightEngine;
    {
        auto synth = std::make_unique<Synth>(false);
        auto &ctrl = *synth->mainThreadPatchController;
        ctrl.setForcedSampleRateStrategy(MainThreadPatchController::hostSource, -1);
        auto host = testHost(hardwareHostExtension);
        embedded_ui::EmbeddedHardware eh(ctrl, synth->dawStateMain.main);
        eh.init(&host);
        REQUIRE(ctrl.forcedSampleRateStrategy() == (lean ? (int)SR_1X : -1));
        REQUIRE(ctrl.forcedEngineBlockSize() == (lean ? (int)EBS_32 : -1));
    }
    {
        auto synth = std::make_unique<Synth>(false);
        auto &ctrl = *synth->mainThreadPatchController;
        auto host =
            testHost([](const clap_host_t *, const char *) -> const void * { return nullptr; });
        embedded_ui::EmbeddedHardware eh(ctrl, synth->dawStateMain.main);
        eh.init(&host);
        REQUIRE(ctrl.forcedSampleRateStrategy() == forcedSampleRateStrategyDefault);
        REQUIRE(ctrl.forcedEngineBlockSize() == -1);
    }
}

TEST_CASE("the block size switch sets the instance's forced block size", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    auto &ctrl = *synth->mainThreadPatchController;
    EmbeddedEditor ed(ctrl, synth->dawStateMain.main, nullptr, 640, 480);
    drainActions(*synth);

    press(ed, tpx::Input::Down);
    press(ed, tpx::Input::Down);
    auto *sw = dynamic_cast<embedded_ui::SegmentedSwitch *>(ed.root().focused());
    REQUIRE(sw);
    REQUIRE(sw->selected() == 3);

    // patch, then 32, then 16
    adjust(ed, tpx::Input::Left);
    REQUIRE(ctrl.forcedEngineBlockSize() == EBS_32);
    adjust(ed, tpx::Input::Left);
    REQUIRE(ctrl.forcedEngineBlockSize() == EBS_16);
    auto actions = drainActions(*synth);
    REQUIRE(actions.size() == 2);
    REQUIRE(actions[0] == Synth::MainToAudioMsg::SET_FORCED_ENGINE_BLOCK_SIZE);
    REQUIRE_FALSE(synth->patchMain.dirty);

    // and it follows a change made elsewhere
    ctrl.setForcedEngineBlockSize(MainThreadPatchController::hostSource, -1);
    REQUIRE(sw->selected() == 3);
}

TEST_CASE("the preset buttons step through the presets", "[embedded]")
{
    auto synth = std::make_unique<Synth>(false);
    auto &ctrl = *synth->mainThreadPatchController;
    REQUIRE(std::string(synth->patchMain.name) == "Init");
    EmbeddedEditor ed(ctrl, synth->dawStateMain.main, nullptr, 640, 480);

    struct Watch : MainThreadPatchController::Listener
    {
        int replaced{0};
        void patchReplaced(MainThreadPatchController::sourceId_t) override { replaced++; }
    } watch;
    auto watchSub = ctrl.subscribe(watch);

    press(ed, tpx::Input::Up);
    press(ed, tpx::Input::Right);
    auto *next = dynamic_cast<embedded_ui::GlyphButton *>(ed.root().focused());
    REQUIRE(next);
    REQUIRE(next->glyphText() == ">");

    // init, then the first factory preset
    press(ed, tpx::Input::Edit);
    presets::PresetManager pm(nullptr);
    REQUIRE(!pm.factoryPatchVector.empty());
    auto first = presets::PresetManager::stripPresetExtension(pm.factoryPatchVector[0].second);
    REQUIRE(std::string(synth->patchMain.name) == first);
    REQUIRE_FALSE(synth->patchMain.dirty);
    REQUIRE(watch.replaced == 1);
    REQUIRE(synth->dawStateMain.main.presetKind == "factory");

    press(ed, tpx::Input::Left);
    auto *prev = dynamic_cast<embedded_ui::GlyphButton *>(ed.root().focused());
    REQUIRE(prev);
    REQUIRE(prev->glyphText() == "<");
    press(ed, tpx::Input::Edit);
    REQUIRE(std::string(synth->patchMain.name) == "Init");
    REQUIRE(watch.replaced == 2);
}

TEST_CASE("the embedded extension is inert in a host without it", "[embedded][clap]")
{
    auto host = testHost([](const clap_host_t *, const char *) -> const void * { return nullptr; });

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
