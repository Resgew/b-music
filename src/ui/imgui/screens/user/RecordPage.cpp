#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/screens/user/RecordPage.h"
#include "app/music/Account.h"
#include "app/music/Users.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace RecordPage {

    namespace {
        enum Tab { TAB_WEEK, TAB_ALL };

        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 14.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr int PREFETCH = 8;
        const float BAR_HEIGHTS[3] = {0.235f, 0.335f, 0.175f};

        int tab = TAB_WEEK;

        bool self(std::int64_t id) {
            return Account::signedIn() && Account::profile().userId == id;
        }

        std::string titleOf(std::int64_t id, const Users::Detail& detail) {
            if (self(id)) {
                return "我的听歌排行";
            }
            return detail.nickname.empty() ? std::string("听歌排行") : detail.nickname + "的听歌排行";
        }
    }

    void paintCover(float x, float y, float size, float radius) {
        UiRender::roundRectGradientV(x, y, size, size, radius, UiRender::color(233, 160, 200),
                                     UiRender::color(118, 150, 232));
        UiRender::roundRectGradient(x, y, size, size, radius, UiRender::color(176, 110, 214, 0),
                                    UiRender::color(176, 110, 214, 70));
        float bar = size * 0.075f;
        float gap = size * 0.115f;
        float base = y + size * 0.665f;
        float center = x + size * 0.5f;
        for (int i = 0; i < 3; i++) {
            float height = size * BAR_HEIGHTS[i];
            float left = center + (float) (i - 1) * gap - bar * 0.5f;
            UiRender::roundRect(left, base - height, bar, height, bar * 0.5f, UiRender::color(255, 255, 255, 242));
        }
    }

    void open(std::int64_t id) {
        tab = TAB_WEEK;
        Users::open(id);
        Users::reloadRecord(id, true);
        Users::reloadRecord(id, false);
    }

    void draw(std::int64_t id) {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Users::Detail& detail = Users::get(id);
        bool week = tab == TAB_WEEK;
        const Users::Record& record = Users::record(id, week);
        std::vector<MusicRows::Row> items;
        items.reserve(record.songs.size());
        for (size_t i = 0; i < record.songs.size(); i++) {
            MusicRows::Row row = MusicRows::songRow(record.songs[i]);
            row.key = "record#" + std::to_string(tab) + "#" + std::to_string(i);
            if (i < record.counts.size() && record.counts[i] > 0) {
                row.stat = std::to_string(record.counts[i]) + " 次";
            }
            items.push_back(std::move(row));
        }
        float tabsOffset = TITLE_H + TITLE_GAP;
        float listOffset = tabsOffset + Segments::HEIGHT + TITLE_GAP;
        bool footer = record.loading || !record.problem.empty() || items.empty();
        float contentH = listOffset + (float) items.size() * MusicRows::ROW_H + MusicGrid::footerHeight(footer) +
                MainWindow::contentInset();
        int playingRow = MusicRows::playingIndex(record.songs);
        std::string scrollId = "record#" + std::to_string(id) + "#" + std::to_string(tab);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("record#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            std::string title = titleOf(id, detail);
            UiSelection::textLine(title, left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            if (detail.listened > 0) {
                float countX = left + UiFont::width(title, UiFont::BOLD, TITLE_SIZE) + 10.0f;
                UiSelection::textLine("累计听歌 " + std::to_string(detail.listened) + " 首", countX, y + 4.0f, TITLE_H,
                                   UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            const std::string play = "播放全部";
            float playW = Page::buttonWidth(play, Icon::PLAY);
            SongSelection::entry("record", right - playW - 78, y + (TITLE_H - BUTTON_H) / 2, blocked, BUTTON_H);
            if (Page::button("record#play", play, right - playW, y + (TITLE_H - BUTTON_H) * 0.5f, playW, true,
                             blocked || record.songs.empty(), Icon::PLAY, BUTTON_H)) {
                Player::playAll(record.songs);
            }
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            std::vector<Segments::Item> tabs = {{TAB_WEEK, "最近一周", Icon::HISTORY, 0, std::string()},
                                                {TAB_ALL, "所有时间", Icon::STAR, 0, std::string()}};
            tab = Segments::draw("record", tab, tabs, left, tabsY, blocked, width);
        }
        float listY = y + listOffset;
        SongSelection::List selection(scrollId, record.songs);
        int count = (int) items.size();
        MusicRows::card(left, listY, width, MusicRows::ROW_H, count, top, bottom);
        int first = std::max(0, (int) std::floor((top - listY) / MusicRows::ROW_H));
        int last = std::min(count - 1, (int) std::ceil((bottom - listY) / MusicRows::ROW_H));
        for (int i = first; i <= last; i++) {
            if (MusicRows::row(items[(size_t) i], left, listY + (float) i * MusicRows::ROW_H, width, MusicRows::ROW_H,
                               i, count, std::string(), blocked || locate.hovered, &selection)) {
                Player::play(record.songs, (size_t) i);
            }
        }
        for (int i = std::max(0, first - PREFETCH); i <= std::min(count - 1, last + PREFETCH); i++) {
            if (i < first || i > last) {
                MusicRows::prefetch(record.songs[(size_t) i].cover);
            }
        }
        float footY = listY + (float) count * MusicRows::ROW_H;
        if (MusicGrid::footer("record#status", record.problem, record.loading && items.empty(), items.empty(),
                              record.loaded ? "还没有听歌记录" : std::string(), left, right, footY, blocked)) {
            Users::reloadRecord(id, week);
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo(scrollId,
                           MusicRows::locateTarget(listOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
    }
}
