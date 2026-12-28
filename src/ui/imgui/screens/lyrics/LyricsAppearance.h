#pragma once

#include <array>

namespace LyricsAppearance {
    enum class Background { Classic, Fluid, Solid };
    enum class Part { Background, Lyrics, Cover, Anthology };

    struct Options {
        Background background = Background::Classic;
        bool motion = true;
        bool pulse = false;
        bool voice = false;
        bool glint = false;
        bool swell = false;
        bool words = true;
        bool spring = true;
        bool blur = true;
        bool foldBacking = false;
        bool coverSpring = true;
        bool noLyricsAnthology = false;
    };

    struct Effect {
        const char* label;
        const char* key;
        bool Options::* value;
        Part part;
        bool fluidOnly = false;
    };

    inline constexpr std::array effects = {
            Effect{"背景流动", "lyricBackgroundMotion", &Options::motion, Part::Background},
            Effect{"背景随节拍跳动", "lyricBackgroundPulse", &Options::pulse, Part::Background},
            Effect{"沙面随歌声起伏", "lyricBackgroundVoice", &Options::voice, Part::Background, true},
            Effect{"沙粒随高音闪光", "lyricBackgroundGlint", &Options::glint, Part::Background, true},
            Effect{"背景随音量变化", "lyricBackgroundSwell", &Options::swell, Part::Background, true},
            Effect{"逐字高亮", "lyricWordHighlight", &Options::words, Part::Lyrics},
            Effect{"歌词弹簧滚动", "lyricSpring", &Options::spring, Part::Lyrics},
            Effect{"聚焦当前行并模糊其他行", "lyricFocusBlur", &Options::blur, Part::Lyrics},
            Effect{"折叠和声歌词", "lyricFoldBacking", &Options::foldBacking, Part::Lyrics},
            Effect{"封面缩放动画", "lyricCoverSpring", &Options::coverSpring, Part::Cover},
            Effect{"无歌词时显示文选", "lyricNoLyricsAnthology", &Options::noLyricsAnthology, Part::Anthology},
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
    void setBackground(Background value);
    void setEffect(const Effect& effect, bool enabled);
}
