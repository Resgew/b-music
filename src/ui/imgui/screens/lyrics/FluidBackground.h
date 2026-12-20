#pragma once

#include "ui/imgui/screens/shell/CoverPalette.h"

#include <string>

namespace FluidBackground {

    struct Beat {
        bool hit = false;
        float strength = 1.0f;
        float bar = 2.0f;
        float ahead = -1.0f;
    };

    struct Cue {
        Beat beat;
        float singing = 0.0f;
        float note = 0.0f;
        float treble = 0.0f;
        float swell = 0.0f;
    };

    struct Scene {
        bool video = false;
        bool started = false;
        CoverPalette::Colors previous{};
        CoverPalette::Colors target{};
        float colorMix = 1.0f;
        double flow = 20.0;
        float kick = 0.0f;
        float hit = 0.0f;
        float gather = 0.0f;
        float fall = 0.3f;
        float swing = 0.0f;
        float swingSpeed = 0.0f;
        float swingRate = 11.0f;
        float side = 1.0f;
        float voice = 0.0f;
        float centre = 0.0f;
        float lift = 0.0f;
        float rise = 0.0f;
        float riseSpeed = 0.0f;
        float sheen = 0.0f;
        float swell = 0.0f;
    };

    void draw(Scene& scene, const std::string& url, float w, float h, float radius, int corners, float dt,
              bool flowing, const Cue& cue);
}
