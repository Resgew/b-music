#pragma once

#include "app/music/Lyrics.h"
#include "app/player/AudioPitch.h"
#include "app/player/AudioPulse.h"

#include <cstdint>
#include <string>
#include <vector>

namespace LyricsFeed {

    struct Offline {
        double position = 0.0;
        float delta = 0.0f;
        const std::vector<Lyrics::Line>* lines = nullptr;
        unsigned revision = 0;
        std::int64_t song = 0;
        bool synced = true;
        bool translation = true;
        bool romanization = false;
        bool ruby = true;
        bool swapSubLyrics = false;
        std::string title;
        const AudioPulse::Meter* pulse = nullptr;
        const AudioPitch::Tracker* pitch = nullptr;
    };

    void attach(const Offline* source);
    bool offline();
    double position();
    float delta();
    const std::vector<Lyrics::Line>& lines();
    unsigned revision();
    std::int64_t song();
    bool synced();
    bool translation(bool live);
    bool romanization(bool live);
    bool ruby(bool live);
    bool swapSubLyrics(bool live);
    std::string title();
    AudioPulse::Frame pulse();
    bool pitch(double from, double to, float& note);
    double pitchReach();
}
