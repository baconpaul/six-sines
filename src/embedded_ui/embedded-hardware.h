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

#ifndef BACONPAUL_SIX_SINES_EMBEDDED_UI_EMBEDDED_HARDWARE_H
#define BACONPAUL_SIX_SINES_EMBEDDED_UI_EMBEDDED_HARDWARE_H

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <utility>

#include <clap/clap.h>
#include <clap/ext/draft/embedded-hardware.h>

#include "synth/synth.h"

namespace baconpaul::six_sines
{
struct MainThreadPatchController;
}

namespace baconpaul::six_sines::embedded_ui
{
// arm linux boards cannot afford oversampling or small blocks, so a hardware host there starts lean
#if defined(__linux__) && (defined(__aarch64__) || defined(__arm__))
static constexpr bool hardwareHostDefaultsToLightEngine{true};
#else
static constexpr bool hardwareHostDefaultsToLightEngine{false};
#endif

struct EmbeddedEditor;

// clap.embedded-hardware: finds the controls and screen, and runs an EmbeddedEditor on it
struct EmbeddedHardware
{
    EmbeddedHardware(MainThreadPatchController &controller, Synth::MainDawState &dawState);
    ~EmbeddedHardware();

    // opts in through clap.event-registry; inert in a host without the extension
    void init(const clap_host_t *host);
    bool present() const { return hostHw != nullptr; }

    uint32_t inputRouting(clap_id element, uint16_t type) const;
    uint32_t outputRouting(clap_id element, uint16_t type) const;
    void processMainThread(const clap_input_events_t *in, const clap_output_events_t *out);
    void hardwareChanged();
    bool displayPreferredApi(clap_id display, const char **api) const;
    bool displayOpen(clap_id display, const clap_embedded_hardware_display_config_t *config);
    void displaySetVisible(clap_id display, bool visible);
    uint32_t displayRender(clap_id display, const clap_embedded_hardware_frame_t *frame);
    void displayClose(clap_id display);
    void suspend();
    void resume();

  private:
    struct Element
    {
        clap_id id{CLAP_INVALID_ID};
        clap_id panel{CLAP_INVALID_ID};
        bool valid() const { return id != CLAP_INVALID_ID; }
        bool is(clap_id e) const { return valid() && id == e; }
    };
    enum Button
    {
        Up,
        Down,
        Left,
        Right,
        South,
        East,
        L1,
        R1,
        // jog presets, so they skip the widget tree
        L2,
        R2,
        numButtons
    };

    void readHardware();
    void handleEvent(const clap_event_header_t *ev);
    void buttonEvent(clap_id id, bool pressed);
    void releaseHeld();
    bool panelFocused(clap_id panel) const;
    void setPanelFocus(clap_id panel, bool focused);
    void updateDisplayLive();
    void requestFrame();
    bool anyDirectionHeld() const;

    MainThreadPatchController &controller;
    Synth::MainDawState &dawState;
    const clap_host_t *host{nullptr};
    const clap_host_embedded_hardware_t *hostHw{nullptr};
    uint16_t space{UINT16_MAX};

    std::array<Element, numButtons> buttons{};
    std::array<bool, numButtons> held{};
    Element screen;

    // panels which have had a FOCUS of their own
    std::array<std::pair<clap_id, bool>, 16> focus{};
    size_t focusCount{0};
    bool focusDefault{true};

    bool displayIsOpen{false}, displayVisible{false}, suspended{false}, displayLive{false};
    int screenWidth{0}, screenHeight{0};
    std::chrono::steady_clock::time_point lastTick{};
    std::unique_ptr<EmbeddedEditor> editor;
};

// the C table for get_extension; from() finds the plugin's EmbeddedHardware
template <EmbeddedHardware &(*from)(const clap_plugin_t *)>
const clap_plugin_embedded_hardware_t *pluginExtension()
{
    static const clap_plugin_embedded_hardware_t ext{
        [](const clap_plugin_t *p, clap_id e, uint16_t t) { return from(p).inputRouting(e, t); },
        [](const clap_plugin_t *p, clap_id e, uint16_t t) { return from(p).outputRouting(e, t); },
        [](const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out)
        { from(p).processMainThread(in, out); },
        [](const clap_plugin_t *p) { from(p).hardwareChanged(); },
        [](const clap_plugin_t *p, clap_id d, const char **api)
        { return from(p).displayPreferredApi(d, api); },
        [](const clap_plugin_t *p, clap_id d, const clap_embedded_hardware_display_config_t *c)
        { return from(p).displayOpen(d, c); },
        [](const clap_plugin_t *p, clap_id d, bool v) { from(p).displaySetVisible(d, v); },
        [](const clap_plugin_t *p, clap_id d, const clap_embedded_hardware_frame_t *f)
        { return from(p).displayRender(d, f); },
        [](const clap_plugin_t *p, clap_id d) { from(p).displayClose(d); },
        [](const clap_plugin_t *p) { from(p).suspend(); },
        [](const clap_plugin_t *p) { from(p).resume(); },
    };
    return &ext;
}
} // namespace baconpaul::six_sines::embedded_ui

#endif // BACONPAUL_SIX_SINES_EMBEDDED_UI_EMBEDDED_HARDWARE_H
