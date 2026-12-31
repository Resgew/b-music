#pragma once

#include "ui/imgui/screens/settings/SettingsSpec.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/value/Values.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    constexpr float SELECT_W = 180.0f;
    constexpr float LABEL_GAP = 10.0f;
    constexpr float DEVICE_W = 250.0f;
    constexpr float WIDE_FIELD = 320.0f;
    constexpr float SIDE_W_MIN = 140.0f;
    constexpr float SIDE_W_MAX = 216.0f;
    constexpr float NAV_ITEM_H = 30.0f;
    constexpr float NAV_STEP = 32.0f;
    constexpr float SEARCH_H = 28.0f;
    constexpr float HOTKEY_LABEL_W = 136.0f;
    constexpr float HOTKEY_GAP = 8.0f;
    constexpr float HOTKEY_MIN_W = 110.0f;
    constexpr float HOTKEY_STATUS_W = 76.0f;
    constexpr float HOTKEY_STATUS_FROM = 540.0f;
    constexpr const char* HOTKEY_TAKEN = "热键被占用";

    float sideWidth();
    inline float mainX() {
        return Page::left() + sideWidth() + 14.0f;
    }
    inline float mainW() {
        return Page::right() - mainX();
    }

    bool select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked, float width);
    bool toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                bool blocked);
    bool action(const std::string& id, const std::string& text, int glyph, float rowY, bool blocked);
    void fontRow(const std::string& id, const std::string& label, int slot, float rowY, bool blocked);
    bool configFlag(const char* key, bool fallback);
    void setConfigFlag(const char* key, bool on);
    void qualitySelect(bool download, float y, bool blocked, float width);
    float afterLabel(const std::string& label);
    void note(const std::string& label, const std::string& text, float rowY, uint32_t color);
    void emptyState(const std::string& text, float top, float bottom);
    void requestRevealTools();
    void requestRevealLyricsTools();
    void openAccount(const std::string& revealLabel);
    void openGeneral(const std::string& revealLabel);

    std::vector<spec::Group> playbackGroups();
    std::vector<spec::Group> lyricsGroups();
    std::vector<spec::Group> playerGroups();
    std::vector<spec::Group> downloadsGroups();
    std::vector<spec::Group> appearanceGroups();
    std::vector<spec::Group> layoutGroups();
    void layoutBeforeRender(const std::vector<std::pair<std::string, float>>& offsets);
    std::vector<spec::Group> appModeGroups();
    std::vector<spec::Group> hotkeysGroups();
    std::vector<spec::Group> accountGroups();
    std::vector<spec::Group> generalGroups();
}
