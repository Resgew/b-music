#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/settings/SettingsScreenInternal.h"

#include "app/music/Account.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricFonts.h"
#include "ui/imgui/screens/player/PlayerTools.h"
#include "ui/imgui/screens/settings/AboutPage.h"
#include "ui/imgui/screens/settings/FontPicker.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace SettingsScreen {

    namespace detail {

        namespace {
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
        }

        bool select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked,
                    float width) {
            SelectWidget widget(id, choice);
            widget.bounds(Page::controlRight() - width, rowY + Page::FIELD_Y, width, Page::FIELD_H).block(blocked);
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
                                Page::FIELD_H);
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
            if (Page::button(id, choose, x, rowY + Page::FIELD_Y, w, false, blocked, 0, Page::FIELD_H)) {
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

        void qualitySelect(bool download, float y, bool blocked, float width) {
            auto choice = std::make_shared<QualityChoice>(download);
            if (select(choice->owner, choice, y, blocked, width)) {
                Account::refreshQualityRights();
            }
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

        void groupPage(const std::string& id, bool covered, const std::vector<Group>& groups) {
            if (groups.empty()) {
                return;
            }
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

        void emptyState(const std::string& text, float top, float bottom) {
            float cy = top + std::max(40.0f, (bottom - top) * 0.4f);
            Page::centredText(text, mainX() + mainW() * 0.5f, cy - 11.0f, 22.0f, UiTheme::textMuted(),
                              UiWidgets::TEXT_CONTROL);
        }
    }

    namespace {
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
        const char* const SEARCH_OWNER = "settings#search";

        const Tab TABS[] = {
                {SECTION_PLAYBACK, Icon::PLAY, "播放", GROUP_MUSIC},
                {SECTION_LYRICS, Icon::LYRICS, "歌词", GROUP_MUSIC},
                {SECTION_DESKTOP_LYRICS, Icon::MONITOR, "桌面歌词", GROUP_MUSIC},
                {SECTION_DOWNLOADS, Icon::DOWNLOAD, "下载", GROUP_MUSIC},
                {SECTION_LOOK, Icon::PALETTE, "外观", GROUP_APP},
                {SECTION_THEMES, Icon::PAINTBRUSH, "主题", GROUP_APP},
                {SECTION_HOTKEYS, Icon::KEYBOARD, "快捷键", GROUP_APP},
                {SECTION_GENERAL, Icon::SETTINGS, "通用", GROUP_APP},
                {SECTION_ABOUT, Icon::INFO, "关于", nullptr},
        };

        struct Entry {
            int section;
            const char* label;
            const char* keywords;
        };

        const Entry ENTRIES[] = {
                {SECTION_PLAYBACK, "播放音质", "音质 码率 无损 音质和设备 quality bitrate"},
                {SECTION_PLAYBACK, "输出设备", "音频 输出 声卡 扬声器 耳机 音质和设备 output device"},
                {SECTION_PLAYBACK, "音乐淡入淡出", "淡入 淡出 渐变 效果 播放音效 fade crossfade"},
                {SECTION_PLAYBACK, "音量平衡", "响度 音量 均衡 效果 播放音效 balance normalize"},
                {SECTION_PLAYBACK, "智能过渡", "过渡 自动混音 效果 播放音效 automix transition"},
                {SECTION_PLAYBACK, "上一曲默认行为", "上一首 播放控制 开头 重播 previous restart"},
                {SECTION_PLAYBACK, "漫游偏好", "漫游 推荐 口味 熟悉 探索 roam taste"},
                {SECTION_PLAYBACK, "无版权和试听歌曲使用其他音源", "解封 音源 无版权 灰歌 替换 unblock source"},
                {SECTION_PLAYBACK, "允许播放试听片段", "试听 片段 VIP 音源 trial preview"},

                {SECTION_LYRICS, "歌词优先来源", "来源 AMLL TTML 网易云 优先级 priority source"},
                {SECTION_LYRICS, "歌词简繁转换", "简体 繁体 转换 script simplified traditional"},
                {SECTION_LYRICS, "显示歌词翻译", "翻译 双语 translation"},
                {SECTION_LYRICS, "还原被打码的脏话", "脏话 打码 敏感词 星号 fix fuck"},
                {SECTION_LYRICS, "歌词显示模式", "滚动 动态 显示模式 mode scroll motion"},
                {SECTION_LYRICS, "滚动歌词字体", "字体 滚动 font scroll"},
                {SECTION_LYRICS, "动态歌词字体", "字体 动态 font motion"},
                {SECTION_LYRICS, "全屏播放器样式", "全屏 样式 经典 流体 预设 preset style"},
                {SECTION_LYRICS, "全屏背景", "全屏 背景 封面模糊 流体配色 纯色 background"},
                {SECTION_LYRICS, "背景流动", "背景 流动 动画 全屏 background motion"},
                {SECTION_LYRICS, "背景随节拍跳动", "背景 节拍 跳动 律动 pulse beat"},
                {SECTION_LYRICS, "逐字高亮", "逐字 逐字歌词 卡拉OK 高亮 word highlight"},
                {SECTION_LYRICS, "歌词弹簧滚动", "弹簧 滚动 动画 spring scroll"},
                {SECTION_LYRICS, "聚焦当前行并模糊其他行", "聚焦 模糊 高亮 focus blur"},
                {SECTION_LYRICS, "封面缩放动画", "封面 缩放 动画 cover spring"},

                {SECTION_DESKTOP_LYRICS, "显示桌面歌词", "桌面歌词 开关 desktop lyrics"},
                {SECTION_DESKTOP_LYRICS, "锁定桌面歌词", "锁定 穿透 桌面歌词 lock"},
                {SECTION_DESKTOP_LYRICS, "全屏时隐藏", "全屏 隐藏 桌面歌词 fullscreen hide"},
                {SECTION_DESKTOP_LYRICS, "显示行数", "行数 桌面歌词 lines"},
                {SECTION_DESKTOP_LYRICS, "对齐方式", "对齐 左对齐 居中 右对齐 桌面歌词 align"},

                {SECTION_DOWNLOADS, "下载位置", "下载 文件夹 路径 目录 folder path"},
                {SECTION_DOWNLOADS, "打开下载文件夹", "打开 下载 文件夹 open folder"},
                {SECTION_DOWNLOADS, "恢复默认位置", "恢复 默认 下载 位置 reset folder"},
                {SECTION_DOWNLOADS, "下载音质", "下载 音质 码率 download quality"},
                {SECTION_DOWNLOADS, "音乐命名格式", "命名 文件名 歌手 歌曲名 naming"},
                {SECTION_DOWNLOADS, "文件分类", "分类 文件夹 歌手 专辑 grouping"},

                {SECTION_LOOK, "界面缩放", "缩放 比例 大小 DPI zoom scale"},
                {SECTION_LOOK, "界面字体大小", "主题字体大小 字体 字号 font scale"},
                {SECTION_LOOK, "动画帧率", "帧率 FPS 刷新率 frame cap"},
                {SECTION_LOOK, "界面音效", "音效 声音 提示音 sound ui"},
                {SECTION_LOOK, "播放栏样式", "播放栏 底部 悬浮 卡片 bar docked"},
                {SECTION_LOOK, "播放栏颜色跟随封面", "播放栏 颜色 封面 取色 tint cover"},
                {SECTION_LOOK, "恢复默认按钮", "播放栏 按钮 恢复 默认 tool reset"},
                {SECTION_LOOK, "主题跟随系统", "主题 跟随系统 深色 浅色 亮色 暗色 system theme"},
                {SECTION_LOOK, "亮色主题", "亮色 浅色 主题 light theme"},
                {SECTION_LOOK, "暗色主题", "暗色 深色 主题 dark theme"},
                {SECTION_LOOK, "主题色", "主题色 强调色 配色 颜色 accent color swatch"},
                {SECTION_LOOK, "主题动画", "主题 动画 特效 animation"},
                {SECTION_LOOK, "自定义着色器", "着色器 滤镜 效果 shader"},
                {SECTION_LOOK, "使用系统窗口边框", "窗口 边框 标题栏 frame border"},
                {SECTION_LOOK, "记住窗口大小", "窗口 大小 记忆 remember window"},
                {SECTION_LOOK, "隐藏社区功能", "社区 隐藏 动态 私信 侧栏 community hide"},

                {SECTION_HOTKEYS, "启用全局快捷键", "全局 快捷键 热键 global hotkey"},
                {SECTION_HOTKEYS, "使用系统媒体快捷键", "媒体键 快捷键 系统 media keys"},
                {SECTION_HOTKEYS, "恢复默认快捷键", "恢复 默认 快捷键 热键 reset hotkeys"},

                {SECTION_GENERAL, "关闭窗口时", "关闭 窗口 托盘 退出 最小化 close tray"},
                {SECTION_GENERAL, "任务栏或程序坞显示播放进度", "任务栏 程序坞 进度 桌面 dock taskbar progress"},
                {SECTION_GENERAL, "境外服务使用系统代理", "代理 网络 系统代理 境外 proxy network"},
                {SECTION_GENERAL, "数据文件夹", "数据 文件夹 配置 缓存 data folder"},
        };

        struct Hit {
            const Tab* tab = nullptr;
            std::string label;
            bool row = true;
        };

        PageTransition sections(SECTION_PLAYBACK);
        std::string searchText;
        std::unordered_map<int, std::vector<std::string>> collectedLabels;
        bool labelsCollected = false;
        std::string collectedTheme;
        bool collectedFollowSystem = false;

        bool tabVisible(const Tab& tab) {
            return tab.section != SECTION_DESKTOP_LYRICS || DesktopLyrics::supported();
        }

        const Tab* findTab(int section) {
            for (const Tab& tab : TABS) {
                if (tab.section == section) {
                    return &tab;
                }
            }
            return &TABS[0];
        }

        const char* groupOf(int section) {
            return findTab(section)->group;
        }

        int groupGlyph(const char* group) {
            return group == GROUP_MUSIC ? Icon::MUSIC : Icon::SETTINGS;
        }

        std::string typedSearch() {
            return NewUi::textEditing == SEARCH_OWNER ? UiInput::get(NewUi::INPUT_TEXT) : searchText;
        }

        std::shared_ptr<TextBinding> searchValue() {
            auto binding = std::make_shared<TextBinding>(
                    SEARCH_OWNER, [] { return searchText; },
                    [](const std::string& text) { searchText = text; }, "搜索设置");
            binding->limit = 40;
            return binding;
        }

        void clearSearch() {
            searchText.clear();
            if (NewUi::textEditing == SEARCH_OWNER) {
                UiInput::set(NewUi::INPUT_TEXT, "");
                NewUi::cancelTextEdit();
            }
        }

        std::string asciiLower(std::string text) {
            for (char& c : text) {
                c = (char) std::tolower((unsigned char) c);
            }
            return text;
        }

        std::vector<std::string> splitTerms(const std::string& query) {
            std::vector<std::string> terms;
            size_t i = 0;
            while (i < query.size()) {
                while (i < query.size() && std::isspace((unsigned char) query[i])) {
                    i++;
                }
                size_t start = i;
                while (i < query.size() && !std::isspace((unsigned char) query[i])) {
                    i++;
                }
                if (i > start) {
                    terms.push_back(asciiLower(query.substr(start, i - start)));
                }
            }
            return terms;
        }

        bool matchesTerms(const std::vector<std::string>& terms, const std::string& haystack) {
            if (terms.empty()) {
                return false;
            }
            std::string lower = asciiLower(haystack);
            for (const std::string& term : terms) {
                if (lower.find(term) == std::string::npos) {
                    return false;
                }
            }
            return true;
        }

        void drawSection(int section, bool covered) {
            switch (section) {
                case SECTION_LYRICS: detail::drawLyrics(covered); break;
                case SECTION_DESKTOP_LYRICS: detail::drawDesktopLyrics(covered); break;
                case SECTION_DOWNLOADS: detail::drawDownloads(covered); break;
                case SECTION_LOOK: detail::drawLook(covered); break;
                case SECTION_THEMES: ThemeManager::draw(detail::mainX(), detail::mainW(), covered); break;
                case SECTION_HOTKEYS: detail::drawHotkeys(covered); break;
                case SECTION_GENERAL: detail::drawGeneral(covered); break;
                case SECTION_ABOUT: AboutPage::draw(covered); break;
                default: detail::drawPlayback(covered); break;
            }
        }

        void collectLabels() {
            const std::string& theme = ThemeRuntime::current();
            bool follow = ThemeRuntime::followsSystem();
            if (labelsCollected && collectedTheme == theme && collectedFollowSystem == follow) {
                return;
            }
            if (NewUi::popupOpen) {
                return;
            }

            float savedMouseX = NewUi::mouseX;
            float savedMouseY = NewUi::mouseY;
            bool savedMouseDown = NewUi::mouseDown;
            bool savedPendingClick = NewUi::pendingClick;
            bool savedPendingRelease = NewUi::pendingRelease;
            bool savedRightClick = NewUi::rightClick;
            std::string savedTooltip = NewUi::tooltipText;
            float savedAlpha = UiRender::alphaMul;

            NewUi::mouseX = -10000.0f;
            NewUi::mouseY = -10000.0f;
            NewUi::mouseDown = false;
            NewUi::pendingClick = false;
            NewUi::pendingRelease = false;
            NewUi::rightClick = false;
            UiRender::alphaMul = 0.0f;
            UiRender::scissor(0.0f, 0.0f, 0.0f, 0.0f);

            collectedLabels.clear();
            {
                Page::ScrollScope scope("settings#collect");
                Page::Column column(detail::mainX());
                for (const Tab& tab : TABS) {
                    if (!tabVisible(tab)) {
                        continue;
                    }
                    if (tab.section == SECTION_HOTKEYS || tab.section == SECTION_THEMES ||
                        tab.section == SECTION_ABOUT) {
                        continue;
                    }
                    std::vector<std::string>& sink = collectedLabels[tab.section];
                    Page::collect(&sink);
                    drawSection(tab.section, true);
                    Page::collect(nullptr);
                }
            }

            UiRender::unscissor();
            UiRender::alphaMul = savedAlpha;
            NewUi::mouseX = savedMouseX;
            NewUi::mouseY = savedMouseY;
            NewUi::mouseDown = savedMouseDown;
            NewUi::pendingClick = savedPendingClick;
            NewUi::pendingRelease = savedPendingRelease;
            NewUi::rightClick = savedRightClick;
            NewUi::tooltipText = std::move(savedTooltip);

            labelsCollected = true;
            collectedTheme = theme;
            collectedFollowSystem = follow;
        }

        bool entryAllowed(const Entry& entry) {
            if (entry.section == SECTION_GENERAL && std::string_view(entry.label) == "关闭窗口时") {
                return Appearance::traySupported();
            }
            if (entry.section == SECTION_HOTKEYS &&
                (std::string_view(entry.label) == "启用全局快捷键" ||
                 std::string_view(entry.label) == "使用系统媒体快捷键")) {
                return Hotkeys::globalSupported();
            }
            if (entry.section == SECTION_LOOK &&
                (std::string_view(entry.label) == "亮色主题" || std::string_view(entry.label) == "暗色主题")) {
                return ThemeRuntime::followsSystem();
            }
            return true;
        }

        std::vector<Hit> hitsFor(const std::string& query) {
            std::vector<std::string> terms = splitTerms(query);
            if (terms.empty()) {
                return {};
            }
            std::vector<Hit> out;
            std::unordered_set<std::string> seen;
            auto push = [&](const Tab* tab, const std::string& label, bool row, const std::string& keywords) {
                if (tab == nullptr || !tabVisible(*tab)) {
                    return;
                }
                std::string key = std::to_string(tab->section) + "#" + (row ? "1#" : "0#") + label;
                if (!seen.insert(key).second) {
                    return;
                }
                std::string haystack = label + " " + keywords + " " + tab->label;
                if (tab->group != nullptr) {
                    haystack += " ";
                    haystack += tab->group;
                }
                if (matchesTerms(terms, haystack)) {
                    out.push_back({tab, label, row});
                }
            };

            for (const Tab& tab : TABS) {
                if (!tabVisible(tab)) {
                    continue;
                }
                std::string extra;
                if (tab.section == SECTION_THEMES) {
                    extra = "主题库 已安装 在线主题 导入主题 theme";
                } else if (tab.section == SECTION_ABOUT) {
                    extra = "版本 鸣谢 开源 about version";
                }
                push(&tab, tab.label, false, extra);
            }

            for (const Entry& entry : ENTRIES) {
                if (!entryAllowed(entry)) {
                    continue;
                }
                push(findTab(entry.section), entry.label, true, entry.keywords);
            }

            const Tab* lookTab = findTab(SECTION_LOOK);
            for (const PlayerTools::Entry& entry : PlayerTools::entries()) {
                if (!PlayerTools::supported(entry.tool)) {
                    continue;
                }
                push(lookTab, PlayerTools::name(entry.tool), true, "播放栏 按钮 顺序 tool bar");
            }
            for (const Appearance::SidebarItem& item : Appearance::sidebarItems()) {
                push(lookTab, item.label, true, "侧栏 项目 导航 显示 隐藏 sidebar");
            }

            const Tab* hotkeyTab = findTab(SECTION_HOTKEYS);
            for (int i = 0; i < Hotkeys::ACTION_COUNT; i++) {
                Hotkeys::Action action = (Hotkeys::Action) i;
                std::string extra = "快捷键 热键 hotkey shortcut";
                if (action == Hotkeys::Action::Window) {
                    extra += " 显示/隐藏主窗口 最小化窗口";
                } else if (action == Hotkeys::Action::Lyrics) {
                    extra += " 打开/关闭桌面歌词 打开/关闭歌词";
                }
                push(hotkeyTab, Hotkeys::name(action), true, extra);
            }

            for (const Tab& tab : TABS) {
                auto found = collectedLabels.find(tab.section);
                if (found == collectedLabels.end()) {
                    continue;
                }
                for (const std::string& label : found->second) {
                    push(&tab, label, true, tab.section == SECTION_LOOK ? "主题设置 theme" : "");
                }
            }
            return out;
        }

        std::string pathOf(const Hit& hit) {
            if (!hit.row) {
                return hit.tab->group != nullptr ? hit.tab->group : "";
            }
            if (hit.tab->group == nullptr) {
                return hit.tab->label;
            }
            return std::string(hit.tab->group) + " \xE2\x80\xBA " + hit.tab->label;
        }

        void openHit(const Hit& hit) {
            clearSearch();
            sections.go(hit.tab->section);
            if (hit.row) {
                Page::reveal(hit.label);
            }
        }

        void resultsView(const std::string& query, bool covered) {
            std::vector<Hit> hits = hitsFor(query);
            int count = (int) hits.size();
            float contentH = count > 0 ? (float) count * Page::ROW_H : 0.0f;
            Page::Scroll body("settings#results", Page::top(),
                              MainWindow::contentBottom() - MainWindow::contentInset() - 14.0f, contentH);
            bool outside = body.begin();
            bool blocked = outside || covered;
            if (count == 0) {
                detail::emptyState("没有找到匹配的设置", body.top, body.bottom);
                body.end();
                return;
            }
            float y = body.top - body.offset;
            Page::card(y, count);
            for (int i = 0; i < count; i++) {
                float rowY = y + (float) i * Page::ROW_H;
                if (!Page::shown(rowY, Page::ROW_H)) {
                    continue;
                }
                const Hit& hit = hits[(size_t) i];
                if (Page::navRow("settings#hit#" + std::to_string(i), hit.label, pathOf(hit), rowY, blocked,
                                 Page::rowCorners(i, count), hit.tab->glyph)) {
                    openHit(hit);
                    break;
                }
            }
            body.end();
        }

        void searchField(bool covered, float sideW) {
            float x = Page::left();
            float y = Page::top();
            bool filled = !typedSearch().empty();
            TextFieldWidget field(searchValue());
            field.lead(22.0f)
                    .room(filled ? 18.0f : 0.0f)
                    .radius(8.0f)
                    .box(x, y, sideW, detail::SEARCH_H)
                    .bounds(x, y, filled ? sideW - 22.0f : sideW, detail::SEARCH_H)
                    .block(covered);
            field.paint();
            UiWidgets::icon(Ui::glyph(Icon::SEARCH), x + 12.0f, y + detail::SEARCH_H * 0.5f, UiTheme::textFaint(),
                            10.0f);
            if (!filled) {
                return;
            }
            float clearX = x + sideW - 22.0f;
            bool clearHovered = !covered && NewUi::hit(clearX, y, 22.0f, detail::SEARCH_H);
            if (clearHovered) {
                UiCursor::hand();
            }
            UiWidgets::icon(Ui::glyph(Icon::CLOSE), clearX + 11.0f, y + detail::SEARCH_H * 0.5f,
                            clearHovered ? UiTheme::textPrimary() : UiTheme::textFaint(), 9.0f);
            if (!covered && NewUi::click(clearX, y, 22.0f, detail::SEARCH_H)) {
                searchText.clear();
                if (NewUi::textEditing == SEARCH_OWNER) {
                    UiInput::set(NewUi::INPUT_TEXT, "");
                }
                UiSound::request(UiSound::TICK);
            }
        }

        void rail(bool covered, const std::string& query) {
            float sideW = detail::sideWidth();
            searchField(covered, sideW);
            float y = Page::top() + detail::SEARCH_H + 10.0f;
            const char* openGroup = groupOf(sections.page);
            size_t count = std::size(TABS);
            size_t index = 0;
            int groupIndex = 0;
            while (index < count) {
                const char* group = TABS[index].group;
                std::vector<const Tab*> items;
                while (index < count && TABS[index].group == group) {
                    if (tabVisible(TABS[index])) {
                        items.push_back(&TABS[index]);
                    }
                    index++;
                }
                if (items.empty()) {
                    if (group != nullptr) {
                        groupIndex++;
                    }
                    continue;
                }
                if (group == nullptr) {
                    for (const Tab* tab : items) {
                        NavItemWidget item("settings#tab#" + std::to_string(tab->section), Ui::glyph(tab->glyph),
                                           tab->label);
                        item.selected(query.empty() && sections.page == tab->section)
                                .bounds(Page::left(), y, sideW, detail::NAV_ITEM_H)
                                .block(covered);
                        item.paint();
                        if (item.pressed) {
                            clearSearch();
                            sections.go(tab->section);
                        }
                        y += detail::NAV_STEP;
                    }
                    continue;
                }
                std::string groupKey = "settings#group#" + std::to_string(groupIndex);
                NavItemWidget header(groupKey, Ui::glyph(groupGlyph(group)), group);
                header.selected(false).bounds(Page::left(), y, sideW, detail::NAV_ITEM_H).block(covered);
                header.paint();
                if (header.pressed) {
                    clearSearch();
                    if (openGroup != group) {
                        sections.go(items.front()->section);
                    }
                }
                y += detail::NAV_STEP;

                float target = openGroup == group ? 1.0f : 0.0f;
                float open = UiState::motionFrom(groupKey + "#open", target, 16.0f, target);
                float fullH = (float) items.size() * detail::NAV_STEP;
                float shownH = open <= 0.001f ? 0.0f : (open >= 0.999f ? fullH : UiRender::snapLayout(fullH * open));
                if (shownH > 0.5f) {
                    bool animating = open < 0.999f;
                    float savedAlpha = UiRender::alphaMul;
                    if (animating) {
                        UiRender::scissor(Page::left(), y, sideW, shownH);
                        UiRender::alphaMul = savedAlpha * std::clamp(open * 1.4f, 0.0f, 1.0f);
                    }
                    bool itemBlocked =
                            covered || (animating && (open < 0.8f || !NewUi::rawHit(Page::left(), y, sideW, shownH)));
                    float itemY = y;
                    for (const Tab* tab : items) {
                        NavItemWidget item("settings#tab#" + std::to_string(tab->section), Ui::glyph(tab->glyph),
                                           tab->label);
                        item.nested(true)
                                .selected(query.empty() && sections.page == tab->section)
                                .bounds(Page::left(), itemY, sideW, detail::NAV_ITEM_H)
                                .block(itemBlocked);
                        item.paint();
                        if (item.pressed) {
                            clearSearch();
                            sections.go(tab->section);
                        }
                        itemY += detail::NAV_STEP;
                    }
                    if (animating) {
                        UiRender::alphaMul = savedAlpha;
                        UiRender::unscissor();
                    }
                }
                y += shownH;
                groupIndex++;
            }
        }
    }

    namespace detail {
        float sideWidth() {
            float width = UiFont::width("搜索设置", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 44.0f;
            width = std::max(width, UiFont::width(GROUP_MUSIC, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 43.0f);
            width = std::max(width, UiFont::width(GROUP_APP, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 43.0f);
            for (const Tab& tab : TABS) {
                if (tabVisible(tab)) {
                    width = std::max(width, UiFont::width(tab.label, UiFont::MEDIUM, UiWidgets::TEXT_BODY) +
                                                    (tab.group != nullptr ? 57.0f : 43.0f));
                }
            }
            float maxW = std::max(SIDE_W_MIN, std::min(SIDE_W_MAX, Page::width() * 0.36f));
            return UiRender::snapLayout(std::clamp(width, SIDE_W_MIN, maxW));
        }
    }

    void draw() {
        bool covered = NewUi::overlayCoversMouse();
        if (!searchText.empty() && NewUi::textEditing != SEARCH_OWNER && Page::escape(covered)) {
            searchText.clear();
        }
        collectLabels();
        std::string query = Ui::trim(typedSearch());
        rail(covered, query);
        sections.begin();
        Page::Column column(detail::mainX());
        if (!query.empty()) {
            resultsView(query, covered);
        } else {
            drawSection(sections.page, covered);
        }
        sections.end();
    }

    void reset() {
        if (NewUi::textEditing == SEARCH_OWNER) {
            NewUi::cancelTextEdit();
        }
        searchText.clear();
        collectedLabels.clear();
        labelsCollected = false;
        sections.mix = 1.0f;
    }

    bool find() {
        if (NewUi::popupOpen || !UiOverlays::isEmpty()) {
            return false;
        }
        if (NewUi::textEditing == SEARCH_OWNER) {
            NewUi::cancelTextEdit();
            return false;
        }
        NewUi::beginTextEdit(searchValue());
        return true;
    }

    void showPlayerTools() {
        reset();
        MainWindow::showSettings();
        sections.go(SECTION_LOOK);
        detail::requestRevealTools();
    }
}
