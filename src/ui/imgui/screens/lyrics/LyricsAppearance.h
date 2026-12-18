#pragma once

#include <array>

namespace LyricsAppearance {
    enum class Background { Classic, Fluid, Solid };
    enum class Preset { Classic, Fluid, Custom };

    struct Options {
        Background background = Background::Classic;
        bool motion = true;
        bool pulse = false;
        bool words = true;
        bool spring = true;
        bool blur = true;
        bool coverSpring = true;

        bool operator==(const Options&) const = default;
    };

    struct Effect {
        const char* label;
        const char* key;
        bool Options::*value;
    };

    inline constexpr std::array effects = {
            Effect{"背景流动", "lyricBackgroundMotion", &Options::motion},
            Effect{"背景随音乐跳动", "lyricBackgroundPulse", &Options::pulse},
            Effect{"逐字高亮", "lyricWordHighlight", &Options::words},
            Effect{"歌词弹簧滚动", "lyricSpring", &Options::spring},
            Effect{"聚焦当前行并模糊其他行", "lyricFocusBlur", &Options::blur},
            Effect{"封面缩放动画", "lyricCoverSpring", &Options::coverSpring},
    };

    Options options();
    Preset preset();
    void apply(Preset value);
    void setBackground(Background value);
    void setEffect(const Effect& effect, bool enabled);
}
