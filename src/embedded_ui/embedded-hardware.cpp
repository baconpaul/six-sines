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

#include "embedded-hardware.h"

#include <cstring>
#include <iterator>
#include <vector>

#include <clap/ext/event-registry.h>

#include "embedded-editor.h"

namespace baconpaul::six_sines::embedded_ui
{
namespace
{
template <typename T> const T *eventAs(const clap_event_header_t *ev)
{
    return ev->size >= sizeof(T) ? reinterpret_cast<const T *>(ev) : nullptr;
}

// a RESET or FOCUS for every panel names none
bool coversPanel(clap_id eventPanel, clap_id panel)
{
    return eventPanel == CLAP_INVALID_ID || eventPanel == panel;
}

// d-pad, south, east, L1, R1 in the order of EmbeddedHardware::Button; A (east) is Edit. L2
// and R2 have no tree input
constexpr tpx::Input buttonInputs[] = {tpx::Input::Up,       tpx::Input::Down,    tpx::Input::Left,
                                       tpx::Input::Right,    tpx::Input::Back,    tpx::Input::Edit,
                                       tpx::Input::PagePrev, tpx::Input::PageNext};

bool isPixels(const char *api)
{
    return api && std::strcmp(api, CLAP_EMBEDDED_HARDWARE_DISPLAY_API_PIXELS) == 0;
}
} // namespace

EmbeddedHardware::EmbeddedHardware(MainThreadPatchController &c, Synth::MainDawState &d)
    : controller(c), dawState(d)
{
}

EmbeddedHardware::~EmbeddedHardware() = default;

void EmbeddedHardware::init(const clap_host_t *h)
{
    auto *eh = static_cast<const clap_host_embedded_hardware_t *>(
        h->get_extension(h, CLAP_EXT_EMBEDDED_HARDWARE));
    auto *reg = static_cast<const clap_host_event_registry_t *>(
        h->get_extension(h, CLAP_EXT_EVENT_REGISTRY));
    // asking for the space is the opt in, so only ask a host which has the extension
    uint16_t s{UINT16_MAX};
    if (!eh || !reg || !reg->query(h, CLAP_EXT_EMBEDDED_HARDWARE, &s))
        return;
    host = h;
    hostHw = eh;
    space = s;
    readHardware();
    if (hardwareHostDefaultsToLightEngine)
    {
        controller.setForcedSampleRateStrategy(MainThreadPatchController::hostSource, SR_1X);
        controller.setForcedEngineBlockSize(MainThreadPatchController::hostSource, EBS_32);
    }
}

void EmbeddedHardware::readHardware()
{
    buttons = {};
    screen = {};
    std::vector<clap_embedded_hardware_element_info_t> elements;
    auto devices = hostHw->count_devices(host);
    for (uint32_t d = 0; d < devices; ++d)
    {
        clap_embedded_hardware_device_info_t device{};
        if (!hostHw->get_device(host, d, &device))
            continue;
        auto panels = hostHw->count_panels(host, device.id);
        for (uint32_t p = 0; p < panels; ++p)
        {
            clap_embedded_hardware_panel_info_t panel{};
            if (!hostHw->get_panel(host, device.id, p, &panel))
                continue;
            auto n = hostHw->count_elements(host, panel.id);
            for (uint32_t i = 0; i < n; ++i)
            {
                clap_embedded_hardware_element_info_t info{};
                if (hostHw->get_element(host, panel.id, i, &info))
                    elements.push_back(info);
            }
        }
    }

    auto take = [](Element &e, const clap_embedded_hardware_element_info_t &info)
    {
        if (!e.valid())
            e = {info.id, info.panel_id};
    };
    auto graphic = [this](clap_id id)
    {
        clap_embedded_hardware_detail_display_t d{};
        return hostHw->get_element_detail(host, id, CLAP_EMBEDDED_HARDWARE_DETAIL_DISPLAY,
                                          &d.header, sizeof(d)) &&
               d.display_kind == CLAP_EMBEDDED_HARDWARE_DISPLAY_GRAPHIC;
    };

    for (auto &e : elements)
    {
        if (e.kind == CLAP_EMBEDDED_HARDWARE_KIND_BUTTON)
        {
            switch (e.role)
            {
            case CLAP_EMBEDDED_HARDWARE_INPUT_DPAD_UP:
                take(buttons[Up], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_DPAD_DOWN:
                take(buttons[Down], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_DPAD_LEFT:
                take(buttons[Left], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_DPAD_RIGHT:
                take(buttons[Right], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_FACE_SOUTH:
                take(buttons[South], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_FACE_EAST:
                take(buttons[East], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_L1:
                take(buttons[L1], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_R1:
                take(buttons[R1], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_L2:
                take(buttons[L2], e);
                break;
            case CLAP_EMBEDDED_HARDWARE_INPUT_R2:
                take(buttons[R2], e);
                break;
            default:
                break;
            }
        }
        else if (e.kind == CLAP_EMBEDDED_HARDWARE_KIND_DISPLAY &&
                 e.role == CLAP_EMBEDDED_HARDWARE_OUTPUT_SCREEN && graphic(e.id))
        {
            take(screen, e);
        }
    }
}

uint32_t EmbeddedHardware::inputRouting(clap_id element, uint16_t type) const
{
    if (!present() || element == CLAP_INVALID_ID || type != CLAP_EMBEDDED_HARDWARE_EVENT_BUTTON)
        return 0;
    for (auto &b : buttons)
        if (b.is(element))
            return CLAP_EMBEDDED_HARDWARE_ROUTE_MAIN_THREAD;
    return 0;
}

uint32_t EmbeddedHardware::outputRouting(clap_id, uint16_t) const { return 0; }

void EmbeddedHardware::processMainThread(const clap_input_events_t *in,
                                         const clap_output_events_t *)
{
    if (!present() || !in)
        return;
    auto n = in->size(in);
    for (uint32_t i = 0; i < n; ++i)
    {
        auto *ev = in->get(in, i);
        if (ev && ev->space_id == space)
            handleEvent(ev);
    }
}

void EmbeddedHardware::handleEvent(const clap_event_header_t *ev)
{
    switch (ev->type)
    {
    case CLAP_EMBEDDED_HARDWARE_EVENT_BUTTON:
    {
        auto *b = eventAs<clap_embedded_hardware_event_button_t>(ev);
        if (b)
            buttonEvent(b->element_id, b->pressed != 0);
        break;
    }
    case CLAP_EMBEDDED_HARDWARE_EVENT_RESET:
    {
        auto *r = eventAs<clap_embedded_hardware_event_reset_t>(ev);
        if (!r)
            break;
        // held buttons are replayed after a RESET, so let go of everything first
        releaseHeld();
        setPanelFocus(r->panel_id, true);
        updateDisplayLive();
        requestFrame();
        break;
    }
    case CLAP_EMBEDDED_HARDWARE_EVENT_FOCUS:
    {
        auto *f = eventAs<clap_embedded_hardware_event_focus_t>(ev);
        if (!f)
            break;
        if (!f->focused)
            releaseHeld();
        setPanelFocus(f->panel_id, f->focused != 0);
        updateDisplayLive();
        requestFrame();
        break;
    }
    default:
        break;
    }
}

void EmbeddedHardware::buttonEvent(clap_id id, bool pressed)
{
    for (int i = 0; i < numButtons; ++i)
    {
        if (!buttons[i].is(id) || held[i] == pressed)
            continue;
        held[i] = pressed;
        if (!editor)
            return;
        if (i == L2 || i == R2)
        {
            if (pressed)
                editor->jogPreset(i == L2 ? -1 : 1);
            return;
        }
        if (pressed && anyDirectionHeld())
            lastTick = std::chrono::steady_clock::now();
        editor->root().input({buttonInputs[i], pressed});
        // key repeat is ticked from render, so keep frames coming while a direction is held
        if (anyDirectionHeld())
            requestFrame();
        return;
    }
}

void EmbeddedHardware::releaseHeld()
{
    for (int i = 0; i < numButtons; ++i)
    {
        if (!held[i])
            continue;
        held[i] = false;
        if (editor && i < (int)std::size(buttonInputs))
            editor->root().input({buttonInputs[i], false});
    }
}

bool EmbeddedHardware::anyDirectionHeld() const
{
    return held[Up] || held[Down] || held[Left] || held[Right];
}

bool EmbeddedHardware::panelFocused(clap_id panel) const
{
    for (size_t i = 0; i < focusCount; ++i)
        if (focus[i].first == panel)
            return focus[i].second;
    return focusDefault;
}

void EmbeddedHardware::setPanelFocus(clap_id panel, bool focused)
{
    if (panel == CLAP_INVALID_ID)
    {
        focusCount = 0;
        focusDefault = focused;
        return;
    }
    for (size_t i = 0; i < focusCount; ++i)
    {
        if (focus[i].first == panel)
        {
            focus[i].second = focused;
            return;
        }
    }
    if (focusCount < focus.size())
        focus[focusCount++] = {panel, focused};
}

void EmbeddedHardware::updateDisplayLive()
{
    displayLive = present() && editor && displayIsOpen && displayVisible && !suspended &&
                  panelFocused(screen.panel);
}

void EmbeddedHardware::requestFrame()
{
    if (displayLive)
        hostHw->display_request_frame(host, screen.id);
}

void EmbeddedHardware::hardwareChanged()
{
    if (!present())
        return;
    releaseHeld();
    readHardware();
    updateDisplayLive();
}

bool EmbeddedHardware::displayPreferredApi(clap_id display, const char **api) const
{
    if (!api || !present() || !screen.is(display))
        return false;
    *api = CLAP_EMBEDDED_HARDWARE_DISPLAY_API_PIXELS;
    return true;
}

bool EmbeddedHardware::displayOpen(clap_id display,
                                   const clap_embedded_hardware_display_config_t *config)
{
    if (!present() || !screen.is(display) || !config || !isPixels(config->api) ||
        config->width == 0 || config->height == 0)
        return false;
    screenWidth = (int)config->width;
    screenHeight = (int)config->height;
    editor =
        std::make_unique<EmbeddedEditor>(controller, dawState, host, screenWidth, screenHeight);
    editor->onNeedsFrame = [this]() { requestFrame(); };
    displayIsOpen = true;
    updateDisplayLive();
    return true;
}

void EmbeddedHardware::displaySetVisible(clap_id display, bool visible)
{
    if (!screen.is(display))
        return;
    displayVisible = visible;
    updateDisplayLive();
}

uint32_t EmbeddedHardware::displayRender(clap_id display,
                                         const clap_embedded_hardware_frame_t *frame)
{
    if (!editor || !screen.is(display) || !frame || !isPixels(frame->api))
        return CLAP_EMBEDDED_HARDWARE_RENDER_FAILED;
    auto *px = frame->surface.pixels;
    if (!px || !px->data || px->stride_bytes < frame->width * 4 ||
        (int)frame->width != screenWidth || (int)frame->height != screenHeight)
        return CLAP_EMBEDDED_HARDWARE_RENDER_FAILED;

    if (anyDirectionHeld())
    {
        auto now = std::chrono::steady_clock::now();
        editor->root().tick(std::chrono::duration<double>(now - lastTick).count());
        lastTick = now;
        requestFrame();
    }

    tpx::Surface s{static_cast<uint32_t *>(px->data), (int)frame->width, (int)frame->height,
                   (int)px->stride_bytes};
    // the whole canvas counts as damaged; tiny-pixel only repaints what changed
    px->damage_count = 0;
    return editor->root().render(s, px->buffer_age) ? CLAP_EMBEDDED_HARDWARE_RENDER_RENDERED
                                                    : CLAP_EMBEDDED_HARDWARE_RENDER_UNCHANGED;
}

void EmbeddedHardware::displayClose(clap_id display)
{
    if (!screen.is(display))
        return;
    releaseHeld();
    displayIsOpen = false;
    displayVisible = false;
    editor.reset();
    updateDisplayLive();
}

void EmbeddedHardware::suspend()
{
    suspended = true;
    releaseHeld();
    updateDisplayLive();
}

void EmbeddedHardware::resume()
{
    suspended = false;
    updateDisplayLive();
}
} // namespace baconpaul::six_sines::embedded_ui
