#pragma once

#include "ui/imgui/screens/music/MusicRows.h"

namespace QueuePanel {

    struct Rows {
        MusicRows::TrackDrag drag;
        size_t lastRow = (size_t) -1;
        double lastClick = 0.0;
        std::uint64_t revision = 0;

        void press(size_t place, float y);
        bool doubleClick(size_t index);
        void draw(float x, float top, float width, float bottom, float rowH, float smooth, float& offset,
                  float maxOffset, bool blocked, uint32_t raised,
                  const std::function<bool(size_t, size_t, float, bool)>& drawRow);
    };

    void toggle();
    void close();
    bool isOpen();
}
