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
#include "ui/imgui/screens/lyrics/LyricFonts.h"
#include "ui/imgui/screens/settings/AboutPage.h"
#include "ui/imgui/screens/settings/FontPicker.h"
#include "ui/imgui/screens/settings/ThemeManager.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/TextFieldWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <algorithm>
#include <cctype>
#ifndef NDEBUG
#include <cstdio>
#endif
#include <memory>
#include <string>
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

        bool toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                    bool blocked) {
            auto flag = std::make_shared<FlagBinding>(id, std::move(read), std::move(write));
            ToggleWidget widget(id, flag, true);
            widget.bounds(Page::controlRight() - 30.0f, rowY + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(mainX(), rowY, mainW(), Page::ROW_H)
                    .block(blocked);
            widget.paint();
            return widget.hovered();
        }

        bool action(const std::string& id, const std::string& text, int glyph, float rowY, bool blocked) {
            float w = Page::buttonWidth(text, glyph);
            return Page::button(id, text, Page::controlRight() - w, rowY + Page::FIELD_Y, w, false, blocked, glyph,
                                Page::FIELD_H);
        }

        void fontRow(const std::string& id, const std::string& label, int slot, float rowY, bool blocked) {
            const std::string choose = "选择";
            float w = Page::buttonWidth(choose);
            float x = Page::controlRight() - w;
            float right = x - LABEL_GAP;
            Page::label(label, rowY, std::max(0.0f, right - Page::labelX()), blocked);
            float room = std::clamp(right - afterLabel(label), 0.0f, WIDE_FIELD);
            std::string name = LyricFonts::label(slot);
            std::string text = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, right - textW, rowY, Page::ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (!blocked && name != text && NewUi::hit(right - textW, rowY, textW, Page::ROW_H)) {
                Page::tooltip(name, right - textW, rowY, textW, Page::ROW_H);
            }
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
                Account::refreshMembership();
                Account::refreshQualityRights();
            }
        }

        float afterLabel(const std::string& label) {
            return Page::labelX() + UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + LABEL_GAP;
        }

        void note(const std::string& label, const std::string& text, float rowY, uint32_t color) {
            float x = afterLabel(label);
            float room = Page::controlRight() - 40.0f - x;
            UiRender::textY(UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), x, rowY, Page::ROW_H,
                            color, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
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
            SECTION_PLAYER,
            SECTION_DOWNLOADS,
            SECTION_THEMES,
            SECTION_APPEARANCE,
            SECTION_LAYOUT,
            SECTION_APP_MODE,
            SECTION_GENERAL,
            SECTION_ACCOUNT,
            SECTION_HOTKEYS,
            SECTION_ABOUT
        };

        const char* const GROUP_MUSIC = "音乐";
        const char* const GROUP_INTERFACE = "界面";
        const char* const GROUP_SYSTEM = "系统";
        const char* const SEARCH_OWNER = "settings#search";

        const std::vector<spec::Page>& pages() {
            static const std::vector<spec::Page> list = {
                    {SECTION_PLAYBACK, "settings#playback", "播放", Icon::PLAY, GROUP_MUSIC, {}, {},
                     detail::playbackGroups, {}, {}},
                    {SECTION_LYRICS, "settings#lyrics", "歌词解析", Icon::LYRICS, GROUP_MUSIC, {},
                     "歌词 词源 翻译 罗马音 振假名 简繁 逐字 lyrics parse", detail::lyricsGroups, {}, {}},
                    {SECTION_PLAYER, "settings#player", "播放器", Icon::ALBUM, GROUP_MUSIC, {},
                     "歌词页 播放页 显示 字体 滚动 动态 背景 流体 封面 player lyrics", detail::playerGroups, {}, {}},
                    {SECTION_DOWNLOADS, "settings#downloads", "下载与本地", Icon::DOWNLOAD, GROUP_MUSIC, {}, {},
                     detail::downloadsGroups, {}, {}},
                    {SECTION_THEMES,
                     "settings#themes",
                     "主题",
                     Icon::PAINTBRUSH,
                     GROUP_INTERFACE,
                     {},
                     "主题 主题库 已安装 在线主题 导入主题 theme",
                     {},
                     [](bool covered) { ThemeManager::draw(detail::mainX(), detail::mainW(), covered); },
                     {}},
                    {SECTION_APPEARANCE, "settings#appearance", "外观", Icon::PALETTE, GROUP_INTERFACE, {}, {},
                     detail::appearanceGroups, {}, {}},
                    {SECTION_LAYOUT, "settings#layout", "布局", Icon::LAYERS, GROUP_INTERFACE, {}, {},
                     detail::layoutGroups, {}, detail::layoutBeforeRender},
                    {SECTION_APP_MODE, "settings#appMode", "应用模式", Icon::MONITOR, GROUP_INTERFACE, {},
                     "桌面歌词 迷你模式 浮窗 模式 desktop mini overlay", detail::appModeGroups, {}, {}},
                    {SECTION_GENERAL, "settings#general", "常规", Icon::SLIDERS, GROUP_SYSTEM, {},
                     "通用 常规 系统集成 网络 代理 线路 general network", detail::generalGroups, {}, {}},
                    {SECTION_ACCOUNT, "settings#account", "账号", Icon::USER, GROUP_SYSTEM, {},
                     "隐私 账号 在线服务 听歌记录 签到 社区 privacy account", detail::accountGroups, {}, {}},
                    {SECTION_HOTKEYS, "settings#hotkeys", "快捷键", Icon::KEYBOARD, GROUP_SYSTEM, {}, {},
                     detail::hotkeysGroups, {}, {}},
                    {SECTION_ABOUT,
                     "settings#about",
                     "关于",
                     Icon::INFO,
                     "",
                     {},
                     "版本 鸣谢 开源 about version",
                     {},
                     [](bool covered) { AboutPage::draw(covered); },
                     {}},
            };
            return list;
        }

        struct Hit {
            const spec::Page* page = nullptr;
            std::string label;
            bool row = true;
        };

        PageTransition sections(SECTION_PLAYBACK);
        std::string searchText;
#ifndef NDEBUG
        bool specVerified = false;
#endif

        const spec::Page* findPage(int section) {
            const auto& list = pages();
            for (const spec::Page& page : list) {
                if (page.section == section) {
                    return &page;
                }
            }
            return &list.front();
        }

        int groupGlyph(const std::string& group) {
            if (group == GROUP_MUSIC) {
                return Icon::MUSIC;
            }
            if (group == GROUP_INTERFACE) {
                return Icon::PALETTE;
            }
            return Icon::SETTINGS;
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
            spec::renderPage(*findPage(section), covered);
        }

#ifndef NDEBUG
        void verifySpecLabels() {
            if (specVerified || NewUi::popupOpen) {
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

            {
                Page::ScrollScope scope("settings#verify");
                Page::Column column(detail::mainX());
                for (const spec::Page& page : pages()) {
                    if (!spec::pageVisible(page) || page.custom || !page.groups || page.section == SECTION_HOTKEYS) {
                        continue;
                    }
                    std::vector<std::string> collected;
                    Page::collect(&collected);
                    spec::Page quiet = page;
                    quiet.beforeRender = {};
                    spec::renderPage(quiet, true);
                    Page::collect(nullptr);
                    for (const spec::Group& group : page.groups()) {
                        std::vector<spec::Row> rows =
                                group.custom ? (group.searchMeta ? group.searchMeta() : std::vector<spec::Row>())
                                             : spec::visibleRows(group);
                        for (const spec::Row& row : rows) {
                            if (row.visible && !row.visible()) {
                                continue;
                            }
                            if (std::find(collected.begin(), collected.end(), row.label) == collected.end()) {
                                std::fprintf(stderr, "[SettingsSpec] Missing collected label '%s' in '%s'\n",
                                             row.label.c_str(), page.pageId.c_str());
                            }
                        }
                    }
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
            specVerified = true;
        }
#endif

        std::vector<Hit> hitsFor(const std::string& query) {
            std::vector<std::string> terms = splitTerms(query);
            if (terms.empty()) {
                return {};
            }
            std::vector<Hit> out;
            std::unordered_set<std::string> seen;
            for (const spec::SearchRow& item : spec::searchRows(pages())) {
                if (item.page == nullptr) {
                    continue;
                }
                if (!matchesTerms(terms, item.label + " " + item.keywords + " " + item.page->title)) {
                    continue;
                }
                std::string key = std::to_string(item.page->section) + "#" + (item.row ? "1#" : "0#") + item.label;
                if (!seen.insert(key).second) {
                    continue;
                }
                out.push_back({item.page, item.label, item.row});
            }
            std::stable_partition(out.begin(), out.end(),
                                  [&terms](const Hit& hit) { return matchesTerms(terms, hit.label); });
            return out;
        }

        std::string pathOf(const Hit& hit) {
            if (!hit.row) {
                return hit.page->group;
            }
            if (hit.page->group.empty()) {
                return hit.page->title;
            }
            return hit.page->group + " \xE2\x80\xBA " + hit.page->title;
        }

        void openHit(const Hit& hit) {
            clearSearch();
            sections.go(hit.page->section);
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
                                 Page::rowCorners(i, count), hit.page->glyph)) {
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
            const std::string& openGroup = findPage(sections.page)->group;
            const auto& list = pages();
            size_t count = list.size();
            size_t index = 0;
            int groupIndex = 0;
            while (index < count) {
                const std::string& group = list[index].group;
                std::vector<const spec::Page*> items;
                while (index < count && list[index].group == group) {
                    if (spec::pageVisible(list[index])) {
                        items.push_back(&list[index]);
                    }
                    index++;
                }
                if (items.empty()) {
                    if (!group.empty()) {
                        groupIndex++;
                    }
                    continue;
                }
                if (group.empty()) {
                    for (const spec::Page* page : items) {
                        NavItemWidget item("settings#tab#" + std::to_string(page->section), Ui::glyph(page->glyph),
                                           page->title);
                        item.selected(query.empty() && sections.page == page->section)
                                .bounds(Page::left(), y, sideW, detail::NAV_ITEM_H)
                                .block(covered);
                        item.paint();
                        if (item.pressed) {
                            clearSearch();
                            sections.go(page->section);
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
                    for (const spec::Page* page : items) {
                        NavItemWidget item("settings#tab#" + std::to_string(page->section), Ui::glyph(page->glyph),
                                           page->title);
                        item.nested(true)
                                .selected(query.empty() && sections.page == page->section)
                                .bounds(Page::left(), itemY, sideW, detail::NAV_ITEM_H)
                                .block(itemBlocked);
                        item.paint();
                        if (item.pressed) {
                            clearSearch();
                            sections.go(page->section);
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
        void openAccount(const std::string& revealLabel) {
            clearSearch();
            sections.go(SECTION_ACCOUNT);
            if (!revealLabel.empty()) {
                Page::reveal(revealLabel);
            }
        }

        void openGeneral(const std::string& revealLabel) {
            clearSearch();
            sections.go(SECTION_GENERAL);
            if (!revealLabel.empty()) {
                Page::reveal(revealLabel);
            }
        }

        float sideWidth() {
            static long long measuredAt = -1;
            static float measured = SIDE_W_MIN;
            if (measuredAt == NewUi::frameCounter) {
                return measured;
            }
            float width = UiFont::width("搜索设置", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 44.0f;
            width = std::max(width, UiFont::width(GROUP_MUSIC, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 43.0f);
            width = std::max(width, UiFont::width(GROUP_INTERFACE, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 43.0f);
            width = std::max(width, UiFont::width(GROUP_SYSTEM, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 43.0f);
            for (const spec::Page& page : pages()) {
                if (spec::pageVisible(page)) {
                    width = std::max(width, UiFont::width(page.title, UiFont::MEDIUM, UiWidgets::TEXT_BODY) +
                                                    (page.group.empty() ? 43.0f : 57.0f));
                }
            }
            float maxW = std::max(SIDE_W_MIN, std::min(SIDE_W_MAX, Page::width() * 0.36f));
            measuredAt = NewUi::frameCounter;
            measured = UiRender::snapLayout(std::clamp(width, SIDE_W_MIN, maxW));
            return measured;
        }
    }

    void draw() {
        bool covered = NewUi::overlayCoversMouse();
        if (!searchText.empty() && NewUi::textEditing != SEARCH_OWNER && Page::escape(covered)) {
            searchText.clear();
        }
#ifndef NDEBUG
        verifySpecLabels();
#endif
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
        sections.go(SECTION_LAYOUT);
        detail::requestRevealTools();
    }

    void showLyricsTools() {
        reset();
        MainWindow::showSettings();
        sections.go(SECTION_LAYOUT);
        detail::requestRevealLyricsTools();
    }
}
