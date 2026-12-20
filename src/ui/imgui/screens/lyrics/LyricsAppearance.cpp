#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "app/system/Config.h"
#include "app/system/Json.h"

namespace LyricsAppearance {
    namespace {
        constexpr auto BACKGROUND = "lyricBackgroundStyle";
    }

    Options options() {
        const auto& config = Config::data();
        Options out;
        int background = Json::integer(config, BACKGROUND, (int) Background::Classic);
        if (background >= (int) Background::Classic && background <= (int) Background::Solid) {
            out.background = (Background) background;
        }
        for (const auto& effect : effects) {
            out.*effect.value = Json::boolean(config, effect.key, out.*effect.value);
        }
        return out;
    }

    void setBackground(Background value) {
        Config::data()[BACKGROUND] = (int) value;
        Config::save();
    }

    void setEffect(const Effect& effect, bool enabled) {
        Config::data()[effect.key] = enabled;
        Config::save();
    }
}
