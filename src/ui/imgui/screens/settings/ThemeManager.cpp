#include "ui/imgui/screens/settings/ThemeManager.h"

#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/theme/ThemeCatalog.h"
#include "ui/imgui/screens/theme/ThemeImport.h"
#include "ui/imgui/screens/theme/ThemePreview.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"
#include "ui/imgui/screens/theme/ThemeStore.h"
#include "ui/imgui/theme/ColorMath.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/InputWidget.h"
#include "ui/imgui/widget/SelectWidget.h"
#include "ui/imgui/widget/SliderWidget.h"
#include "ui/imgui/widget/SwatchWidget.h"
#include "ui/imgui/widget/ToggleWidget.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

namespace ThemeManager {

    namespace {
        constexpr float CARD_MIN = 196.0f;
        constexpr float CARD_GAP = 14.0f;
        constexpr float CARD_PAD = 8.0f;
        constexpr float NAME_H = 22.0f;
        constexpr float SELECT_W = 180.0f;
        constexpr float TRACK_W = 200.0f;
        constexpr float BAR_H = 4.0f;
        constexpr float HEADER_GAP = 12.0f;
        constexpr float ROW = 56.0f;
        constexpr float ICON = 36.0f;
        constexpr float HEAD_ICON = 64.0f;
        constexpr float PREVIEW_GAP = 10.0f;
        constexpr float PREVIEW_RATIO = 638.0f / 1025.0f;
        constexpr float SEARCH_W = 220.0f;
        constexpr float LINE_H = 22.0f;
        constexpr int PROBLEM_LINES = 8;
        constexpr float PROBLEMS_W = 440.0f;
        constexpr float PROBLEMS_H = Dialog::HEADER + (float) PROBLEM_LINES * LINE_H + Dialog::GAP + Dialog::FOOTER;
        constexpr float DELETE_W = 360.0f;
        constexpr float DELETE_H = Dialog::HEADER + LINE_H + Dialog::GAP + Dialog::FOOTER;
        constexpr int PROBLEM_ROWS = 12;
        const char* const PROBLEMS_DIALOG = "theme#problems";
        const char* const DELETE_DIALOG = "theme#delete";
        const char* const SEARCH = "settings#themes#search";

        enum View { VIEW_LOCAL, VIEW_ONLINE };

        int view = VIEW_LOCAL;
        std::string opened;
        std::string dialogTheme;
        float sectionLeft = 0.0f;
        float sectionWidth = 0.0f;

        float thumbHeight(float cardW) {
            return std::round((cardW - 2.0f * CARD_PAD) * MainWindow::MIN_HEIGHT / MainWindow::MIN_WIDTH);
        }

        float cardHeight(float cardW) {
            return CARD_PAD + thumbHeight(cardW) + 6.0f + NAME_H + CARD_PAD;
        }

        float bottom() {
            return MainWindow::contentBottom() - MainWindow::contentInset() - 14.0f;
        }

        std::vector<std::string> currentProblems() {
            std::vector<std::string> out = ThemeRuntime::problems();
            for (const std::vector<std::string>& more :
                 {ThemeAssets::problems(), ThemeShaders::problems(), UiFont::problems(), ThemeSounds::problems()}) {
                out.insert(out.end(), more.begin(), more.end());
            }
            return out;
        }

        std::vector<std::string> problemsOf(const std::string& id) {
            return id == ThemeRuntime::current() ? currentProblems() : ThemePreview::of(id).problems;
        }

        void select(const std::string& id, const std::shared_ptr<Choice>& choice, float rowY, bool blocked) {
            SelectWidget widget(id, choice);
            widget.bounds(Page::controlRight() - SELECT_W, rowY + Page::FIELD_Y, SELECT_W, Page::FIELD_H)
                    .block(blocked);
            widget.paint();
        }

        void toggle(const std::string& id, std::function<bool()> read, std::function<void(bool)> write, float rowY,
                    bool blocked) {
            auto flag = std::make_shared<FlagBinding>(id, std::move(read), std::move(write));
            ToggleWidget widget(id, flag, true);
            widget.bounds(Page::controlRight() - 30.0f, rowY + (Page::ROW_H - 18.0f) * 0.5f, 30.0f, 18.0f)
                    .hitArea(sectionLeft, rowY, sectionWidth, Page::ROW_H)
                    .block(blocked);
            widget.paint();
        }

        void reloadAll() {
            ThemeStore::rescan();
            ThemePreview::forget();
            ThemeShaders::reset();
            ThemeAssets::reset();
            ThemeRuntime::reload();
        }

        void problemsBody(float x, float y, float w, float h) {
            if (Dialog::header(PROBLEMS_DIALOG, "主题的问题", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            std::vector<std::string> lines = problemsOf(dialogTheme);
            int count = std::min((int) lines.size(), PROBLEM_LINES);
            for (int i = 0; i < count; i++) {
                UiRender::textY(UiFont::fitEnd(lines[(size_t) i], UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width), left,
                                cy, LINE_H, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                cy += LINE_H;
            }
            Dialog::fit(cy);
            if (Dialog::footer(x, y, w, h, {{"theme#problems#close", "关闭", true}}) == 0) {
                Dialog::close();
            }
        }

        void deleteBody(float x, float y, float w, float h) {
            if (Dialog::header(DELETE_DIALOG, "删除主题", x, y, w)) {
                return;
            }
            const ThemeStore::Entry* entry = ThemeStore::find(dialogTheme);
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float cy = y + Dialog::HEADER;
            std::string line = UiFont::fitEnd("删除 " + (entry != nullptr ? entry->name : dialogTheme) + " 后无法恢复",
                                              UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width);
            UiRender::textY(line, left, cy, LINE_H, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            cy += LINE_H;
            Dialog::fit(cy);
            int pressed =
                    Dialog::footer(x, y, w, h, {{"theme#delete#cancel", "取消"}, {"theme#delete#ok", "删除", true}});
            if (pressed == 0) {
                Dialog::close();
                return;
            }
            if (pressed == 1) {
                std::string id = dialogTheme;
                if (ThemeRuntime::current() == id) {
                    Appearance::setTheme("plain");
                }
                if (ThemeStore::remove(id)) {
                    ThemePreview::forget();
                    Notices::add(Notices::Kind::Done, "已删除主题", 2500);
                } else {
                    Notices::add(Notices::Kind::Failed, "无法删除这个主题", 3000);
                }
                Dialog::close();
            }
        }

        void themeMenu(const ThemeStore::Entry& entry, float x, float y) {
            std::string id = entry.id;
            bool builtIn = entry.builtIn;
            NewUi::openMenu(
                    "settings#themes#menu#" + id,
                    [id, builtIn] {
                        MenuItems items;
                        if (ThemeRuntime::current() != id) {
                            items.push_back(
                                    ActionMenuItem::make("应用", Icon::CHECK, [id] { Appearance::setTheme(id); }));
                        }
                        items.push_back(ActionMenuItem::make("复制为新主题", Icon::COPY, [id] {
                            if (std::optional<std::string> copy = ThemeStore::duplicate(id)) {
                                ThemePreview::forget();
                                Notices::add(Notices::Kind::Done, "已复制为 " + *copy, 3000);
                            } else {
                                Notices::add(Notices::Kind::Failed, "无法复制这个主题", 3000);
                            }
                        }));
                        if (!builtIn) {
                            items.push_back(ActionMenuItem::make("打开所在文件夹", Icon::FOLDER_OPEN,
                                                                 [id] { Platform::open(ThemeStore::location(id)); }));
                        }
                        if (!problemsOf(id).empty()) {
                            items.push_back(ActionMenuItem::make("查看问题", Icon::WARNING, [id] {
                                dialogTheme = id;
                                Dialog::open(PROBLEMS_DIALOG, PROBLEMS_W, PROBLEMS_H, problemsBody);
                            }));
                        }
                        if (!builtIn) {
                            items.push_back(ActionMenuItem::make("删除", Icon::TRASH, [id] {
                                                dialogTheme = id;
                                                Dialog::open(DELETE_DIALOG, DELETE_W, DELETE_H, deleteBody);
                                            })->dangerous());
                        }
                        return items;
                    },
                    x, y, 180.0f);
        }

        void card(const ThemeStore::Entry& entry, float x, float y, float w, bool blocked) {
            float h = cardHeight(w);
            bool current = ThemeRuntime::current() == entry.id;
            std::string key = "settings#themes#card#" + entry.id;
            bool hovered = !blocked && NewUi::hit(x, y, w, h);
            float hover = UiState::motion(key + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
            Page::card(x, y, w, h);
            if (hover > 0.001f) {
                UiRender::roundRect(x, y, w, h, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(10 * hover)));
            }
            if (current) {
                UiRender::outline(x, y, w, h, Page::CARD_RADIUS, UiTheme::accent(), 0xF, 2.0f);
            }
            const ThemePreview::Data& data = ThemePreview::of(entry.id);
            float thumbW = w - 2.0f * CARD_PAD;
            float thumbH = thumbHeight(w);
            if (UiRender::alphaMul > 0.001f) {
                ThemePreview::Scope scope(entry.id);
                MainWindow::miniature(x + CARD_PAD, y + CARD_PAD, thumbW, thumbH);
            }
            float textY = y + CARD_PAD + thumbH + 6.0f;
            float dotsX = x + w - CARD_PAD - 26.0f;
            std::string author = data.facts.author;
            float nameRoom = dotsX - 6.0f - (x + CARD_PAD + 2.0f);
            float authorW = author.empty()
                    ? 0.0f
                    : std::min(nameRoom * 0.45f, UiFont::width(author, UiFont::MEDIUM, UiWidgets::TEXT_SMALL));
            std::string name = UiFont::fitEnd(entry.name, UiFont::BOLD, UiWidgets::TEXT_CONTROL,
                                              nameRoom - (authorW > 0.0f ? authorW + 8.0f : 0.0f));
            UiRender::textY(name, x + CARD_PAD + 2.0f, textY, NAME_H, UiTheme::textPrimary(), UiFont::BOLD,
                            UiWidgets::TEXT_CONTROL);
            if (authorW > 0.0f) {
                std::string shown = UiFont::fitEnd(author, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, authorW);
                UiRender::textY(shown, dotsX - 6.0f - UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_SMALL),
                                textY, NAME_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            bool menuOpen = NewUi::popupOpen && NewUi::menuOwner == "settings#themes#menu#" + entry.id;
            bool dotsHovered = !blocked && NewUi::hit(dotsX, textY, 26.0f, 22.0f);
            UiWidgets::dotsButton(key + "#dots", dotsX, textY, menuOpen, dotsHovered);
            if (!blocked && NewUi::click(dotsX, textY, 26.0f, 22.0f)) {
                UiSound::request(UiSound::TICK);
                themeMenu(entry, dotsX + 26.0f - 180.0f, textY + 26.0f);
                return;
            }
            if (hovered && NewUi::rightClick && !NewUi::overlayCoversMouse()) {
                NewUi::rightClick = false;
                themeMenu(entry, NewUi::mouseX, NewUi::mouseY);
                return;
            }
            if (!blocked && !current && NewUi::click(x, y, w, h)) {
                UiSound::request(UiSound::TICK);
                Appearance::setTheme(entry.id);
            }
        }

        void localActions(float right, float top, bool covered) {
            float iconY = top + (Segments::HEIGHT - 28.0f) * 0.5f;
            float x = right - 28.0f;
            if (Page::iconButton("settings#themes#reload", Icon::REFRESH, "重新加载", x, iconY, covered)) {
                reloadAll();
            }
            x -= 32.0f;
            if (Page::iconButton("settings#themes#folder", Icon::FOLDER_OPEN, "打开主题文件夹", x, iconY, covered)) {
                std::error_code ec;
                std::filesystem::create_directories(ThemeStore::folder(), ec);
                Platform::open(ThemeStore::folder());
            }
            std::string text = ThemeImport::busy() ? "正在导入" : "导入主题";
            float w = Page::buttonWidth(text, Icon::IMPORT);
            x -= 8.0f + w;
            if (Page::button("settings#themes#import", text, x, top + (Segments::HEIGHT - Page::FIELD_H) * 0.5f, w,
                             true, covered || ThemeImport::busy(), Icon::IMPORT)) {
                FileDialog::openFiles("选择主题", {{"主题压缩包", {"zip"}}}, false,
                                      [](const std::vector<std::filesystem::path>& files) {
                                          if (!files.empty()) {
                                              ThemeImport::start(files.front());
                                          }
                                      });
            }
        }

        void localView(float left, float width, float top, bool covered) {
            ThemeStore::rescanIfStale();
            const std::vector<ThemeStore::Entry>& entries = ThemeStore::entries();
            int total = (int) entries.size();
            int columns = std::max(1, (int) ((width + CARD_GAP) / (CARD_MIN + CARD_GAP)));
            float cardW = std::floor((width - CARD_GAP * (float) (columns - 1)) / (float) columns);
            float cardH = cardHeight(cardW);
            int rows = (total + columns - 1) / columns;
            float gridH = (float) rows * cardH + (float) std::max(0, rows - 1) * CARD_GAP;
            std::vector<std::string> problems = currentProblems();
            int problemRows = std::min((int) problems.size(), PROBLEM_ROWS);
            float contentH = gridH;
            if (problemRows > 0) {
                contentH += Page::GAP + Page::CAPTION_H + (float) problemRows * Page::ROW_H;
            }
            Page::Scroll body("settings#themes", top, bottom(), contentH);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            for (int i = 0; i < total; i++) {
                float cardX = left + (float) (i % columns) * (cardW + CARD_GAP);
                float cardY = y + (float) (i / columns) * (cardH + CARD_GAP);
                if (!Page::shown(cardY, cardH)) {
                    continue;
                }
                ThemeStore::Entry entry = entries[(size_t) i];
                card(entry, cardX, cardY, cardW, blocked);
            }
            y += gridH;
            if (problemRows > 0) {
                y += Page::GAP;
                Page::caption("当前主题的问题", y);
                y += Page::CAPTION_H;
                Page::card(y, problemRows);
                for (int i = 0; i < problemRows; i++) {
                    float rowY = y + (float) i * Page::ROW_H;
                    UiWidgets::icon(Ui::glyph(Icon::WARNING), left + 22.0f, rowY + Page::ROW_H * 0.5f,
                                    UiTheme::warningInk(), 11.0f);
                    std::string line = UiFont::fitEnd(problems[(size_t) i], UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                                      width - 60.0f);
                    UiRender::textY(line, left + 38.0f, rowY, Page::ROW_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                    UiWidgets::TEXT_CONTROL);
                }
            }
            body.end();
        }

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return text;
        }

        bool matches(const ThemeCatalog::Entry& entry, const std::string& query) {
            if (query.empty()) {
                return true;
            }
            std::string needle = lower(query);
            for (const std::string* field : {&entry.name, &entry.author, &entry.description, &entry.id}) {
                if (lower(*field).find(needle) != std::string::npos) {
                    return true;
                }
            }
            return false;
        }

        void picture(const std::string& url, float x, float y, float w, float h, float radius, int glyph) {
            const ThemeCatalog::Picture* shown = ThemeCatalog::picture(url);
            if (shown == nullptr || shown->width <= 0 || shown->height <= 0) {
                UiRender::roundRect(x, y, w, h, radius, UiTheme::surfaceRaised());
                if (glyph != 0) {
                    UiWidgets::icon(Ui::glyph(glyph), x + w * 0.5f, y + h * 0.5f, UiTheme::textMuted(),
                                    std::min(w, h) * 0.36f);
                }
                return;
            }
            float u = 1.0f;
            float v = 1.0f;
            float aspect = w / h;
            float image = (float) shown->width / (float) shown->height;
            if (aspect > image) {
                v = image / aspect;
            } else {
                u = aspect / image;
            }
            ShaderUtil::roundTex(UiRender::transformX(x), UiRender::transformY(y), UiRender::transformW(w),
                                 UiRender::transformW(h), UiRender::transformW(radius), shown->texture,
                                 (1.0f - u) * 0.5f, (1.0f - v) * 0.5f, (1.0f + u) * 0.5f, (1.0f + v) * 0.5f,
                                 UiRender::applyAlpha(0xFFFFFFFFu));
        }

        float tag(const std::string& text, float x, float centreY, float limit, uint32_t fill, uint32_t ink) {
            constexpr float height = 18.0f;
            constexpr float padding = 6.0f;
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 2.0f * padding;
            if (x + w > limit) {
                return 0.0f;
            }
            float y = centreY - height * 0.5f;
            UiRender::roundRect(x, y, w, height, 6.0f, fill);
            UiRender::textY(text, x + padding, y, height, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            return w;
        }

        std::string sizeLabel(uint64_t size) {
            if (size == 0) {
                return {};
            }
            if (size < 1000000) {
                return std::to_string(std::max<uint64_t>(1, (size + 500) / 1000)) + " KB";
            }
            return std::to_string((size + 500000) / 1000000) + " MB";
        }

        float button(const std::string& id, const std::string& text, int glyph, float right, float cy, bool primary,
                     bool blocked, bool& pressed) {
            float w = Page::buttonWidth(text, glyph);
            pressed = Page::button(id, text, right - w, cy - Page::FIELD_H * 0.5f, w, primary, blocked, glyph);
            return right - w;
        }

        float actions(const ThemeCatalog::Entry& entry, float right, float cy, bool blocked) {
            using ThemeCatalog::Local;
            std::string id = "settings#themes#online#" + entry.id;
            if (ThemeCatalog::busy(entry.id)) {
                Page::progressRing(right - 10.0f, cy, ThemeCatalog::progress(entry.id));
                std::string text = "下载中";
                float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(text, right - 26.0f - w, cy - 12.0f, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                return right - 26.0f - w;
            }
            bool pressed = false;
            bool current = ThemeRuntime::current() == entry.id;
            Local local = ThemeCatalog::local(entry);
            if (local == Local::Missing) {
                float x = button(id + "#apply", "下载并应用", Icon::DOWNLOAD, right, cy, true, blocked, pressed);
                if (pressed) {
                    ThemeCatalog::install(entry.id, true);
                }
                x = button(id + "#get", "下载", 0, x - 8.0f, cy, false, blocked, pressed);
                if (pressed) {
                    ThemeCatalog::install(entry.id, false);
                }
                return x;
            }
            if (local == Local::Current && current) {
                std::string text = "使用中";
                float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(text, right - w, cy - 12.0f, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                UiWidgets::check(right - w - 12.0f, cy, UiTheme::accent(), 9.0f);
                return right - w - 22.0f;
            }
            if (local == Local::Current) {
                float x = button(id + "#use", "应用", Icon::CHECK, right, cy, true, blocked, pressed);
                if (pressed) {
                    Appearance::setTheme(entry.id);
                }
                return x;
            }
            float x = button(id + "#update", "更新", Icon::REFRESH, right, cy, true, blocked, pressed);
            if (pressed) {
                ThemeCatalog::install(entry.id, false);
            }
            if (!current) {
                x = button(id + "#use", "应用", 0, x - 8.0f, cy, false, blocked, pressed);
                if (pressed) {
                    Appearance::setTheme(entry.id);
                }
            }
            return x;
        }

        float stateTags(const ThemeCatalog::Entry& entry, float x, float centreY, float limit) {
            using ThemeCatalog::Local;
            Local local = ThemeCatalog::local(entry);
            if (local == Local::Missing) {
                return x;
            }
            bool current = ThemeRuntime::current() == entry.id;
            bool fresh = local == Local::Current;
            std::string text = fresh ? (current ? "使用中" : "已安装") : "可更新";
            uint32_t fill = fresh ? UiTheme::accentSoft(40) : UiTheme::surfaceRaised();
            uint32_t ink = fresh ? UiTheme::accentText() : UiTheme::warningInk();
            float w = tag(text, x, centreY, limit, fill, ink);
            return w > 0.0f ? x + w + 4.0f : x;
        }

        void row(const ThemeCatalog::Entry& entry, float x, float y, float w, int index, int count, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, ROW);
            float hover =
                    UiState::motion("settings#themes#online#" + entry.id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (hover > 0.001f) {
                UiRender::roundRect(x, y, w, ROW, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * hover)),
                                    Page::rowCorners(index, count));
            }
            picture(entry.icon, x + 12.0f, y + (ROW - ICON) * 0.5f, ICON, ICON, 8.0f, Icon::PAINTBRUSH);
            float actionX = actions(entry, x + w - 14.0f, y + ROW * 0.5f, blocked);
            float textX = x + 12.0f + ICON + 12.0f;
            float limit = actionX - 14.0f;
            float titleY = entry.description.empty() ? y + (ROW - 20.0f) * 0.5f : y + 9.0f;
            float centre = titleY + 10.0f;
            std::string title = UiFont::fitEnd(entry.name, UiFont::MEDIUM, UiWidgets::TEXT_BODY, limit - textX);
            UiRender::textY(title, textX, titleY, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            float tagX = textX + UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_BODY) + 8.0f;
            if (!entry.version.empty()) {
                float tagW =
                        tag(entry.version, tagX, centre, limit, UiTheme::surfaceRaised(), UiTheme::textSecondary());
                tagX += tagW > 0.0f ? tagW + 4.0f : 0.0f;
            }
            tagX = stateTags(entry, tagX, centre, limit);
            if (!entry.author.empty() && tagX + 30.0f < limit) {
                std::string author = UiFont::fitEnd(entry.author, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, limit - tagX);
                UiRender::textY(author, tagX + 2.0f, titleY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
            }
            if (!entry.description.empty()) {
                UiRender::textY(UiFont::fitEnd(entry.description, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, limit - textX),
                                textX, y + 30.0f, 16.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (!blocked && NewUi::click(x, y, w, ROW)) {
                UiSound::request(UiSound::PAGE);
                opened = entry.id;
            }
        }

        void message(const std::string& text, bool loading, float left, float width, float top) {
            float cy = top + std::max(60.0f, (bottom() - top) * 0.4f);
            if (loading) {
                Page::spinner(left + width * 0.5f, cy - 26.0f, 9.0f, UiTheme::textMuted());
            }
            Page::centredText(text, left + width * 0.5f, cy - 11.0f, 22.0f, UiTheme::textMuted(),
                              UiWidgets::TEXT_CONTROL);
        }

        void onlineActions(float right, float top, float room, bool covered) {
            float iconY = top + (Segments::HEIGHT - 28.0f) * 0.5f;
            bool loading = ThemeCatalog::status() == ThemeCatalog::Status::Loading;
            float x = right - 28.0f;
            if (Page::iconButton("settings#themes#refresh", Icon::REFRESH, "刷新", x, iconY, covered || loading)) {
                ThemeCatalog::refresh();
            }
            float searchW = std::min(SEARCH_W, room - 36.0f);
            if (searchW < 80.0f) {
                return;
            }
            float sx = x - 8.0f - searchW;
            float sy = top + (Segments::HEIGHT - Page::FIELD_H) * 0.5f;
            bool focused = UiInput::isFocused(SEARCH);
            UiRender::roundRect(sx, sy, searchW, Page::FIELD_H, 7.0f, UiTheme::overlay(10));
            UiRender::outline(sx, sy, searchW, Page::FIELD_H, 7.0f,
                              focused ? UiTheme::accent() : UiTheme::border(UiTheme::outlineSoft()));
            UiWidgets::icon(Ui::glyph(Icon::SEARCH), sx + 12.0f, sy + Page::FIELD_H * 0.5f, UiTheme::textFaint(), 9.0f);
            InputWidget input(SEARCH);
            input.area(sx + 24.0f, searchW - 30.0f, UiWidgets::TEXT_CONTROL, 13.0f)
                    .limit(64)
                    .hint("搜索主题")
                    .bounds(sx, sy, searchW, Page::FIELD_H)
                    .block(covered);
            input.paint();
        }

        void onlineList(float left, float width, float top, bool covered) {
            ThemeCatalog::Status status = ThemeCatalog::status();
            const std::vector<ThemeCatalog::Entry>& all = ThemeCatalog::entries();
            if (all.empty()) {
                if (status == ThemeCatalog::Status::Failed) {
                    message("无法加载主题列表：" + ThemeCatalog::error(), false, left, width, top);
                } else if (status == ThemeCatalog::Status::Ready) {
                    message("还没有可下载的主题", false, left, width, top);
                } else {
                    message("正在加载", true, left, width, top);
                }
                return;
            }
            std::string query = Ui::trim(UiInput::get(SEARCH));
            std::vector<const ThemeCatalog::Entry*> shown;
            for (const ThemeCatalog::Entry& entry : all) {
                if (matches(entry, query)) {
                    shown.push_back(&entry);
                }
            }
            if (shown.empty()) {
                message("没有找到匹配的主题", false, left, width, top);
                return;
            }
            int count = (int) shown.size();
            Page::Scroll body("settings#themes#online", top, bottom(), (float) count * ROW);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y0 = body.top - body.offset;
            Page::card(left, y0, width, (float) count * ROW);
            for (int i = 0; i < count; i++) {
                float y = y0 + (float) i * ROW;
                if (Page::shown(y, ROW)) {
                    row(*shown[(size_t) i], left, y, width, i, count, blocked);
                }
            }
            body.end();
        }

        void detail(const ThemeCatalog::Entry& entry, float left, float width, bool covered) {
            float top = Page::top();
            if (Page::back("settings#themes#back", "返回", left, top, covered)) {
                opened.clear();
                return;
            }
            UiRender::textY("在线主题", left + 36.0f, top, 28.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
            std::vector<std::string> lines = entry.description.empty()
                    ? std::vector<std::string>()
                    : UiFont::wrap(entry.description, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width - 8.0f);
            float previewW = std::floor((width - PREVIEW_GAP) * 0.5f);
            float previewH = std::round(previewW * PREVIEW_RATIO);
            int previewRows = ((int) entry.previews.size() + 1) / 2;
            float headH = HEAD_ICON + 18.0f;
            float textH = lines.empty() ? 0.0f : (float) lines.size() * 22.0f + 12.0f;
            float galleryH = previewRows > 0 ? (float) previewRows * (previewH + PREVIEW_GAP) : 0.0f;
            Page::Scroll body("settings#themes#detail#" + entry.id, top + 40.0f, bottom(), headH + textH + galleryH);
            bool outside = body.begin();
            bool blocked = outside || covered;
            float y = body.top - body.offset;
            float x = left;
            picture(entry.icon, x, y, HEAD_ICON, HEAD_ICON, 10.0f, Icon::PAINTBRUSH);
            float actionX = actions(entry, x + width, y + HEAD_ICON * 0.5f, blocked);
            float textX = x + HEAD_ICON + 16.0f;
            float limit = actionX - 16.0f;
            std::string name = UiFont::fitEnd(entry.name, UiFont::BOLD, UiWidgets::TEXT_TITLE + 3.0f, limit - textX);
            UiRender::textY(name, textX, y + 6.0f, 26.0f, UiTheme::textPrimary(), UiFont::BOLD,
                            UiWidgets::TEXT_TITLE + 3.0f);
            float tagX = textX + UiFont::width(name, UiFont::BOLD, UiWidgets::TEXT_TITLE + 3.0f) + 10.0f;
            stateTags(entry, tagX, y + 19.0f, limit);
            std::vector<std::string> facts;
            if (!entry.author.empty()) {
                facts.push_back(entry.author);
            }
            if (!entry.version.empty()) {
                facts.push_back("版本 " + entry.version);
            }
            if (entry.updated.size() >= 10) {
                facts.push_back("更新于 " + entry.updated.substr(0, 10));
            }
            if (std::string size = sizeLabel(entry.size); !size.empty()) {
                facts.push_back(size);
            }
            float factX = textX;
            for (const std::string& fact : facts) {
                float w = UiFont::width(fact, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                if (factX + w > limit) {
                    break;
                }
                UiRender::textY(fact, factX, y + 36.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                UiWidgets::TEXT_SMALL);
                factX += w + 16.0f;
            }
            y += headH;
            for (const std::string& line : lines) {
                UiRender::textY(line, x + 2.0f, y, 22.0f, UiTheme::textSecondary(), UiFont::MEDIUM,
                                UiWidgets::TEXT_CONTROL);
                y += 22.0f;
            }
            if (!lines.empty()) {
                y += 12.0f;
            }
            for (size_t i = 0; i < entry.previews.size(); i++) {
                float px = x + (i % 2 == 0 ? 0.0f : previewW + PREVIEW_GAP);
                float py = y + (float) (i / 2) * (previewH + PREVIEW_GAP);
                if (Page::shown(py, previewH)) {
                    picture(entry.previews[i], px, py, previewW, previewH, 10.0f, Icon::IMAGE);
                }
            }
            body.end();
        }

        void paintSettingRow(const ThemeSetting& setting, float y, bool blocked) {
            std::string id = "settings#themes#setting#" + setting.id;
            std::string name = setting.id;
            Page::label(setting.label.empty() ? setting.id : setting.label, y);
            if (setting.type == "toggle") {
                toggle(
                        id,
                        [name] {
                            nlohmann::json now = ThemeRuntime::settingValues();
                            auto it = now.find(name);
                            return it != now.end() && it->is_boolean() && it->get<bool>();
                        },
                        [name](bool on) { ThemeRuntime::setSetting(name, on); }, y, blocked);
            } else if (setting.type == "slider") {
                auto value = std::make_shared<NumberBinding>(
                        id,
                        [name, setting] {
                            nlohmann::json now = ThemeRuntime::settingValues();
                            auto it = now.find(name);
                            return it != now.end() && it->is_number() ? it->get<double>() : setting.min;
                        },
                        [name](double picked) { ThemeRuntime::setSetting(name, picked); }, setting.min, setting.max,
                        setting.step > 0.0 ? setting.step : (setting.max - setting.min) / 100.0, "");
                SliderWidget widget(id, value);
                widget.compactTrack(Page::controlRight() - TRACK_W, y + (Page::ROW_H - BAR_H) * 0.5f, TRACK_W);
                widget.block(blocked);
                widget.paint();
            } else if (setting.type == "select") {
                std::vector<std::string> options = setting.options;
                select(id,
                       std::make_shared<ModeBinding>(
                               id,
                               [name] {
                                   nlohmann::json now = ThemeRuntime::settingValues();
                                   auto it = now.find(name);
                                   return it != now.end() && it->is_string() ? it->get<std::string>() : std::string();
                               },
                               [name](const std::string& picked) { ThemeRuntime::setSetting(name, picked); },
                               [options] { return options; }),
                       y, blocked);
            } else if (setting.type == "color") {
                auto color = std::make_shared<ColorBinding>(
                        id,
                        [name] {
                            nlohmann::json now = ThemeRuntime::settingValues();
                            auto it = now.find(name);
                            return it != now.end() && it->is_number() ? (uint32_t) it->get<double>() : 0xFF808080u;
                        },
                        [name](uint32_t argb) { ThemeRuntime::setSetting(name, ColorMath::format(argb)); });
                float swatchX = Page::controlRight() - 15.0f;
                SwatchWidget swatch(color);
                swatch.swatchAt(swatchX, y + Page::SWATCH_Y).picker(swatchX - 214.0f - 12.0f, y - 120.0f).hoverRing();
                swatch.block(blocked);
                swatch.paint();
            }
        }
    }

    void draw(float left, float width, bool covered) {
        sectionLeft = left;
        sectionWidth = width;
        if (ThemeCatalog::installing()) {
            UiState::keepAnimating();
        }
        if (view == VIEW_ONLINE && !opened.empty()) {
            if (const ThemeCatalog::Entry* entry = ThemeCatalog::find(opened)) {
                detail(*entry, left, width, covered);
                return;
            }
            opened.clear();
        }
        float top = Page::top();
        std::vector<Segments::Item> items = {{VIEW_LOCAL, "已安装"}, {VIEW_ONLINE, "在线主题"}};
        int picked = Segments::draw("settings#themes#view", view, items, left, top, covered);
        if (picked != view) {
            view = picked;
            opened.clear();
        }
        float right = left + width;
        float room = width - Segments::width(items) - 16.0f;
        float bodyTop = top + Segments::HEIGHT + HEADER_GAP;
        if (view == VIEW_ONLINE) {
            if (ThemeCatalog::status() == ThemeCatalog::Status::Idle) {
                ThemeCatalog::refresh();
            }
            onlineActions(right, top, room, covered);
            onlineList(left, width, bodyTop, covered);
            return;
        }
        localActions(right, top, covered);
        localView(left, width, bodyTop, covered);
    }

    int settingsCount() {
        return (int) ThemeRuntime::settings().size();
    }

    void settingRow(const ThemeSetting& setting, float left, float width, float y, bool blocked) {
        sectionLeft = left;
        sectionWidth = width;
        paintSettingRow(setting, y, blocked);
    }

    void settingRows(float left, float width, float y, bool blocked) {
        sectionLeft = left;
        sectionWidth = width;
        for (const ThemeSetting& setting : ThemeRuntime::settings()) {
            paintSettingRow(setting, y, blocked);
            y += Page::ROW_H;
        }
    }
}
