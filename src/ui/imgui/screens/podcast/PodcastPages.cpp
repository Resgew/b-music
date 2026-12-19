#include "ui/imgui/screens/podcast/PodcastPages.h"
#include "app/music/Account.h"
#include "app/music/Podcasts.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include <algorithm>
#include <string>
#include <vector>

namespace PodcastPages {

    namespace {
        enum Tab { TAB_PROGRAMS, TAB_ABOUT };

        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 14.0f;
        constexpr float CHIP_H = 28.0f;
        constexpr float CHIP_GAP = 8.0f;
        constexpr float CHIP_PAD = 14.0f;
        constexpr float SECTION_GAP = 28.0f;
        constexpr float SECTION_H = 28.0f;
        constexpr float SECTION_SIZE = 18.0f;
        constexpr float SECTION_BODY = 12.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr float COVER = 172.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float HEAD_SIZE = 22.0f;
        constexpr float HEAD_H = 32.0f;
        constexpr float LINE_Y = 42.0f;
        constexpr float LINE_H = 24.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float TABS_GAP = 24.0f;
        constexpr float LIST_GAP = 14.0f;
        constexpr float ABOUT_LINE = 24.0f;
        constexpr float META_SPACE = 12.0f;

        std::int64_t pickedCategory = 0;
        int radioTab = TAB_PROGRAMS;

        struct About {
            std::int64_t id = 0;
            float width = 0.0f;
            unsigned fonts = 0;
            std::string text;
            std::vector<std::string> lines;
        };

        About about;

        std::vector<MusicGrid::Card> cardsOf(const std::vector<Podcasts::Radio>& radios) {
            std::vector<MusicGrid::Card> cards;
            for (const Podcasts::Radio& radio : radios) {
                MusicGrid::Card card;
                card.key = std::to_string(radio.id);
                card.cover = radio.cover;
                card.glyph = Icon::PODCAST;
                card.title = radio.name;
                card.detail = !radio.hint.empty() ? radio.hint : radio.host;
                card.badge = MusicRows::amount(radio.plays);
                cards.push_back(std::move(card));
            }
            return cards;
        }

        float chipWidth(const std::string& text) {
            return UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + CHIP_PAD * 2.0f;
        }

        bool chip(const std::string& id, const std::string& text, float x, float y, bool selected, bool blocked) {
            float w = chipWidth(text);
            bool hovered = !blocked && NewUi::hit(x, y, w, CHIP_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            UiRender::roundRect(x, y, w, CHIP_H, CHIP_H * 0.5f,
                                selected ? UiTheme::accentSoft(60) : UiTheme::surfaceRaised());
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, CHIP_H, CHIP_H * 0.5f, UiTheme::overlay(Ui::round(14 * lit)));
            }
            UiRender::textLine(text, x + CHIP_PAD, y, CHIP_H,
                               selected ? UiTheme::accentText() : UiTheme::textSecondary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, CHIP_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        struct Chip {
            std::int64_t id = 0;
            std::string label;
        };

        std::vector<Chip> chipsOf(const Podcasts::Discover& state) {
            std::vector<Chip> chips;
            chips.push_back({0, "推荐"});
            for (const Podcasts::Category& category : state.categories) {
                chips.push_back({category.id, category.name});
            }
            return chips;
        }

        float chipsHeight(const std::vector<Chip>& chips, float width) {
            float x = 0.0f;
            int rows = 1;
            for (const Chip& item : chips) {
                float w = chipWidth(item.label);
                if (x > 0.0f && x + w > width) {
                    rows++;
                    x = 0.0f;
                }
                x += w + CHIP_GAP;
            }
            return (float) rows * CHIP_H + (float) (rows - 1) * CHIP_GAP;
        }

        void drawChips(const std::vector<Chip>& chips, float left, float right, float y, float top, float bottom,
                       bool blocked) {
            float x = left;
            for (const Chip& item : chips) {
                float w = chipWidth(item.label);
                if (x > left && x + w > right) {
                    x = left;
                    y += CHIP_H + CHIP_GAP;
                }
                if (y + CHIP_H > top && y < bottom &&
                    chip("podcast#chip#" + std::to_string(item.id), item.label, x, y, pickedCategory == item.id,
                         blocked)) {
                    pickedCategory = item.id;
                }
                x += w + CHIP_GAP;
            }
        }

        float sectionHeight(const Podcasts::Section& section, float width) {
            return SECTION_GAP + SECTION_H + SECTION_BODY + MusicGrid::height(section.radios.size(), width, false);
        }

        const std::vector<std::string>& aboutLines(const Podcasts::Radio& radio, float width) {
            if (about.id != radio.id || about.width != width || about.fonts != UiFont::generation() ||
                about.text != radio.description) {
                about.id = radio.id;
                about.width = width;
                about.fonts = UiFont::generation();
                about.text = radio.description;
                about.lines.clear();
                std::string clean;
                for (char c : radio.description) {
                    if (c != '\r') {
                        clean += c;
                    }
                }
                for (const std::string& line : UiFont::wrap(clean, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width)) {
                    about.lines.push_back(line);
                }
            }
            return about.lines;
        }

        void radioHeader(const Podcasts::Radio& radio, bool playable, float left, float right, float y, bool blocked) {
            MusicRows::cover(radio.cover, left, y, COVER, COVER_RADIUS, Icon::PODCAST);
            float x = left + COVER + TEXT_GAP;
            float room = std::max(0.0f, right - x);
            UiSelection::textLine(UiFont::fitEnd(radio.name, UiFont::BOLD, HEAD_SIZE, room), x, y, HEAD_H,
                               UiTheme::textPrimary(), UiFont::BOLD, HEAD_SIZE);
            float lineY = y + LINE_Y;
            if (!radio.host.empty()) {
                if (MusicRows::textLink("radio#host", radio.host, x, lineY, LINE_H, room, UiWidgets::TEXT_CONTROL,
                                        UiTheme::textSecondary(), UiTheme::textPrimary(),
                                        blocked || radio.hostId <= 0) &&
                    radio.hostId > 0) {
                    MainWindow::showUser(radio.hostId);
                }
            }
            lineY += LINE_H;
            float metaX = x;
            std::vector<std::string> parts;
            if (!radio.category.empty()) {
                parts.push_back(radio.category);
            }
            if (radio.programs > 0) {
                parts.push_back(std::to_string(radio.programs) + " 期节目");
            }
            std::string plays = MusicRows::amount(radio.plays);
            if (!plays.empty() && radio.plays > 0) {
                parts.push_back(plays + " 次播放");
            }
            for (const std::string& part : parts) {
                if (metaX >= right) {
                    break;
                }
                std::string text = UiFont::fitEnd(part, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, right - metaX);
                UiSelection::textLine(text, metaX, lineY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
                metaX += UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + META_SPACE;
            }
            float actionsY = y + COVER - BUTTON_H;
            const std::string play = "播放全部";
            float playW = Page::buttonWidth(play, Icon::PLAY);
            if (Page::button("radio#play", play, x, actionsY, playW, true, blocked || !playable, Icon::PLAY,
                             BUTTON_H)) {
                Podcasts::play(radio.id, 0);
            }
            bool on = radio.subscribed;
            std::string count = MusicRows::amount(radio.subscribers);
            std::string label = std::string(on ? "已订阅" : "订阅") + (count.empty() ? "" : " " + count);
            int glyph = on ? Icon::CHECK : Icon::PLUS;
            float w = Page::buttonWidth(label, glyph);
            if (Page::button("radio#subscribe", label, x + playW + BUTTON_GAP, actionsY, w, false, blocked, glyph,
                             BUTTON_H)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Podcasts::subscribe(radio.id, !on);
                }
            }
        }

        std::vector<MusicRows::Row> voiceRows(const Podcasts::Voices& voices) {
            std::vector<MusicRows::Row> rows;
            for (const Podcasts::Program& program : voices.items) {
                MusicRows::Row row;
                row.key = "voice#" + std::to_string(program.id);
                row.cover = program.cover;
                row.glyph = Icon::MIC;
                row.title = program.name;
                row.detail = program.radio;
                std::string heard = MusicRows::amount(program.listeners);
                if (!heard.empty() && program.listeners > 0) {
                    row.extra = heard + " 次播放";
                }
                row.stat = MusicRows::clock(program.durationMs);
                row.voice = program.song.id;
                rows.push_back(std::move(row));
            }
            return rows;
        }

        float voicesHeight(const std::vector<MusicRows::Row>& rows) {
            return rows.empty() ? 0.0f
                                : SECTION_GAP + SECTION_H + SECTION_BODY + (float) rows.size() * MusicRows::ROW_H;
        }

        std::vector<MusicRows::Row> programRows(const Podcasts::Detail& detail) {
            std::vector<MusicRows::Row> rows;
            for (const Podcasts::Program& program : detail.programs) {
                MusicRows::Row row;
                row.key = "program#" + std::to_string(program.id);
                row.cover = program.cover;
                row.glyph = Icon::MIC;
                row.title = program.name;
                row.detail = MusicRows::day(program.created);
                if (program.serial > 0) {
                    row.extra = "第 " + std::to_string(program.serial) + " 期";
                }
                std::string heard = MusicRows::amount(program.listeners);
                if (!heard.empty() && program.listeners > 0) {
                    row.extra = MusicRows::joined({row.extra, heard + " 次播放"});
                }
                row.stat = MusicRows::clock(program.durationMs);
                row.voice = program.song.id;
                rows.push_back(std::move(row));
            }
            return rows;
        }
    }

    void drawDiscover() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Podcasts::Discover& state = Podcasts::discover();
        std::vector<Chip> chips = chipsOf(state);
        if (std::none_of(chips.begin(), chips.end(), [](const Chip& item) { return item.id == pickedCategory; })) {
            pickedCategory = 0;
        }
        float chipsOffset = TITLE_H + TITLE_GAP;
        float bodyOffset = chipsOffset + chipsHeight(chips, width);
        float bodyH = 0.0f;
        std::vector<MusicGrid::Card> cards;
        const Podcasts::Listing* listing = nullptr;
        bool footer = false;
        std::vector<MusicRows::Row> voices;
        if (pickedCategory == 0) {
            voices = voiceRows(Podcasts::voices());
            bodyH += voicesHeight(voices);
            for (const Podcasts::Section& section : state.sections) {
                bodyH += sectionHeight(section, width);
            }
            footer = state.loading || !state.problem.empty() || (state.loaded && state.sections.empty());
            bodyH += footer ? SECTION_GAP + MusicGrid::STATUS_H : SECTION_GAP;
        } else {
            listing = &Podcasts::category(pickedCategory);
            cards = cardsOf(listing->radios);
            footer = listing->loading || listing->more || !listing->problem.empty() || cards.empty();
            bodyH = SECTION_GAP * 0.5f + MusicGrid::height(cards.size(), width, false) +
                    MusicGrid::footerHeight(footer);
        }
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        Page::Scroll scroll("podcast#" + std::to_string(pickedCategory), top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            UiSelection::textLine("播客", left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        }
        drawChips(chips, left, right, y + chipsOffset, top, bottom, blocked);
        float cursor = y + bodyOffset;
        if (listing == nullptr) {
            float voicesH = voicesHeight(voices);
            if (voicesH > 0.0f && cursor + voicesH >= top && cursor <= bottom) {
                float titleY = cursor + SECTION_GAP;
                UiSelection::textLine("推荐声音", left, titleY, SECTION_H, UiTheme::textPrimary(), UiFont::BOLD,
                                   SECTION_SIZE);
                float listY = titleY + SECTION_H + SECTION_BODY;
                int clicked = MusicRows::list(voices, left, listY, width, MusicRows::ROW_H, top, bottom, std::string(),
                                              blocked);
                if (clicked >= 0) {
                    Podcasts::playVoice((size_t) clicked);
                }
            }
            cursor += voicesH;
            for (const Podcasts::Section& section : state.sections) {
                float h = sectionHeight(section, width);
                if (cursor + h >= top && cursor <= bottom) {
                    float titleY = cursor + SECTION_GAP;
                    UiSelection::textLine(UiFont::fitEnd(section.title, UiFont::BOLD, SECTION_SIZE, width), left, titleY,
                                       SECTION_H, UiTheme::textPrimary(), UiFont::BOLD, SECTION_SIZE);
                    float gridY = titleY + SECTION_H + SECTION_BODY;
                    int clicked = MusicGrid::draw("podcast#" + section.title, cardsOf(section.radios), left, gridY,
                                                  width, top, bottom, false, blocked);
                    if (clicked >= 0) {
                        MainWindow::showRadio(section.radios[(size_t) clicked].id);
                    }
                }
                cursor += h;
            }
            if (footer &&
                MusicGrid::footer("podcast#status", state.problem, state.loading,
                                  state.loaded && state.sections.empty(), "暂时没有推荐", left, right,
                                  cursor + SECTION_GAP, blocked)) {
                Podcasts::refreshDiscover();
            }
        } else {
            float gridY = cursor + SECTION_GAP * 0.5f;
            int clicked = MusicGrid::draw("podcast#category", cards, left, gridY, width, top, bottom, false, blocked);
            if (clicked >= 0) {
                MainWindow::showRadio(listing->radios[(size_t) clicked].id);
            }
            float footY = gridY + MusicGrid::height(cards.size(), width, false);
            if (MusicGrid::footer("podcast#category#status", listing->problem, listing->loading || listing->more,
                                  cards.empty(), "这个分类还没有播客", left, right, footY, blocked)) {
                Podcasts::moreCategory(pickedCategory);
            }
        }
        scroll.end();
        if (listing != nullptr && listing->more && !listing->loading && listing->problem.empty() &&
            scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            Podcasts::moreCategory(pickedCategory);
        }
    }

    void openMine() {
        Podcasts::refreshSubscribed();
    }

    void drawMine() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Podcasts::Listing& state = Podcasts::subscribed();
        std::vector<MusicGrid::Card> cards = cardsOf(state.radios);
        bool footer = state.loading || state.more || !state.problem.empty() || cards.empty();
        float gridOffset = TITLE_H + TITLE_GAP;
        float gridH = MusicGrid::height(cards.size(), width, false);
        float contentH = gridOffset + gridH + MusicGrid::footerHeight(footer) + MainWindow::contentInset();
        Page::Scroll scroll("myPodcast", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            const std::string title = "我的播客";
            UiSelection::textLine(title, left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            if (!state.radios.empty()) {
                float countX = left + UiFont::width(title, UiFont::BOLD, TITLE_SIZE) + 10.0f;
                UiSelection::textLine(std::to_string(state.radios.size()), countX, y + 4.0f, TITLE_H, UiTheme::textMuted(),
                                   UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
        }
        float gridY = y + gridOffset;
        int clicked = MusicGrid::draw("myPodcast#grid", cards, left, gridY, width, top, bottom, false, blocked);
        if (clicked >= 0) {
            MainWindow::showRadio(state.radios[(size_t) clicked].id);
        }
        if (MusicGrid::footer("myPodcast#status", state.problem, state.loading || state.more, cards.empty(),
                              "还没有订阅播客", left, right, gridY + gridH, blocked)) {
            Podcasts::moreSubscribed();
        }
        scroll.end();
        if (state.more && !state.loading && state.problem.empty() &&
            scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            Podcasts::moreSubscribed();
        }
    }

    void openRadio(std::int64_t id) {
        radioTab = TAB_PROGRAMS;
        Podcasts::open(id);
    }

    void drawRadio(std::int64_t id) {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Podcasts::Detail& detail = Podcasts::get(id);
        if (!detail.loaded) {
            float h = std::max(MusicGrid::STATUS_H, (bottom - top) * 0.6f);
            if (!detail.problem.empty()) {
                if (MusicGrid::footer("radio#load", detail.problem, false, false, std::string(), left, right,
                                      top + (h - MusicGrid::STATUS_H) * 0.5f, false)) {
                    Podcasts::open(id);
                }
            } else {
                Page::spinner((left + right) * 0.5f, top + h * 0.5f, 9.0f, UiTheme::accent());
            }
            return;
        }
        std::vector<MusicRows::Row> rows = programRows(detail);
        float tabsOffset = COVER + TABS_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + LIST_GAP;
        bool footer = detail.listing || detail.more || !detail.listProblem.empty() || rows.empty();
        float bodyH = 0.0f;
        if (radioTab == TAB_ABOUT) {
            const std::vector<std::string>& lines = aboutLines(detail.radio, width);
            bodyH = std::max<float>(1.0f, (float) lines.size()) * ABOUT_LINE + MusicGrid::END_GAP;
        } else {
            bodyH = (float) rows.size() * MusicRows::ROW_H + MusicGrid::footerHeight(footer);
        }
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        Page::Scroll scroll("radio#" + std::to_string(id) + "#" + std::to_string(radioTab), top, bottom, contentH, left,
                            width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + COVER > top) {
            radioHeader(detail.radio, !detail.programs.empty(), left, right, y, blocked);
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            int total = std::max(detail.total, (int) detail.programs.size());
            std::vector<Segments::Item> tabs = {
                    {TAB_PROGRAMS, "节目", Icon::MIC, 0, total > 0 ? std::to_string(total) : ""},
                    {TAB_ABOUT, "播客详情", Icon::INFO, 0, ""}};
            radioTab = Segments::draw("radio", radioTab, tabs, left, tabsY, blocked, width);
        }
        float bodyY = y + bodyOffset;
        if (radioTab == TAB_ABOUT) {
            const std::vector<std::string>& lines = aboutLines(detail.radio, width);
            if (lines.empty()) {
                UiRender::textLine("暂无播客介绍", left, bodyY, ABOUT_LINE, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            UiSelection::paragraph(lines, left, bodyY, ABOUT_LINE, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                   detail.radio.description);
            for (size_t i = 0; i < lines.size(); i++) {
                float lineY = bodyY + (float) i * ABOUT_LINE;
                if (lineY + ABOUT_LINE >= top && lineY <= bottom) {
                    UiRender::textLine(lines[i], left, lineY, ABOUT_LINE, UiTheme::textSecondary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
            }
        } else {
            int clicked =
                    MusicRows::list(rows, left, bodyY, width, MusicRows::ROW_H, top, bottom, std::string(), blocked);
            if (clicked >= 0) {
                Podcasts::play(id, (size_t) clicked);
            }
            float footY = bodyY + (float) rows.size() * MusicRows::ROW_H;
            if (MusicGrid::footer("radio#programs", detail.listProblem, detail.listing || detail.more, rows.empty(),
                                  "还没有节目", left, right, footY, blocked)) {
                Podcasts::morePrograms(id);
            }
        }
        scroll.end();
        if (radioTab == TAB_PROGRAMS && detail.more && !detail.listing && detail.listProblem.empty() &&
            scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            Podcasts::morePrograms(id);
        }
    }
}
