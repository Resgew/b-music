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
    void draw();
}
