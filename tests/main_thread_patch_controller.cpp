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

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "synth/synth.h"
#include "synth/main_thread_patch_controller.h"

using namespace baconpaul::six_sines;
namespace
{
struct Recorder : MainThreadPatchController::Listener
{
    struct Heard
    {
        std::string what;
        uint32_t paramId{0};
        float value{0};
        MainThreadPatchController::sourceId_t from{0};
    };
    std::vector<Heard> heard;
    std::vector<Synth::AudioToMainMsg::Action> telemetryHeard;
    bool telemetryWanted{false};
    std::function<void(uint32_t)> onParam{nullptr};

    void paramChanged(uint32_t paramId, float value,
                      MainThreadPatchController::sourceId_t from) override
    {
        heard.push_back({"param", paramId, value, from});
        if (onParam)
            onParam(paramId);
    }
    void patchReplaced(MainThreadPatchController::sourceId_t from) override
    {
        heard.push_back({"replaced", 0, 0, from});
    }
    void metaChanged(MainThreadPatchController::sourceId_t from) override
    {
        heard.push_back({"meta", 0, 0, from});
    }
    bool wantsTelemetry() const override { return telemetryWanted; }
    void telemetry(const Synth::AudioToMainMsg &m) override { telemetryHeard.push_back(m.action); }

    size_t count(const std::string &w) const
    {
        size_t n{0};
        for (auto &h : heard)
            n += (h.what == w);
        return n;
    }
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
} // namespace

TEST_CASE("A user edit writes patchMain, dirties it and tells the audio thread", "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    Recorder writer, other;
    auto ws = c.subscribe(writer);
    auto os = c.subscribe(other);

    const auto pid = s->patchMain.output.level.meta.id;
    s->patchMain.dirty = false;

    c.beginEdit(ws.id(), pid);
    c.setParam(ws.id(), pid, 0.3f);
    c.endEdit(ws.id(), pid);

    REQUIRE(s->patchMain.paramMap.at(pid)->value == 0.3f);
    REQUIRE(s->patchMain.dirty);

    auto acts = drainActions(*s);
    REQUIRE(acts.size() == 3);
    REQUIRE(acts[0] == Synth::MainToAudioMsg::BEGIN_EDIT);
    REQUIRE(acts[1] == Synth::MainToAudioMsg::SET_PARAM);
    REQUIRE(acts[2] == Synth::MainToAudioMsg::END_EDIT);

    SECTION("the writer hears nothing back") { REQUIRE(writer.heard.empty()); }
    SECTION("everyone else hears the value and the dirty flip")
    {
        REQUIRE(other.count("param") == 1);
        REQUIRE(other.heard[0].paramId == pid);
        REQUIRE(other.heard[0].value == 0.3f);
        REQUIRE(other.heard[0].from == ws.id());
        REQUIRE(other.count("meta") == 1);
    }
    SECTION("a second edit does not flip dirty again")
    {
        c.setParam(ws.id(), pid, 0.4f);
        REQUIRE(other.count("param") == 2);
        REQUIRE(other.count("meta") == 1);
    }
}

TEST_CASE("A host value reaches every listener and neither dirties nor echoes", "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    Recorder a, b;
    auto as = c.subscribe(a);
    auto bs = c.subscribe(b);

    const auto pid = s->patchMain.sourceNodes[0].ratio.meta.id;
    s->patchMain.dirty = false;

    c.applyHostValue(pid, 0.25f);

    REQUIRE(s->patchMain.paramMap.at(pid)->value == 0.25f);
    REQUIRE_FALSE(s->patchMain.dirty);
    REQUIRE(drainActions(*s).empty());
    REQUIRE(a.count("param") == 1);
    REQUIRE(b.count("param") == 1);
    REQUIRE(a.heard[0].from == MainThreadPatchController::hostSource);
}

TEST_CASE("pump applies host automation and hands telemetry only to those who want it",
          "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    Recorder quiet, meters;
    meters.telemetryWanted = true;
    auto qs = c.subscribe(quiet);
    auto ms = c.subscribe(meters);

    const auto pid = s->patchMain.output.level.meta.id;
    s->audioToMain.push({Synth::AudioToMainMsg::UPDATE_VU, 0, 0.9f, 0.8f});
    s->audioToMain.push({Synth::AudioToMainMsg::UPDATE_PARAM, pid, 0.61f});
    s->audioToMain.push({Synth::AudioToMainMsg::UPDATE_VOICE_COUNT, 3});

    c.pump();

    REQUIRE(s->patchMain.paramMap.at(pid)->value == 0.61f);
    REQUIRE(quiet.count("param") == 1);
    REQUIRE(meters.count("param") == 1);
    REQUIRE(quiet.telemetryHeard.empty());
    REQUIRE(meters.telemetryHeard.size() == 2);
    REQUIRE_FALSE(s->audioToMain.pop().has_value());

    SECTION("pumping again is harmless")
    {
        c.pump();
        REQUIRE(quiet.count("param") == 1);
    }
}

TEST_CASE("telemetryWanted follows the subscribers", "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    Recorder quiet, meters;
    meters.telemetryWanted = true;

    REQUIRE_FALSE(s->telemetryWanted.load());
    auto qs = c.subscribe(quiet);
    REQUIRE_FALSE(s->telemetryWanted.load());
    {
        auto ms = c.subscribe(meters);
        REQUIRE(s->telemetryWanted.load());
    }
    REQUIRE_FALSE(s->telemetryWanted.load());
}

TEST_CASE("A write from inside a listener is delivered after the current event", "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    const auto p1 = s->patchMain.output.level.meta.id;
    const auto p2 = s->patchMain.sourceNodes[0].ratio.meta.id;

    Recorder partner, watcher;
    auto ps = c.subscribe(partner);
    auto wsub = c.subscribe(watcher);

    int depth{0}, maxDepth{0};
    partner.onParam = [&](uint32_t id)
    {
        depth++;
        maxDepth = std::max(maxDepth, depth);
        if (id == p1)
            c.setParam(ps.id(), p2, 0.7f);
        depth--;
    };

    c.applyHostValue(p1, 0.2f);

    REQUIRE(maxDepth == 1);
    REQUIRE(s->patchMain.paramMap.at(p2)->value == 0.7f);
    REQUIRE(watcher.count("param") == 2);
    REQUIRE(watcher.heard[0].paramId == p1);
    REQUIRE(watcher.heard[1].paramId == p2);
    // the partner wrote p2, so it hears only p1
    REQUIRE(partner.count("param") == 1);
}

TEST_CASE("A listener can unsubscribe from inside a callback", "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    const auto pid = s->patchMain.output.level.meta.id;

    Recorder leaver, stayer;
    auto ls = std::make_unique<MainThreadPatchController::Subscription>(c.subscribe(leaver));
    auto ss = c.subscribe(stayer);
    leaver.onParam = [&](uint32_t) { ls.reset(); };

    c.applyHostValue(pid, 0.1f);
    c.applyHostValue(pid, 0.2f);

    REQUIRE(leaver.count("param") == 1);
    REQUIRE(stayer.count("param") == 2);
}

TEST_CASE("Loads and meta reach everyone but their source", "[controller]")
{
    auto s = std::make_unique<Synth>(false);
    auto &c = *s->mainThreadPatchController;
    Recorder a, b;
    auto as = c.subscribe(a);
    auto bs = c.subscribe(b);

    c.notifyPatchReplaced(MainThreadPatchController::hostSource);
    REQUIRE(a.count("replaced") == 1);
    REQUIRE(b.count("replaced") == 1);

    c.notifyPatchReplaced(as.id());
    REQUIRE(a.count("replaced") == 1);
    REQUIRE(b.count("replaced") == 2);

    c.setName(bs.id(), "Renamed");
    REQUIRE(std::string(s->patchMain.name) == "Renamed");
    REQUIRE(a.count("meta") == 1);
    REQUIRE(b.count("meta") == 0);
}

namespace
{
int markDirtyCalls{0};
void countMarkDirty(const clap_host_t *) { markDirtyCalls++; }
const clap_host_state_t fakeHostState{countMarkDirty};
const void *fakeGetExtension(const clap_host_t *, const char *id)
{
    return std::string(id) == CLAP_EXT_STATE ? &fakeHostState : nullptr;
}
} // namespace

TEST_CASE("view loads and meta mark the host dirty, host loads and param edits don't",
          "[controller]")
{
    auto synth = std::make_unique<Synth>(false);
    clap_host_t fakeHost{};
    fakeHost.get_extension = fakeGetExtension;
    const clap_host_t *hostPtr{&fakeHost};
    MainThreadPatchController ctrl(synth->patchMain, synth->mainToAudio, synth->audioToMain,
                                   synth->telemetryWanted, hostPtr);
    Recorder view;
    auto sub = ctrl.subscribe(view);
    markDirtyCalls = 0;

    const auto pid = synth->patchMain.output.level.meta.id;
    ctrl.setParam(sub.id(), pid, 0.3f);
    ctrl.notifyPatchReplaced(MainThreadPatchController::hostSource);
    ctrl.notifyMetaChanged(MainThreadPatchController::hostSource);
    REQUIRE(markDirtyCalls == 0);

    ctrl.notifyPatchReplaced(sub.id());
    REQUIRE(markDirtyCalls == 1);
    ctrl.setName(sub.id(), "Renamed");
    REQUIRE(markDirtyCalls == 2);
    ctrl.notifyMetaChanged(sub.id());
    REQUIRE(markDirtyCalls == 3);
}
