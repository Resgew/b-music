#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Home {

    constexpr std::int64_t RADAR = 3136952023;

    struct Section {
        std::string code;
        std::string title;
        std::vector<MusicSearch::Playlist> playlists;
        std::vector<MusicSearch::Song> songs;
    };

    struct Radar {
        std::int64_t id = RADAR;
        std::string name;
        std::string cover;
        std::string hint;
        std::vector<MusicSearch::Song> songs;
        bool loading = false;
        bool loaded = false;
    };

    struct Daily {
        std::vector<MusicSearch::Song> songs;
        int day = 0;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct State {
        std::vector<Section> sections;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    const State& state();
    const Daily& daily();
    const Radar& radar();
    void refresh();
    void clear();
    int today();
}
