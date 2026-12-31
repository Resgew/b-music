#pragma once

#include <cstddef>
#include <vector>

namespace PlayerTools {

    enum class Tool { Dislike, Like, Comment, DesktopLyrics, Together, Speed, Quality, Equalizer, Volume };
    enum class Place { Bar, Fold, Hidden };

    constexpr int COUNT = 9;

    struct Entry {
        Tool tool = Tool::Like;
        Place place = Place::Bar;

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
