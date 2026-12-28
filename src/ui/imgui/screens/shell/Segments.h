#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace Segments {

    struct Item {
        int id = 0;
        std::string label;
        int glyph = 0;
        size_t count = 0;
        std::string detail;
    };

    constexpr float HEIGHT = 28.0f;

    float width(const std::vector<Item>& items);
    void reset(const std::string& owner);
    int draw(const std::string& owner, int current, const std::vector<Item>& items, float x, float y, bool covered,
             float maxWidth = 0.0f, float* drawnWidth = nullptr, float trailingWidth = 0.0f);
}
