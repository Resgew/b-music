#pragma once

namespace DesktopLyrics {

    enum Align { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT };

    bool supported();
    void setHost(void* handle);
    bool enabled();
    void setEnabled(bool on);
    int lines();
    void setLines(int count);
    int align();
    void setAlign(int value);
    bool locked();
    void setLocked(bool on);
    bool hiddenOnFullscreen();
    void setHiddenOnFullscreen(bool on);
    bool busy();
    bool handleCursor();
    void frame(float scale);
    void shutdown();
}
