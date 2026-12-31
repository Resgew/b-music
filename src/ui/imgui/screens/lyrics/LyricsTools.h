#pragma once

#include <cstddef>
#include <vector>

namespace LyricsTools {

    enum class Tool { Export, Motion, DesktopLyrics, Quality, Equalizer, Volume, Ruby, Romanization, Translation };
    enum class Place { Rail, Fold, Hidden };

    constexpr int COUNT = 9;

    struct Entry {
        Tool tool = Tool::Volume;
        Place place = Place::Rail;

        bool operator==(const Entry&) const = default;
    };

    const std::vector<Entry>& entries();
    void place(Tool tool, Place value);
    void move(Tool tool, Tool target);
    void reorder(Tool tool, Place value, Tool anchor, bool after);
    void restore();
    bool dragDisabled();
    void setDragDisabled(bool value);
    bool supported(Tool tool);
    const char* name(Tool tool);
    int shape(Tool tool);
}
