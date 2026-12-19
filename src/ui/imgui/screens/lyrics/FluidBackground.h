#pragma once

#include <string>

namespace FluidBackground {

    struct Beat {
        bool hit = false;
        float strength = 1.0f;
        float bar = 2.0f;
        float ahead = -1.0f;
    };

    void draw(const std::string& url, float w, float h, float radius, int corners, float dt, bool flowing,
              const Beat& beat);
}
