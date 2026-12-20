#pragma once

namespace MiniPlayer {

    bool active();
    void enter();
    void leave();
    float width();
    float height();
    float restingHeight();
    float shownHeight();
    float windowHeight();
    bool growsUp();
    void beginMove();
    bool moving();
    void setWindowFollows(bool on);
    void setCanRise(bool on);
    void refresh();
    bool takeChange();
    bool isDragArea(float x, float y);
    bool doubleClick(float x, float y);
    void draw(float w, float h, float radius);
    bool compact();
    void setCompact(bool on);
    bool hideFromTaskbar();
    void setHideFromTaskbar(bool on);
    bool canHideFromTaskbar();
    void setCanHideFromTaskbar(bool supported);
}
