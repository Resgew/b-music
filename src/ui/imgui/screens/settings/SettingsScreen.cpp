#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "app/music/Account.h"
#include "app/music/Downloads.h"
#include "app/music/LocalMusic.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/Paths.h"
#include "app/system/Platform.h"
#include "app/system/ProxyHttp.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricFonts.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/PlayerTools.h"
#include "ui/imgui/screens/settings/AboutPage.h"
#include "ui/imgui/screens/settings/FontPicker.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/ShortcutWidget.h"
#include "ui/imgui/widget/SwatchWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace SettingsScreen {

    namespace {
        using Page::FIELD_H;

        constexpr float SELECT_W = 180.0f;
        constexpr float DEVICE_W = 250.0f;
        constexpr float WIDE_FIELD = 320.0f;
        constexpr float SIDE_W = 140.0f;
        constexpr float NAV_ITEM_H = 30.0f;
        constexpr float NAV_STEP = 32.0f;
        constexpr float GROUP_H = 18.0f;
        constexpr float GROUP_GAP = 12.0f;
        constexpr float HOTKEY_LABEL_W = 136.0f;
        constexpr float HOTKEY_GAP = 8.0f;
        constexpr float HOTKEY_MIN_W = 110.0f;
        constexpr float HOTKEY_STATUS_W = 76.0f;
        constexpr float HOTKEY_STATUS_FROM = 540.0f;
        constexpr const char* HOTKEY_TAKEN = "热键被占用";

        enum Section {
            SECTION_PLAYBACK,
            SECTION_LYRICS,
            SECTION_DESKTOP_LYRICS,
            SECTION_DOWNLOADS,
            SECTION_LOOK,
            SECTION_THEMES,
            SECTION_HOTKEYS,
            SECTION_GENERAL,
            SECTION_ABOUT
        };

        struct Tab {
            int section;
            int glyph;
            const char* label;
            const char* group;
        };

        const char* const GROUP_MUSIC = "音乐";
        const char* const GROUP_APP = "应用";

        const Tab TABS[] = {{SECTION_PLAYBACK, Icon::PLAY, "播放", GROUP_MUSIC},
                            {SECTION_LYRICS, Icon::LYRICS, "歌词", GROUP_MUSIC},
                            {SECTION_DESKTOP_LYRICS, Icon::MONITOR, "桌面歌词", GROUP_MUSIC},
                            {SECTION_DOWNLOADS, Icon::DOWNLOAD, "下载", GROUP_MUSIC},
                            {SECTION_LOOK, Icon::PALETTE, "外观", GROUP_APP},
                            {SECTION_THEMES, Icon::PAINTBRUSH, "主题", GROUP_APP},
                            {SECTION_HOTKEYS, Icon::KEYBOARD, "快捷键", GROUP_APP},
                            {SECTION_GENERAL, Icon::SETTINGS, "通用", GROUP_APP},
                            {SECTION_ABOUT, Icon::INFO, "关于", GROUP_APP}};

        PageTransition sections(SECTION_PLAYBACK);

        float mainX() {
            return Page::left() + SIDE_W + 14.0f;
        }

        float mainW() {
            return Page::right() - mainX();
        }

        bool select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked,
                    float width = SELECT_W) {
            SelectWidget widget(id, choice);
            widget.bounds(Page::controlRight() - width, rowY + Page::FIELD_Y, width, FIELD_H).block(blocked);
            bool showing = widget.showing();
            widget.paint();
            return !showing && widget.showing();
        }

        void toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                    bool blocked) {
            auto flag = std::make_shared<FlagBinding>(id, std::move(read), std::move(write));
            ToggleWidget widget(id, flag, true);
            widget.bounds(Page::controlRight() - 30.0f, rowY + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(mainX(), rowY, mainW(), Page::ROW_H)
                    .block(blocked);
            widget.paint();
        }

        bool action(const std::string& id, const std::string& text, int glyph, float rowY, bool blocked) {
            float w = Page::buttonWidth(text, glyph);
            return Page::button(id, text, Page::controlRight() - w, rowY + Page::FIELD_Y, w, false, blocked, glyph,
                                FIELD_H);
        }

        void fontRow(const std::string& id, int slot, float rowY, bool blocked) {
            const std::string choose = "选择";
            float w = Page::buttonWidth(choose);
            float x = Page::controlRight() - w;
            std::string text =
                    UiFont::fitEnd(LyricFonts::label(slot), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, WIDE_FIELD);
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, x - 10.0f - textW, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (Page::button(id, choose, x, rowY + Page::FIELD_Y, w, false, blocked, 0, FIELD_H)) {
                FontPicker::open(slot);
            }
        }

        bool configFlag(const char* key, bool fallback) {
            return Config::data().value(key, fallback);
        }

        void setConfigFlag(const char* key, bool on) {
            Config::data()[key] = on;
            Config::save();
        }

        struct QualityChoice final : Choice {
            bool download;

            explicit QualityChoice(bool download)
                : Choice(download ? "settings#downloadQuality" : "settings#quality"), download(download) {}

            const char* name(int value) const {
                return value == -1 ? "跟随播放音质" : Player::qualityName((Player::Quality) value);
            }

            std::vector<std::string> options() override {
                std::vector<std::string> out;
                for (int i = download ? -1 : 0; i < Player::QUALITY_COUNT; i++) {
                    out.emplace_back(name(i));
                }
                return out;
            }

            int index(const std::string& option) const {
                for (int i = download ? -1 : 0; i < Player::QUALITY_COUNT; i++) {
                    if (option == name(i)) {
                        return i;
                    }
                }
                return Player::QUALITY_COUNT;
            }

            std::string label() override {
                if (!download) {
                    return Player::qualityName(Player::quality());
                }
                int value = Json::integer(Config::data(), "downloadQuality", -1);
                return name(value >= 0 && value < Player::QUALITY_COUNT ? value : -1);
            }

            bool optionEnabled(const std::string& option) override {
                int value = index(option);
                if (value == Player::QUALITY_COUNT) {
                    return false;
                }
                if (value == -1) {
                    return true;
                }
                return Player::canSetQuality((Player::Quality) value);
            }

            bool selected(const std::string& option) override {
                return option == label() && optionEnabled(option);
            }

            uint32_t optionColor(const std::string& option, bool selected) override {
                return optionEnabled(option) ? Choice::optionColor(option, selected) : UiTheme::textFaint();
            }

            bool optionMark(const std::string&) override {
                return true;
            }

            void paintOptionMark(const std::string& option, float x, float y, float size) override {
                float cx = x + size * 0.5f;
                float cy = y + size * 0.5f;
                if (!optionEnabled(option)) {
                    SvgIcon::draw(SvgIcon::Shape::Lock, cx, cy, size, UiTheme::textFaint());
                } else if (selected(option)) {
                    UiWidgets::check(cx, cy, UiTheme::textPrimary());
                }
            }

            void choose(const std::string& option) override {
                if (!optionEnabled(option)) {
                    return;
                }
                int value = index(option);
                if (download) {
                    Config::data()["downloadQuality"] = value;
                    Config::save();
                } else {
                    Player::setQuality((Player::Quality) value);
                }
            }
        };

        void qualitySelect(bool download, float y, bool blocked, float width) {
            auto choice = std::make_shared<QualityChoice>(download);
            if (select(choice->owner, choice, y, blocked, width)) {
                Account::refreshQualityRights();
            }
        }

        struct Group {
            const char* caption;
            int rows;
            void (*paint)(float y, bool blocked);
        };

        void groupPage(const std::string& id, bool covered, const std::vector<Group>& groups) {
            float height = (float) (groups.size() - 1) * Page::GAP;
            for (const Group& group : groups) {
                height += (group.caption != nullptr ? Page::CAPTION_H : 0.0f) + (float) group.rows * Page::ROW_H;
            }
            Page::Scroll body(id, Page::top(), MainWindow::contentBottom() - MainWindow::contentInset() - 14.0f,
                              height);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            for (const Group& group : groups) {
                if (group.caption != nullptr) {
                    Page::caption(group.caption, y);
                    y += Page::CAPTION_H;
                }
                Page::card(y, group.rows);
                group.paint(y, blocked);
                y += (float) group.rows * Page::ROW_H + Page::GAP;
            }
            body.end();
        }

        void outputRows(float y, bool blocked) {
            Page::label("播放音质", y);
            qualitySelect(false, y, blocked, DEVICE_W);
            y += Page::ROW_H;

            Page::label("输出设备", y);
            std::vector<std::pair<std::string, std::string>> outputs = {{std::string(), "系统默认"}};
            for (const std::string& name : Player::outputDevices()) {
                outputs.emplace_back(name, name);
            }
            std::string active = Player::outputDevice();
            select("settings#output",
                   ModeBinding::mapped<std::string>(
                           "settings#output", [] { return Player::outputDevice(); },
                           [](const std::string& name) { Player::setOutputDevice(name); }, std::move(outputs),
                           active.empty() ? "系统默认" : active),
                   y, blocked, DEVICE_W);
        }

        void effectRows(float y, bool blocked) {
            Page::label("音乐淡入淡出", y);
            toggle("settings#fade", [] { return Player::fade(); }, [](bool on) { Player::setFade(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("音量平衡", y);
            toggle(
                    "settings#balance", [] { return Player::volumeBalance(); },
                    [](bool on) { Player::setVolumeBalance(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("智能过渡", y);
            toggle(
                    "settings#automix", [] { return Player::automix(); }, [](bool on) { Player::setAutomix(on); }, y,
                    blocked);
        }

        void controlRows(float y, bool blocked) {
            Page::label("上一曲默认行为", y);
            select("settings#previousAction",
                   ModeBinding::mapped<Player::PreviousAction>(
                           "settings#previousAction", [] { return Player::previousAction(); },
                           [](Player::PreviousAction value) { Player::setPreviousAction(value); },
                           {{Player::PreviousAction::Restart, "回到这一曲开头"},
                            {Player::PreviousAction::Previous, "直接播放上一曲"}}),
                   y, blocked, DEVICE_W);
        }

        void sourceRows(float y, bool blocked) {
            Page::label("无版权和试听歌曲使用其他音源", y);
            toggle(
                    "settings#unblock", [] { return Player::unblock(); }, [](bool on) { Player::setUnblock(on); }, y,
                    blocked);
            y += Page::ROW_H;
            Page::label("允许播放试听片段", y);
            toggle("settings#allowTrial", [] { return Player::allowTrial(); },
                   [](bool on) { Player::setAllowTrial(on); }, y, blocked);
        }

        float afterLabel(const std::string& label);

        void localPlaybackRows(float y, bool blocked) {
            Page::label("本地文件播放劫持", y);
            select("settings#localHijackMode",
                   ModeBinding::mapped<Player::LocalHijackMode>(
                           "settings#localHijackMode", [] { return Player::localHijackMode(); },
                           [](Player::LocalHijackMode value) { Player::setLocalHijackMode(value); },
                           {{Player::LocalHijackMode::Always,
                             Player::localHijackModeName(Player::LocalHijackMode::Always)},
                            {Player::LocalHijackMode::QualityMatch,
                             Player::localHijackModeName(Player::LocalHijackMode::QualityMatch)},
                            {Player::LocalHijackMode::FallbackOnly,
                             Player::localHijackModeName(Player::LocalHijackMode::FallbackOnly)},
                            {Player::LocalHijackMode::Off,
                             Player::localHijackModeName(Player::LocalHijackMode::Off)}}),
                   y, blocked, DEVICE_W);
            y += Page::ROW_H;

            Page::label("本地劫持时上报听歌记录", y);
            toggle(
                    "settings#localHijackReport", [] { return Player::localHijackReport(); },
                    [](bool on) { Player::setLocalHijackReport(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("自动同步网易云官方下载库", y);
            toggle(
                    "settings#localAutoSyncOfficial", [] { return LocalMusic::autoSyncOfficial(); },
                    [](bool on) { LocalMusic::setAutoSyncOfficial(on); }, y, blocked);
            y += Page::ROW_H;

            const std::string dirLabel = "官方下载目录";
            Page::label(dirLabel, y);
            auto officialDir = std::make_shared<TextBinding>(
                    "settings#localOfficialDir", [] { return LocalMusic::officialDownloadDir(); },
                    [](const std::string& text) { LocalMusic::setOfficialDownloadDir(text); },
                    "未指定，手动选择官方下载目录");
            officialDir->limit = 260;
            const std::string choose = "选择";
            float chooseW = Page::buttonWidth(choose, Icon::FOLDER_OPEN);
            float chooseX = Page::controlRight() - chooseW;
            if (Page::button("settings#chooseLocalOfficialDir", choose, chooseX, y + Page::FIELD_Y, chooseW, false,
                             blocked, Icon::FOLDER_OPEN, FIELD_H)) {
                FileDialog::openFolder("选择网易云官方下载目录", [](const std::vector<std::filesystem::path>& folders) {
                    if (!folders.empty()) {
                        std::u8string text = folders.front().u8string();
                        LocalMusic::setOfficialDownloadDir(std::string(text.begin(), text.end()));
                    }
                });
            }
            TextFieldWidget field(officialDir);
            float fieldRight = chooseX - 8.0f;
            float fieldW = std::clamp(fieldRight - afterLabel(dirLabel), 0.0f, WIDE_FIELD);
            float fieldX = fieldRight - fieldW;
            field.box(fieldX, y + Page::FIELD_Y, fieldW, FIELD_H)
                    .radius(7.0f)
                    .bounds(fieldX, y + Page::FIELD_Y, fieldW, FIELD_H)
                    .block(blocked);
            field.paint();
        }

        void roamRows(float y, bool blocked) {
            Page::label("漫游偏好", y);
            select("settings#roamTaste",
                   ModeBinding::mapped<Player::Taste>(
                           "settings#roamTaste", [] { return Player::taste(); },
                           [](Player::Taste value) { Player::setTaste(value); },
                           {{Player::Taste::Default, "默认"},
                            {Player::Taste::Familiar, "熟悉的歌"},
                            {Player::Taste::Explore, "没听过的歌"}}),
                   y, blocked, DEVICE_W);
        }

        void lyricSourceRows(float y, bool blocked) {
            Page::label("歌词优先来源", y);
            select("settings#lyricPriority",
                   ModeBinding::mapped<Lyrics::Priority>(
                           "settings#lyricPriority", [] { return Lyrics::priority(); },
                           [](Lyrics::Priority value) { Lyrics::setPriority(value); },
                           {{Lyrics::Priority::Amll, "AMLL-TTML 数据库"},
                            {Lyrics::Priority::Ncm, "网易云歌词"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("歌词简繁转换", y);
            select("settings#lyricScript",
                   ModeBinding::mapped<Lyrics::Script>(
                           "settings#lyricScript", [] { return Lyrics::script(); },
                           [](Lyrics::Script value) { Lyrics::setScript(value); },
                           {{Lyrics::Script::Original, "不转换"},
                            {Lyrics::Script::Simplified, "简体"},
                            {Lyrics::Script::Traditional, "繁体"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("歌词显示模式", y);
            select("settings#lyricMode",
                   ModeBinding::mapped<bool>(
                           "settings#lyricMode", [] { return LyricsView::motion(); },
                           [](bool on) { LyricsView::setMotion(on); }, {{false, "滚动"}, {true, "动态"}}),
                   y, blocked);
        }

        void lyricTextRows(float y, bool blocked) {
            Page::label("显示歌词翻译", y);
            toggle(
                    "settings#translation", [] { return configFlag("lyricTranslation", true); },
                    [](bool on) { setConfigFlag("lyricTranslation", on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("还原被打码的脏话", y);
            toggle(
                    "settings#fixFuck", [] { return configFlag("fixFuck", true); },
                    [](bool on) {
                        setConfigFlag("fixFuck", on);
                        Lyrics::reload();
                    },
                    y, blocked);
        }

        void progressRows(float y, bool blocked) {
            Page::label("任务栏或程序坞显示播放进度", y);
            toggle("settings#desktopIconProgress", [] { return configFlag("desktopIconProgress", true); },
                   [](bool on) { setConfigFlag("desktopIconProgress", on); }, y, blocked);
        }

        void lyricStyleRows(float y, bool blocked) {
            using namespace LyricsAppearance;
            Page::label("全屏播放器样式", y);
            select("settings#lyricPreset",
                   ModeBinding::mapped<Preset>("settings#lyricPreset", preset, apply,
                                               {{Preset::Classic, "经典样式"}, {Preset::Fluid, "流体样式"}}, "自定义"),
                   y, blocked);
            y += Page::ROW_H;
            Page::label("全屏背景", y);
            select("settings#lyricBackground",
                   ModeBinding::mapped<Background>(
                           "settings#lyricBackground", [] { return options().background; }, setBackground,
                           {{Background::Classic, "封面模糊"}, {Background::Fluid, "流体配色"},
                            {Background::Solid, "纯色"}}), y, blocked);
        }

        float effectRows(LyricsAppearance::Part part, float y, bool blocked) {
            for (const auto& effect : LyricsAppearance::effects) {
                if (effect.part != part) {
                    continue;
                }
                Page::label(effect.label, y);
                toggle(
                        std::string("settings#") + effect.key,
                        [effect] { return LyricsAppearance::options().*effect.value; },
                        [effect](bool on) { LyricsAppearance::setEffect(effect, on); }, y, blocked);
                y += Page::ROW_H;
            }
            return y;
        }

        void lyricLookRows(float y, bool blocked) {
            y = effectRows(LyricsAppearance::Part::Background, y, blocked);
            effectRows(LyricsAppearance::Part::Cover, y, blocked);
        }

        void lyricScrollRows(float y, bool blocked) {
            effectRows(LyricsAppearance::Part::Lyrics, y, blocked);
        }

        void lyricFontRows(float y, bool blocked) {
            Page::label("滚动歌词字体", y);
            fontRow("settings#scrollFont", UiFont::LYRIC_SCROLL, y, blocked);
            y += Page::ROW_H;

            Page::label("动态歌词字体", y);
            fontRow("settings#motionFont", UiFont::LYRIC_MOTION, y, blocked);
        }

        void desktopShowRows(float y, bool blocked) {
            Page::label("显示桌面歌词", y);
            toggle(
                    "settings#desktopLyrics", [] { return DesktopLyrics::enabled(); },
                    [](bool on) { DesktopLyrics::setEnabled(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("锁定桌面歌词", y);
            toggle(
                    "settings#desktopLocked", [] { return DesktopLyrics::locked(); },
                    [](bool on) { DesktopLyrics::setLocked(on); }, y, blocked);
            y += Page::ROW_H;

            Page::label("全屏时隐藏", y);
            toggle(
                    "settings#desktopYield", [] { return DesktopLyrics::hiddenOnFullscreen(); },
                    [](bool on) { DesktopLyrics::setHiddenOnFullscreen(on); }, y, blocked);
        }

        void desktopLayoutRows(float y, bool blocked) {
            Page::label("显示行数", y);
            select("settings#desktopLines",
                   ModeBinding::mapped<int>(
                           "settings#desktopLines", [] { return DesktopLyrics::lines(); },
                           [](int count) { DesktopLyrics::setLines(count); },
                           {{1, "1 句"}, {2, "2 句"}, {3, "3 句"}, {5, "5 句"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("对齐方式", y);
            select("settings#desktopAlign",
                   ModeBinding::mapped<int>(
                           "settings#desktopAlign", [] { return DesktopLyrics::align(); },
                           [](int value) { DesktopLyrics::setAlign(value); },
                           {{DesktopLyrics::ALIGN_LEFT, "左对齐"},
                            {DesktopLyrics::ALIGN_CENTER, "居中"},
                            {DesktopLyrics::ALIGN_RIGHT, "右对齐"}}),
                   y, blocked);
        }

        float afterLabel(const std::string& label) {
            return mainX() + 16.0f + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 10.0f;
        }

        void note(const std::string& label, const std::string& text, float rowY, uint32_t color) {
            float x = afterLabel(label);
            float room = Page::controlRight() - 40.0f - x;
            UiRender::textY(UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), x, rowY, Page::ROW_H,
                            color, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        }

        void shortcutField(Hotkeys::Action action, Hotkeys::Scope scope, float x, float rowY, float w, bool blocked) {
            std::shared_ptr<ShortcutValue> value = Hotkeys::value(action, scope);
            bool taken = scope == Hotkeys::Scope::Global && Hotkeys::taken(action);
            ShortcutWidget field(value->owner, value);
            field.conflict(taken).bounds(x, rowY + Page::FIELD_Y, w, FIELD_H).block(blocked);
            field.paint();
            if (field.hovered()) {
                std::string hint = field.recording() ? "退格键清空，Esc 取消"
                        : taken                      ? "已被其他程序占用"
                                                     : "单击修改，右键恢复默认";
                Page::tooltip(hint, x, rowY + Page::FIELD_Y, w, FIELD_H);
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

        std::string folderText() {
            std::u8string text = Downloads::folder().u8string();
            return std::string(text.begin(), text.end());
        }

        void folderRows(float y, bool blocked) {
            const std::string label = "下载位置";
            Page::label(label, y);
            auto folder = std::make_shared<TextBinding>(
                    "settings#folder", [] { return folderText(); },
                    [](const std::string& text) {
                        Config::data()["downloadFolder"] = text;
                        Config::save();
                    },
                    "音乐文件夹里的 B Music");
            folder->limit = 260;
            const std::string choose = "选择";
            float chooseW = Page::buttonWidth(choose, Icon::FOLDER_OPEN);
            float chooseX = Page::controlRight() - chooseW;
            if (Page::button("settings#chooseFolder", choose, chooseX, y + Page::FIELD_Y, chooseW, false, blocked,
                             Icon::FOLDER_OPEN, FIELD_H)) {
                FileDialog::openFolder("选择下载位置", [](const std::vector<std::filesystem::path>& folders) {
                    std::u8string text = folders.front().u8string();
                    Config::data()["downloadFolder"] = std::string(text.begin(), text.end());
                    Config::save();
                });
            }
            TextFieldWidget field(folder);
            float fieldRight = chooseX - 8.0f;
            float fieldW = std::clamp(fieldRight - afterLabel(label), 0.0f, WIDE_FIELD);
            float fieldX = fieldRight - fieldW;
            field.box(fieldX, y + Page::FIELD_Y, fieldW, FIELD_H)
                    .radius(7.0f)
                    .bounds(fieldX, y + Page::FIELD_Y, fieldW, FIELD_H)
                    .block(blocked);
            field.paint();
            y += Page::ROW_H;

            Page::label("打开下载文件夹", y);
            if (action("settings#openFolder", "打开", Icon::FOLDER_OPEN, y, blocked)) {
                Downloads::openFolder();
            }
            y += Page::ROW_H;

            Page::label("恢复默认位置", y);
            if (action("settings#resetFolder", "恢复", Icon::REFRESH, y, blocked)) {
                Config::data()["downloadFolder"] = std::string();
                Config::save();
            }
        }

        void fileRows(float y, bool blocked) {
            const std::string namingLabel = "音乐命名格式";
            float width = std::clamp(Page::controlRight() - afterLabel(namingLabel), 0.0f, SELECT_W);
            Page::label("下载音质", y);
            qualitySelect(true, y, blocked, width);
            y += Page::ROW_H;

            Page::label(namingLabel, y);
            select("settings#downloadNaming",
                   ModeBinding::mapped<Downloads::Naming>(
                           "settings#downloadNaming", [] { return Downloads::naming(); },
                           [](Downloads::Naming value) { Downloads::setNaming(value); },
                           {{Downloads::Naming::Title, "歌曲名"},
                            {Downloads::Naming::ArtistTitle, "歌手 - 歌曲名"},
                            {Downloads::Naming::TitleArtist, "歌曲名 - 歌手"}}),
                   y, blocked, width);
            y += Page::ROW_H;

            Page::label("文件分类", y);
            select("settings#downloadGrouping",
                   ModeBinding::mapped<Downloads::Grouping>(
                           "settings#downloadGrouping", [] { return Downloads::grouping(); },
                           [](Downloads::Grouping value) { Downloads::setGrouping(value); },
                           {{Downloads::Grouping::None, "关闭"},
                            {Downloads::Grouping::Artist, "按歌手分"},
                            {Downloads::Grouping::ArtistAlbum, "按歌手和专辑分"}}),
                   y, blocked, width);
        }

        void styleRows(float y, bool blocked) {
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

            Page::label("播放栏样式", y);
            select("settings#bar",
                   ModeBinding::mapped<bool>(
                           "settings#bar", [] { return PlayerBar::docked(); },
                           [](bool docked) { PlayerBar::setDocked(docked); },
                           {{true, "贴在底部"}, {false, "悬浮卡片"}}),
                   y, blocked);
            y += Page::ROW_H;

            Page::label("主题字体大小", y);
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
            std::string note = "已暂停";
            UiRender::textY(note, x - 12.0f - UiFont::width(note, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL), y,
                            Page::ROW_H, UiTheme::warningInk(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (Page::button("settings#shaderUnblock", text, x, y + Page::FIELD_Y, w, false, blocked, Icon::REFRESH,
                             FIELD_H)) {
                ThemeShaders::unblock();
            }
        }

        void themeToggleRows(float y, bool blocked) {
            ThemeManager::settingRows("toggle", mainX(), mainW(), y, blocked);
        }

        void themeSelectRows(float y, bool blocked) {
            ThemeManager::settingRows("select", mainX(), mainW(), y, blocked);
        }

        void themeSliderRows(float y, bool blocked) {
            ThemeManager::settingRows("slider", mainX(), mainW(), y, blocked);
        }

        void themeColorRows(float y, bool blocked) {
            ThemeManager::settingRows("color", mainX(), mainW(), y, blocked);
        }

        struct ThemeRows {
            const char* type;
            void (*paint)(float y, bool blocked);
        };

        const ThemeRows THEME_ROWS[] = {{"select", themeSelectRows},
                                        {"slider", themeSliderRows},
                                        {"color", themeColorRows},
                                        {"toggle", themeToggleRows}};

        void colorRows(float y, bool blocked) {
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
            y += Page::ROW_H;

            Page::label("播放栏颜色跟随封面", y);
            toggle(
                    "settings#barTint", [] { return PlayerBar::coverTint(); },
                    [](bool on) { PlayerBar::setCoverTint(on); }, y, blocked);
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
            y += Page::ROW_H;

            Page::label("隐藏社区功能", y);
            toggle(
                    "settings#hideCommunity", [] { return Appearance::hideCommunity(); },
                    [](bool on) { Appearance::setHideCommunity(on); }, y, blocked);
        }

        void closeRows(float y, bool blocked) {
            Page::label("关闭窗口时", y);
            select("settings#closeAction",
                   ModeBinding::mapped<bool>(
                           "settings#closeAction", [] { return Appearance::closeToTray(); },
                           [](bool on) { Appearance::setCloseToTray(on); }, {{false, "退出"}, {true, "最小化到托盘"}}),
                   y, blocked);
        }

        void appRows(float y, bool blocked) {
            Page::label("界面音效", y);
            toggle(
                    "settings#sounds", [] { return Appearance::uiSounds(); },
                    [](bool on) { Appearance::setUiSounds(on); }, y, blocked);
            y += Page::ROW_H;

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

        void hotkeySection(bool covered) {
            if (!Hotkeys::globalSupported()) {
                groupPage("settings#hotkeys", covered,
                          {{"按键", Hotkeys::ACTION_COUNT, hotkeyRows}, {"恢复默认", 1, resetHotkeyRows}});
                return;
            }
            groupPage("settings#hotkeys", covered,
                      {{"按键", Hotkeys::ACTION_COUNT + 1, hotkeyRows},
                       {"全局和媒体键", 2, globalHotkeyRows},
                       {"恢复默认", 1, resetHotkeyRows}});
        }

        void generalSection(bool covered) {
            std::vector<Group> groups = {{"声音和网络", 2, appRows}, {"数据", 1, dataRows}};
            if (Appearance::traySupported()) {
                groups.insert(groups.begin(), {"窗口", 1, closeRows});
            }
            groupPage("settings#general", covered, groups);
        }

        constexpr float TOOL_GRIP_W = 22.0f;
        constexpr float TOOL_ICON = 16.0f;
        constexpr float TOOL_DRAG_START = 4.0f;
        constexpr const char* TOOLS_CAPTION = "播放栏按钮";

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

        void sidebarRows(float y, bool blocked) {
            for (const auto& item : Appearance::sidebarItems()) {
                Page::label(item.label, y);
                std::string key = item.key;
                toggle("settings#sidebar#" + key, [key] { return Appearance::sidebarVisible(key); },
                       [key](bool on) { Appearance::setSidebarVisible(key, on); }, y, blocked);
                y += Page::ROW_H;
            }
        }

        void lookSection(bool covered) {
            std::vector<Group> groups = {{"样式", 4, styleRows},
                                         {"主题切换", ThemeRuntime::followsSystem() ? 3 : 1, systemThemeRows},
                                         {"颜色", 2, colorRows},
                                         {TOOLS_CAPTION, (int) settingTools().size(), toolRows},
                                         {nullptr, 1, toolResetRows}};
            const char* caption = "主题设置";
            for (const ThemeRows& kind : THEME_ROWS) {
                int rows = ThemeManager::settingCount(kind.type);
                if (rows > 0) {
                    groups.push_back({caption, rows, kind.paint});
                    caption = nullptr;
                }
            }
            groups.push_back({"主题效果", 2, themeEffectRows});
            groups.push_back({"窗口和侧栏", 3, windowRows});
            groups.push_back({"侧栏项目", (int) Appearance::sidebarItems().size(), sidebarRows});
            if (revealTools) {
                revealTools = false;
                float offset = 0.0f;
                for (const Group& group : groups) {
                    if (group.caption == TOOLS_CAPTION) {
                        break;
                    }
                    offset += (group.caption != nullptr ? Page::CAPTION_H : 0.0f) + (float) group.rows * Page::ROW_H +
                            Page::GAP;
                }
                Page::scrollTo("settings#look", offset);
            }
            groupPage("settings#look", covered, groups);
        }

        void drawSection(int section, bool covered) {
            switch (section) {
                case SECTION_LYRICS:
                    groupPage("settings#lyrics", covered,
                              {{"来源和显示", 3, lyricSourceRows},
                               {"全屏播放器", 2, lyricStyleRows},
                               {"背景和封面",
                                LyricsAppearance::effectCount(LyricsAppearance::Part::Background) +
                                        LyricsAppearance::effectCount(LyricsAppearance::Part::Cover),
                                lyricLookRows},
                               {"滚动歌词", LyricsAppearance::effectCount(LyricsAppearance::Part::Lyrics),
                                lyricScrollRows},
                               {"文字", 2, lyricTextRows},
                               {"字体", 2, lyricFontRows}});
                    break;
                case SECTION_DESKTOP_LYRICS:
                    groupPage("settings#desktop", covered,
                              {{"显示", 3, desktopShowRows}, {"排版", 2, desktopLayoutRows}});
                    break;
                case SECTION_DOWNLOADS:
                    groupPage("settings#downloads", covered, {{"位置", 3, folderRows}, {"文件", 3, fileRows}});
                    break;
                case SECTION_LOOK: lookSection(covered); break;
                case SECTION_THEMES: ThemeManager::draw(mainX(), mainW(), covered); break;
                case SECTION_HOTKEYS: hotkeySection(covered); break;
                case SECTION_GENERAL: generalSection(covered); break;
                case SECTION_ABOUT: AboutPage::draw(covered); break;
                default:
                    groupPage("settings#playback", covered,
                              {{"音质和设备", 2, outputRows},
                               {"效果", 3, effectRows},
                               {"播放控制", 1, controlRows},
                               {"音源", 2, sourceRows},
                               {"本地播放", 4, localPlaybackRows},
                               {"桌面", 1, progressRows},
                               {"漫游", 1, roamRows}});
                    break;
            }
        }

        void rail(bool covered) {
            float y = Page::top();
            const char* group = nullptr;
            for (const Tab& tab : TABS) {
                if (tab.section == SECTION_DESKTOP_LYRICS && !DesktopLyrics::supported()) {
                    continue;
                }
                if (tab.group != group) {
                    y += group != nullptr ? GROUP_GAP : 0.0f;
                    group = tab.group;
                    UiRender::textY(group, Page::left() + 10.0f, y + 2.0f, GROUP_H - 2.0f, UiTheme::textMuted(),
                                    UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    y += GROUP_H + 4.0f;
                }
                NavItemWidget item("settings#tab#" + std::to_string(tab.section), Ui::glyph(tab.glyph), tab.label);
                item.selected(sections.page == tab.section).bounds(Page::left(), y, SIDE_W, NAV_ITEM_H).block(covered);
                item.paint();
                if (item.pressed) {
                    sections.go(tab.section);
                }
                y += NAV_STEP;
            }
        }
    }

    void draw() {
        bool covered = NewUi::overlayCoversMouse();
        rail(covered);
        sections.begin();
        Page::Column column(mainX());
        drawSection(sections.page, covered);
        sections.end();
    }

    void showPlayerTools() {
        MainWindow::showSettings();
        sections.go(SECTION_LOOK);
        revealTools = true;
    }
}
