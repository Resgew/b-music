#pragma once

namespace LyricsView {

    bool draw(float x, float y, float w, float h, float alpha, bool blocked, bool suppressShortcuts = false,
              float rightReserve = 0.0f, bool covered = false);
    bool hasSelection();
    void clearSelection();
    void reset();
    void drawOffline(float x, float y, float w, float h, bool motionMode, bool fresh);
    bool motion();
    void setMotion(bool on);
    bool staged();
    void translationButton(float x, float y, bool blocked);
    void romanizationButton(float x, float y, bool blocked);
    void rubyButton(float x, float y, bool blocked);
}
