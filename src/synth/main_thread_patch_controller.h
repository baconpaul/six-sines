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

#ifndef BACONPAUL_SIX_SINES_SYNTH_MAIN_THREAD_PATCH_CONTROLLER_H
#define BACONPAUL_SIX_SINES_SYNTH_MAIN_THREAD_PATCH_CONTROLLER_H

#include <atomic>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include <clap/clap.h>

#include "synth/patch.h"
#include "synth/synth.h"

namespace baconpaul::six_sines
{
// the one main-thread writer of patchMain; views write through it and subscribe to every change
struct MainThreadPatchController
{
    using sourceId_t = uint32_t;
    // changes the host made: automation, an inactive flush, a host load
    static constexpr sourceId_t hostSource{0};

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void paramChanged(uint32_t paramId, float value, sourceId_t from) {}
        // every value, the name and the macro names may have changed
        virtual void patchReplaced(sourceId_t from) {}
        // name, dirty, author or macro names
        virtual void metaChanged(sourceId_t from) {}
        // the instance's oversampling override
        virtual void forcedSampleRateStrategyChanged(sourceId_t from) {}
        // the instance's block size override
        virtual void forcedEngineBlockSizeChanged(sourceId_t from) {}

        // read once, at subscribe
        virtual bool wantsTelemetry() const { return false; }
        // VU, voice count, CPU, sample rate, MTS pointer
        virtual void telemetry(const Synth::AudioToMainMsg &) {}
    };

    // unsubscribes when destroyed; its id is the listener's source for writes
    struct Subscription
    {
        Subscription() = default;
        Subscription(MainThreadPatchController *c, sourceId_t i) : controller(c), sid(i) {}
        Subscription(Subscription &&o) noexcept : controller(o.controller), sid(o.sid)
        {
            o.controller = nullptr;
        }
        Subscription &operator=(Subscription &&o) noexcept;
        Subscription(const Subscription &) = delete;
        Subscription &operator=(const Subscription &) = delete;
        ~Subscription() { reset(); }

        void reset();
        sourceId_t id() const { return sid; }

      private:
        MainThreadPatchController *controller{nullptr};
        sourceId_t sid{hostSource};
    };

    MainThreadPatchController(Patch &patchMain, Synth::mainToAudioQueue_T &mainToAudio,
                              Synth::audioToMainQueue_t &audioToMain,
                              std::atomic<bool> &telemetryWanted, const clap_host_t *const &host);
    ~MainThreadPatchController();

    Patch &patch() { return patchMain; }
    const Patch &patch() const { return patchMain; }

    // a user edit: write patchMain, dirty it, tell the audio thread and the host, tell the others
    void beginEdit(sourceId_t from, uint32_t paramId);
    void setParam(sourceId_t from, uint32_t paramId, float value);
    void endEdit(sourceId_t from, uint32_t paramId);

    // the host already has this value, so it neither dirties nor goes back out
    void applyHostValue(uint32_t paramId, float value);

    void setDirty(sourceId_t from, bool dirty);
    void setName(sourceId_t from, const std::string &name);
    // for meta the caller wrote itself, such as a macro name
    void notifyMetaChanged(sourceId_t from);
    // the caller has already rewritten patchMain and moved the audio thread
    void notifyPatchReplaced(sourceId_t from);

    // an instance setting, never streamed: a SampleRateStrategy run whatever the patch says,
    // or -1 to follow the patch
    int forcedSampleRateStrategy() const { return forcedStrategy; }
    void setForcedSampleRateStrategy(sourceId_t from, int strategy);
    // likewise an EngineBlockSize, or -1 to follow the patch
    int forcedEngineBlockSize() const { return forcedBlockSize; }
    void setForcedEngineBlockSize(sourceId_t from, int ebs);

    Subscription subscribe(Listener &l);

    // the only consumer of audioToMain; idempotent, so call it from any main-thread tick
    void pump();

    // for messages that are not patch edits: panic, design mode, DAW state, wavetables
    Synth::mainToAudioQueue_T &mainToAudioQueue() { return mainToAudio; }
    void requestParamsFlush();

  private:
    void markHostDirty(sourceId_t from);

    struct Event
    {
        enum Kind
        {
            PARAM,
            REPLACED,
            META,
            FORCED_RATE,
            FORCED_BLOCK_SIZE
        } kind;
        uint32_t paramId{0};
        float value{0};
        sourceId_t from{hostSource};
    };
    struct Slot
    {
        sourceId_t id{hostSource};
        Listener *listener{nullptr};
        bool telemetry{false};
    };

    void post(const Event &e);
    void drainPending();
    void deliver(const Event &e);
    void unsubscribe(sourceId_t id);
    void compact();
    void updateTelemetryWanted();

    Patch &patchMain;
    Synth::mainToAudioQueue_T &mainToAudio;
    Synth::audioToMainQueue_t &audioToMain;
    std::atomic<bool> &telemetryWanted;
    const clap_host_t *const &host;
    const clap_host_params_t *hostParams{nullptr};
    const clap_host_state_t *hostState{nullptr};
    int forcedStrategy{forcedSampleRateStrategyDefault};
    int forcedBlockSize{-1};

    std::vector<Slot> slots;
    sourceId_t nextId{hostSource + 1};
    // a write made from inside a listener is delivered after the current event, not nested in it
    std::deque<Event> pending;
    bool dispatching{false};
    bool needsCompact{false};
};
} // namespace baconpaul::six_sines
#endif
