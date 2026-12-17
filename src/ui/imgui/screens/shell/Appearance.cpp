#include "ui/imgui/screens/shell/Appearance.h"
#include "app/player/Player.h"
#include "app/system/AppInfo.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/screens/shell/EmbeddedSounds.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeStore.h"

#include "ui/imgui/panel/UiSound.h"

#include <algorithm>
#include <charconv>
#include <cstdio>

namespace Appearance {

    namespace {
        constexpr uint32_t DEFAULT_ACCENT = 0xFF4F7DFFu;

        std::vector<Theme> listed;
        Theme shown;

        std::string hex(uint32_t argb) {
            char out[8];
            std::snprintf(out, sizeof(out), "#%06X", argb & 0x00FFFFFFu);
            return out;
        }

        bool parseHex(const std::string& value, uint32_t& argb) {
            if (value.size() != 7 || value[0] != '#') {
                return false;
            }
            uint32_t rgb = 0;
            const char* end = value.data() + value.size();
            auto parsed = std::from_chars(value.data() + 1, end, rgb, 16);
            if (parsed.ec != std::errc() || parsed.ptr != end) {
                return false;
            }
            argb = 0xFF000000u | rgb;
            return true;
        }
    }

    const std::vector<Theme>& themes() {
        ThemeStore::rescanIfStale();
        listed.clear();
        for (const ThemeStore::Entry& entry : ThemeStore::entries()) {
            listed.push_back({entry.id, entry.name, entry.builtIn});
        }
        return listed;
    }

    void load() {
        ThemeStore::rescan();
        uint32_t color = DEFAULT_ACCENT;
        parseHex(Json::text(Config::data(), "accent"), color);
        ThemeRuntime::setUserAccent(color);
        ThemeRuntime::installConfigured();
        ThemeRuntime::commit();
        const float volume = 0.32f;
        UiSound::load(UiSound::PRESS, EmbeddedSounds::press, EmbeddedSounds::pressSize, volume);
        UiSound::load(UiSound::TICK, EmbeddedSounds::tick, EmbeddedSounds::tickSize, volume);
        UiSound::load(UiSound::RELEASE, EmbeddedSounds::release, EmbeddedSounds::releaseSize, volume);
        UiSound::load(UiSound::PAGE, EmbeddedSounds::page, EmbeddedSounds::pageSize, volume);
        UiSound::load(UiSound::PULSE, EmbeddedSounds::pulse, EmbeddedSounds::pulseSize, volume);
        UiSound::enabled = uiSounds();
    }

    const Theme& theme() {
        const ThemeStore::Entry* entry = ThemeStore::find(ThemeRuntime::current());
        shown = entry != nullptr ? Theme{entry->id, entry->name, entry->builtIn}
                                 : Theme{ThemeRuntime::current(), ThemeRuntime::current(), false};
        return shown;
    }

    void setTheme(const std::string& key) {
        if (key == ThemeRuntime::current() || ThemeStore::find(key) == nullptr) {
            return;
        }
        if (ThemeRuntime::followsSystem()) {
            const auto& system = ThemeRuntime::currentInputs().system;
            ThemeRuntime::setSystemTheme(system.darkKnown && system.dark, key);
            return;
        }
        ThemeRuntime::install(key);
        Config::data()["theme"] = key;
        Config::save();
    }

    uint32_t accent() {
        return ThemeRuntime::userAccent();
    }

    void setAccent(uint32_t argb) {
        ThemeRuntime::setUserAccent(0xFF000000u | argb);
        Config::data()["accent"] = hex(argb);
        Config::save();
    }

    uint32_t defaultAccent() {
        return DEFAULT_ACCENT;
    }

    const std::vector<int>& zooms() {
        static const std::vector<int> options = {75, 100, 125, 150, 175, 200};
        return options;
    }

    int zoom() {
        return std::clamp(Json::integer(Config::data(), "zoom", 100), 75, 200);
    }

    void setZoom(int percent) {
        percent = std::clamp(percent, 75, 200);
        if (percent == zoom()) {
            return;
        }
        Config::data()["zoom"] = percent;
        Config::save();
    }

    bool uiSounds() {
        return Json::boolean(Config::data(), "uiSounds", true);
    }

    void setUiSounds(bool on) {
        UiSound::enabled = on;
        Config::data()["uiSounds"] = on;
        Config::save();
    }

    bool rememberWindow() {
        return Json::boolean(Config::data(), "rememberWindow", true);
    }

    void setRememberWindow(bool on) {
        Config::data()["rememberWindow"] = on;
        Config::save();
    }

    bool traySupported() {
#if defined(_WIN32)
        return true;
#else
        return false;
#endif
    }

    bool closeToTray() {
        return traySupported() && Json::boolean(Config::data(), "closeToTray", false);
    }

    void setCloseToTray(bool on) {
        Config::data()["closeToTray"] = on;
        Config::save();
    }

    bool hideCommunity() {
        const nlohmann::json& doc = Config::data();
        if (doc.is_object()) {
            if (auto it = doc.find("hideCommunity"); it != doc.end() && it->is_boolean()) {
                return it->get<bool>();
            }
        }
        return Json::boolean(doc, "hideSidebarCommunity", false);
    }

    void setHideCommunity(bool on) {
        Config::data()["hideCommunity"] = on;
        Config::data().erase("hideSidebarCommunity");
        Config::save();
    }

    bool systemFrame() {
        return Json::boolean(Config::data(), "systemFrame", false);
    }

    void setSystemFrame(bool on) {
        Config::data()["systemFrame"] = on;
        Config::save();
    }

    bool systemFrameRunning() {
        static const bool running = systemFrame();
        return running;
    }

    bool updateWindowTitle(std::string& title) {
        const auto* song = Player::current();
        if (!song || song->name.empty()) {
            if (title == AppInfo::NAME) {
                return false;
            }
            title = AppInfo::NAME;
        } else {
            static const std::string suffix = std::string(" | ") + AppInfo::NAME;
            if (title.size() == song->name.size() + suffix.size() && title.starts_with(song->name)) {
                return false;
            }
            title = song->name + suffix;
        }
        return true;
    }
}
