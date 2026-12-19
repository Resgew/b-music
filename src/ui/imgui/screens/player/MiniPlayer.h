#pragma once

namespace MiniPlayer {

    constexpr float WIDTH = 360.0f;
    constexpr float BAR = 64.0f;
    constexpr float LIST = 300.0f;

    bool active();
    void enter();
    void leave();
    float height();
    void refresh();
    bool takeChange();
    bool isDragArea(float x, float y);
    void draw(float w, float h, float radius);
    bool showLyrics();
    void setShowLyrics(bool on);
    bool hideFromTaskbar();
    void setHideFromTaskbar(bool on);
    bool canHideFromTaskbar();
    void setCanHideFromTaskbar(bool supported);
}
