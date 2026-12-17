#pragma once

#include <string>

namespace LyricsPage {

    void open();
    void close();
    void shutdown();
    void toggle();
    bool isOpen();
    void update();
    float progress();
    bool covering();
    void draw();
    void backdrop(const std::string& url, float w, float h, float time);
}
