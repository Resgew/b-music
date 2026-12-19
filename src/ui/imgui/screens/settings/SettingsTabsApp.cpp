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
#include "ui/imgui/screens/player/MiniPlayer.h"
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
#include <utility>
#include <vector>

namespace SettingsScreen::detail {

    namespace {
        using spec::Group;
        using spec::Row;
        using spec::RowKind;

        constexpr float TOOL_GRIP_W = 22.0f;
        constexpr float TOOL_ICON = 16.0f;
        constexpr float TOOL_DRAG_START = 4.0f;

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

            Page::label("恢复默认按钮", y);
            if (action("settings#resetTools", "恢复", Icon::REFRESH, y, blocked)) {
                PlayerTools::restore();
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
    }

    void requestRevealTools() {
        revealTools = true;
    }

    std::vector<Group> lookGroups() {
        return {
                {"look.interface",
                 "界面",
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
                                     "settings#sounds", "界面音效", [] { return Appearance::uiSounds(); },
                                     [](bool on) { Appearance::setUiSounds(on); }, "音效 声音 提示音 sound ui"),
                     };
                 }},
                {"look.playerBar",
                 "播放栏",
                 {},
                 playerBarRows,
                 [] { return 2 + (int) settingTools().size() + 1; },
                 [] {
                     std::vector<Row> meta = {
                             Row::custom("settings#bar", "播放栏样式", "播放栏 底部 悬浮 卡片 bar docked", {},
                                         RowKind::Select),
                             Row::custom("settings#barTint", "播放栏颜色跟随封面",
                                         "播放栏 颜色 封面 取色 tint cover", {}, RowKind::Toggle),
                     };
                     for (const PlayerTools::Entry& entry : settingTools()) {
                         meta.push_back(Row::custom("settings#tool#" + std::to_string((int) entry.tool),
                                                    PlayerTools::name(entry.tool), "播放栏 按钮 顺序 tool bar", {}));
                     }
                     meta.push_back(Row::custom("settings#resetTools", "恢复默认按钮", "播放栏 按钮 恢复 默认 tool reset",
                                                {}, RowKind::Action));
                     return meta;
                 }},
                {"look.themeMode",
                 "主题模式",
                 [] {
                     auto themeChoice = [](bool dark) {
                         std::string id = dark ? "settings#themeDark" : "settings#themeLight";
                         return [id, dark] {
                             std::vector<std::pair<std::string, std::string>> options;
                             for (const auto& theme : Appearance::themes()) {
                                 options.emplace_back(theme.key, theme.label);
                             }
                             return ModeBinding::mapped<std::string>(
                                     id, [dark] { return ThemeRuntime::systemTheme(dark); },
                                     [dark](const std::string& key) { ThemeRuntime::setSystemTheme(dark, key); },
                                     std::move(options));
                         };
                     };
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#themeFollowSystem", "主题跟随系统", ThemeRuntime::followsSystem,
                                     ThemeRuntime::setFollowSystem,
                                     "主题 跟随系统 深色 浅色 亮色 暗色 system theme"),
                             Row::select("settings#themeLight", "亮色主题", themeChoice(false), "亮色 浅色 主题 light theme",
                                         DEVICE_W, ThemeRuntime::followsSystem),
                             Row::select("settings#themeDark", "暗色主题", themeChoice(true), "暗色 深色 主题 dark theme",
                                         DEVICE_W, ThemeRuntime::followsSystem),
                     };
                 }},
                {"look.themeColor",
                 "主题配色",
                 [] {
                     return std::vector<Row>{
                             Row::custom(
                                     "settings#accent", "主题色", "主题色 强调色 配色 颜色 accent color swatch",
                                     [](float y, bool blocked) { accentRow(y, blocked); }, RowKind::Color),
                     };
                 }},
                {"look.themeSettings",
                 "主题设置",
                 [] {
                     std::vector<Row> rows;
                     for (const ThemeSetting& setting : ThemeRuntime::settings()) {
                         std::string label = setting.label.empty() ? setting.id : setting.label;
                         RowKind kind = RowKind::Custom;
                         if (setting.type == "toggle") {
                             kind = RowKind::Toggle;
                         } else if (setting.type == "select") {
                             kind = RowKind::Select;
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
                {"look.themeEffects",
                 "主题效果",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#themeAnimation", "主题动画",
                                     [] { return ThemeRuntime::animationEnabled(); },
                                     [](bool on) { ThemeRuntime::setAnimationEnabled(on); },
                                     "主题 动画 特效 animation"),
                             Row::custom("settings#themeShaders", "自定义着色器", "着色器 滤镜 效果 shader",
                                         [](float y, bool blocked) { shaderRow(y, blocked); }),
                     };
                 }},
                {"look.window",
                 "窗口",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#systemFrame", "使用系统窗口边框",
                                     [] { return Appearance::systemFrame(); },
                                     [](bool on) { Appearance::setSystemFrame(on); },
                                     "窗口 边框 标题栏 frame border"),
                             Row::toggle(
                                     "settings#rememberWindow", "记住窗口大小",
                                     [] { return Appearance::rememberWindow(); },
                                     [](bool on) { Appearance::setRememberWindow(on); },
                                     "窗口 大小 记忆 remember window"),
                     };
                 }},
                {"look.mini",
                 "迷你模式",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#miniLyrics", "显示滚动歌词", [] { return MiniPlayer::showLyrics(); },
                                     [](bool on) { MiniPlayer::setShowLyrics(on); },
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
                {"look.sidebar",
                 "侧栏",
                 [] {
                     std::vector<Row> rows;
                     rows.push_back(Row::toggle(
                             "settings#hideCommunity", "隐藏社区功能", [] { return Appearance::hideCommunity(); },
                             [](bool on) { Appearance::setHideCommunity(on); },
                             "社区 隐藏 动态 私信 侧栏 community hide"));
                     for (const auto& item : Appearance::sidebarItems()) {
                         std::string key = item.key;
                         rows.push_back(Row::toggle(
                                 "settings#sidebar#" + key, item.label,
                                 [key] { return Appearance::sidebarVisible(key); },
                                 [key](bool on) { Appearance::setSidebarVisible(key, on); },
                                 "侧栏 项目 导航 显示 隐藏 sidebar"));
                     }
                     return rows;
                 }},
        };
    }

    void lookBeforeRender(const std::vector<std::pair<std::string, float>>& offsets) {
        if (!revealTools) {
            return;
        }
        revealTools = false;
        for (const auto& [id, offset] : offsets) {
            if (id == "look.playerBar") {
                Page::scrollTo("settings#look", offset);
                return;
            }
        }
    }

    std::vector<Group> hotkeysGroups() {
        return {
                {"hotkeys.global",
                 "快捷键",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#globalHotkeys", "启用全局快捷键", [] { return Hotkeys::globalEnabled(); },
                                     [](bool on) { Hotkeys::setGlobalEnabled(on); },
                                     "全局 快捷键 热键 global hotkey", Hotkeys::globalSupported),
                             Row::custom(
                                     "settings#mediaHotkeys", "使用系统媒体快捷键",
                                     "媒体键 快捷键 系统 media keys",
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
                {"hotkeys.reset",
                 "恢复默认",
                 [] {
                     return std::vector<Row>{
                             Row::action(
                                     "settings#resetHotkeys", "恢复默认快捷键", "恢复", Icon::REFRESH,
                                     [] { Hotkeys::restoreDefaults(); },
                                     "恢复 默认 快捷键 热键 reset hotkeys"),
                     };
                 }},
        };
    }

    std::vector<Group> generalGroups() {
        return {
                {"general.system",
                 "系统集成",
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
                                     "settings#desktopIconProgress", "任务栏或程序坞显示播放进度",
                                     [] { return configFlag("desktopIconProgress", true); },
                                     [](bool on) { setConfigFlag("desktopIconProgress", on); },
                                     "任务栏 程序坞 进度 桌面 dock taskbar progress"),
                     };
                 }},
                {"general.network",
                 "网络",
                 [] {
                     return std::vector<Row>{
                             Row::toggle(
                                     "settings#systemProxy", "境外服务使用系统代理",
                                     [] { return ProxyHttp::enabled(); },
                                     [](bool on) { ProxyHttp::setEnabled(on); },
                                     "代理 网络 系统代理 境外 proxy network"),
                     };
                 }},
                {"general.data",
                 "数据",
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
