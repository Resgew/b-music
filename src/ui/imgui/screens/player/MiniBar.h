#pragma once

namespace MiniBar {

    constexpr float WIDTH = 360.0f;

    void reset();
    void collapse();
    float restingHeight();
    float height();
    bool isDragArea(float x, float y);
    void draw(float w, float h, float radius);
}
