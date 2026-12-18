#pragma once

#include <array>

namespace LyricsAppearance {
    enum class Background { Classic, Fluid, Solid };
    enum class Preset { Classic, Fluid, Custom };
    enum class Part { Background, Lyrics, Cover };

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
        Part part;
    };

    inline constexpr std::array effects = {
            Effect{"背景流动", "lyricBackgroundMotion", &Options::motion, Part::Background},
            Effect{"背景随节拍跳动", "lyricBackgroundPulse", &Options::pulse, Part::Background},
            Effect{"逐字高亮", "lyricWordHighlight", &Options::words, Part::Lyrics},
            Effect{"歌词弹簧滚动", "lyricSpring", &Options::spring, Part::Lyrics},
            Effect{"聚焦当前行并模糊其他行", "lyricFocusBlur", &Options::blur, Part::Lyrics},
            Effect{"封面缩放动画", "lyricCoverSpring", &Options::coverSpring, Part::Cover},
    };

    constexpr int effectCount(Part part) {
        int count = 0;
        for (const auto& effect : effects) {
            if (effect.part == part) {
                ++count;
            }
        }
        return count;
    }

    Options options();
    Preset preset();
    void apply(Preset value);
    void setBackground(Background value);
    void setEffect(const Effect& effect, bool enabled);
}
