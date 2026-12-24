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

#include "ui/spectrum-analyzer.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include <sst/jucegui/components/GlyphPainter.h>
#include <sst/jucegui/style/StyleSheet.h>

namespace baconpaul::six_sines::ui
{

namespace jcmp = sst::jucegui::components;

namespace
{
// dB range for both spectrogram colormap and line plot
constexpr float dbMin = -96.f;
constexpr float dbMax = 0.f;

// both are under half a pixel
constexpr float peakFloor = 1e-3f;
constexpr float scopeFloor = 1e-3f;

float magToNorm(float mag)
{
    auto db = 20.f * std::log10(std::max(mag, 1e-12f));
    return (db - dbMin) / (dbMax - dbMin);
}
} // namespace

SpectrumAnalyzerComponent::SpectrumAnalyzerComponent(Synth::audioOutputQueue_t &r, float hostSr,
                                                     defaultsProvder_t *d,
                                                     const SixSinesSkin &initialSkin)
    : ring(r), defaults(d), skin(initialSkin)
{
    if (hostSr > 0.f)
        hostSampleRate = hostSr;
    setOpaque(true);

    alwaysOnTopAdapter = std::make_unique<
        sst::jucegui::component_adapters::DiscreteToValueReference<jcmp::ToggleButton, bool>>(
        alwaysOnTopState);
    auto *btn = alwaysOnTopAdapter->widget.get();
    btn->setGlyph(jcmp::GlyphPainter::PIN);
    btn->setOffGlyph(jcmp::GlyphPainter::UNPIN);
    btn->setTitle("Always on Top");
    addAndMakeVisible(*btn);
    alwaysOnTopAdapter->onValueChanged = [this](bool b)
    {
        if (onAlwaysOnTopChanged)
            onAlwaysOnTopChanged(b);
    };

    setStyle(sst::jucegui::style::StyleSheet::getBuiltInStyleSheet(
        sst::jucegui::style::StyleSheet::DARK));

    // setSize last so the resulting resized() positions the toggle.
    setSize(720, 690);

    int savedMode = defaultModeIdx;
    int savedScale = defaultScopeScale;
    if (defaults)
    {
        savedMode = defaults->getUserDefaultValue(Defaults::spectrumAnalysisMode, defaultModeIdx);
        savedScale = defaults->getUserDefaultValue(Defaults::spectrumScopeScale, defaultScopeScale);
    }
    if (savedMode < 0 || savedMode >= (int)modes.size())
        savedMode = defaultModeIdx;
    if (savedScale < 1 || savedScale > (int)scopeScales.back())
        savedScale = defaultScopeScale;
    scopeScale = savedScale;
    lastSavedModeIdx = savedMode;

    applyMode(savedMode);
    startTimer(repaintIntervalMs);
}

void SpectrumAnalyzerComponent::setHostSampleRate(float sr)
{
    if (sr <= 0.f)
        return;
    if (std::abs(sr - hostSampleRate) < 1.f)
        return;
    hostSampleRate = sr;
    applyMode(modeIdx);
}

void SpectrumAnalyzerComponent::setSkin(const SixSinesSkin &s)
{
    skin = s;
    // The analyzer shares the editor's (already re-skinned) stylesheet singleton, so just
    // re-propagate it to the child widgets (e.g. the always-on-top toggle) and repaint.
    if (auto st = style())
        setStyle(st);
    requestRepaint();
}

SpectrumAnalyzerComponent::~SpectrumAnalyzerComponent()
{
    running = false;
    if (analysisThread.joinable())
        analysisThread.join();

    ring.unsubscribe();
    ring.clear();
}

void SpectrumAnalyzerComponent::resized()
{
    if (alwaysOnTopAdapter)
    {
        constexpr int sz = 20;
        constexpr int pad = 4;
        alwaysOnTopAdapter->widget->setBounds(getWidth() - sz - pad, pad, sz, sz);
    }
}

void SpectrumAnalyzerComponent::mouseDown(const juce::MouseEvent &e)
{
    if (!e.mods.isPopupMenu())
        return;
    juce::PopupMenu m;
    m.addSectionHeader("Resolution");
    for (int i = 0; i < (int)modes.size(); ++i)
    {
        m.addItem(modes[i].label, true, i == modeIdx,
                  [w = juce::Component::SafePointer(this), i]()
                  {
                      if (w)
                          w->applyMode(i);
                  });
    }
    m.addSeparator();
    m.addSectionHeader("Waveform Scale");
    for (auto s : scopeScales)
    {
        m.addItem(juce::String(s) + "x", true, s == scopeScale,
                  [w = juce::Component::SafePointer(this), s]()
                  {
                      if (w)
                          w->setScopeScale(s);
                  });
    }
    m.showMenuAsync(juce::PopupMenu::Options());
}

void SpectrumAnalyzerComponent::timerCallback()
{
    if (repaintRequested.exchange(false))
        repaint();
}

void SpectrumAnalyzerComponent::applyMode(int newIdx)
{
    bool wasRunning = running.exchange(false);
    if (analysisThread.joinable())
        analysisThread.join();

    ring.unsubscribe();
    ring.clear();

    modeIdx = newIdx;
    fftOrder = modes[modeIdx].fftOrder;
    fftSize = 1 << fftOrder;
    hopSize = modes[modeIdx].hopSize;
    numBins = fftSize / 2;

    fft = std::make_unique<juce::dsp::FFT>(fftOrder);
    hann = std::make_unique<juce::dsp::WindowingFunction<float>>(
        (size_t)fftSize, juce::dsp::WindowingFunction<float>::hann);

    windowBuffer.assign(fftSize, 0.f);
    windowFill = 0;
    fftScratch.assign(2 * fftSize, 0.f);
    col.assign(numBins, 0.f);

    // Scope window: 20 ms regardless of mode.
    scopeFrameLen = std::max(64, (int)std::round(0.02f * hostSampleRate));
    scopeBuilding.assign(scopeFrameLen, 0.f);
    scopeFill = 0;
    scopeWaitingForTrigger = false;
    scopePrev = 0.f;

    // the cleared history is already blank
    blankHops = spectrogramColumns;
    displaySettled = false;

    {
        std::lock_guard<std::mutex> lk(snapshotMutex);
        columns.assign((size_t)spectrogramColumns * numBins, 0.f);
        nextColumn = 0;
        latestLine.assign(numBins, 0.f);
        peakLine.assign(numBins, 0.f);
        scopeFrame.assign(scopeFrameLen, 0.f);
        lastPaintedSpectrumVersion = spectrumVersion.load(std::memory_order_relaxed);
    }

    // Paint-side scratch resized once per mode change so paint never allocates.
    paintCols.assign((size_t)spectrogramColumns * numBins, 0.f);
    paintLine.assign(numBins, 0.f);
    paintPeak.assign(numBins, 0.f);
    paintScope.assign(scopeFrameLen, 0.f);
    paintNextColumn = 0;
    spectrogram.invalidate();

    auto framePeriod = (float)hopSize / hostSampleRate;
    constexpr float halfLife = 1.2f;
    peakDecay = std::pow(0.5f, framePeriod / halfLife);

    if (wasRunning || !analysisThread.joinable())
    {
        ring.subscribe();
        running = true;
        analysisThread = std::thread(&SpectrumAnalyzerComponent::analysisThreadMain, this);
    }
    if (defaults && modeIdx != lastSavedModeIdx)
    {
        defaults->updateUserDefaultValue(Defaults::spectrumAnalysisMode, modeIdx);
        lastSavedModeIdx = modeIdx;
    }
    requestRepaint();
}

void SpectrumAnalyzerComponent::setScopeScale(int s)
{
    scopeScale = s;
    if (defaults)
        defaults->updateUserDefaultValue(Defaults::spectrumScopeScale, s);
    requestRepaint();
}

void SpectrumAnalyzerComponent::analysisThreadMain()
{
    int newSamples = 0;

    while (running.load(std::memory_order_relaxed))
    {
        // Drain whatever audio is available, mono-summed into windowBuffer with wrap.
        bool drained = false;
        while (auto p = ring.pop())
        {
            auto m = 0.5f * (p->first + p->second);
            windowBuffer[windowFill % fftSize] = m;
            windowFill++;
            newSamples++;
            drained = true;

            // Scope: collect a frame, then wait for next positive zero-crossing.
            if (scopeWaitingForTrigger)
            {
                if (scopePrev <= 0.f && m > 0.f)
                {
                    scopeWaitingForTrigger = false;
                    scopeFill = 0;
                    scopeBuilding[scopeFill++] = m;
                }
            }
            else
            {
                scopeBuilding[scopeFill++] = m;
                if (scopeFill >= scopeFrameLen)
                {
                    auto audible = [](float s) { return std::fabs(s) > scopeFloor; };
                    bool visible =
                        std::any_of(scopeBuilding.begin(), scopeBuilding.end(), audible) ||
                        std::any_of(scopeFrame.begin(), scopeFrame.end(), audible);
                    {
                        std::lock_guard<std::mutex> lk(snapshotMutex);
                        std::copy(scopeBuilding.begin(), scopeBuilding.end(), scopeFrame.begin());
                    }
                    if (visible)
                        requestRepaint();
                    scopeWaitingForTrigger = true;
                }
            }
            scopePrev = m;

            // Cap per drain pass to keep things responsive.
            if (newSamples >= hopSize && windowFill >= fftSize)
                break;
        }

        if (!drained || windowFill < fftSize || newSamples < hopSize)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            continue;
        }

        // Compose the latest fftSize samples in time order from the wrap-around buffer.
        auto start = (windowFill - fftSize) % fftSize;
        if (start < 0)
            start += fftSize;
        for (int i = 0; i < fftSize; ++i)
            fftScratch[i] = windowBuffer[(start + i) % fftSize];

        std::fill(fftScratch.begin() + fftSize, fftScratch.end(), 0.f);
        hann->multiplyWithWindowingTable(fftScratch.data(), (size_t)fftSize);
        fft->performFrequencyOnlyForwardTransform(fftScratch.data());

        // Normalize: 1/N for FFT, ~2 for Hann coherent gain
        auto scale = 2.f / (float)fftSize;

        for (int b = 0; b < numBins; ++b)
            col[b] = magToNorm(fftScratch[b] * scale);

        bool peaksCleared{true};
        {
            std::lock_guard<std::mutex> lk(snapshotMutex);
            auto *dst = columns.data() + (size_t)nextColumn * numBins;
            std::copy(col.begin(), col.end(), dst);
            nextColumn = (nextColumn + 1) % spectrogramColumns;
            std::copy(col.begin(), col.end(), latestLine.begin());
            for (int b = 0; b < numBins; ++b)
            {
                auto held = peakLine[b] * peakDecay;
                peakLine[b] = std::max(col[b], held < peakFloor ? 0.f : held);
                peaksCleared = peaksCleared && peakLine[b] <= 0.f;
            }
            spectrumVersion.fetch_add(1, std::memory_order_relaxed);
        }

        bool blank = std::all_of(col.begin(), col.end(), [](float v) { return v <= 0.f; });
        blankHops = blank ? std::min(blankHops + 1, spectrogramColumns) : 0;
        bool wasSettled = displaySettled;
        displaySettled = blankHops == spectrogramColumns && peaksCleared;
        // the hop that settles still paints, so the cleared state is what stays up
        if (!displaySettled || !wasSettled)
            requestRepaint();

        newSamples = 0;
    }
}

void SpectrumAnalyzerComponent::paint(juce::Graphics &g)
{
    using LC = SixSinesSkin::LogicalColor;
    auto bg = skin.get(LC::Background);
    auto curveCol = skin.get(LC::AnalyzerCurve);
    auto peakCol = curveCol.darker(0.4f);
    auto frameCol = skin.get(LC::Border);                // plot bounding boxes
    auto gridCol = bg.interpolatedWith(frameCol, 0.55f); // internal grid lines
    auto gridMid = bg.interpolatedWith(frameCol, 0.8f);  // emphasized scope centre line
    auto labelCol = skin.get(LC::Label);
    auto insetBg = skin.isDark() ? bg.darker(0.4f) : bg.darker(0.08f); // scope inset fill
    const SpectrogramImage::stops_t stops{skin.get(LC::AnalyzerStop0), skin.get(LC::AnalyzerStop1),
                                          skin.get(LC::AnalyzerStop2), skin.get(LC::AnalyzerStop3),
                                          skin.get(LC::AnalyzerStop4)};

    g.fillAll(bg);

    constexpr int leftMargin = 38;
    constexpr int bottomMargin = 14;
    constexpr int splitGap = 4;
    constexpr int scopeHeight = 132;
    constexpr int lineHeight = 186;

    auto bounds = getLocalBounds();
    auto leftLabels = bounds.removeFromLeft(leftMargin);
    auto scopeArea = bounds.removeFromBottom(scopeHeight);
    bounds.removeFromBottom(splitGap);
    auto freqLabels = bounds.removeFromBottom(bottomMargin);
    auto lineArea = bounds.removeFromBottom(lineHeight);
    bounds.removeFromBottom(splitGap);
    auto specArea = bounds;

    auto specRect = specArea.toFloat();
    auto lineRect = lineArea.toFloat();
    auto scopeRect = scopeArea.toFloat();

    int snapNumBins = 0;
    int snapFftSize = 0;
    uint32_t snapVersion = 0;
    {
        std::lock_guard<std::mutex> lk(snapshotMutex);
        snapNumBins = numBins;
        snapFftSize = fftSize;
        snapVersion = spectrumVersion.load(std::memory_order_relaxed);
        // Always copy scope (changes asynchronously from spectrum); copy spectrum data
        // only when something new arrived since the last paint.
        if (paintScope.size() == scopeFrame.size())
            std::copy(scopeFrame.begin(), scopeFrame.end(), paintScope.begin());
        if (snapVersion != lastPaintedSpectrumVersion)
        {
            auto fresh = (int)std::min(snapVersion - lastPaintedSpectrumVersion,
                                       (uint32_t)spectrogramColumns);
            for (int i = 1; i <= fresh; ++i)
            {
                auto idx = (nextColumn + spectrogramColumns - i) % spectrogramColumns;
                auto from = columns.begin() + (size_t)idx * numBins;
                std::copy(from, from + numBins, paintCols.begin() + (size_t)idx * numBins);
            }
            if (paintLine.size() == latestLine.size())
                std::copy(latestLine.begin(), latestLine.end(), paintLine.begin());
            if (paintPeak.size() == peakLine.size())
                std::copy(peakLine.begin(), peakLine.end(), paintPeak.begin());
            paintNextColumn = nextColumn;
            lastPaintedSpectrumVersion = snapVersion;
        }
    }

    if (snapNumBins == 0)
        return;

    LogFrequencyMap freqMap(hostSampleRate, snapFftSize);
    constexpr float fmin = LogFrequencyMap::fmin;
    auto fmax = freqMap.fmax;
    auto freqAt = [&](float t) { return freqMap.freqAt(t); };
    auto tAt = [&](float f) { return freqMap.tAt(f); };
    auto binAt = [&](float f) { return freqMap.binAt(f); };

    // Spectrogram: rotated so frequency runs along X (matching the line plot below) and
    // time runs along Y, with the newest row at the bottom.
    auto specPxW = specArea.getWidth();
    if (specPxW > 0)
    {
        spectrogram.update(paintCols.data(), snapNumBins, paintNextColumn, snapVersion, specPxW,
                           hostSampleRate, snapFftSize, stops);
        g.drawImage(spectrogram.image, specRect);
    }

    auto dbToY = [&](float db)
    {
        auto v = (db - dbMin) / (dbMax - dbMin);
        return lineRect.getBottom() - v * lineRect.getHeight();
    };
    static constexpr std::array<float, 9> ticks{50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000};

    // Grid + line-plot drawing is clipped to lineArea: magToNorm can yield negative
    // values (signals below dbMin), and stroked paths straddle getBottom() by half their
    // width, so without a clip those bits leak into the labels strip.
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(lineArea);

        // Match the scope's inset fill so the two bottom plots share a background.
        g.setColour(insetBg);
        g.fillRect(lineRect);
        g.setColour(frameCol);
        g.drawRect(lineRect, 1.f);
        g.setColour(gridCol);
        for (int db = -20; db >= -80; db -= 20)
        {
            auto y = dbToY((float)db);
            g.drawHorizontalLine((int)y, lineRect.getX(), lineRect.getRight());
        }
        for (auto f : ticks)
        {
            if (f < fmin || f > fmax)
                continue;
            auto t = tAt(f);
            auto x = lineRect.getX() + t * lineRect.getWidth();
            g.drawVerticalLine((int)x, lineRect.getY(), lineRect.getBottom());
        }

        // Peak-hold trace (drawn first so live spectrum sits on top)
        juce::Path peakPath;
        {
            bool first = true;
            auto lineW = lineRect.getWidth();
            auto pxW = std::max(1, (int)std::round(lineW));
            for (int px = 0; px < pxW; ++px)
            {
                auto t0 = px / (float)pxW;
                auto t1 = (px + 1) / (float)pxW;
                auto v =
                    magInRange(paintPeak.data(), snapNumBins, binAt(freqAt(t0)), binAt(freqAt(t1)));
                auto x = lineRect.getX() + t0 * lineW;
                auto y = lineRect.getBottom() - v * lineRect.getHeight();
                if (first)
                {
                    peakPath.startNewSubPath(x, y);
                    first = false;
                }
                else
                    peakPath.lineTo(x, y);
            }
        }
        g.setColour(peakCol);
        g.strokePath(peakPath, juce::PathStrokeType(1.f));

        // Live line spectrum
        juce::Path linePath;
        {
            bool first = true;
            auto lineW = lineRect.getWidth();
            auto pxW = std::max(1, (int)std::round(lineW));
            for (int px = 0; px < pxW; ++px)
            {
                auto t0 = px / (float)pxW;
                auto t1 = (px + 1) / (float)pxW;
                auto v =
                    magInRange(paintLine.data(), snapNumBins, binAt(freqAt(t0)), binAt(freqAt(t1)));
                auto x = lineRect.getX() + t0 * lineW;
                auto y = lineRect.getBottom() - v * lineRect.getHeight();
                if (first)
                {
                    linePath.startNewSubPath(x, y);
                    first = false;
                }
                else
                    linePath.lineTo(x, y);
            }
        }
        g.setColour(curveCol);
        g.strokePath(linePath, juce::PathStrokeType(1.5f));
    }

    // Labels (drawn outside the line-area clip)
    g.setColour(labelCol);
    g.setFont(10.f);

    auto freqLabel = [](float f)
    {
        if (f >= 1000.f)
        {
            float k = f / 1000.f;
            if (std::abs(k - std::round(k)) < 0.05f)
                return juce::String((int)std::round(k)) + "k";
            return juce::String(k, 1) + "k";
        }
        return juce::String((int)f);
    };
    for (auto f : ticks)
    {
        if (f < fmin || f > fmax)
            continue;
        auto x = lineRect.getX() + tAt(f) * lineRect.getWidth();
        g.drawText(freqLabel(f), (int)x - 24, freqLabels.getY(), 48, freqLabels.getHeight(),
                   juce::Justification::centred);
    }
    for (int db = 0; db >= -80; db -= 20)
    {
        auto y = dbToY((float)db);
        g.drawText(juce::String(db), leftLabels.getX(), (int)y - 6, leftMargin - 4, 12,
                   juce::Justification::centredRight);
    }

    // Scope: 20 ms left-to-right, retriggered at the next positive zero crossing.
    // Samples beyond ±1 are clipped by the scope rect.
    g.setColour(insetBg);
    g.fillRect(scopeRect);
    g.setColour(frameCol);
    g.drawRect(scopeRect, 1.f);
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(scopeArea);

        auto cy = scopeRect.getCentreY();
        auto halfH = scopeRect.getHeight() * 0.5f;
        g.setColour(gridMid);
        g.drawHorizontalLine((int)cy, scopeRect.getX(), scopeRect.getRight());
        g.setColour(gridCol);
        g.drawHorizontalLine((int)(cy - 0.5f * halfH), scopeRect.getX(), scopeRect.getRight());
        g.drawHorizontalLine((int)(cy + 0.5f * halfH), scopeRect.getX(), scopeRect.getRight());

        if (!paintScope.empty())
        {
            auto N = (int)paintScope.size();
            auto W = scopeRect.getWidth();
            auto X0 = scopeRect.getX();
            juce::Path tracePath;
            for (int i = 0; i < N; ++i)
            {
                auto x = X0 + (i / (float)(N - 1)) * W;
                auto y = cy - paintScope[i] * (float)scopeScale * halfH;
                if (i == 0)
                    tracePath.startNewSubPath(x, y);
                else
                    tracePath.lineTo(x, y);
            }
            g.setColour(curveCol);
            g.strokePath(tracePath, juce::PathStrokeType(1.f));
        }
    }

    // Info overlays in the upper-left of each plot.
    auto drawInfo = [&](juce::Rectangle<int> area, const juce::String &txt)
    {
        auto pad = 4;
        auto box = juce::Rectangle<int>(area.getX() + pad, area.getY() + pad, 200, 14);
        g.setColour(bg.withAlpha(0.65f));
        g.fillRect(box);
        g.setColour(labelCol);
        g.setFont(10.f);
        g.drawText(txt, box.reduced(4, 0), juce::Justification::centredLeft);
    };
    drawInfo(specArea, juce::String(fftSize) + "/" + juce::String(hopSize) + " - RMB to change");
    drawInfo(scopeArea, juce::String(scopeScale) + "x - RMB to change");
}

SpectrumAnalyzerWindow::SpectrumAnalyzerWindow(std::unique_ptr<SpectrumAnalyzerComponent> content)
    : juce::DocumentWindow("Six Sines Analyzer", juce::Colours::black,
                           juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar(true);
    setResizable(true, false);
    // Default on-top so the window isn't hidden by hosts (e.g. Reaper) that pin the
    // plugin window above all peers. The toggle in the component's upper-right lets
    // the user opt out per session.
    setAlwaysOnTop(true);
    content->onAlwaysOnTopChanged = [this](bool b) { setAlwaysOnTop(b); };
    setContentOwned(content.release(), true);
    setSize(720, 690);
}

void SpectrumAnalyzerWindow::closeButtonPressed()
{
    // Defer: deleting the window inside its own callback is fragile in JUCE.
    juce::MessageManager::callAsync(
        [cb = onCloseRequested]()
        {
            if (cb)
                cb();
        });
}

} // namespace baconpaul::six_sines::ui
