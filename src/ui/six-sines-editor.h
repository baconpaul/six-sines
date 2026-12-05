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

#ifndef BACONPAUL_SIX_SINES_UI_SIX_SINES_EDITOR_H
#define BACONPAUL_SIX_SINES_UI_SIX_SINES_EDITOR_H

#include <concepts>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <juce_gui_basics/juce_gui_basics.h>
#include "sst/jucegui/style/JUCELookAndFeelAdapter.h"

#include <sst/jucegui/components/NamedPanel.h>
#include <sst/jucegui/components/WindowPanel.h>
#include <sst/jucegui/components/Knob.h>
#include <sst/jucegui/components/ToolTip.h>
#include <sst/jucegui/components/ToggleButton.h>
#include <sst/jucegui/components/MenuButton.h>
#include <sst/jucegui/components/JogUpDownButton.h>
#include <sst/jucegui/components/VUMeter.h>
#include <sst/jucegui/accessibility/FocusDebugger.h>
#include <sst/jucegui/data/Continuous.h>
#include <sst/jucegui/screens/ColorEditor.h>
#include <sst/jucegui/screens/ScreenHolder.h>

#include "synth/synth.h"
#include "synth/main_thread_patch_controller.h"
#include "synth/macro_usage.h"
#include "presets/preset-manager.h"
#include "presets/ui-theme-manager.h"
#include "ui-defaults.h"
#include "six-sines-skin.h"

namespace jcmp = sst::jucegui::components;
namespace jdat = sst::jucegui::data;

namespace baconpaul::six_sines::ui
{
template <typename T>
concept HasContinuous = std::derived_from<T, juce::Component> && requires(T &t) {
    { t.continuous() } -> std::same_as<sst::jucegui::data::Continuous *>;
    t.onBeginEdit();
    t.onEndEdit();
    t.notifyAccessibleChange();
};

struct MainPanel;
struct MainSubPanel;
struct MatrixPanel;
struct MatrixSubPanel;
struct SelfSubPanel;
struct MixerPanel;
struct MixerSubPanel;
struct MainPanSubPanel;
struct FineTuneSubPanel;
struct PlayModeSubPanel;
struct SourcePanel;
struct SourceSubPanel;
struct MacroPanel;
struct MacroSubPanel;
struct SettingsPanel;
struct Clipboard;
struct PresetDataBinding;

struct SixSinesEditor : jcmp::WindowPanel,
                        sst::jucegui::screens::ScreenHolder<SixSinesEditor>,
                        MainThreadPatchController::Listener
{
    MainThreadPatchController &controller;
    // Bound to Synth::patchMain — the editor renders the main-thread source of truth directly and
    // writes it through the controller; it does not own a patch copy.
    Patch &patchMainRef;
    // The main-thread side of wavetable handover. The tables themselves hang off patchMainRef's
    // source nodes, so this is only needed to build and publish after a load gesture.
    WavetableHandoff &wavetableHandoffRef;
    // the session scl/kbm reaches the audio thread only through applySclKbmText
    TuningHandoff &tuningHandoffRef;
    std::array<std::string, numOps> wavetableError{};
    // Errors are shown once each. The reconcile runs every idle, so without this a patch
    // carrying a bad blob would raise the same alert forever.
    std::array<std::string, numOps> reportedWavetableError{};

    // Build and publish anything patchMainRef newly references. Cheap and idempotent when
    // nothing changed, so the idle calls it unconditionally. Returns true when a node's table
    // actually changed, which the source panel needs to know: switching an operator to a
    // wavetable sets the waveform now but the table only exists after the next reconcile, so
    // the panel cannot lay out the morph controls until then.
    bool reconcileWavetables();
    ModMatrixConfig modMatrixConfig;

    // for messages that are not patch edits; patch edits go through the controller
    Synth::mainToAudioQueue_T &mainToAudio;
    Synth::audioOutputQueue_t &audioOutputRing;
    const clap_host_t *clapHost{nullptr};

    SixSinesEditor(MainThreadPatchController &controller, WavetableHandoff &handoff,
                   TuningHandoff &tuningHandoff, Synth::audioOutputQueue_t &aor,
                   Synth::DawStateMain &dawStateMain, defaultsProvder_t &defaults,
                   const clap_host_t *ch);
    virtual ~SixSinesEditor();

    // the editor's own writes carry this id, so the controller does not echo them back
    MainThreadPatchController::Subscription subscription;
    MainThreadPatchController::sourceId_t sourceId() const { return subscription.id(); }

    void paramChanged(uint32_t paramId, float value,
                      MainThreadPatchController::sourceId_t from) override;
    void patchReplaced(MainThreadPatchController::sourceId_t from) override;
    void metaChanged(MainThreadPatchController::sourceId_t from) override;
    void forcedSampleRateStrategyChanged(MainThreadPatchController::sourceId_t from) override;
    void forcedEngineBlockSizeChanged(MainThreadPatchController::sourceId_t from) override;
    bool wantsTelemetry() const override { return true; }
    void telemetry(const Synth::AudioToMainMsg &msg) override;
    // repaint the widget showing this param from patchMainRef
    void refreshParamWidget(uint32_t paramId);

    // Rebuild every widget from patchMainRef after an out-of-band load (host stateLoad / preset).
    void rebuildFromPatchMain();
    // the controller dirties patchMain on an edit and doesn't echo to the editor; mirror it here
    void showDirtyState();
    // Tell the host to re-read param INFO (name / module). Direct main-thread call, used when a
    // macro rename changes the primary macro param's host-visible name.
    void requestParamInfoRescan();

    std::unique_ptr<sst::jucegui::style::LookAndFeelManager> lnf;
    void onStyleChanged() override;

    void paint(juce::Graphics &g) override;
    void resized() override;

    void idle();
    std::unique_ptr<juce::Timer> idleTimer;

    std::unique_ptr<Clipboard> clipboard;

    std::unique_ptr<jcmp::NamedPanel> singlePanel;
    void doSinglePanelHamburger();
    void activateHamburger(bool b);

    std::unique_ptr<MainPanel> mainPanel;
    std::unique_ptr<MainSubPanel> mainSubPanel;
    std::unique_ptr<MainPanSubPanel> mainPanSubPanel;
    std::unique_ptr<FineTuneSubPanel> fineTuneSubPanel;
    std::unique_ptr<PlayModeSubPanel> playModeSubPanel;

    std::unique_ptr<MatrixPanel> matrixPanel;
    std::unique_ptr<MatrixSubPanel> matrixSubPanel;
    std::unique_ptr<SelfSubPanel> selfSubPanel;

    std::unique_ptr<MixerPanel> mixerPanel;
    std::unique_ptr<MixerSubPanel> mixerSubPanel;

    std::unique_ptr<MacroPanel> macroPanel;
    std::unique_ptr<MacroSubPanel> macroSubPanel;
    std::unique_ptr<SettingsPanel> settingsPanel;

    std::unique_ptr<SourcePanel> sourcePanel;
    std::unique_ptr<SourceSubPanel> sourceSubPanel;

    std::unique_ptr<presets::PresetManager> presetManager;
    std::unique_ptr<presets::UIThemeManager> uiThemeManager;
    std::unique_ptr<PresetDataBinding> presetDataBinding;
    std::unique_ptr<jcmp::JogUpDownButton> presetButton;
    void showPresetPopup();
    void doLoadPatch();
    void startSavePatch();
    void finishSavePatch();
    void doSetDefaultAuthor(bool saveAfter = false);
    void postPatchChange();
    void resetToDefault();
    void setPatchNameDisplay();
    void setPatchNameTo(const std::string &);
    std::unique_ptr<juce::FileChooser> fileChooser;
    // Remembers the directory of the most recent save so the next save
    // dialog opens there. Reset to empty (use default) on editor construction.
    fs::path lastUserSaveDirectory{};
    std::unique_ptr<juce::DocumentWindow> colorEditorWindow;
    std::unique_ptr<juce::FileChooser> colorThemeFileChooser;

    // Owned by the Synth; the editor only borrows it.
    defaultsProvder_t *defaultsProvider{nullptr};

    SixSinesSkin currentSkin;

    // The engine's main-thread-authoritative session state (audio + main parts), shared by a single
    // reference. The editor edits it single-threaded — the colour map (main part) directly, and the
    // audio part with a SET_AUDIO_DAW_STATE message so the audio thread follows
    // (pushAudioDawState). It never writes the engine's audio-thread copy directly.
    Synth::DawStateMain &dawStateMainRef;
    // Debounce timer: restarted on every colour edit; when it fires, the latest colour map is
    // committed into dawStateMainRef.main.colorMapXml.
    std::unique_ptr<juce::Timer> dawExtraStatePushTimer;
    void scheduleDawExtraStatePush();
    // Commit the current skin's colour map into the main-authoritative dawStateMain (read by
    // stateSave). Main-thread-only; it never ships across the audio thread.
    void commitSessionColorMap();
    // Push the audio-relevant session state (dawStateMainRef.audio) to the audio thread by value.
    void pushAudioDawState();
    // Apply the current session state to the editor: if a colour map is present, parse it and
    // applyTheme(). Also fans out to dawExtraStateRefreshListeners so widgets bound to non-patch
    // session state (e.g. MPE controls) can refresh. Called on a load and at editor open.
    void applyDawExtraState();

    // Listeners called when the session state (dawStateMainRef) may have changed — a load, or a
    // direct edit. Panels with widgets backed by it register here (e.g. PlayModeSubPanel's MPE
    // active toggle and bend-range jog).
    std::vector<std::function<void()>> dawExtraStateRefreshListeners;
    // Install the dark base stylesheet + dark skin.  Called once during construction
    // before lnf exists; setThemeFromPreference() then overlays the user's saved theme.
    void initializeBaseSkin();

    // Load a TTF from the embedded fonts cmrc filesystem (paths relative to
    // resources/fonts, e.g. "Manrope/static/Manrope-Regular.ttf"). Cached on
    // the editor instance: a second call with the same path returns the same
    // Typeface::Ptr without re-parsing. Non-static so the cache dies with the
    // editor — keeping it static caused a JUCE leak warning at exit because
    // typeface ownership outlived the JUCE shutdown sequence.
    juce::Typeface::Ptr typefaceFromResources(const std::string &relPath);

    // Show a modal alert overlay with the given title and message. Display is
    // deferred via the message manager so it is safe to call during editor
    // construction (when bounds aren't yet set).
    void reportError(const std::string &title, const std::string &msg);

  private:
    std::unordered_map<std::string, juce::Typeface::Ptr> typefaceCache;

  public:
    // Sentinel prefix used when storing a factory theme name in the themePath user default.
    // A stored value of e.g. "factory:Dark" means use uiThemeManager->factoryThemes["Dark"].
    static constexpr const char *factoryThemeSentinel{"factory:"};

    // Apply a complete skin: updates currentSkin, projects onto the stylesheet, notifies
    // the LookAndFeel, repaints the main editor, and propagates the style update to the
    // colour editor window if it is open.
    // If preference is non-empty it is written to the themePath user default so the choice
    // persists across sessions.  Pass "" (the default) when applying a theme internally
    // (e.g. from setThemeFromPreference) to avoid overwriting the stored preference.
    void applyTheme(const SixSinesSkin &skin, const std::string &preference = "");

    // Read the themePath user default and apply the corresponding theme.  Falls back to
    // darkDefault() if the factory name is not found or the file path no longer exists.
    void setThemeFromPreference();

    void openColorEditor();
    // Safe pointer to the ColorEditorContent (a WindowPanel subclass) so that
    // onStyleChanged() can propagate style changes to the floating colour editor window.
    juce::Component::SafePointer<jcmp::WindowPanel> colorEditorContent;
    // Safe pointer to the live ColorEditor screen (a child of colorEditorContent). The
    // editor caches each logical colour in its `entries`; a wholesale theme swap restyles
    // the window but leaves those snapshots stale, so refreshColorEditorFromSkin() re-reads
    // them from currentSkin. Both auto-null when the colour editor window is closed.
    juce::Component::SafePointer<sst::jucegui::screens::ColorEditor> colorEditorScreen;
    void refreshColorEditorFromSkin();

    // Spectrum analyzer floating window. Lifecycle: created on showSpectrumAnalyzer(),
    // destroyed on close (which unsubscribes the audio ring and joins the analysis thread).
    std::unique_ptr<struct SpectrumAnalyzerWindow> spectrumWindow;
    void showSpectrumAnalyzer();
    void toggleSpectrumAnalyzer();
    // Push the current skin to the spectrum analyzer window (if open) so its paint colours
    // track theme swaps and live colour edits.
    void refreshSpectrumAnalyzerSkin();
    std::unique_ptr<struct AnalyzerToggleButton> analyzerToggleButton;

    std::unique_ptr<jcmp::ToolTip> toolTip;
    void showTooltipOn(juce::Component *c);
    void updateTooltip(jdat::Continuous *c);
    void updateTooltip(jdat::Discrete *d);
    void hideTooltip();

    template <typename T>
        requires HasContinuous<T>
    void popupMenuForContinuous(T *e, const std::function<void(juce::PopupMenu &)> &addToMenu = {});

    void hideAllSubPanels();
    std::unordered_map<uint32_t, juce::Component::SafePointer<juce::Component>> componentByID;
    std::unordered_map<uint32_t, std::function<void()>> componentRefreshByID;

    // Per-macro list of consumers. Recomputed event-driven on post-load,
    // UPDATE_PARAM (gated by modRoutingParamIds) and onModulationRoutingChanged.
    std::array<std::vector<MacroUsedRef>, numMacros> macroUsageCache;
    void recomputeMacroUsage();
    std::unordered_set<uint32_t> modRoutingParamIds;
    // Fired by ModulationComponents after a UI commit of modsource/modtarget.
    std::function<void()> onModulationRoutingChanged{nullptr};

    // a whole user gesture (begin, set, end) through the controller
    void setAndSendParamValue(uint32_t id, float value);
    void setAndSendParamValue(const Param &p, float value)
    {
        setAndSendParamValue(p.meta.id, value);
    }

    bool keyPressed(const juce::KeyPress &key) override;

    void showNavigationMenu();
    void showAboutScreen();
    void showTuningScreen();
    // validate, store in the session and publish; reports and changes nothing on a bad scale
    bool applySclKbmText(const std::string &scl, const std::string &kbm);

    void setZoomFactor(float zf);
    float zoomFactor{1.0f};
    std::function<void(float)> onZoomChanged{nullptr};
    bool toggleDebug();

    static constexpr uint32_t edWidth{1048}, edHeight{690};

    std::unique_ptr<jcmp::VUMeter> vuMeter;

    // Latest MTSClient pointer reported by the audio thread via MTS_POINTER messages.
    // Read on the UI thread only; queried by PlayModeSubPanel for connection status.
    struct MTSClient *mtsClient{nullptr};

    // To turn this on, recompile with it on in six-sines-editor.cpp
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    std::unique_ptr<sst::jucegui::accessibility::FocusDebugger> focusDebugger;

    std::unordered_map<juce::Component *, std::function<void()>> panelSelectGestureFor;

    float engineSR{0}, hostSR{0};
    // Fired on the UI thread whenever hostSR/engineSR change (panels needing the
    // rate in their display register here).
    std::vector<std::function<void()>> onSampleRateChanged;

    bool sessionRunAllNodes{false};
    bool sessionAllSoundsOffOnToggle{false};
    bool isRunAllNodes() const;
    bool isAllSoundsOffOnToggle() const;
    void sendDesignModeToAudio();

    void requestParamsFlush();
    const clap_host_params_t *clapParamsExtension{nullptr};
};

struct HasEditor
{
    SixSinesEditor &editor;
    HasEditor(SixSinesEditor &e) : editor(e) {}

    void optionalAllSoundsOffOnToggle()
    {
        if (editor.isAllSoundsOffOnToggle())
            editor.mainToAudio.push({Synth::MainToAudioMsg::PANIC_STOP_VOICES});
    }
};
} // namespace baconpaul::six_sines::ui
#endif
