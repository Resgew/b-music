#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "app/music/Checkin.h"
#include "app/music/MusicApi.h"
#include "app/player/Player.h"
#include "app/system/Paths.h"
#include "app/system/Platform.h"
#include "app/system/ProxyHttp.h"
#include "app/system/Text.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsTools.h"
#include "ui/imgui/screens/player/MiniLyrics.h"
#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/PlayerTools.h"
#include "ui/imgui/screens/search/SearchOverlay.h"
#include "ui/imgui/screens/settings/FontPicker.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/ShortcutWidget.h"
#include "ui/imgui/widget/SwatchWidget.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace {
        using spec::Group;
        using spec::Row;
        using spec::RowKind;

        constexpr int LIST_ROWS = 10;
        constexpr float PLACE_H = 22.0f;
        constexpr float PLACE_PAD = 7.0f;
        constexpr const char* PLACE_NAMES[] = {"显示", "折叠", "隐藏"};
        constexpr const char* TOOLS_ID = "settings#playerTools";
        constexpr const char* LYRICS_TOOLS_ID = "settings#lyricsTools";

#if defined(__APPLE__)
        constexpr const char* MINI_HIDE_LABEL = "隐藏程序坞图标";
        constexpr const char* MINI_HIDE_HINT = "迷你模式下不在程序坞显示，菜单栏和 Cmd+Tab 里也没有";
#elif defined(_WIN32)
        constexpr const char* MINI_HIDE_LABEL = "隐藏任务栏图标";
        constexpr const char* MINI_HIDE_HINT = "迷你模式下不在任务栏显示，Alt+Tab 里也没有";
#else
        constexpr const char* MINI_HIDE_LABEL = "隐藏任务栏图标";
        constexpr const char* MINI_HIDE_HINT = "迷你模式下不在任务栏显示";
#endif

        bool revealTools = false;
        bool openTools = false;
        bool revealLyricsTools = false;
        bool openLyricsTools = false;

        std::vector<PlayerTools::Entry> settingTools() {
            std::vector<PlayerTools::Entry> out;
            for (const PlayerTools::Entry& entry : PlayerTools::entries()) {
                if (PlayerTools::supported(entry.tool)) {
                    out.push_back(entry);
                }
            }
            return out;
        }

        std::vector<LyricsTools::Entry> settingLyricsTools() {
            std::vector<LyricsTools::Entry> out;
            for (const LyricsTools::Entry& entry : LyricsTools::entries()) {
                if (LyricsTools::supported(entry.tool)) {
                    out.push_back(entry);
                }
            }
            return out;
        }

        float placeWidth(int place) {
            return UiFont::width(PLACE_NAMES[place], UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + PLACE_PAD * 2.0f;
        }

        float placeControlWidth() {
            return placeWidth(0) + placeWidth(1) + placeWidth(2) + 4.0f;
        }

        void paintPlaceControl(int currentPlace, float x, float y, float h, bool blocked,
                               const std::function<void(int)>& onSelect) {
            float top = y + (h - PLACE_H) * 0.5f;
            UiRender::roundRect(x, top, placeControlWidth(), PLACE_H, 7.0f, UiTheme::surfaceRaised());
            float cursor = x + 2.0f;
            for (int i = 0; i < 3; i++) {
                float w = placeWidth(i);
                bool active = i == currentPlace;
                bool hovered = !blocked && NewUi::hit(cursor, top, w, PLACE_H);
                if (active) {
                    UiRender::roundRect(cursor, top + 2.0f, w, PLACE_H - 4.0f, 5.0f, UiTheme::surface());
                    UiRender::outline(cursor, top + 2.0f, w, PLACE_H - 4.0f, 5.0f,
                                      UiTheme::border(UiTheme::outlineSoft()));
                }
                UiRender::textY(PLACE_NAMES[i], cursor + PLACE_PAD, top, PLACE_H,
                                active            ? UiTheme::textPrimary()
                                        : hovered ? UiTheme::textSecondary()
                                                  : UiTheme::textMuted(),
                                UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                if (hovered) {
                    UiCursor::hand();
                }
                if (!blocked && NewUi::click(cursor, top, w, PLACE_H) && !active) {
                    UiSound::request(UiSound::TICK);
                    onSelect(i);
                }
                cursor += w;
            }
        }

        std::string countText(int shown, int folded, int hidden) {
            if (folded == 0 && hidden == 0) {
                return "全部显示";
            }
            std::string out;
            auto add = [&out](const char* name, int count) {
                if (count > 0) {
                    out += (out.empty() ? "" : "，") + std::string(name) + " " + std::to_string(count);
                }
            };
            add("显示", shown);
            add("折叠", folded);
            add("隐藏", hidden);
            return out;
        }

        struct ToolChoice final : Choice {
            ToolChoice() : Choice(TOOLS_ID) {}

            static PlayerTools::Entry entryOf(const std::string& option) {
                for (const PlayerTools::Entry& entry : settingTools()) {
                    if (option == PlayerTools::name(entry.tool)) {
                        return entry;
                    }
                }
                return {};
            }

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (const PlayerTools::Entry& entry : settingTools()) {
                    out.emplace_back(PlayerTools::name(entry.tool));
                }
                return out;
            }

            bool multi() override {
                return true;
            }

            std::string label() override {
                int counts[3] = {};
                for (const PlayerTools::Entry& entry : settingTools()) {
                    counts[(int) entry.place]++;
                }
                return countText(counts[0], counts[1], counts[2]);
            }

            uint32_t optionColor(const std::string& option, bool) override {
                return entryOf(option).place == PlayerTools::Place::Hidden ? UiTheme::textFaint()
                                                                           : UiTheme::textPrimary();
            }

            bool optionMark(const std::string&) override {
                return true;
            }

            void paintOptionMark(const std::string& option, float x, float y, float size) override {
                SvgIcon::draw((SvgIcon::Shape) PlayerTools::shape(entryOf(option).tool), x + size * 0.5f,
                              y + size * 0.5f, size, optionColor(option, false));
            }

            bool reorderable() override {
                return true;
            }

            void reorder(int from, int to) override {
                std::vector<PlayerTools::Entry> tools = settingTools();
                int count = (int) tools.size();
                if (from >= 0 && from < count && to >= 0 && to < count && from != to) {
                    PlayerTools::move(tools[(size_t) from].tool, tools[(size_t) to].tool);
                }
            }

            int visibleOptions() override {
                return LIST_ROWS;
            }

            float controlWidth() override {
                return placeControlWidth();
            }

            void paintControl(const std::string& option, float x, float y, float h, bool blocked) override {
                PlayerTools::Entry entry = entryOf(option);
                paintPlaceControl((int) entry.place, x, y, h, blocked,
                                  [tool = entry.tool](int place) { PlayerTools::place(tool, (PlayerTools::Place) place); });
            }
        };

        struct LyricsToolChoice final : Choice {
            LyricsToolChoice() : Choice(LYRICS_TOOLS_ID) {}

            static LyricsTools::Entry entryOf(const std::string& option) {
                for (const LyricsTools::Entry& entry : settingLyricsTools()) {
                    if (option == LyricsTools::name(entry.tool)) {
                        return entry;
                    }
                }
                return {};
            }

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (const LyricsTools::Entry& entry : settingLyricsTools()) {
                    out.emplace_back(LyricsTools::name(entry.tool));
                }
                return out;
            }

            bool multi() override {
                return true;
            }

            std::string label() override {
                int counts[3] = {};
                for (const LyricsTools::Entry& entry : settingLyricsTools()) {
                    counts[(int) entry.place]++;
                }
                return countText(counts[0], counts[1], counts[2]);
            }

            uint32_t optionColor(const std::string& option, bool) override {
                return entryOf(option).place == LyricsTools::Place::Hidden ? UiTheme::textFaint()
                                                                           : UiTheme::textPrimary();
            }

            bool optionMark(const std::string&) override {
                return true;
            }

            void paintOptionMark(const std::string& option, float x, float y, float size) override {
                SvgIcon::draw((SvgIcon::Shape) LyricsTools::shape(entryOf(option).tool), x + size * 0.5f,
                              y + size * 0.5f, size, optionColor(option, false));
            }

            bool reorderable() override {
                return true;
            }

            void reorder(int from, int to) override {
                std::vector<LyricsTools::Entry> tools = settingLyricsTools();
                int count = (int) tools.size();
                if (from >= 0 && from < count && to >= 0 && to < count && from != to) {
                    LyricsTools::move(tools[(size_t) from].tool, tools[(size_t) to].tool);
                }
            }

            int visibleOptions() override {
                return LIST_ROWS;
            }

            float controlWidth() override {
                return placeControlWidth();
            }

            void paintControl(const std::string& option, float x, float y, float h, bool blocked) override {
                LyricsTools::Entry entry = entryOf(option);
                paintPlaceControl((int) entry.place, x, y, h, blocked,
                                  [tool = entry.tool](int place) { LyricsTools::place(tool, (LyricsTools::Place) place); });
            }
        };

        struct SidebarChoice final : Choice {
            SidebarChoice() : Choice("settings#sidebar") {}

            static std::string keyOf(const std::string& option) {
                for (const auto& item : Appearance::sidebarItems()) {
                    if (option == item.label) {
                        return item.key;
                    }
                }
                return {};
            }

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (const auto& item : Appearance::sidebarItems()) {
                    out.emplace_back(item.label);
                }
                return out;
            }

            bool multi() override {
                return true;
            }

            bool selected(const std::string& option) override {
                return Appearance::sidebarVisible(keyOf(option));
            }

            void choose(const std::string& option) override {
                std::string key = keyOf(option);
                if (!key.empty()) {
                    Appearance::setSidebarVisible(key, !Appearance::sidebarVisible(key));
                }
            }

            std::string label() override {
                int shown = 0;
                int hidden = 0;
                for (const auto& item : Appearance::sidebarItems()) {
                    (Appearance::sidebarVisible(item.key) ? shown : hidden)++;
                }
                return countText(shown, 0, hidden);
            }

            std::string optionIcon(const std::string& option) override {
                for (const auto& item : Appearance::sidebarItems()) {
                    if (option == item.label) {
                        return Ui::glyph(item.glyph);
                    }
                }
                return {};
            }

            int visibleOptions() override {
                return LIST_ROWS;
            }

            bool filterable() override {
                return false;
            }
        };

        std::string optionWords(Choice& choice, const std::string& lead) {
            std::string out = lead;
            for (const std::string& option : choice.options()) {
                out += " " + option;
            }
            return out;
        }

        void playerToolsRow(float y, bool blocked, float width) {
            auto choice = std::make_shared<ToolChoice>();
            select(TOOLS_ID, choice, y, blocked, width);
            if (openTools && UiOverlays::isEmpty()) {
                openTools = false;
                NewUi::openChoice(choice, Page::controlRight() - width, y + Page::FIELD_Y, width, TOOLS_ID);
            }
        }

        void lyricsToolsRow(float y, bool blocked, float width) {
            auto choice = std::make_shared<LyricsToolChoice>();
            select(LYRICS_TOOLS_ID, choice, y, blocked, width);
            if (openLyricsTools && UiOverlays::isEmpty()) {
                openLyricsTools = false;
                NewUi::openChoice(choice, Page::controlRight() - width, y + Page::FIELD_Y, width, LYRICS_TOOLS_ID);
            }
        }

        void systemThemeRow(bool dark, float y, bool blocked, float width) {
            std::string id = dark ? "settings#themeDark" : "settings#themeLight";
            std::vector<std::pair<std::string, std::string>> options;
            for (const auto& theme : Appearance::themes()) {
                options.emplace_back(theme.key, theme.label);
            }
            select(id,
                   ModeBinding::mapped<std::string>(
                           id, [dark] { return ThemeRuntime::systemTheme(dark); },
                           [dark](const std::string& key) { ThemeRuntime::setSystemTheme(dark, key); },
                           std::move(options)),
                   y, blocked, width);
        }

        Row themeSelect(const ThemeSetting& setting, const std::string& label) {
            std::string id = "settings#themes#setting#" + setting.id;
            return Row::select(
                    id, label,
                    [id, name = setting.id, options = setting.options] {
                        return std::make_shared<ModeBinding>(
                                id,
                                [name] {
                                    nlohmann::json now = ThemeRuntime::settingValues();
                                    auto it = now.find(name);
                                    return it != now.end() && it->is_string() ? it->get<std::string>() : std::string();
                                },
                                [name](const std::string& picked) { ThemeRuntime::setSetting(name, picked); },
                                [options] { return options; });
                    },
                    "主题设置 theme " + setting.id);
        }

        void accentRow(float y, bool blocked) {
            Page::label("主题色", y);
            auto accent = Bind::color(
                    "settings#accent", [] { return Appearance::accent(); },
                    [](uint32_t argb) { Appearance::setAccent(argb); });
            accent->resetTo(Appearance::defaultAccent());
            std::string picker = ThemeRuntime::accentPicker();
            accent->opaque = true;
            accent->hueOnly = picker == "hue";
            bool locked = picker == "none";
            float swatchX = Page::controlRight() - 15.0f;
            float savedAlpha = UiRender::alphaMul;
            if (locked) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            SwatchWidget swatch(accent);
            swatch.swatchAt(swatchX, y + Page::SWATCH_Y)
                    .picker(swatchX - 214.0f - 12.0f, y + (accent->hueOnly ? 7.0f : -120.0f))
                    .hoverRing()
                    .block(blocked || locked);
            swatch.paint();
            UiRender::alphaMul = savedAlpha;
        }

        void pickBackground() {
#if defined(_WIN32)
            const std::vector<std::string> extensions = {"jpg", "jpeg", "png", "webp", "bmp"};
#else
            const std::vector<std::string> extensions = {"jpg", "jpeg", "png", "bmp"};
#endif
            FileDialog::openFiles("选择背景图片", {{"图片", extensions}}, false,
                                  [](const std::vector<std::filesystem::path>& files) {
                                      Background::setPath(Text::fromPath(files.front()));
                                      Appearance::setBackgroundImage(true);
                                  });
        }

        void backgroundRow(float y, bool blocked) {
            const std::string label = "背景图片";
            Page::label(label, y);
            const std::string choose = "选择";
            float chooseW = Page::buttonWidth(choose, Icon::IMAGE);
            float right = Page::controlRight() - chooseW;
            if (Page::button("settings#backgroundPick", choose, right, y + Page::FIELD_Y, chooseW, false, blocked,
                             Icon::IMAGE, Page::FIELD_H)) {
                pickBackground();
            }
            right -= 8.0f;
            std::string path = Background::path();
            if (!path.empty()) {
                right -= 28.0f;
                if (Page::iconButton("settings#backgroundClear", Icon::CLOSE, "移除图片", right,
                                     y + (Page::ROW_H - 28.0f) * 0.5f, blocked)) {
                    Background::setPath(std::string());
                }
                right -= 4.0f;
            }
            bool busy = Background::preparing();
            float room = std::max(0.0f, right - afterLabel(label) - (busy ? 24.0f : 0.0f));
            std::string name = !path.empty()   ? Text::fromPath(Text::toPath(path).filename())
                    : Background::themeImage() ? "主题自带的图片"
                                               : "未选择";
            name = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(name, right - nameW, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            if (busy) {
                Page::spinner(right - nameW - 16.0f, y + Page::ROW_H * 0.5f, 7.0f, UiTheme::accent());
            }
        }

        void backgroundBlurRow(float y, bool blocked) {
            constexpr float BAR_H = 4.0f;
            constexpr float RESET_SLOT = 32.0f;
            const std::string id = "settings#backgroundBlur";
            const std::string label = "背景模糊度";
            const float valueSlot = UiFont::width("100%", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float right = Page::controlRight();
            float room = std::max(0.0f, right - afterLabel(label) - valueSlot - 10.0f - RESET_SLOT);
            float trackW = std::min(SELECT_W, room);
            float trackX = right - trackW;
            float trackY = y + (Page::ROW_H - BAR_H) * 0.5f;
            float valueRight = trackX - 10.0f;
            float labelMax = std::max(0.0f, valueRight - valueSlot - RESET_SLOT - Page::labelX() - LABEL_GAP);
            Page::label(label, y, labelMax, blocked);

            if (Background::customBlur()) {
                float resetX = valueRight - valueSlot - 4.0f - 28.0f;
                if (Page::iconButton("settings#backgroundBlurReset", Icon::REFRESH, "恢复默认", resetX,
                                     y + (Page::ROW_H - 28.0f) * 0.5f, blocked)) {
                    Background::resetBlur();
                }
            }

            bool sliderHover = false;
            bool active = false;
            if (trackW >= 40.0f) {
                auto value = std::make_shared<NumberBinding>(
                        id, [] { return (double) Background::blur(); },
                        [](double picked) { Background::setBlur((int) std::lround(picked)); }, 0.0, 100.0, 1.0, "%");
                sliderHover = NewUi::compactSliderInput(id, value, trackX, trackY, trackW, blocked);
                active = id == NewUi::draggingSlider;
                float amount = (float) value->get() / 100.0f;
                UiWidgets::subSlider("subprop#" + id, trackX, trackY, trackW, amount, sliderHover, active,
                                     std::string());
                if (sliderHover || active) {
                    UiCursor::hand();
                }
            }

            const std::string valueText = std::to_string(Background::blur()) + "%";
            float textW = UiFont::width(valueText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            uint32_t valueColor = active ? UiTheme::textPrimary()
                    : sliderHover        ? UiTheme::textSecondary()
                                         : UiTheme::textMuted();
            UiRender::textY(valueText, valueRight - textW, y, Page::ROW_H, valueColor, UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        void shaderRow(float y, bool blocked) {
            Page::label("自定义着色器", y);
            if (!ThemeShaders::blocked()) {
                toggle(
                        "settings#themeShaders", [] { return ThemeShaders::enabled(); },
                        [](bool on) { ThemeShaders::setEnabled(on); }, y, blocked);
                return;
            }
            std::string text = "重新启用";
            float w = Page::buttonWidth(text, Icon::REFRESH);
            float x = Page::controlRight() - w;
            std::string status = "已暂停";
            UiRender::textY(status, x - 12.0f - UiFont::width(status, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL), y,
                            Page::ROW_H, UiTheme::warningInk(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (Page::button("settings#shaderUnblock", text, x, y + Page::FIELD_Y, w, false, blocked, Icon::REFRESH,
                             Page::FIELD_H)) {
                ThemeShaders::unblock();
            }
        }

        void shortcutField(Hotkeys::Action action, Hotkeys::Scope scope, float x, float rowY, float w, bool blocked) {
            std::shared_ptr<ShortcutValue> value = Hotkeys::value(action, scope);
            bool taken = scope == Hotkeys::Scope::Global && Hotkeys::taken(action);
            ShortcutWidget field(value->owner, value);
            field.conflict(taken).bounds(x, rowY + Page::FIELD_Y, w, Page::FIELD_H).block(blocked);
            field.paint();
            if (field.hovered()) {
                std::string hint = field.recording() ? "退格键清空，Esc 取消"
                        : taken                      ? "已被其他程序占用"
                                                     : "单击修改，右键恢复默认";
                Page::tooltip(hint, x, rowY + Page::FIELD_Y, w, Page::FIELD_H);
            }
        }

        void hotkeyRows(float y, bool blocked) {
            bool global = Hotkeys::globalSupported();
            bool globalOn = Hotkeys::globalEnabled();
            float inner = Page::controlRight() - mainX() - 16.0f;
            float statusW = global && mainW() >= HOTKEY_STATUS_FROM ? HOTKEY_STATUS_W : 0.0f;
            float room = inner - HOTKEY_LABEL_W - statusW;
            float fieldW = global ? std::clamp((room - HOTKEY_GAP) * 0.5f, HOTKEY_MIN_W, SELECT_W) : SELECT_W;
            float globalX = Page::controlRight() - statusW - fieldW;
            float windowX = global ? globalX - HOTKEY_GAP - fieldW : Page::controlRight() - fieldW;
            if (global) {
                UiRender::textY("功能说明", mainX() + 16.0f, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                Page::centredText("快捷键", windowX + fieldW * 0.5f, y, Page::ROW_H, UiTheme::textMuted(),
                                  UiWidgets::TEXT_CONTROL);
                Page::centredText("全局快捷键", globalX + fieldW * 0.5f, y, Page::ROW_H, UiTheme::textMuted(),
                                  UiWidgets::TEXT_CONTROL);
                y += Page::ROW_H;
            }
            for (int i = 0; i < Hotkeys::ACTION_COUNT; i++) {
                Hotkeys::Action action = (Hotkeys::Action) i;
                Page::label(Hotkeys::name(action), y);
                shortcutField(action, Hotkeys::Scope::Window, windowX, y, fieldW, blocked);
                if (global && Hotkeys::hasGlobal(action)) {
                    float savedAlpha = UiRender::alphaMul;
                    UiRender::alphaMul = globalOn ? savedAlpha : savedAlpha * 0.45f;
                    shortcutField(action, Hotkeys::Scope::Global, globalX, y, fieldW, blocked || !globalOn);
                    UiRender::alphaMul = savedAlpha;
                    if (statusW > 0.0f && Hotkeys::taken(action)) {
                        UiRender::textY(HOTKEY_TAKEN, globalX + fieldW + 10.0f, y, Page::ROW_H, UiTheme::danger(),
                                        UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    }
                }
                y += Page::ROW_H;
            }
        }

        void uiFontRow(float rowY, bool blocked) {
            Page::label("界面字体", rowY);
            const std::string choose = "选择";
            float w = Page::buttonWidth(choose);
            float x = Page::controlRight() - w;
            std::string text =
                    UiFont::fitEnd(ThemeFonts::userFontLabel(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, WIDE_FIELD);
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, x - 10.0f - textW, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (Page::button("settings#uiFont", choose, x, rowY + Page::FIELD_Y, w, false, blocked, 0, Page::FIELD_H)) {
                FontPicker::openUi();
            }
        }

        void desktopLyricsColorRow(float y, bool blocked) {
            static const auto played = Bind::color("settings#desktopPlayedColor", DesktopLyrics::playedColor,
                                                   DesktopLyrics::setPlayedColor);
            static const auto unplayed = Bind::color("settings#desktopUnplayedColor", DesktopLyrics::unplayedColor,
                                                     DesktopLyrics::setUnplayedColor);
            float right = Page::controlRight();
            auto swatch = [&](const std::string& label, const std::shared_ptr<ColorBinding>& color, uint32_t fallback) {
                color->resetTo(fallback);
                color->opaque = true;
                float x = right - 15.0f;
                float left = x - 8.0f - UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(label, left, y, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                SwatchWidget widget(color);
                widget.swatchAt(x, y + Page::SWATCH_Y)
                        .picker(x - 214.0f - 12.0f, y - 120.0f)
                        .hoverRing()
                        .block(blocked);
                widget.paint();
                UiRender::outline(x, y + Page::SWATCH_Y, 15.0f, 15.0f, 5.0f, UiTheme::border(UiTheme::outlineSoft()));
                right = left - 18.0f;
            };
            swatch("未播", unplayed, DesktopLyrics::defaultUnplayedColor());
            swatch("已播", played, DesktopLyrics::defaultPlayedColor());
            Page::label("桌面歌词颜色", y, std::max(0.0f, right - Page::labelX()), blocked);
        }
    }

    void requestRevealTools() {
        revealTools = true;
        openTools = false;
        revealLyricsTools = false;
        openLyricsTools = false;
    }

    void requestRevealLyricsTools() {
        revealLyricsTools = true;
        openLyricsTools = false;
        revealTools = false;
        openTools = false;
    }

    std::vector<Group> appearanceGroups() {
        return {
                {"appearance.mode", "配色",
                 [] {
                     return std::vector<Row>{
                             Row::customSelect(
                                     "settings#themeLight", "亮色主题", "亮色 浅色 主题 light theme",
                                     [](float y, bool blocked, float w) { systemThemeRow(false, y, blocked, w); },
                                     DEVICE_W, ThemeRuntime::followsSystem),
                             Row::customSelect(
                                     "settings#themeDark", "暗色主题", "暗色 深色 主题 dark theme",
                                     [](float y, bool blocked, float w) { systemThemeRow(true, y, blocked, w); },
                                     DEVICE_W, ThemeRuntime::followsSystem),
                             Row::custom(
                                     "settings#accent", "主题色", "主题色 强调色 配色 颜色 accent color swatch",
                                     [](float y, bool blocked) { accentRow(y, blocked); }, RowKind::Color),
                             Row::toggle("settings#themeFollowSystem", "主题跟随系统", ThemeRuntime::followsSystem,
                                         ThemeRuntime::setFollowSystem,
                                         "主题 跟随系统 深色 浅色 亮色 暗色 system theme"),
                     };
                 }},
                {"appearance.themeSettings", "主题设置",
                 [] {
                     std::vector<Row> rows;
                     for (const ThemeSetting& setting : ThemeRuntime::settings()) {
                         std::string label = setting.label.empty() ? setting.id : setting.label;
                         RowKind kind = RowKind::Custom;
                         if (setting.type == "toggle") {
                             kind = RowKind::Toggle;
                         } else if (setting.type == "select") {
                             rows.push_back(themeSelect(setting, label));
                             continue;
                         } else if (setting.type == "color") {
                             kind = RowKind::Color;
                         }
                         rows.push_back(Row::custom(
                                 "settings#themes#setting#" + setting.id, std::move(label),
                                 "主题设置 theme " + setting.id,
                                 [setting](float y, bool blocked) {
                                     ThemeManager::settingRow(setting, mainX(), mainW(), y, blocked);
                                 },
                                 kind));
                     }
                     return rows;
                 }},
                {"appearance.visual", "应用视觉",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#zoom", "界面缩放",
                                     [] {
                                         std::vector<std::pair<int, std::string>> zooms;
                                         for (int percent : Appearance::zooms()) {
                                             zooms.emplace_back(percent, std::to_string(percent) + "%");
                                         }
                                         return ModeBinding::mapped<int>(
                                                 "settings#zoom", [] { return Appearance::zoom(); },
                                                 [](int percent) { Appearance::setZoom(percent); }, std::move(zooms));
                                     },
                                     "缩放 比例 大小 DPI zoom scale"),
                             Row::custom(
                                     "settings#uiFont", "界面字体", "界面字体 字体 自定义字体 font ui",
                                     [](float y, bool blocked) { uiFontRow(y, blocked); }, RowKind::Select),
                             Row::select(
                                     "settings#themeFontScale", "界面字体大小",
                                     [] {
                                         std::vector<std::pair<int, std::string>> scales;
                                         for (int percent : {90, 95, 100, 105, 110, 115}) {
                                             scales.emplace_back(percent, std::to_string(percent) + "%");
                                         }
                                         return ModeBinding::mapped<int>(
                                                 "settings#themeFontScale",
                                                 [] { return (int) std::lround(ThemeFonts::userScale() * 100.0f); },
                                                 [](int percent) {
                                                     ThemeFonts::setUserScale((float) percent / 100.0f);
                                                 },
                                                 std::move(scales));
                                     },
                                     "主题字体大小 字体 字号 font scale"),
                             Row::custom("settings#backgroundFile", "背景图片",
                                         "背景 图片 壁纸 background wallpaper image", backgroundRow),
                             Row::custom("settings#backgroundBlur", "背景模糊度",
                                         "背景 模糊 模糊度 高斯模糊 毛玻璃 清晰 background blur frosted",
                                         backgroundBlurRow),
                             Row::toggle(
                                     "settings#background", "显示背景图片",
                                     [] { return Appearance::backgroundImage(); },
                                     [](bool on) { Appearance::setBackgroundImage(on); },
                                     "背景 图片 壁纸 background wallpaper image", Background::available),
                             Row::toggle(
                                     "settings#sounds", "界面音效", [] { return Appearance::uiSounds(); },
                                     [](bool on) { Appearance::setUiSounds(on); }, "音效 声音 提示音 sound ui"),
                             Row::link("settings#hideCommunityEntry", "隐藏社区功能",
                                       [] { openAccount("隐藏社区功能"); }),
                             Row::link("settings#systemFrameEntry", "使用系统窗口边框",
                                       [] { openGeneral("使用系统窗口边框"); }),
                     };
                 }},
                {"appearance.effects", "性能",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#themeFrameCap", "动画帧率",
                                     [] {
                                         return ModeBinding::mapped<int>(
                                                 "settings#themeFrameCap", [] { return ThemeRuntime::frameCap(); },
                                                 [](int fps) { ThemeRuntime::setFrameCap(fps); },
                                                 {{0, "跟随屏幕刷新率"},
                                                  {60, "60 FPS"},
                                                  {30, "30 FPS"},
                                                  {24, "24 FPS"}});
                                     },
                                     "帧率 FPS 刷新率 frame cap"),
                             Row::toggle(
                                     "settings#themeAnimation", "主题动画",
                                     [] { return ThemeRuntime::animationEnabled(); },
                                     [](bool on) { ThemeRuntime::setAnimationEnabled(on); },
                                     "主题 动画 特效 animation"),
                             Row::custom(
                                     "settings#themeShaders", "自定义着色器", "着色器 滤镜 效果 shader",
                                     [](float y, bool blocked) { shaderRow(y, blocked); }, RowKind::Toggle),
                     };
                 }},
        };
    }

    std::vector<Group> layoutGroups() {
        return {
                {"layout.playerBar", "播放栏",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#bar", "播放栏样式",
                                     [] {
                                         return ModeBinding::mapped<bool>(
                                                 "settings#bar", [] { return PlayerBar::docked(); },
                                                 [](bool docked) { PlayerBar::setDocked(docked); },
                                                 {{true, "贴在底部"}, {false, "悬浮卡片"}});
                                     },
                                     "底部 悬浮 卡片 bar docked"),
                             Row::customSelect(
                                     TOOLS_ID, "播放栏按钮",
                                     optionWords(*std::make_shared<ToolChoice>(), "顺序 显示 折叠 隐藏 tool bar"),
                                     playerToolsRow),
                             Row::toggle(
                                     "settings#playerToolsDisableDrag", "禁用播放栏拖拽排序",
                                     [] { return PlayerTools::dragDisabled(); },
                                     [](bool on) { PlayerTools::setDragDisabled(on); },
                                     "播放栏 按钮 拖拽 排序 锁定 禁用 drag reorder"),
                             Row::toggle(
                                     "settings#barTint", "播放栏颜色跟随封面", [] { return PlayerBar::coverTint(); },
                                     [](bool on) { PlayerBar::setCoverTint(on); }, "颜色 封面 取色 tint cover"),
                             Row::action(
                                     "settings#resetTools", "恢复默认播放栏按钮", "恢复", Icon::REFRESH,
                                     [] { PlayerTools::restore(); }, "顺序 tool reset"),
                     };
                 }},
                {"layout.lyricsPage", "正在播放页",
                 [] {
                     return std::vector<Row>{
                             Row::customSelect(
                                     LYRICS_TOOLS_ID, "快捷按钮",
                                     optionWords(*std::make_shared<LyricsToolChoice>(),
                                                 "正在播放页 播放页 歌词页 快捷 按钮 顺序 显示 折叠 隐藏 lyrics rail tool"),
                                     lyricsToolsRow),
                             Row::toggle(
                                     "settings#lyricsToolsDisableDrag", "禁用正在播放页拖拽排序",
                                     [] { return LyricsTools::dragDisabled(); },
                                     [](bool on) { LyricsTools::setDragDisabled(on); },
                                     "正在播放页 播放页 歌词页 快捷 按钮 拖拽 排序 锁定 禁用 drag reorder"),
                             Row::action(
                                     "settings#resetLyricsTools", "恢复默认快捷按钮", "恢复", Icon::REFRESH,
                                     [] { LyricsTools::restore(); },
                                     "正在播放页 播放页 歌词页 快捷 按钮 顺序 tool reset"),
                     };
                 }},
                {"layout.sidebar", "侧栏",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#sidebar", "侧栏项目", [] { return std::make_shared<SidebarChoice>(); },
                                     optionWords(*std::make_shared<SidebarChoice>(), "导航 显示 隐藏 sidebar")),
                     };
                 }},
        };
    }

    void layoutBeforeRender(const std::vector<std::pair<std::string, float>>& offsets) {
        std::string target;
        if (revealTools) {
            revealTools = false;
            openTools = true;
            target = "layout.playerBar";
        } else if (revealLyricsTools) {
            revealLyricsTools = false;
            openLyricsTools = true;
            target = "layout.lyricsPage";
        } else {
            return;
        }
        for (const auto& [id, offset] : offsets) {
            if (id == target) {
                Page::jumpTo("settings#layout", offset);
                return;
            }
        }
    }

    std::vector<Group> appModeGroups() {
        return {
                {"appMode.desktop", "桌面歌词",
                 [] {
                     if (!DesktopLyrics::supported()) {
                         return std::vector<Row>{};
                     }
                     return std::vector<Row>{
                             Row::select(
                                     "settings#desktopLines", "显示行数",
                                     [] {
                                         return ModeBinding::mapped<int>(
                                                 "settings#desktopLines", [] { return DesktopLyrics::lines(); },
                                                 [](int count) { DesktopLyrics::setLines(count); },
                                                 {{1, "1 句"}, {2, "2 句"}, {3, "3 句"}, {5, "5 句"}});
                                     },
                                     "行数 排版 desktop lyrics lines"),
                             Row::select(
                                     "settings#desktopAlign", "对齐方式",
                                     [] {
                                         return ModeBinding::mapped<int>(
                                                 "settings#desktopAlign", [] { return DesktopLyrics::align(); },
                                                 [](int value) { DesktopLyrics::setAlign(value); },
                                                 {{DesktopLyrics::ALIGN_LEFT, "左对齐"},
                                                  {DesktopLyrics::ALIGN_CENTER, "居中"},
                                                  {DesktopLyrics::ALIGN_RIGHT, "右对齐"}});
                                     },
                                     "对齐 左对齐 居中 右对齐 排版 desktop lyrics align"),
                             Row::font("settings#desktopFont", "桌面歌词字体", UiFont::LYRIC_DESKTOP,
                                       "字体 桌面歌词 font desktop"),
                             Row::custom("settings#desktopColor", "桌面歌词颜色",
                                         "桌面歌词 颜色 配色 已播 未播 高亮 color swatch desktop",
                                         desktopLyricsColorRow, RowKind::Color),
                             Row::toggle(
                                     "settings#desktopLyrics", "显示桌面歌词", [] { return DesktopLyrics::enabled(); },
                                     [](bool on) { DesktopLyrics::setEnabled(on); }, "开关 desktop lyrics"),
                             Row::toggle(
                                     "settings#desktopLocked", "锁定桌面歌词", [] { return DesktopLyrics::locked(); },
                                     [](bool on) { DesktopLyrics::setLocked(on); },
                                     "显示 锁定 穿透 desktop lyrics lock"),
                             Row::toggle(
                                     "settings#desktopYield", "全屏时隐藏",
                                     [] { return DesktopLyrics::hiddenOnFullscreen(); },
                                     [](bool on) { DesktopLyrics::setHiddenOnFullscreen(on); },
                                     "显示 全屏 隐藏 desktop lyrics fullscreen hide"),
                     };
                 }},
                {"appMode.mini", "迷你模式",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#miniZoom", "迷你模式缩放",
                                     [] {
                                         std::vector<std::pair<int, std::string>> zooms = {{0, "跟随界面缩放"}};
                                         for (int percent : Appearance::zooms()) {
                                             zooms.emplace_back(percent, std::to_string(percent) + "%");
                                         }
                                         return ModeBinding::mapped<int>(
                                                 "settings#miniZoom", [] { return Appearance::miniZoom(); },
                                                 [](int percent) { Appearance::setMiniZoom(percent); },
                                                 std::move(zooms));
                                     },
                                     "迷你 缩放 比例 大小 mini player zoom scale"),
                             Row::toggle(
                                     "settings#miniCompact", "紧凑模式", [] { return MiniPlayer::compact(); },
                                     [](bool on) { MiniPlayer::setCompact(on); },
                                     "迷你 紧凑 横条 样式 mini player compact"),
                             Row::toggle(
                                     "settings#miniLyrics", "显示滚动歌词", [] { return MiniLyrics::enabled(); },
                                     [](bool on) { MiniLyrics::setEnabled(on); },
                                     "迷你 歌词 翻译 滚动 mini player lyrics"),
                             Row::custom(
                                     "settings#miniHideTaskbar", MINI_HIDE_LABEL,
                                     "迷你 任务栏 程序坞 隐藏 图标 mini taskbar dock",
                                     [](float y, bool blocked) {
                                         Page::label(MINI_HIDE_LABEL, y);
                                         if (toggle(
                                                     "settings#miniHideTaskbar",
                                                     [] { return MiniPlayer::hideFromTaskbar(); },
                                                     [](bool on) { MiniPlayer::setHideFromTaskbar(on); }, y, blocked)) {
                                             Page::tooltip(MINI_HIDE_HINT, mainX(), y, mainW(), Page::ROW_H);
                                         }
                                     },
                                     RowKind::Toggle, MiniPlayer::canHideFromTaskbar),
                     };
                 }},
        };
    }

    std::vector<Group> hotkeysGroups() {
        return {
                {"hotkeys.global", "快捷键",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#globalHotkeys", "启用全局快捷键",
                                     [] { return Hotkeys::globalEnabled(); },
                                     [](bool on) { Hotkeys::setGlobalEnabled(on); }, "全局 快捷键 热键 global hotkey",
                                     Hotkeys::globalSupported),
                             Row::custom(
                                     "settings#mediaHotkeys", "使用系统媒体快捷键", "媒体键 快捷键 系统 media keys",
                                     [](float y, bool blocked) {
                                         const std::string mediaLabel = "使用系统媒体快捷键";
                                         Page::label(mediaLabel, y);
                                         if (Hotkeys::mediaTaken()) {
                                             note(mediaLabel, "部分按键被其他程序占用", y, UiTheme::danger());
                                         }
                                         toggle(
                                                 "settings#mediaHotkeys", [] { return Hotkeys::mediaEnabled(); },
                                                 [](bool on) { Hotkeys::setMediaEnabled(on); }, y, blocked);
                                     },
                                     RowKind::Toggle, Hotkeys::globalSupported),
                     };
                 }},
                {"hotkeys.keys",
                 "按键",
                 {},
                 hotkeyRows,
                 [] { return Hotkeys::globalSupported() ? Hotkeys::ACTION_COUNT + 1 : Hotkeys::ACTION_COUNT; },
                 [] {
                     std::vector<Row> meta;
                     meta.reserve((size_t) Hotkeys::ACTION_COUNT);
                     for (int i = 0; i < Hotkeys::ACTION_COUNT; i++) {
                         Hotkeys::Action action = (Hotkeys::Action) i;
                         std::string keywords = "快捷键 热键 hotkey shortcut";
                         if (action == Hotkeys::Action::Window) {
                             keywords += " 显示/隐藏主窗口 最小化窗口";
                         } else if (action == Hotkeys::Action::Lyrics) {
                             keywords += " 打开/关闭桌面歌词 打开/关闭歌词";
                         }
                         meta.push_back(Row::custom("", Hotkeys::name(action), std::move(keywords), {}));
                     }
                     return meta;
                 }},
                {"hotkeys.reset", "恢复默认",
                 [] {
                     return std::vector<Row>{
                             Row::action(
                                     "settings#resetHotkeys", "恢复默认快捷键", "恢复", Icon::REFRESH,
                                     [] { Hotkeys::restoreDefaults(); }, "恢复 默认 快捷键 热键 reset hotkeys"),
                     };
                 }},
        };
    }

    std::vector<Group> accountGroups() {
        return {
                {"account.online", "在线服务",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#searchHot", "获取搜索热词与热搜榜",
                                     [] { return SearchOverlay::hotSearchEnabled(); },
                                     [](bool on) { SearchOverlay::setHotSearchEnabled(on); },
                                     "热搜 热词 搜索 推荐 hot search"),
                             Row::toggle(
                                     "settings#autoSign", "自动每日签到", [] { return Checkin::autoEnabled(); },
                                     [](bool on) { Checkin::setAuto(on); },
                                     "签到 自动签到 云贝 打卡 每日 账号 checkin sign auto"),
                             Row::toggle(
                                     "settings#hideCommunity", "隐藏社区功能",
                                     [] { return Appearance::hideCommunity(); },
                                     [](bool on) { Appearance::setHideCommunity(on); },
                                     "社区 隐藏 动态 私信 侧栏 绑定 社交 隐私 community hide"),
                     };
                 }},
                {"account.history", "听歌记录",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#playReport", "上报听歌记录", [] { return Player::playReport(); },
                                     [](bool on) { Player::setPlayReport(on); },
                                     "上报 听歌 记录 打卡 排行 网易云 scrobble report"),
                             Row::toggle(
                                     "settings#localHijackReport", "播放本地文件时上报听歌记录",
                                     [] { return Player::playReport() && Player::localHijackReport(); },
                                     [](bool on) { Player::setLocalHijackReport(on); },
                                     "本地 文件 听歌 记录 上报 打卡 排行 report", {}, Player::playReport),
                     };
                 }},
        };
    }

    std::vector<Group> generalGroups() {
        return {
                {"general.window", "系统集成",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#closeAction", "关闭窗口时",
                                     [] {
                                         return ModeBinding::mapped<bool>(
                                                 "settings#closeAction", [] { return Appearance::closeToTray(); },
                                                 [](bool on) { Appearance::setCloseToTray(on); },
                                                 {{false, "退出"}, {true, "最小化到托盘"}});
                                     },
                                     "关闭 窗口 托盘 退出 最小化 close tray", SELECT_W, Appearance::traySupported),
                             Row::toggle(
                                     "settings#systemFrame", "使用系统窗口边框",
                                     [] { return Appearance::systemFrame(); },
                                     [](bool on) { Appearance::setSystemFrame(on); }, "窗口 边框 标题栏 frame border"),
                             Row::toggle(
                                     "settings#rememberWindow", "记住窗口大小",
                                     [] { return Appearance::rememberWindow(); },
                                     [](bool on) { Appearance::setRememberWindow(on); },
                                     "窗口 大小 记忆 remember window"),
                             Row::toggle(
                                     "settings#desktopIconProgress", "任务栏或程序坞显示播放进度",
                                     [] { return configFlag("desktopIconProgress", true); },
                                     [](bool on) { setConfigFlag("desktopIconProgress", on); },
                                     "任务栏 程序坞 进度 桌面 dock taskbar progress"),
                     };
                 }},
                {"general.network", "网络",
                 [] {
                     return std::vector<Row>{
                             Row::select(
                                     "settings#apiChannel", "连接线路",
                                     [] {
                                         return ModeBinding::mapped<MusicApi::Channel>(
                                                 "settings#apiChannel", [] { return MusicApi::channel(); },
                                                 [](MusicApi::Channel value) { MusicApi::setChannel(value); },
                                                 {{MusicApi::Channel::Xeapi, "默认线路"},
                                                  {MusicApi::Channel::Eapi, "备用线路 1"},
                                                  {MusicApi::Channel::Weapi, "备用线路 2"}});
                                     },
                                     "线路 连接 网络 接口 通道 加密 xeapi eapi weapi api channel", DEVICE_W),
                             Row::toggle(
                                     "settings#systemProxy", "境外服务使用系统代理",
                                     [] { return ProxyHttp::enabled(); }, [](bool on) { ProxyHttp::setEnabled(on); },
                                     "代理 网络 系统代理 境外 proxy network"),
                     };
                 }},
                {"general.data", "数据",
                 [] {
                     return std::vector<Row>{
                             Row::action(
                                     "settings#dataFolder", "数据文件夹", "打开", Icon::FOLDER_OPEN,
                                     [] { Platform::open(Paths::dataDirectory()); },
                                     "数据 文件夹 配置 缓存 data folder"),
                     };
                 }},
        };
    }
}
