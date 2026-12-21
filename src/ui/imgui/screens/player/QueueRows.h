#pragma once

#include "ui/imgui/screens/music/MusicRows.h"

class QueueRows {
public:
    bool holding() const;
    bool dragging() const;
    void press(size_t place, float y);
    bool doubleClick(size_t index);
    void draw(const MusicRows::TrackFrame& frame, float smooth, float& offset, float maxOffset, bool blocked,
              const std::function<bool(size_t place, size_t index, float y, bool blocked)>& drawRow);

private:
    MusicRows::TrackDrag drag;
    size_t lastRow = (size_t) -1;
    double lastClick = 0.0;
    std::uint64_t revision = 0;
};
