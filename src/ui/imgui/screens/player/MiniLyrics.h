#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <string>

namespace MiniLyrics {

    struct Cue {
        std::int64_t song = 0;
        unsigned revision = 0;
        int index = -1;
        int start = 0;
        int span = 0;
        std::string text;
        std::string translation;
    };

    bool enabled();
    void setEnabled(bool on);
    double now();
    bool find(const MusicSearch::Song* song, double nowMs, Cue& out);
    float scroll(const Cue& cue, const std::string& text, float fontSize, float room, double nowMs, bool& moving,
                 bool& overflowLeft, bool& overflowRight);
}
