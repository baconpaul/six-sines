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

#include "main_thread_patch_controller.h"

#include <algorithm>
#include <cstring>

namespace baconpaul::six_sines
{
MainThreadPatchController::Subscription &
MainThreadPatchController::Subscription::operator=(Subscription &&o) noexcept
{
    if (this != &o)
    {
        reset();
        controller = o.controller;
        sid = o.sid;
        o.controller = nullptr;
    }
    return *this;
}

void MainThreadPatchController::Subscription::reset()
{
    if (controller)
        controller->unsubscribe(sid);
    controller = nullptr;
}

MainThreadPatchController::MainThreadPatchController(Patch &pm, Synth::mainToAudioQueue_T &m2a,
                                                     Synth::audioToMainQueue_t &a2m,
                                                     std::atomic<bool> &tw,
                                                     const clap_host_t *const &h)
    : patchMain(pm), mainToAudio(m2a), audioToMain(a2m), telemetryWanted(tw), host(h)
{
}

MainThreadPatchController::~MainThreadPatchController() = default;

void MainThreadPatchController::beginEdit(sourceId_t, uint32_t paramId)
{
    mainToAudio.push({Synth::MainToAudioMsg::BEGIN_EDIT, paramId});
}

void MainThreadPatchController::setParam(sourceId_t from, uint32_t paramId, float value)
{
    auto it = patchMain.paramMap.find(paramId);
    if (it == patchMain.paramMap.end())
        return;

    it->second->value = value;
    mainToAudio.push({Synth::MainToAudioMsg::SET_PARAM, paramId, value});
    requestParamsFlush();

    post({Event::PARAM, paramId, value, from});
    setDirty(from, true);
}

void MainThreadPatchController::endEdit(sourceId_t, uint32_t paramId)
{
    mainToAudio.push({Synth::MainToAudioMsg::END_EDIT, paramId});
}

void MainThreadPatchController::applyHostValue(uint32_t paramId, float value)
{
    auto it = patchMain.paramMap.find(paramId);
    if (it == patchMain.paramMap.end())
        return;

    it->second->value = value;
    post({Event::PARAM, paramId, value, hostSource});
}

void MainThreadPatchController::setDirty(sourceId_t from, bool dirty)
{
    if (patchMain.dirty == dirty)
        return;
    patchMain.dirty = dirty;
    post({Event::META, 0, 0, from});
}

void MainThreadPatchController::setName(sourceId_t from, const std::string &name)
{
    memset(patchMain.name, 0, sizeof(patchMain.name));
    strncpy(patchMain.name, name.c_str(), sizeof(patchMain.name) - 1);
    markHostDirty(from);
    post({Event::META, 0, 0, from});
}

void MainThreadPatchController::notifyMetaChanged(sourceId_t from)
{
    markHostDirty(from);
    post({Event::META, 0, 0, from});
}

void MainThreadPatchController::notifyPatchReplaced(sourceId_t from)
{
    markHostDirty(from);
    post({Event::REPLACED, 0, 0, from});
}

void MainThreadPatchController::setForcedSampleRateStrategy(sourceId_t from, int strategy)
{
    if (strategy != SR_1X && strategy != SR_2X)
        strategy = -1;
    if (strategy == forcedStrategy)
        return;
    forcedStrategy = strategy;
    mainToAudio.push({Synth::MainToAudioMsg::SET_FORCED_SAMPLE_RATE_STRATEGY, 0, (float)strategy});
    post({Event::FORCED_RATE, 0, 0, from});
}

void MainThreadPatchController::setForcedEngineBlockSize(sourceId_t from, int ebs)
{
    if (ebs != EBS_8 && ebs != EBS_16 && ebs != EBS_32)
        ebs = -1;
    if (ebs == forcedBlockSize)
        return;
    forcedBlockSize = ebs;
    mainToAudio.push({Synth::MainToAudioMsg::SET_FORCED_ENGINE_BLOCK_SIZE, 0, (float)ebs});
    post({Event::FORCED_BLOCK_SIZE, 0, 0, from});
}

MainThreadPatchController::Subscription MainThreadPatchController::subscribe(Listener &l)
{
    auto id = nextId++;
    slots.push_back({id, &l, l.wantsTelemetry()});
    updateTelemetryWanted();
    return {this, id};
}

void MainThreadPatchController::unsubscribe(sourceId_t id)
{
    for (auto &s : slots)
        if (s.id == id)
            s.listener = nullptr;
    needsCompact = true;
    if (!dispatching)
        compact();
    updateTelemetryWanted();
}

void MainThreadPatchController::compact()
{
    if (!needsCompact)
        return;
    slots.erase(std::remove_if(slots.begin(), slots.end(),
                               [](const Slot &s) { return s.listener == nullptr; }),
                slots.end());
    needsCompact = false;
}

void MainThreadPatchController::updateTelemetryWanted()
{
    bool want{false};
    for (const auto &s : slots)
        want = want || (s.listener && s.telemetry);
    telemetryWanted.store(want, std::memory_order_relaxed);
}

void MainThreadPatchController::post(const Event &e)
{
    pending.push_back(e);
    if (!dispatching)
        drainPending();
}

void MainThreadPatchController::drainPending()
{
    dispatching = true;
    while (!pending.empty())
    {
        auto ev = pending.front();
        pending.pop_front();
        deliver(ev);
    }
    dispatching = false;
    compact();
}

void MainThreadPatchController::deliver(const Event &e)
{
    // a listener subscribed mid-dispatch hears the next event, not this one
    auto n = slots.size();
    for (size_t i = 0; i < n; ++i)
    {
        auto *l = slots[i].listener;
        if (!l || slots[i].id == e.from)
            continue;
        switch (e.kind)
        {
        case Event::PARAM:
            l->paramChanged(e.paramId, e.value, e.from);
            break;
        case Event::REPLACED:
            l->patchReplaced(e.from);
            break;
        case Event::META:
            l->metaChanged(e.from);
            break;
        case Event::FORCED_RATE:
            l->forcedSampleRateStrategyChanged(e.from);
            break;
        case Event::FORCED_BLOCK_SIZE:
            l->forcedEngineBlockSizeChanged(e.from);
            break;
        }
    }
}

void MainThreadPatchController::pump()
{
    auto m = audioToMain.pop();
    while (m.has_value())
    {
        if (m->action == Synth::AudioToMainMsg::UPDATE_PARAM)
        {
            applyHostValue(m->paramId, m->value);
        }
        else
        {
            auto wasDispatching = dispatching;
            dispatching = true;
            auto n = slots.size();
            for (size_t i = 0; i < n; ++i)
                if (slots[i].listener && slots[i].telemetry)
                    slots[i].listener->telemetry(*m);
            dispatching = wasDispatching;
            if (!dispatching)
                drainPending();
        }
        m = audioToMain.pop();
    }
}

void MainThreadPatchController::requestParamsFlush()
{
    if (!host)
        return;
    if (!hostParams)
        hostParams =
            static_cast<const clap_host_params_t *>(host->get_extension(host, CLAP_EXT_PARAMS));
    if (hostParams)
        hostParams->request_flush(host);
}

void MainThreadPatchController::markHostDirty(sourceId_t from)
{
    // the host's own loads aren't news to it; param edits reach it as param events
    if (from == hostSource || !host)
        return;
    if (!hostState)
        hostState =
            static_cast<const clap_host_state_t *>(host->get_extension(host, CLAP_EXT_STATE));
    if (hostState)
        hostState->mark_dirty(host);
}
} // namespace baconpaul::six_sines
