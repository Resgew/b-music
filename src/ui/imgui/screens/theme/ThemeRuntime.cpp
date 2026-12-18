#include "ui/imgui/screens/theme/ThemeRuntime.h"

#include "app/system/Config.h"
#include "app/system/SystemColors.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ThemePaintSpec.h"
#include "ui/imgui/theme/ThemeStyle.h"

#include "app/system/Json.h"

#include <algorithm>

#include <chrono>

namespace ThemeRuntime {

    namespace {
        const char* const FALLBACK = "plain";
        constexpr auto SYSTEM_INTERVAL = std::chrono::seconds(2);

        ThemeResolver resolver;
        ThemeInputs inputs;
        std::string active;
        bool loaded = false;
        bool dirty = false;
        bool resolvedDark = false;
        std::chrono::steady_clock::time_point nextSystem;
        UiTheme::Palette pending;
        ThemeStyle::Style pendingStyle;
        ThemePaintSpec::Spec pendingPaints;
        bool ticking = false;
        double clock = 0.0;
        double lastScript = -1.0;
        std::chrono::steady_clock::time_point lastTick = std::chrono::steady_clock::now();
        std::vector<std::string> notes;
        std::vector<std::string> combined;
        bool pressFailed = false;

        void readSystem() {
            inputs.system = SystemColors::read();
            nextSystem = std::chrono::steady_clock::now() + SYSTEM_INTERVAL;
        }

        bool systemDark() {
            return inputs.system.darkKnown && inputs.system.dark;
        }

        nlohmann::json storedSettings(const std::string& id) {
            const nlohmann::json& doc = Config::data();
            auto all = doc.find("themeSettings");
            if (all == doc.end() || !all->is_object()) {
                return nlohmann::json::object();
            }
            auto mine = all->find(id);
            return mine != all->end() && mine->is_object() ? *mine : nlohmann::json::object();
        }

        void resolveNow() {
            if (!loaded) {
                return;
            }
            pending = resolver.resolve(inputs);
            pendingStyle = resolver.style();
            pendingPaints = resolver.paints();
            dirty = true;
        }

        bool load(const std::string& id) {
            resolvedDark = systemDark();
            if (!resolver.load(id, resolvedDark)) {
                return false;
            }
            active = id;
            inputs.settings = storedSettings(id);
            return true;
        }
    }

    void install(const std::string& id) {
        notes.clear();
        pressFailed = false;
        if (!load(id)) {
            notes.push_back("无法加载主题 " + id + "，已改用默认主题");
            notes.insert(notes.end(), resolver.loadIssues().begin(), resolver.loadIssues().end());
            if (!load(FALLBACK)) {
                return;
            }
        }
        loaded = true;
        resolveNow();
    }

    bool followsSystem() {
        return Json::boolean(Config::data(), "themeFollowSystem", false);
    }

    std::string systemTheme(bool dark) {
        const char* fallback = dark ? "dark" : "light";
        std::string id = Json::text(Config::data(), dark ? "themeDark" : "themeLight", fallback);
        return ThemeStore::find(id) ? id : fallback;
    }

    void installConfigured() {
        readSystem();
        if (followsSystem()) {
            install(systemTheme(systemDark()));
        } else {
            std::string id = Json::text(Config::data(), "theme", FALLBACK);
            install(ThemeStore::find(id) ? id : FALLBACK);
        }
    }

    void setFollowSystem(bool on) {
        Config::data()["themeFollowSystem"] = on;
        Config::save();
        installConfigured();
    }

    void setSystemTheme(bool dark, const std::string& id) {
        if (!ThemeStore::find(id)) {
            return;
        }
        Config::data()[dark ? "themeDark" : "themeLight"] = id;
        Config::save();
        if (followsSystem() && dark == systemDark()) {
            install(id);
        }
    }

    const std::string& current() {
        return active;
    }

    void setUserAccent(uint32_t argb) {
        if (inputs.accent == argb) {
            return;
        }
        inputs.accent = argb;
        resolveNow();
    }

    uint32_t userAccent() {
        return inputs.accent;
    }

    void setImageSample(const ImageSample& sample) {
        if (inputs.image == sample) {
            return;
        }
        inputs.image = sample;
        resolveNow();
    }

    const std::vector<ThemeSetting>& settings() {
        return resolver.settings();
    }

    nlohmann::json settingValues() {
        return resolver.settingValues(inputs.settings);
    }

    void setSetting(const std::string& id, const nlohmann::json& value) {
        if (active.empty()) {
            return;
        }
        inputs.settings[id] = value;
        nlohmann::json& all = Config::data()["themeSettings"];
        if (!all.is_object()) {
            all = nlohmann::json::object();
        }
        all[active] = inputs.settings;
        Config::save();
        resolveNow();
    }

    void commit() {
        auto now = std::chrono::steady_clock::now();
        double step = std::min(0.1, std::chrono::duration<double>(now - lastTick).count());
        lastTick = now;
        if (ticking) {
            clock += step;
            double rate = resolver.scriptRate();
            if (rate > 0.0 && clock - lastScript >= 1.0 / rate) {
                lastScript = clock;
                inputs.time = clock;
                resolveNow();
            }
        }
        if (loaded && now >= nextSystem) {
            SystemColors::State before = inputs.system;
            readSystem();
            if (!(before == inputs.system)) {
                bool dark = systemDark();
                if (followsSystem() && dark != resolvedDark) {
                    install(systemTheme(dark));
                } else if (resolver.followsSystem() && dark != resolvedDark) {
                    install(active);
                } else {
                    resolveNow();
                }
            }
        }
        if (!dirty) {
            return;
        }
        dirty = false;
        UiTheme::apply(pending);
        ThemeStyle::apply(pendingStyle);
        ThemePaintSpec::apply(pendingPaints);
    }

    bool animated() {
        return loaded && (resolver.scriptRate() > 0.0 || resolver.paints().animated);
    }

    double time() {
        return clock;
    }

    const ThemeInputs& currentInputs() {
        return inputs;
    }

    ThemeFacts facts() {
        return resolver.facts();
    }

    bool accentPinned() {
        return resolver.accentPinned();
    }

    std::string accentPicker() {
        return resolver.accentPinned() ? std::string("none") : resolver.accentPicker();
    }

    bool effects() {
        return loaded && !pressFailed && resolver.hasPress();
    }

    std::optional<nlohmann::json> press(const nlohmann::json& event) {
        if (!effects()) {
            return std::nullopt;
        }
        std::string error;
        std::optional<nlohmann::json> output = resolver.press(event, error);
        if (!error.empty()) {
            pressFailed = true;
            notes.push_back("press()：" + error);
            return std::nullopt;
        }
        return output;
    }

    void reload() {
        if (!active.empty()) {
            install(active);
        }
    }

    double frameInterval(bool foreground, bool visible, double frameMs) {
        ticking = animated() && animationEnabled() && foreground && visible;
        if (!ticking) {
            return 0.0;
        }
        int fps = frameCap();
        return fps == 0 ? frameMs : std::max(frameMs, 1000.0 / fps);
    }

    bool animationEnabled() {
        return Json::boolean(Config::data(), "themeAnimation", true);
    }

    void setAnimationEnabled(bool on) {
        Config::data()["themeAnimation"] = on;
        Config::save();
    }

    int frameCap() {
        const nlohmann::json& doc = Config::data();
        auto it = doc.find("themeFrameCap");
        int fps = it != doc.end() && it->is_number_integer() ? it->get<int>() : 30;
        return fps == 0 ? 0 : std::clamp(fps, 15, 60);
    }

    void setFrameCap(int fps) {
        Config::data()["themeFrameCap"] = fps == 0 ? 0 : std::clamp(fps, 15, 60);
        Config::save();
    }

    const std::vector<std::string>& problems() {
        combined = notes;
        combined.insert(combined.end(), resolver.problems().begin(), resolver.problems().end());
        return combined;
    }
}
