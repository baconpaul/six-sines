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

#include "ui/spectrogram-image.h"

#include <random>

using baconpaul::six_sines::ui::SpectrogramImage;

namespace
{
struct History
{
    History(int fftSize, float sampleRate)
        : fftSize(fftSize), numBins(fftSize / 2), sampleRate(sampleRate),
          columns((size_t)SpectrogramImage::numRows * numBins, 0.f)
    {
    }

    void hop()
    {
        std::uniform_real_distribution<float> level(-0.5f, 1.2f);
        for (int b = 0; b < numBins; ++b)
            columns[(size_t)nextColumn * numBins + b] = level(gen);
        nextColumn = (nextColumn + 1) % SpectrogramImage::numRows;
        ++version;
    }

    void drawInto(SpectrogramImage &s) const
    {
        s.update(columns.data(), numBins, nextColumn, version, width, sampleRate, fftSize, stops);
    }

    int fftSize, numBins;
    float sampleRate;
    std::vector<float> columns;
    int nextColumn{0};
    uint32_t version{0};
    int width{682};
    SpectrogramImage::stops_t stops{juce::Colour(0xff000004), juce::Colour(0xff51127c),
                                    juce::Colour(0xffb73779), juce::Colour(0xfffc8961),
                                    juce::Colour(0xfffcfdbf)};
    std::minstd_rand gen{17};
};

int differingPixels(const juce::Image &a, const juce::Image &b)
{
    if (a.getBounds() != b.getBounds())
        return -1;
    juce::Image::BitmapData da(a, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData db(b, juce::Image::BitmapData::readOnly);
    int res{0};
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            res += da.getPixelColour(x, y) != db.getPixelColour(x, y);
    return res;
}

void requireMatchesRebuild(const History &h, SpectrogramImage &scrolled)
{
    h.drawInto(scrolled);
    SpectrogramImage rebuilt;
    h.drawInto(rebuilt);
    REQUIRE(differingPixels(scrolled.image, rebuilt.image) == 0);
}
} // namespace

TEST_CASE("A scrolled spectrogram matches a full rebuild", "[spectrogram]")
{
    SpectrogramImage scrolled;
    History h(2048, 48000.f);
    requireMatchesRebuild(h, scrolled);

    SECTION("Any number of hops between paints")
    {
        for (int hops : {1, 1, 2, 3, 0, 4, 100, 255, 1, 256, 1, 257, 600, 2})
        {
            for (int i = 0; i < hops; ++i)
                h.hop();
            requireMatchesRebuild(h, scrolled);
        }
    }

    SECTION("After a resize")
    {
        for (int width : {682, 683, 300, 1200, 682})
        {
            h.width = width;
            for (int i = 0; i < 5; ++i)
            {
                h.hop();
                requireMatchesRebuild(h, scrolled);
            }
        }
    }

    SECTION("After a sample rate change")
    {
        for (float rate : {44100.f, 96000.f, 48000.f})
        {
            h.sampleRate = rate;
            for (int i = 0; i < 5; ++i)
            {
                h.hop();
                requireMatchesRebuild(h, scrolled);
            }
        }
    }

    SECTION("After a colour change with no new hop")
    {
        h.hop();
        requireMatchesRebuild(h, scrolled);
        h.stops[0] = juce::Colours::white;
        requireMatchesRebuild(h, scrolled);
    }

    SECTION("After the history is replaced")
    {
        for (int i = 0; i < 10; ++i)
            h.hop();
        requireMatchesRebuild(h, scrolled);
        std::fill(h.columns.begin(), h.columns.end(), 0.f);
        h.nextColumn = 0;
        scrolled.invalidate();
        requireMatchesRebuild(h, scrolled);
    }

    SECTION("Across a version wrap")
    {
        h.version = (uint32_t)-2;
        scrolled.invalidate();
        for (int i = 0; i < 5; ++i)
        {
            requireMatchesRebuild(h, scrolled);
            h.hop();
        }
    }
}
