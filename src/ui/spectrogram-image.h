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

#ifndef BACONPAUL_SIX_SINES_UI_SPECTROGRAM_IMAGE_H
#define BACONPAUL_SIX_SINES_UI_SPECTROGRAM_IMAGE_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <juce_graphics/juce_graphics.h>

namespace baconpaul::six_sines::ui
{

// log frequency axis shared by the spectrogram and the line plot
struct LogFrequencyMap
{
    static constexpr float fmin{20.f};

    LogFrequencyMap(float sampleRate, int fftSize)
        : fmax(std::max(sampleRate * 0.5f, fmin * 2.f)), logRatio(std::log(fmax / fmin)),
          sampleRate(sampleRate), fftSize(fftSize)
    {
    }

    float freqAt(float t) const { return fmin * std::exp(t * logRatio); }
    float tAt(float f) const { return std::log(f / fmin) / logRatio; }
    float binAt(float f) const { return f * (float)fftSize / sampleRate; }

    float fmax, logRatio, sampleRate;
    int fftSize;
};

inline float magInRange(const float *c, int numBins, float b0, float b1)
{
    int ib0 = std::max(0, (int)std::floor(b0));
    int ib1 = std::min(numBins - 1, (int)std::ceil(b1));
    if (b1 - b0 < 1.f && ib0 + 1 < numBins)
    {
        // Sub-bin: linear interp between adjacent bins.
        auto bf = 0.5f * (b0 + b1);
        int bi = std::clamp((int)std::floor(bf), 0, numBins - 2);
        auto f = bf - bi;
        return c[bi] * (1.f - f) + c[bi + 1] * f;
    }
    float v = 0.f;
    for (int b = ib0; b <= ib1; ++b)
        v = std::max(v, c[b]);
    return v;
}

// Frequency along x, one row per fft hop, newest at the bottom.
struct SpectrogramImage
{
    static constexpr int numRows{256};
    using stops_t = std::array<juce::Colour, 5>;

    // the column history was replaced, so nothing drawn can be kept
    void invalidate() { valid = false; }

    // columns is a numRows ring of numBins each, written at nextColumn; version counts the writes
    void update(const float *columns, int numBins, int nextColumn, uint32_t version, int width,
                float sampleRate, int fftSize, const stops_t &stops)
    {
        Layout wanted{width, numBins, fftSize, sampleRate, stops};
        int newRows{numRows};
        if (valid && wanted == layout)
            newRows = (int)std::min(version - drawnVersion, (uint32_t)numRows);
        else
            setLayout(wanted);

        valid = true;
        drawnVersion = version;
        if (newRows == 0)
            return;

        juce::Image::BitmapData bd(image, juce::Image::BitmapData::readWrite);
        for (int row = 0; row < numRows - newRows; ++row)
            std::memcpy(bd.getLinePointer(row), bd.getLinePointer(row + newRows),
                        width * sizeof(juce::PixelARGB));

        for (int row = numRows - newRows; row < numRows; ++row)
        {
            auto *column = columns + (size_t)((nextColumn + row) % numRows) * numBins;
            auto *line = (juce::PixelARGB *)bd.getLinePointer(row);
            for (int x = 0; x < width; ++x)
            {
                auto c = colourFor(magInRange(column, numBins, binEdges[x], binEdges[x + 1]));
                line[x] = juce::PixelARGB(255, c.getRed(), c.getGreen(), c.getBlue());
            }
        }
    }

    juce::Image image;

  private:
    struct Layout
    {
        int width{0}, numBins{0}, fftSize{0};
        float sampleRate{0.f};
        stops_t stops{};
        bool operator==(const Layout &) const = default;
    } layout;

    void setLayout(const Layout &l)
    {
        if (!image.isValid() || l.width != layout.width)
            image = juce::Image(juce::Image::ARGB, l.width, numRows, false);
        layout = l;

        LogFrequencyMap map(l.sampleRate, l.fftSize);
        binEdges.resize(l.width + 1);
        for (int x = 0; x <= l.width; ++x)
            binEdges[x] = map.binAt(map.freqAt(x / (float)l.width));
    }

    juce::Colour colourFor(float t) const
    {
        auto x = std::clamp(t, 0.f, 1.f) * 4.f;
        int i = std::min((int)x, 3);
        return layout.stops[i].interpolatedWith(layout.stops[i + 1], x - i);
    }

    std::vector<float> binEdges;
    uint32_t drawnVersion{0};
    bool valid{false};
};

} // namespace baconpaul::six_sines::ui

#endif // BACONPAUL_SIX_SINES_UI_SPECTROGRAM_IMAGE_H
