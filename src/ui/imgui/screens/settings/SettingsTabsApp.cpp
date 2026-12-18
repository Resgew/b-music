#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "app/system/Paths.h"
#include "app/system/Platform.h"
#include "app/system/ProxyHttp.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/PlayerTools.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/Segments.h"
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
#include <string_view>
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace {
        constexpr float TOOL_GRIP_W = 22.0f;
        constexpr float TOOL_ICON = 16.0f;
        constexpr float TOOL_DRAG_START = 4.0f;
        constexpr const char* THEME_TYPES[] = {"select", "slider", "color", "toggle"};

        struct ToolDrag {
            int press = -1;
            float pressY = 0.0f;
            bool active = false;
            int from = 0;
            float grab = 0.0f;
        };

        ToolDrag toolDrag;
        bool revealTools = false;

        std::vector<PlayerTools::Entry> settingTools() {
            std::vector<PlayerTools::Entry> out;
            for (const PlayerTools::Entry& entry : PlayerTools::entries()) {
                if (PlayerTools::supported(entry.tool)) {
                    out.push_back(entry);
                }
            }
            return out;
        }

        const std::vector<Segments::Item>& placeItems() {
            static const std::vector<Segments::Item> items = {{(int) PlayerTools::Place::Bar, "显示"},
                                                              {(int) PlayerTools::Place::Fold, "折叠"},
                                                              {(int) PlayerTools::Place::Hidden, "隐藏"}};
            return items;
        }

        float toolGrabWidth() {
            return std::max(0.0f, Page::controlRight() - Segments::width(placeItems()) - 12.0f - Page::columnLeft());
        }

        void toolRow(const PlayerTools::Entry& entry, float y, bool blocked, bool lifted, bool hovered) {
            if (!lifted && Page::revealRow(PlayerTools::name(entry.tool), y)) {
                return;
            }
            float x = Page::columnLeft();
            float cy = y + Page::ROW_H * 0.5f;
            if (lifted) {
                UiRender::roundRect(x, y, Page::columnWidth(), Page::ROW_H, Page::CARD_RADIUS,
                                    UiTheme::surfaceRaised());
                UiRender::outline(x, y, Page::columnWidth(), Page::ROW_H, Page::CARD_RADIUS,
                                  UiTheme::border(UiTheme::outlineSoft()));
            }
            uint32_t grip = lifted || hovered ? UiTheme::textSecondary() : UiTheme::textFaint();
            UiWidgets::icon(Ui::glyph(Icon::GRIP), x + 16.0f + 6.0f, cy, grip, 12.0f);
            float iconX = x + 16.0f + TOOL_GRIP_W + TOOL_ICON * 0.5f;
            SvgIcon::draw((SvgIcon::Shape) PlayerTools::shape(entry.tool), iconX, cy, TOOL_ICON,
                          UiTheme::textSecondary());
            UiRender::textY(PlayerTools::name(entry.tool), iconX + TOOL_ICON * 0.5f + 10.0f, y, Page::ROW_H,
                            UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float segW = Segments::width(placeItems());
            int place = Segments::draw("settings#tool#" + std::to_string((int) entry.tool), (int) entry.place,
                                       placeItems(), Page::controlRight() - segW,
                                       y + (Page::ROW_H - Segments::HEIGHT) * 0.5f, blocked || lifted);
            if (place != (int) entry.place) {
                PlayerTools::place(entry.tool, (PlayerTools::Place) place);
            }
        }

        void toolRows(float y, bool blocked) {
            std::vector<PlayerTools::Entry> tools = settingTools();
            int count = (int) tools.size();
            float x = Page::columnLeft();
            float grabW = toolGrabWidth();
            if (!toolDrag.active) {
                if (!blocked && NewUi::pendingClick && !NewUi::clickConsumed) {
                    int index = (int) std::floor((NewUi::mouseY - y) / Page::ROW_H);
                    if (index >= 0 && index < count &&
                        NewUi::hit(x, y + (float) index * Page::ROW_H, grabW, Page::ROW_H)) {
                        toolDrag.press = index;
                        toolDrag.pressY = NewUi::mouseY;
                    }
                }
                if (!NewUi::mouseDown && !NewUi::pendingClick) {
                    toolDrag.press = -1;
                }
                if (toolDrag.press >= 0 && toolDrag.press < count && NewUi::mouseDown && !NewUi::touchDown() &&
                    std::fabs(NewUi::mouseY - toolDrag.pressY) > TOOL_DRAG_START) {
                    toolDrag.active = true;
                    toolDrag.from = toolDrag.press;
                    toolDrag.grab = toolDrag.pressY - (y + (float) toolDrag.from * Page::ROW_H);
                }
            }
            if (!toolDrag.active || count < 2) {
                toolDrag.active = false;
                for (int i = 0; i < count; i++) {
                    float rowY = y + (float) i * Page::ROW_H;
                    bool hovered = !blocked && NewUi::hit(x, rowY, grabW, Page::ROW_H);
                    if (hovered) {
                        UiCursor::hand();
                    }
                    toolRow(tools[(size_t) i], rowY, blocked, false, hovered);
                }
                return;
            }
            int from = std::min(toolDrag.from, count - 1);
            float dragY = std::clamp(NewUi::mouseY - toolDrag.grab, y, y + (float) (count - 1) * Page::ROW_H);
            int to = std::clamp((int) std::lround((dragY - y) / Page::ROW_H), 0, count - 1);
            for (int i = 0; i < count; i++) {
                if (i == from) {
                    continue;
                }
                int slot = i;
                if (from < to && i > from && i <= to) {
                    slot = i - 1;
                } else if (from > to && i >= to && i < from) {
                    slot = i + 1;
                }
                toolRow(tools[(size_t) i], y + (float) slot * Page::ROW_H, true, false, false);
            }
            toolRow(tools[(size_t) from], dragY, true, true, true);
            UiCursor::hand();
            if (!NewUi::mouseDown) {
                toolDrag = ToolDrag();
                if (to != from) {
                    PlayerTools::move(tools[(size_t) from].tool, tools[(size_t) to].tool);
                }
            }
        }

        void toolResetRows(float y, bool blocked) {
            Page::label("恢复默认按钮", y);
            if (action("settings#resetTools", "恢复", Icon::REFRESH, y, blocked)) {
                PlayerTools::restore();
            }
        }

        void interfaceRows(float y, bool blocked) {
            Page::label("界面缩放", y);
            std::vector<std::pair<int, std::string>> zooms;
            for (int percent : Appearance::zooms()) {
                zooms.emplace_back(percent, std::to_string(percent) + "%");
            }
            select("settings#zoom",
                   ModeBinding::mapped<int>(
                           "settings#zoom", [] { return Appearance::zoom(); },
                           [](int percent) { Appearance::setZoom(percent); }, std::move(zooms)),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("界面字体大小", y);
            std::vector<std::pair<int, std::string>> scales;
            for (int percent : {90, 95, 100, 105, 110, 115}) {
                scales.emplace_back(percent, std::to_string(percent) + "%");
            }
            select("settings#themeFontScale",
                   ModeBinding::mapped<int>(
                           "settings#themeFontScale",
                           [] { return (int) std::lround(ThemeFonts::userScale() * 100.0f); },
                           [](int percent) { ThemeFonts::setUserScale((float) percent / 100.0f); }, std::move(scales)),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("动画帧率", y);
            select("settings#themeFrameCap",
                   ModeBinding::mapped<int>(
                           "settings#themeFrameCap", [] { return ThemeRuntime::frameCap(); },
                           [](int fps) { ThemeRuntime::setFrameCap(fps); },
                           {{0, "跟随屏幕刷新率"}, {60, "60 FPS"}, {30, "30 FPS"}, {24, "24 FPS"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("界面音效", y);
            toggle(
                    "settings#sounds", [] { return Appearance::uiSounds(); },
                    [](bool on) { Appearance::setUiSounds(on); }, y, blocked);
        }

        void playerBarRows(float y, bool blocked) {
            Page::label("播放栏样式", y);
            select("settings#bar",
                   ModeBinding::mapped<bool>(
                           "settings#bar", [] { return PlayerBar::docked(); },
                           [](bool docked) { PlayerBar::setDocked(docked); },
                           {{true, "贴在底部"}, {false, "悬浮卡片"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("播放栏颜色跟随封面", y);
            toggle(
                    "settings#barTint", [] { return PlayerBar::coverTint(); },
                    [](bool on) { PlayerBar::setCoverTint(on); }, y, blocked);
            y += Page::ROW_H;

            toolRows(y, blocked);
            y += (float) settingTools().size() * Page::ROW_H;

            toolResetRows(y, blocked);
        }

        void systemThemeRows(float y, bool blocked) {
            bool enabled = ThemeRuntime::followsSystem();
            Page::label("主题跟随系统", y);
            toggle("settings#themeFollowSystem", ThemeRuntime::followsSystem, ThemeRuntime::setFollowSystem, y, blocked);
            if (!enabled) {
                return;
            }
            std::vector<std::pair<std::string, std::string>> options;
            for (const auto& theme : Appearance::themes()) {
                options.emplace_back(theme.key, theme.label);
            }
            for (bool dark : {false, true}) {
                y += Page::ROW_H;
                Page::label(dark ? "暗色主题" : "亮色主题", y);
                std::string id = dark ? "settings#themeDark" : "settings#themeLight";
                select(id,
                       ModeBinding::mapped<std::string>(
                               id, [dark] { return ThemeRuntime::systemTheme(dark); },
                               [dark](const std::string& key) { ThemeRuntime::setSystemTheme(dark, key); }, options),
                       y, blocked, DEVICE_W);
            }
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

        void themeSettingRows(float y, bool blocked) {
            for (const char* type : THEME_TYPES) {
                int rows = ThemeManager::settingCount(type);
                if (rows <= 0) {
                    continue;
                }
                ThemeManager::settingRows(type, mainX(), mainW(), y, blocked);
                y += (float) rows * Page::ROW_H;
            }
        }

        void themeEffectRows(float y, bool blocked) {
            Page::label("主题动画", y);
            toggle(
                    "settings#themeAnimation", [] { return ThemeRuntime::animationEnabled(); },
                    [](bool on) { ThemeRuntime::setAnimationEnabled(on); }, y, blocked);
            y += Page::ROW_H;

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

        void windowRows(float y, bool blocked) {
            Page::label("使用系统窗口边框", y);
            toggle(
                    "settings#systemFrame", [] { return Appearance::systemFrame(); },
                    [](bool on) { Appearance::setSystemFrame(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("记住窗口大小", y);
            toggle(
                    "settings#rememberWindow", [] { return Appearance::rememberWindow(); },
                    [](bool on) { Appearance::setRememberWindow(on); }, y, blocked);
        }

        void sidebarRows(float y, bool blocked) {
            Page::label("隐藏社区功能", y);
            toggle(
                    "settings#hideCommunity", [] { return Appearance::hideCommunity(); },
                    [](bool on) { Appearance::setHideCommunity(on); }, y, blocked);
            y += Page::ROW_H;

            for (const auto& item : Appearance::sidebarItems()) {
                Page::label(item.label, y);
                std::string key = item.key;
                toggle("settings#sidebar#" + key, [key] { return Appearance::sidebarVisible(key); },
                       [key](bool on) { Appearance::setSidebarVisible(key, on); }, y, blocked);
                y += Page::ROW_H;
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

        void globalHotkeyRows(float y, bool blocked) {
            Page::label("启用全局快捷键", y);
            toggle(
                    "settings#globalHotkeys", [] { return Hotkeys::globalEnabled(); },
                    [](bool on) { Hotkeys::setGlobalEnabled(on); }, y, blocked);
            y += Page::ROW_H;

            const std::string mediaLabel = "使用系统媒体快捷键";
            Page::label(mediaLabel, y);
            if (Hotkeys::mediaTaken()) {
                note(mediaLabel, "部分按键被其他程序占用", y, UiTheme::danger());
            }
            toggle(
                    "settings#mediaHotkeys", [] { return Hotkeys::mediaEnabled(); },
                    [](bool on) { Hotkeys::setMediaEnabled(on); }, y, blocked);
        }

        void resetHotkeyRows(float y, bool blocked) {
            Page::label("恢复默认快捷键", y);
            if (action("settings#resetHotkeys", "恢复", Icon::REFRESH, y, blocked)) {
                Hotkeys::restoreDefaults();
            }
        }

        void systemRows(float y, bool blocked) {
            if (Appearance::traySupported()) {
                Page::label("关闭窗口时", y);
                select("settings#closeAction",
                       ModeBinding::mapped<bool>(
                               "settings#closeAction", [] { return Appearance::closeToTray(); },
                               [](bool on) { Appearance::setCloseToTray(on); },
                               {{false, "退出"}, {true, "最小化到托盘"}}),
                       y, blocked);
                y += Page::ROW_H;
            }

            Page::label("任务栏或程序坞显示播放进度", y);
            toggle("settings#desktopIconProgress", [] { return configFlag("desktopIconProgress", true); },
                   [](bool on) { setConfigFlag("desktopIconProgress", on); }, y, blocked);
        }

        void appRows(float y, bool blocked) {
            Page::label("境外服务使用系统代理", y);
            toggle(
                    "settings#systemProxy", [] { return ProxyHttp::enabled(); },
                    [](bool on) { ProxyHttp::setEnabled(on); }, y, blocked);
        }

        void dataRows(float y, bool blocked) {
            Page::label("数据文件夹", y);
            if (action("settings#dataFolder", "打开", Icon::FOLDER_OPEN, y, blocked)) {
                Platform::open(Paths::dataDirectory());
            }
        }
    }

    void requestRevealTools() {
        revealTools = true;
    }

    void drawLook(bool covered) {
        std::vector<Group> groups = {
                {"look.interface", "界面", 4, interfaceRows},
                {"look.playerBar", "播放栏", 2 + (int) settingTools().size() + 1, playerBarRows},
                {"look.themeMode", "主题模式", ThemeRuntime::followsSystem() ? 3 : 1, systemThemeRows},
                {"look.themeColor", "主题配色", 1, accentRow},
        };
        int themeRows = 0;
        for (const char* type : THEME_TYPES) {
            themeRows += ThemeManager::settingCount(type);
        }
        if (themeRows > 0) {
            groups.push_back({"look.themeSettings", "主题设置", themeRows, themeSettingRows});
        }
        groups.push_back({"look.themeEffects", "主题效果", 2, themeEffectRows});
        groups.push_back({"look.window", "窗口", 2, windowRows});
        groups.push_back({"look.sidebar", "侧栏", 1 + (int) Appearance::sidebarItems().size(), sidebarRows});

        if (revealTools) {
            revealTools = false;
            float offset = 0.0f;
            for (const Group& group : groups) {
                if (std::string_view(group.id) == "look.playerBar") {
                    break;
                }
                offset += (group.caption != nullptr ? Page::CAPTION_H : 0.0f) + (float) group.rows * Page::ROW_H +
                        Page::GAP;
            }
            Page::scrollTo("settings#look", offset);
        }
        groupPage("settings#look", covered, groups);
    }

    void drawHotkeys(bool covered) {
        if (!Hotkeys::globalSupported()) {
            groupPage("settings#hotkeys", covered,
                      {{"hotkeys.keys", "按键", Hotkeys::ACTION_COUNT, hotkeyRows},
                       {"hotkeys.reset", "恢复默认", 1, resetHotkeyRows}});
            return;
        }
        groupPage("settings#hotkeys", covered,
                  {{"hotkeys.global", "快捷键", 2, globalHotkeyRows},
                   {"hotkeys.keys", "按键", Hotkeys::ACTION_COUNT + 1, hotkeyRows},
                   {"hotkeys.reset", "恢复默认", 1, resetHotkeyRows}});
    }

    void drawGeneral(bool covered) {
        groupPage("settings#general", covered,
                  {{"general.system", "系统集成", Appearance::traySupported() ? 2 : 1, systemRows},
                   {"general.network", "网络", 1, appRows},
                   {"general.data", "数据", 1, dataRows}});
    }
}
