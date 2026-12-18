#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "app/system/Config.h"
#include "app/system/Json.h"

namespace LyricsAppearance {
    namespace {
        constexpr auto BACKGROUND = "lyricBackgroundStyle";
        constexpr Options fluid{};
        constexpr Options classic{.background = Background::Classic, .pulse = false};
    }

    Options options() {
        const auto& config = Config::data();
        Options out;
        int fallback = Json::boolean(config, "lyricFluidBackground", true) ? (int) Background::Fluid
                                                                          : (int) Background::Classic;
        int background = Json::integer(config, BACKGROUND, fallback);
        if (background >= (int) Background::Classic && background <= (int) Background::Solid) {
            out.background = (Background) background;
        }
        for (const auto& effect : effects) {
            out.*effect.value = Json::boolean(config, effect.key, out.*effect.value);
        }
        return out;
    }

    Preset preset() {
        auto current = options();
        if (current == classic) return Preset::Classic;
        return current == fluid ? Preset::Fluid : Preset::Custom;
    }

    void apply(Preset value) {
        if (value == Preset::Custom) return;
        const auto& chosen = value == Preset::Classic ? classic : fluid;
        auto& config = Config::data();
        config[BACKGROUND] = (int) chosen.background;
        for (const auto& effect : effects) config[effect.key] = chosen.*effect.value;
        Config::save();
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
