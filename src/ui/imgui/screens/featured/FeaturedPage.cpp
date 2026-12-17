#include "ui/imgui/screens/featured/FeaturedPage.h"
#include "app/music/Featured.h"
#include "app/music/Playlists.h"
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
#include "ui/imgui/screens/music/Chips.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace FeaturedPage {

    namespace {
        enum Tab { TAB_PLAZA, TAB_CHARTS, TAB_ALBUMS };

        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 14.0f;
        constexpr float TABS_GAP = 20.0f;
        constexpr float BODY_GAP = 20.0f;
        constexpr float GROUP_GAP = 14.0f;
        constexpr float GROUP_LABEL_W = 64.0f;
        constexpr float SECTION_GAP = 28.0f;
        constexpr float SECTION_H = 28.0f;
        constexpr float SECTION_SIZE = 18.0f;
        constexpr float SECTION_BODY = 12.0f;
        constexpr float CHART_H = 116.0f;
        constexpr float CHART_GAP = 16.0f;
        constexpr float CHART_MIN = 320.0f;
        constexpr float CHART_RADIUS = 12.0f;
        constexpr float CHART_TITLE_SIZE = 15.0f;
        constexpr float CHART_TITLE_TOP = 14.0f;
        constexpr float CHART_TITLE_LINE = 24.0f;
        constexpr float CHART_PREVIEW_TOP = 46.0f;
        constexpr float CHART_PREVIEW_LINE = 21.0f;
        constexpr float RANK_W = 18.0f;
        constexpr size_t PREVIEW_ROWS = 3;
        constexpr float LOAD_AHEAD = 600.0f;

        const std::string ALL = "全部";
        const std::string QUALITY = "精品";
        const std::string MORE = "更多分类";

        struct Area {
            const char* code;
            const char* label;
        };

        constexpr Area AREAS[] = {{"ALL", "全部"}, {"ZH", "华语"}, {"EA", "欧美"}, {"KR", "韩国"}, {"JP", "日本"}};

        int tab = TAB_PLAZA;
        std::string category = ALL;
        bool quality = false;
        bool expanded = false;
        int area = 0;

        std::vector<Chips::Chip> plazaChips(const Playlists::Catalogue& catalogue) {
            std::vector<Chips::Chip> chips = {{ALL}, {QUALITY}};
            bool listed = category == ALL;
            for (const Playlists::Tag& tag : catalogue.tags) {
                if (tag.hot) {
                    chips.push_back({tag.name});
                    listed = listed || tag.name == category;
                }
            }
            if (!listed) {
                chips.push_back({category});
            }
            if (!catalogue.tags.empty()) {
                chips.push_back({MORE, expanded ? Icon::CHEVRON_UP : Icon::CHEVRON_DOWN});
            }
            return chips;
        }

        int plazaSelected(const std::vector<Chips::Chip>& chips) {
            if (quality) {
                return 1;
            }
            for (size_t i = 0; i < chips.size(); i++) {
                if (chips[i].glyph == 0 && chips[i].label == category) {
                    return (int) i;
                }
            }
            return -1;
        }

        std::vector<Chips::Chip> groupChips(const Playlists::Catalogue& catalogue, int group) {
            std::vector<Chips::Chip> chips;
            for (const Playlists::Tag& tag : catalogue.tags) {
                if (tag.group == group) {
                    chips.push_back({tag.name});
                }
            }
            return chips;
        }

        float panelHeight(const Playlists::Catalogue& catalogue, float width) {
            if (!expanded) {
                return 0.0f;
            }
            float h = 0.0f;
            for (size_t g = 0; g < catalogue.groups.size(); g++) {
                std::vector<Chips::Chip> chips = groupChips(catalogue, (int) g);
                if (!chips.empty()) {
                    h += GROUP_GAP + Chips::flowHeight(chips, width - GROUP_LABEL_W);
                }
            }
            return h;
        }

        void pick(const std::string& name, bool best) {
            category = name;
            quality = best;
            expanded = false;
        }

        void panel(const Playlists::Catalogue& catalogue, float left, float right, float y, float top, float bottom,
                   bool blocked) {
            for (size_t g = 0; g < catalogue.groups.size(); g++) {
                std::vector<Chips::Chip> chips = groupChips(catalogue, (int) g);
                if (chips.empty()) {
                    continue;
                }
                y += GROUP_GAP;
                float h = Chips::flowHeight(chips, right - left - GROUP_LABEL_W);
                if (y + h > top && y < bottom) {
                    UiRender::textLine(catalogue.groups[g], left, y, Chips::HEIGHT, UiTheme::textMuted(),
                                       UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    int selected = -1;
                    for (size_t i = 0; i < chips.size(); i++) {
                        if (!quality && chips[i].label == category) {
                            selected = (int) i;
                        }
                    }
                    int clicked = Chips::flow("featured#group#" + std::to_string(g), chips, selected,
                                              left + GROUP_LABEL_W, right, y, top, bottom, blocked);
                    if (clicked >= 0) {
                        pick(chips[(size_t) clicked].label, false);
                    }
                }
                y += h;
            }
        }

        std::vector<MusicGrid::Card> playlistCards(const std::vector<MusicSearch::Playlist>& items) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Playlist& playlist : items) {
                MusicGrid::Card card;
                card.key = std::to_string(playlist.id);
                card.cover = playlist.cover;
                card.glyph = Icon::LIST_MUSIC;
                card.title = playlist.name;
                card.badge = MusicRows::amount(playlist.plays);
                card.menu = MusicMenus::playlistOpener(playlist.id, playlist.name, playlist.creator);
                cards.push_back(std::move(card));
            }
            return cards;
        }

        std::vector<MusicGrid::Card> chartCards(const std::vector<Featured::Chart>& charts) {
            std::vector<MusicGrid::Card> cards;
            for (const Featured::Chart& chart : charts) {
                MusicGrid::Card card;
                card.key = std::to_string(chart.id);
                card.cover = chart.cover;
                card.glyph = Icon::LIST_ORDERED;
                card.title = chart.name;
                card.detail = chart.update;
                card.menu = MusicMenus::playlistOpener(chart.id, chart.name, std::string());
                cards.push_back(std::move(card));
            }
            return cards;
        }

        std::vector<MusicGrid::Card> albumCards(const std::vector<MusicSearch::Album>& albums) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Album& album : albums) {
                MusicGrid::Card card;
                card.key = std::to_string(album.id);
                card.cover = album.cover;
                card.glyph = Icon::ALBUM;
                card.title = album.name;
                card.detail = album.artists;
                cards.push_back(std::move(card));
            }
            return cards;
        }

        int chartColumns(float width) {
            return width >= CHART_MIN * 2.0f + CHART_GAP ? 2 : 1;
        }

        float officialHeight(size_t count, float width) {
            if (count == 0) {
                return 0.0f;
            }
            int columns = chartColumns(width);
            int rows = ((int) count + columns - 1) / columns;
            return (float) rows * CHART_H + (float) (rows - 1) * CHART_GAP;
        }

        void coverTile(const std::string& cover, float x, float y) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pixels = std::max(1, (int) std::lround(CHART_H * k));
            uint32_t texture = cover.empty() ? 0 : Covers::texture(cover, pixels);
            if (texture != 0) {
                UiRender::textureRound(texture, x, y, CHART_H, CHART_H, CHART_RADIUS, 0.0f, 0.0f, 1.0f, 1.0f,
                                       0xFFFFFFFFu, 1 | 4);
                return;
            }
            UiRender::roundRect(x, y, CHART_H, CHART_H, CHART_RADIUS, UiTheme::surfaceSunken(), 1 | 4);
            UiWidgets::icon(Ui::glyph(Icon::LIST_ORDERED), x + CHART_H * 0.5f, y + CHART_H * 0.5f, UiTheme::textFaint(),
                            22.0f);
        }

        bool chartCard(const Featured::Chart& chart, float x, float y, float w, bool blocked) {
            std::string id = "featured#chart#" + std::to_string(chart.id);
            bool hovered = !blocked && NewUi::hit(x, y, w, CHART_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
            UiRender::roundRect(x, y, w, CHART_H, CHART_RADIUS, UiTheme::surfaceRaised());
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, CHART_H, CHART_RADIUS, UiTheme::overlay(Ui::round(12 * lit)));
            }
            coverTile(chart.cover, x, y);
            float textX = x + CHART_H + 18.0f;
            float room = std::max(0.0f, x + w - 16.0f - textX);
            float updateW =
                    chart.update.empty() ? 0.0f : UiFont::width(chart.update, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float titleRoom = updateW > 0.0f && updateW + 12.0f < room * 0.5f ? room - updateW - 12.0f : room;
            UiRender::textLine(UiFont::fitEnd(chart.name, UiFont::BOLD, CHART_TITLE_SIZE, titleRoom), textX,
                               y + CHART_TITLE_TOP, CHART_TITLE_LINE, UiTheme::textPrimary(), UiFont::BOLD,
                               CHART_TITLE_SIZE);
            if (titleRoom < room) {
                UiRender::textLine(chart.update, textX + room - updateW, y + CHART_TITLE_TOP, CHART_TITLE_LINE,
                                   UiTheme::textFaint(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            for (size_t i = 0; i < chart.preview.size() && i < PREVIEW_ROWS; i++) {
                float lineY = y + CHART_PREVIEW_TOP + (float) i * CHART_PREVIEW_LINE;
                UiRender::textLine(std::to_string(i + 1), textX, lineY, CHART_PREVIEW_LINE, UiTheme::textMuted(),
                                   UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                float nameX = textX + RANK_W;
                float nameRoom = std::max(0.0f, textX + room - nameX);
                std::string name =
                        UiFont::fitEnd(chart.preview[i].name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, nameRoom);
                UiRender::textLine(name, nameX, lineY, CHART_PREVIEW_LINE, UiTheme::textSecondary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                float artistX = nameX + UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 8.0f;
                float artistRoom = textX + room - artistX;
                if (!chart.preview[i].artist.empty() && artistRoom > 24.0f) {
                    UiRender::textLine(
                            UiFont::fitEnd(chart.preview[i].artist, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, artistRoom),
                            artistX, lineY, CHART_PREVIEW_LINE, UiTheme::textFaint(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL, UiWidgets::TEXT_CONTROL);
                }
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, CHART_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        void sectionTitle(const std::string& text, float left, float width, float y) {
            UiSelection::textLine(UiFont::fitEnd(text, UiFont::BOLD, SECTION_SIZE, width), left, y, SECTION_H,
                               UiTheme::textPrimary(), UiFont::BOLD, SECTION_SIZE);
        }

        std::vector<Chips::Chip> areaChips() {
            std::vector<Chips::Chip> chips;
            for (const Area& item : AREAS) {
                chips.push_back({item.label});
            }
            return chips;
        }
    }

    void draw() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        float tabsOffset = TITLE_H + TITLE_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + TABS_GAP;
        int shownTab = tab;

        const Playlists::Catalogue* catalogue = nullptr;
        std::vector<Chips::Chip> chips;
        const Featured::Plaza* plaza = nullptr;
        const Featured::Charts* charts = nullptr;
        const Featured::Albums* albums = nullptr;
        std::vector<MusicGrid::Card> cards;
        std::vector<MusicGrid::Card> otherCards;
        float bodyH = 0.0f;
        float gridOffset = 0.0f;
        bool footer = false;
        std::string scrollId;

        if (shownTab == TAB_PLAZA) {
            catalogue = &Playlists::catalogue();
            chips = plazaChips(*catalogue);
            plaza = &Featured::plaza(category, quality);
            cards = playlistCards(plaza->playlists);
            footer = plaza->loading || plaza->more || !plaza->problem.empty() || cards.empty();
            gridOffset = Chips::flowHeight(chips, width) + panelHeight(*catalogue, width) + BODY_GAP;
            bodyH = gridOffset + MusicGrid::height(cards.size(), width, false) + MusicGrid::footerHeight(footer);
            scrollId = "featured#plaza#" + std::string(quality ? "q#" : "c#") + category;
        } else if (shownTab == TAB_CHARTS) {
            charts = &Featured::charts();
            otherCards = chartCards(charts->others);
            footer = charts->loading || !charts->problem.empty() ||
                    (charts->loaded && charts->official.empty() && charts->others.empty());
            if (!charts->official.empty()) {
                bodyH += SECTION_H + SECTION_BODY + officialHeight(charts->official.size(), width);
            }
            if (!otherCards.empty()) {
                bodyH += (bodyH > 0.0f ? SECTION_GAP : 0.0f) + SECTION_H + SECTION_BODY +
                        MusicGrid::height(otherCards.size(), width, false);
            }
            bodyH += MusicGrid::footerHeight(footer);
            scrollId = "featured#charts";
        } else {
            albums = &Featured::albums(AREAS[area].code);
            cards = albumCards(albums->albums);
            footer = albums->loading || albums->more || !albums->problem.empty() || cards.empty();
            gridOffset = Chips::flowHeight(areaChips(), width) + BODY_GAP;
            bodyH = gridOffset + MusicGrid::height(cards.size(), width, false) + MusicGrid::footerHeight(footer);
            scrollId = "featured#albums#" + std::string(AREAS[area].code);
        }

        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            UiSelection::textLine("精选", left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            std::vector<Segments::Item> tabs = {
                    {TAB_PLAZA, "歌单广场"}, {TAB_CHARTS, "排行榜"}, {TAB_ALBUMS, "新碟上架"}};
            tab = Segments::draw("featured", tab, tabs, left, tabsY, blocked, width);
        }
        float bodyY = y + bodyOffset;

        if (plaza != nullptr) {
            int clickedChip = Chips::flow("featured#chips", chips, plazaSelected(chips), left, right, bodyY, top,
                                          bottom, blocked);
            if (clickedChip >= 0) {
                const Chips::Chip& chip = chips[(size_t) clickedChip];
                if (chip.glyph != 0) {
                    expanded = !expanded;
                } else if (clickedChip == 1) {
                    pick(ALL, true);
                } else {
                    pick(chip.label, false);
                }
            }
            if (expanded) {
                panel(*catalogue, left, right, bodyY + Chips::flowHeight(chips, width), top, bottom, blocked);
            }
            float gridY = bodyY + gridOffset;
            int clicked = MusicGrid::draw("featured#plaza", cards, left, gridY, width, top, bottom, false, blocked);
            if (clicked >= 0) {
                MainWindow::showPlaylist(plaza->playlists[(size_t) clicked].id);
            }
            float footY = gridY + MusicGrid::height(cards.size(), width, false);
            if (footer &&
                MusicGrid::footer("featured#plaza#status", plaza->problem, plaza->loading || plaza->more, cards.empty(),
                                  "这个分类还没有歌单", left, right, footY, blocked)) {
                Featured::morePlaza(category, quality);
            }
        } else if (charts != nullptr) {
            float cursor = bodyY;
            if (!charts->official.empty()) {
                if (cursor + SECTION_H > top && cursor < bottom) {
                    sectionTitle("官方榜", left, width, cursor);
                }
                cursor += SECTION_H + SECTION_BODY;
                int columns = chartColumns(width);
                float cellW = (width - CHART_GAP * (float) (columns - 1)) / (float) columns;
                for (size_t i = 0; i < charts->official.size(); i++) {
                    int column = (int) i % columns;
                    int row = (int) i / columns;
                    float cardX = left + (float) column * (cellW + CHART_GAP);
                    float cardY = cursor + (float) row * (CHART_H + CHART_GAP);
                    if (cardY + CHART_H < top || cardY > bottom) {
                        continue;
                    }
                    if (chartCard(charts->official[i], cardX, cardY, cellW, blocked)) {
                        MainWindow::showPlaylist(charts->official[i].id);
                    }
                }
                cursor += officialHeight(charts->official.size(), width);
            }
            if (!otherCards.empty()) {
                if (cursor > bodyY) {
                    cursor += SECTION_GAP;
                }
                if (cursor + SECTION_H > top && cursor < bottom) {
                    sectionTitle("更多榜单", left, width, cursor);
                }
                cursor += SECTION_H + SECTION_BODY;
                int clicked = MusicGrid::draw("featured#charts", otherCards, left, cursor, width, top, bottom, false,
                                              blocked);
                if (clicked >= 0) {
                    MainWindow::showPlaylist(charts->others[(size_t) clicked].id);
                }
                cursor += MusicGrid::height(otherCards.size(), width, false);
            }
            if (footer &&
                MusicGrid::footer("featured#charts#status", charts->problem, charts->loading,
                                  charts->loaded && charts->official.empty() && charts->others.empty(), "暂时没有榜单",
                                  left, right, cursor, blocked)) {
                Featured::refreshCharts();
            }
        } else if (albums != nullptr) {
            int clickedArea =
                    Chips::flow("featured#areas", areaChips(), area, left, right, bodyY, top, bottom, blocked);
            if (clickedArea >= 0) {
                area = clickedArea;
            }
            float gridY = bodyY + gridOffset;
            int clicked = MusicGrid::draw("featured#albums", cards, left, gridY, width, top, bottom, false, blocked);
            if (clicked >= 0) {
                MainWindow::showAlbum(albums->albums[(size_t) clicked].id);
            }
            float footY = gridY + MusicGrid::height(cards.size(), width, false);
            if (footer &&
                MusicGrid::footer("featured#albums#status", albums->problem, albums->loading || albums->more,
                                  cards.empty(), "暂时没有新碟", left, right, footY, blocked)) {
                Featured::moreAlbums(AREAS[area].code);
            }
        }
        scroll.end();
        if (scroll.offset + (bottom - top) <= contentH - LOAD_AHEAD) {
            return;
        }
        if (plaza != nullptr && plaza->more && !plaza->loading && plaza->problem.empty()) {
            Featured::morePlaza(category, quality);
        } else if (albums != nullptr && albums->more && !albums->loading && albums->problem.empty()) {
            Featured::moreAlbums(AREAS[(size_t) area].code);
        }
    }
}
