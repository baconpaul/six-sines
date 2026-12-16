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

#ifndef BACONPAUL_SIX_SINES_UI_PATCH_DATA_BINDINGS_H
#define BACONPAUL_SIX_SINES_UI_PATCH_DATA_BINDINGS_H

#include <cstdint>
#include "sst/jucegui/data/Continuous.h"
#include "sst/jucegui/data/Discrete.h"
#include <sst/jucegui/component-adapters/ThrowRescaler.h>
#include <sst/jucegui/component-adapters/ComponentTags.h>

#include "sst/jucegui/components/Knob.h"
#include "sst/jucegui/components/DraggableTextEditableValue.h"
#include "sst/jucegui/components/JogUpDownButton.h"

#include "six-sines-editor.h"
#include "six-sines-editor-impl.h"

namespace baconpaul::six_sines::ui
{
struct PatchContinuous : jdat::Continuous
{
    SixSinesEditor &editor;
    uint32_t pid;
    Param *p{nullptr};
    std::function<void()> onGuiSetValue{nullptr};

    PatchContinuous(SixSinesEditor &e, uint32_t id) : editor(e), pid(id)
    {
        if (e.patchMainRef.paramMap.find(id) == e.patchMainRef.paramMap.end())
        {
            SXSNLOG("You were unable to find param " << id
                                                     << " - its probably not in patch::params()");
            assert(false);
            std::terminate();
        }

        p = e.patchMainRef.paramMap.at(id);
    }
    ~PatchContinuous() override = default;

    std::string getLabel() const override
    {
        auto r = p->meta.name;
        return r;
    }
    float getValue() const override { return p->value; }
    std::string getValueAsStringFor(float f) const override
    {
        if (tsPowerPartner && tsPowerPartner->getValue())
        {
            auto r = p->meta.valueToString(
                f, sst::basic_blocks::params::ParamMetaData::FeatureState().withTemposync(true));
            if (r.has_value())
            {
                return *r;
            }
        }
        auto r = p->meta.valueToString(f);
        if (r.has_value())
            return *r;
        return "error";
    }
    void setValueAsString(const std::string &s) override
    {
        if (tsPowerPartner && tsPowerPartner->getValue())
        {
            auto f = p->meta.valueFromTemposyncNotation(s);
            if (f.has_value())
            {
                setValueFromGUI(*f);
            }
        }
        else
        {
            std::string em;
            auto v = p->meta.valueFromString(s, em);
            if (v.has_value())
            {
                setValueFromGUI(*v);
            }
        }
    }
    void setValueFromGUI(const float &f) override
    {
        if (p->value == p->meta.minVal && f != p->value)
        {
            if (onPullFromMin)
                onPullFromMin();
        }

        if (p->value == p->meta.defaultVal && f != p->value)
        {
            if (onPullFromDef)
                onPullFromDef();
        }
        editor.controller.setParam(editor.sourceId(), pid, f);
        editor.showDirtyState();
        editor.updateTooltip(this);

        if (onGuiSetValue)
            onGuiSetValue();
    }
    void setValueFromModel(const float &f) override { p->value = f; }
    float getDefaultValue() const override { return p->meta.defaultVal; }
    bool isBipolar() const override { return p->meta.isBipolar(); }
    float getMin() const override { return p->meta.minVal; }
    float getMax() const override { return p->meta.maxVal; }

    bool isTemposynced() const { return tsPowerPartner && tsPowerPartner->getValue(); }
    void setValueFromGUIQuantized(const float &f) override
    {
        // a synced value snaps to the note table, not the param's quantization
        if (!isTemposynced() && p->meta.supportsQuantization())
            setValueFromGUI(p->meta.quantize(f));
        else
            setValueFromGUI(f);
    }
    float getQuantizedStepSize() const override
    {
        using pmd = sst::basic_blocks::params::ParamMetaData;
        // these scales quantize in display units, not stored ones
        auto plain = p->meta.displayScale != pmd::CUBED_AS_DECIBEL &&
                     p->meta.displayScale != pmd::SCALED_OFFSET_EXP;
        if (plain && p->meta.quantization == pmd::Quantization::CUSTOM_INTERVAL &&
            p->meta.quantizationParam > 0)
            return p->meta.quantizationParam;
        if (plain && p->meta.quantization == pmd::Quantization::CUSTOM_STEP_COUNT &&
            p->meta.quantizationParam > 0)
            return getMinMaxRange() / p->meta.quantizationParam;
        return getMinMaxRange() / 10.f;
    }
    float getWheelNotchStepSize() const override
    {
        if (isTemposynced())
            return 0.f;
        return p->meta.wheelNotchStep;
    }

    jdat::Discrete *tsPowerPartner{nullptr};
    void setTemposyncPowerPartner(jdat::Discrete *d) { tsPowerPartner = d; }

    std::function<void()> onPullFromMin{nullptr}, onPullFromDef{nullptr};

    using cubic_t = sst::jucegui::component_adapters::CubicThrowRescaler<PatchContinuous>;
};

struct PatchDiscrete : jdat::Discrete
{
    SixSinesEditor &editor;
    uint32_t pid;
    Param *p{nullptr};
    std::function<void()> onGuiSetValue{nullptr};

    PatchDiscrete(SixSinesEditor &e, uint32_t id) : editor(e), pid(id)
    {
        if (e.patchMainRef.paramMap.find(id) == e.patchMainRef.paramMap.end())
        {
            SXSNLOG("You were unable to find param " << id
                                                     << " - its probably not in patch::params()");
            assert(false);
            std::terminate();
        }
        p = e.patchMainRef.paramMap.at(id);
    }
    ~PatchDiscrete() override = default;

    std::string getLabel() const override
    {
        auto r = p->meta.name;
        return r;
    }
    int getValue() const override { return static_cast<int>(std::round(p->value)); }
    std::string getValueAsStringFor(int i) const override
    {
        auto res = p->meta.valueToString(i);
        if (res.has_value())
            return *res;
        return "error";
    }
    void setValueFromGUI(const int &f) override
    {
        editor.controller.setParam(editor.sourceId(), pid, static_cast<float>(f));
        editor.showDirtyState();

        if (onGuiSetValue)
            onGuiSetValue();
    }
    void setValueFromModel(const int &f) override { p->value = f; }
    int getDefaultValue() const override
    {
        return static_cast<int>(std::round(p->meta.defaultVal));
    }
    int getMin() const override { return static_cast<int>(std::round(p->meta.minVal)); }
    int getMax() const override { return static_cast<int>(std::round(p->meta.maxVal)); }
};

/*
 * Gates the tooltip show/hide/update plumbing inside createComponent / createRescaledComponent.
 *
 * Default is false — tooltips are wired up on begin/end edit, idle hover, and popup menu.
 *
 * To suppress tooltips for a particular widget type, specialize by widget only:
 *   template <> constexpr bool suppressTooltipByWidget<MyWidget>() { return true; }
 * This catches every source binding of that widget (PatchContinuous, PatchDiscrete, and any
 * subclass such as WaveformPatchDiscrete), so you don't need one spec per source type.
 */
template <typename Q> constexpr bool suppressTooltipByWidget() { return false; }

// JogUpDown buttons already display the current value in the button label, so a tooltip is
// redundant and distracting.
template <> constexpr bool suppressTooltipByWidget<jcmp::JogUpDownButton>() { return true; }

template <typename P, typename T, typename Q, typename... Args>
void createComponent(SixSinesEditor &e, P &panel, const Param &parm, std::unique_ptr<T> &cm,
                     std::unique_ptr<Q> &pc, Args... args)
{
    auto id = parm.meta.id;
    pc = std::make_unique<Q>(e, id);
    cm = std::make_unique<T>();

    if constexpr (std::is_same_v<Q, PatchContinuous> &&
                  !std::is_same_v<T, jcmp::DraggableTextEditableValue>) // hack
    {
        cm->onPopupMenu = [&e, ptr = cm.get()](auto &mods)
        {
            if constexpr (!suppressTooltipByWidget<T>())
                e.hideTooltip();
            e.popupMenuForContinuous(ptr);
        };
    }
    cm->onBeginEdit = [&e, &cm, &pc, args..., id, &panel]()
    {
        e.controller.beginEdit(e.sourceId(), id);
        if constexpr (!suppressTooltipByWidget<T>())
        {
            e.updateTooltip(pc.get());
            e.showTooltipOn(cm.get());
        }

        panel.beginEdit(args...);
    };
    cm->onEndEdit = [&e, id, &pc]()
    {
        e.controller.endEdit(e.sourceId(), id);
        if constexpr (!suppressTooltipByWidget<T>())
        {
            e.updateTooltip(pc.get());
            if (std::is_same_v<Q, PatchContinuous>)
            {
                e.hideTooltip();
            }
        }
    };
    cm->onWheelEditOccurred = [&cm]()
    {
        if (std::is_same_v<Q, PatchContinuous>)
        {
            cm->immediatelyInitiateIdleAction(2000);
        }
    };

    cm->onIdleHover = [&e, &cm, &pc]()
    {
        if constexpr (!suppressTooltipByWidget<T>())
        {
            e.updateTooltip(pc.get());
            e.showTooltipOn(cm.get());
        }
    };
    cm->onIdleHoverEnd = [&e]()
    {
        if constexpr (!suppressTooltipByWidget<T>())
            e.hideTooltip();
    };

    cm->setSource(pc.get());
    sst::jucegui::component_adapters::setClapParamId(cm.get(), id);
    e.componentByID[id] = juce::Component::SafePointer<juce::Component>(cm.get());
    e.panelSelectGestureFor[cm.get()] = [args..., &panel]() { panel.beginEdit(args...); };
}

template <typename P, typename T, typename Rescaler, typename... Args>
void createRescaledComponent(SixSinesEditor &e, P &panel, const Param &parm, std::unique_ptr<T> &cm,
                             std::unique_ptr<Rescaler> &rc, Args... args)
{
    auto id = parm.meta.id;
    auto pc = std::make_unique<PatchContinuous>(e, id);
    rc = std::make_unique<Rescaler>(std::move(pc));
    cm = std::make_unique<T>();

    if constexpr (!std::is_same_v<T, jcmp::DraggableTextEditableValue>) // hack
    {
        cm->onPopupMenu = [&e, ptr = cm.get()](auto &mods)
        {
            if constexpr (!suppressTooltipByWidget<T>())
                e.hideTooltip();
            e.popupMenuForContinuous(ptr);
        };
    }
    cm->onBeginEdit = [&e, &cm, &rc, args..., id, &panel]()
    {
        e.controller.beginEdit(e.sourceId(), id);
        if constexpr (!suppressTooltipByWidget<T>())
        {
            e.updateTooltip(rc.get());
            e.showTooltipOn(cm.get());
        }

        panel.beginEdit(args...);
    };
    cm->onEndEdit = [&e, id, &panel]()
    {
        e.controller.endEdit(e.sourceId(), id);
        if constexpr (!suppressTooltipByWidget<T>())
            e.hideTooltip();
    };
    cm->onIdleHover = [&e, &cm, &rc]()
    {
        if constexpr (!suppressTooltipByWidget<T>())
        {
            e.updateTooltip(rc.get());
            e.showTooltipOn(cm.get());
        }
    };
    cm->onIdleHoverEnd = [&e]()
    {
        if constexpr (!suppressTooltipByWidget<T>())
            e.hideTooltip();
    };
    cm->setSource(rc.get());
    sst::jucegui::component_adapters::setClapParamId(cm.get(), id);

    e.componentByID[id] = juce::Component::SafePointer<juce::Component>(cm.get());
    e.panelSelectGestureFor[cm.get()] = [args..., &panel]() { panel.beginEdit(args...); };
}

} // namespace baconpaul::six_sines::ui
#endif // PATCH_CONTINUOUS_H
