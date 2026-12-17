#pragma once

#include <cstddef>
#include <vector>

namespace PlayerTools {

    enum class Tool { Dislike, Like, Comment, DesktopLyrics, Together, Speed, Quality, Volume };
    enum class Place { Bar, Fold, Hidden };

    constexpr int COUNT = 8;

    struct Entry {
        Tool tool = Tool::Like;
        Place place = Place::Bar;

        bool operator==(const Entry&) const = default;
    };

    const std::vector<Entry>& entries();
    void place(Tool tool, Place value);
    void move(Tool tool, Tool target);
    void restore();
    bool supported(Tool tool);
    const char* name(Tool tool);
    int shape(Tool tool);
}
