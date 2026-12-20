#pragma once

#include "app/music/SongBeats.h"
#include "app/player/AudioPulse.h"
#include "ui/imgui/screens/lyrics/FluidBackground.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace LyricsBackdrop {

    struct Source {
        std::string cover;
        std::int64_t song = 0;
        const std::vector<SongBeats::Beat>* beats = nullptr;
        double position = 0.0;
        double speed = 1.0;
        bool playing = true;
        AudioPulse::Frame heard;
        float delta = 0.0f;
    };

    struct Scene {
        FluidBackground::Scene fluid;
        float clock = 0.0f;
        std::string art;
        std::string previousArt;
        float artMix = 1.0f;
        float pulse = 0.0f;
        float kick = 0.0f;
        std::uint32_t beatSeen = 0;
        unsigned heardBeats = 0;
        std::int64_t gridSong = 0;
        std::ptrdiff_t gridBeat = -1;
        float barSeconds = 2.0f;
        std::int64_t loudSong = -1;
        float loudness = 0.0f;
        float loudest = 0.0f;
    };

    void draw(Scene& scene, const Source& source, const LyricsAppearance::Options& options, float w, float h,
              float radius, int corners);
}
