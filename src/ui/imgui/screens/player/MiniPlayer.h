#pragma once

namespace MiniPlayer {

    constexpr float WIDTH = 344.0f;
    constexpr float COMPACT_H = 178.0f;
    constexpr float COVER_H = 344.0f;
    constexpr float TALL_H = 588.0f;

    bool active();
    void enter();
    void leave();
    float headHeight();
    float height();
    void refresh();
    bool takeChange();
    bool isDragArea(float x, float y);
    bool doubleClick(float x, float y);
    void draw(float w, float h, float radius);
    bool hideFromTaskbar();
    void setHideFromTaskbar(bool on);
    bool canHideFromTaskbar();
    void setCanHideFromTaskbar(bool supported);
}
