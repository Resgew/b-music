#pragma once

#include <string>

namespace VolumeControl {

    float level();
    std::string hint();
    bool nudge(float steps);
    void finishDrag(bool& dragging);
    void drag(bool& dragging, float value, bool blocked);
    void tip(float x, float y, float w, float h, float alpha, bool dragging);

    struct Panel {
        static constexpr float WIDTH = 168.0f;
        static constexpr float HEIGHT = 30.0f;
        enum class Style { Glass, Tinted };

        std::string id;
        Style style;
        bool open = false;
        bool dragging = false;
        float alpha = 0.0f;
        float dragOffset = 0.0f;

        void close();
        bool covers(float x, float y) const;
        void draw(float x, float y, bool overButton, bool blocked);
    };
}
