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

#ifndef BACONPAUL_SIX_SINES_UI_PAULS_MUSIC_MENU_H
#define BACONPAUL_SIX_SINES_UI_PAULS_MUSIC_MENU_H

#include <string>
#include <juce_gui_basics/juce_gui_basics.h>

namespace baconpaul::six_sines::ui
{
struct MusicLink
{
    const char *provider;
    const char *url;
};

struct MusicRelease
{
    const char *title;
    MusicLink links[4];
};

// empty urls are skipped
static constexpr MusicRelease paulsMusic[] = {
    {"Motion // Sketches",
     {{"Apple Music", "https://music.apple.com/us/album/motion-sketches/6816859301"},
      {"Spotify", "https://open.spotify.com/album/5A7hoxlGTbESNi5RilLNOS"},
      {"YouTube Music",
       "https://music.youtube.com/playlist?list=OLAK5uy_n0mdpLmGSNy09SwijWcuzK13BHhknkaiM"},
      {"Bandcamp", "https://baconpaul.bandcamp.com/album/motion-sketches"}}},
    {"Cathedral, Canyon, Songbird, Subway",
     {{"Apple Music",
       "https://music.apple.com/us/album/cathedral-canyon-songbird-subway/1883707911"},
      {"Spotify", "https://open.spotify.com/album/2uxHrk7jKmFIW2B89pJnVN"},
      {"YouTube Music",
       "https://music.youtube.com/playlist?list=OLAK5uy_mzEPluUhXQOmLouesrGIPrRtFw4DFWbbQ"},
      {"Bandcamp", "https://baconpaul.bandcamp.com/album/cathedral-canyon-songbird-subway"}}},
    {"Leeward: You Made It",
     {{"Apple Music", "https://music.apple.com/us/album/you-made-it/6830034343"},
      {"Spotify", "https://open.spotify.com/album/1B44Wq4AKxyUhFk4JoT4wy"},
      {"YouTube Music",
       "https://music.youtube.com/playlist?list=OLAK5uy_mORAFw2hrUwuKmZYeH7TsMOR1D3fPYypI"},
      {"Bandcamp", "https://leeward.bandcamp.com/album/you-made-it"}}},
};

inline void addPaulsMusicMenu(juce::PopupMenu &p)
{
    p.addItem("Visit baconpaul.org",
              []() { juce::URL("https://baconpaul.org").launchInDefaultBrowser(); });

    auto music = juce::PopupMenu();
    for (const auto &r : paulsMusic)
    {
        auto sub = juce::PopupMenu();
        for (const auto &l : r.links)
        {
            if (l.url[0] == 0)
                continue;
            auto url = std::string(l.url);
            sub.addItem(l.provider, [url]() { juce::URL(url).launchInDefaultBrowser(); });
        }
        if (sub.getNumItems() > 0)
            music.addSubMenu(r.title, sub);
    }
    p.addSubMenu("Listen to Paul's Music", music);
}
} // namespace baconpaul::six_sines::ui

#endif // BACONPAUL_SIX_SINES_UI_PAULS_MUSIC_MENU_H
