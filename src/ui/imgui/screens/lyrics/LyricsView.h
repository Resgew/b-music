#pragma once

namespace LyricsView {

    void draw(float x, float y, float w, float h, float alpha, bool blocked, bool suppressShortcuts = false);
    bool hasSelection();
    void clearSelection();
    void reset();
    void drawOffline(float x, float y, float w, float h, bool motionMode, bool fresh);
    bool motion();
    void setMotion(bool on);
    bool staged();
    float railRow(float right, float cy, float timeX, bool blocked);
    void translationButton(float x, float y, bool blocked);
    void romanizationButton(float x, float y, bool blocked);
    void rubyButton(float x, float y, bool blocked);
}
