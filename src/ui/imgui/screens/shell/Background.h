#pragma once

#include <cstdint>
#include <string>

namespace Background {

    bool ready();
    uint32_t sidebar();
    uint32_t panel();
    float aspect();

    bool available();
    bool themeImage();
    std::string path();
    void setPath(const std::string& path);
    int blur();
    bool customBlur();
    void setBlur(int percent);
    void resetBlur();
    bool preparing();

    void poll();
    void shutdown();
}
