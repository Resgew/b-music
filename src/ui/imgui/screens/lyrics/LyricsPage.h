#pragma once

#include <string>

namespace LyricsPage {

    void open();
    void close();
    void toggle();
    bool isOpen();
    void update();
    float progress();
    bool covering();
    bool remainingTime();
    void setRemainingTime(bool on);
    void draw();
}
