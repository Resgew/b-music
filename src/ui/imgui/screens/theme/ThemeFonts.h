#pragma once

#include <string>

namespace ThemeFonts {

    struct Choice {
        std::string name;
        std::string style;
        std::string file;
        int face = 0;
        int weight = 0;
        std::string boldFile;
        int boldFace = 0;
        int boldWeight = 0;

        bool operator==(const Choice& other) const = default;
    };

    void sync();
    float userScale();
    void setUserScale(float scale);
    Choice userFont();
    void setUserFont(const Choice& choice);
    void suspendUserFont(bool on);
    std::string userFontLabel();
}
