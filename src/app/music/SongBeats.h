#pragma once

#include <cstdint>
#include <vector>

namespace SongBeats {

    struct Beat {
        double ms = 0.0;
        bool downbeat = false;
    };

    const std::vector<Beat>* grid(std::int64_t song);
    bool pending(std::int64_t song);
}
