#include "ui/imgui/screens/shell/Appearance.h"
#include "app/player/MediaControls.h"
#include "app/system/AppInfo.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/screens/shell/EmbeddedSounds.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include "ui/imgui/panel/Icon.h"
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

    int miniZoom() {
        int percent = Json::integer(Config::data(), "miniPlayerZoom", 0);
        return percent > 0 ? std::clamp(percent, 75, 200) : 0;
    }

    void setMiniZoom(int percent) {
        percent = percent > 0 ? std::clamp(percent, 75, 200) : 0;
        if (percent == miniZoom()) {
            return;
        }
        Config::data()["miniPlayerZoom"] = percent;
        Config::save();
    }

    float zoomFactor(bool mini) {
        int own = mini ? miniZoom() : 0;
        return (float) (own > 0 ? own : zoom()) / 100.0f;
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

    bool backgroundImage() {
        return Json::boolean(Config::data(), "backgroundImage", ThemePaintSpec::current().background.enabled == 1);
    }

    void setBackgroundImage(bool on) {
        Config::data()["backgroundImage"] = on;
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

    const std::vector<SidebarItem>& sidebarItems() {
        static const std::vector<SidebarItem> items = {
                {"nav#recommend", "推荐", Icon::HOME},
                {"nav#featured", "精选", Icon::COMPASS},
                {"nav#podcast", "播客", Icon::PODCAST},
                {"nav#follow", "关注", Icon::USERS},
                {"nav#roam", "漫游", Icon::ORBIT},
                {"nav#liked", "我喜欢的音乐", Icon::HEART},
                {"nav#downloads", "下载管理", Icon::DOWNLOAD},
                {"nav#recent", "最近播放", Icon::HISTORY},
                {"nav#collection", "我的收藏", Icon::BOOKMARK},
                {"nav#myPodcast", "我的播客", Icon::MIC},
                {"nav#local", "本地音乐", Icon::FOLDER_OPEN},
                {"nav#cloud", "音乐网盘", Icon::CLOUD},
                {"sidebar#created", "我创建的歌单", Icon::LIST_MUSIC},
                {"sidebar#subscribed", "我收藏的歌单", Icon::FOLDER_PLUS},
        };
        return items;
    }

    bool sidebarVisible(const std::string& key) {
        const auto& config = Config::data();
        auto settings = config.find("sidebarVisibility");
        if (settings == config.end() || !settings->is_object()) return true;
        return Json::boolean(*settings, key.c_str(), true);
    }

    void setSidebarVisible(const std::string& key, bool visible) {
        auto& config = Config::data();
        if (!config["sidebarVisibility"].is_object()) config["sidebarVisibility"] = nlohmann::json::object();
        config["sidebarVisibility"][key] = visible;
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
        auto name = MediaControls::playback().title;
        if (name.empty()) {
            if (title == AppInfo::NAME) {
                return false;
            }
            title = AppInfo::NAME;
        } else {
            static const std::string suffix = std::string(" | ") + AppInfo::NAME;
            if (title.size() == name.size() + suffix.size() && title.starts_with(name)) {
                return false;
            }
            title = name;
            title += suffix;
        }
        return true;
    }
}
