#include "ui/imgui/screens/artist/ArtistPage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/Account.h"
#include "app/music/Artists.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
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

namespace ArtistPage {

    namespace {
        enum Tab { TAB_SONGS, TAB_ALBUMS, TAB_MVS, TAB_ABOUT, TAB_SIMILAR };

        constexpr float COVER = 172.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 34.0f;
        constexpr float LINE_Y = 42.0f;
        constexpr float LINE_H = 24.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float TABS_GAP = 24.0f;
        constexpr float LIST_GAP = 14.0f;
        constexpr float ABOUT_LINE = 24.0f;
        constexpr float ABOUT_GAP = 12.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr float STAT_SPACE = 16.0f;

        int tab = TAB_SONGS;

        struct About {
            std::int64_t id = 0;
            float width = 0.0f;
            unsigned fonts = 0;
            std::vector<std::string> lines;
        };

        About about;

        const std::vector<std::string>& aboutLines(const Artists::Detail& detail, float width) {
            if (about.id != detail.id || about.width != width || about.fonts != UiFont::generation()) {
                about.id = detail.id;
                about.width = width;
                about.fonts = UiFont::generation();
                about.lines.clear();
                std::string clean;
                for (char c : detail.brief) {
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

        float stat(const std::string& label, int value, float x, float y) {
            if (value <= 0) {
                return x;
            }
            UiRender::textLine(label, x, y, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            x += UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 4.0f;
            std::string number = std::to_string(value);
            UiRender::textLine(number, x, y, LINE_H, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            return x + UiFont::width(number, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + STAT_SPACE;
        }

        void header(const Artists::Detail& detail, float left, float right, float y, bool blocked) {
            MusicRows::cover(detail.avatar, left, y, COVER, COVER * 0.5f, Icon::SINGER);
            float x = left + COVER + TEXT_GAP;
            float room = std::max(0.0f, right - x);
            UiSelection::textLine(UiFont::fitEnd(detail.name, UiFont::BOLD, TITLE_SIZE, room), x, y, TITLE_H,
                               UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            float lineY = y + LINE_Y;
            if (!detail.alias.empty()) {
                UiSelection::textLine(UiFont::fitEnd(detail.alias, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                                   lineY, LINE_H, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                lineY += LINE_H;
            }
            if (!detail.identity.empty()) {
                UiSelection::textLine(UiFont::fitEnd(detail.identity, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), x,
                                   lineY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                lineY += LINE_H;
            }
            float statX = stat("单曲", detail.songCount, x, lineY);
            statX = stat("专辑", detail.albumCount, statX, lineY);
            stat("MV", detail.mvCount, statX, lineY);
            float actionsY = y + COVER - BUTTON_H;
            const std::string play = "播放全部";
            float playW = Page::buttonWidth(play, Icon::PLAY);
            if (Page::button("artist#play", play, x, actionsY, playW, true, blocked || detail.songs.empty(), Icon::PLAY,
                             BUTTON_H)) {
                Player::playAll(detail.songs);
            }
            float cursor = x + playW + BUTTON_GAP;
            bool on = detail.followed;
            std::string label = on ? "已关注" : "关注";
            int glyph = on ? Icon::CHECK : Icon::PLUS;
            float w = Page::buttonWidth(label, glyph);
            if (Page::button("artist#follow", label, cursor, actionsY, w, false, blocked, glyph, BUTTON_H)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Artists::follow(detail.id, !on);
                }
            }
            cursor += w + BUTTON_GAP;
            if (tab == TAB_SONGS) {
                SongSelection::entry("artist", cursor, actionsY, blocked, BUTTON_H);
                cursor += 68 + BUTTON_GAP;
            }
            if (detail.userId > 0) {
                const std::string home = "个人主页";
                float homeW = Page::buttonWidth(home, Icon::USER);
                if (Page::button("artist#home", home, cursor, actionsY, homeW, false, blocked, Icon::USER, BUTTON_H)) {
                    MainWindow::showUser(detail.userId);
                }
            }
        }

        std::vector<Segments::Item> tabItems(const Artists::Detail& detail) {
            return {{TAB_SONGS, "热门歌曲", Icon::MUSIC, 0, ""},
                    {TAB_ALBUMS, "专辑", Icon::ALBUM, 0,
                     detail.albumCount > 0 ? std::to_string(detail.albumCount) : ""},
                    {TAB_MVS, "MV", Icon::VIDEO, 0, detail.mvCount > 0 ? std::to_string(detail.mvCount) : ""},
                    {TAB_ABOUT, "歌手详情", Icon::INFO, 0, ""},
                    {TAB_SIMILAR, "相似歌手", Icon::USERS, 0, ""}};
        }

        std::vector<MusicGrid::Card> albumCards(const Artists::AlbumList& list) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Album& album : list.items) {
                MusicGrid::Card card;
                card.key = std::to_string(album.id);
                card.cover = album.cover;
                card.glyph = Icon::ALBUM;
                card.title = album.name;
                card.detail = MusicRows::day(album.published);
                cards.push_back(std::move(card));
            }
            return cards;
        }

        std::vector<MusicGrid::Card> mvCards(const Artists::MvList& list) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Mv& mv : list.items) {
                MusicGrid::Card card;
                card.key = std::to_string(mv.id);
                card.cover = mv.cover;
                card.glyph = Icon::VIDEO;
                card.title = mv.name;
                card.detail = mv.published.empty() ? MusicRows::clock(mv.durationMs) : mv.published;
                card.badge = MusicRows::amount(mv.plays);
                cards.push_back(std::move(card));
            }
            return cards;
        }

        std::vector<MusicGrid::Card> artistCards(const Artists::Similar& list) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Artist& artist : list.items) {
                MusicGrid::Card card;
                card.key = std::to_string(artist.id);
                card.cover = artist.avatar;
                card.round = true;
                card.glyph = Icon::SINGER;
                card.title = artist.name;
                card.detail = artist.alias;
                cards.push_back(std::move(card));
            }
            return cards;
        }
    }

    void open(std::int64_t id) {
        tab = TAB_SONGS;
        Artists::open(id);
    }

    void draw(std::int64_t id) {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Artists::Detail& detail = Artists::get(id);
        if (detail.name.empty()) {
            float h = std::max(MusicGrid::STATUS_H, (bottom - top) * 0.6f);
            if (!detail.problem.empty()) {
                if (MusicGrid::footer("artist#load", detail.problem, false, false, std::string(), left, right,
                                      top + (h - MusicGrid::STATUS_H) * 0.5f, false)) {
                    Artists::open(id);
                }
            } else {
                Page::spinner((left + right) * 0.5f, top + h * 0.5f, 9.0f, UiTheme::accent());
            }
            return;
        }
        float tabsOffset = COVER + TABS_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + LIST_GAP;
        std::vector<MusicGrid::Card> cards;
        bool wide = false;
        float bodyH = 0.0f;
        const Artists::AlbumList* albums = tab == TAB_ALBUMS ? &Artists::albums(id) : nullptr;
        const Artists::MvList* mvs = tab == TAB_MVS ? &Artists::mvs(id) : nullptr;
        const Artists::Similar* similar = tab == TAB_SIMILAR ? &Artists::similar(id) : nullptr;
        if (albums != nullptr) {
            cards = albumCards(*albums);
            bodyH = MusicGrid::height(cards.size(), width, false) +
                    MusicGrid::footerHeight(albums->loading || albums->more || !albums->problem.empty() ||
                                            cards.empty());
        } else if (mvs != nullptr) {
            cards = mvCards(*mvs);
            wide = true;
            bodyH = MusicGrid::height(cards.size(), width, true) +
                    MusicGrid::footerHeight(mvs->loading || mvs->more || !mvs->problem.empty() || cards.empty());
        } else if (similar != nullptr) {
            cards = artistCards(*similar);
            bodyH = MusicGrid::height(cards.size(), width, false) +
                    MusicGrid::footerHeight(similar->loading || !similar->problem.empty() || cards.empty());
        } else if (tab == TAB_ABOUT) {
            const std::vector<std::string>& lines = aboutLines(detail, width);
            bodyH = (detail.identity.empty() ? 0.0f : ABOUT_LINE + ABOUT_GAP) +
                    std::max<float>(1.0f, (float) lines.size()) * ABOUT_LINE + MusicGrid::END_GAP;
        } else {
            bodyH = (float) detail.songs.size() * MusicRows::ROW_H + MusicGrid::footerHeight(detail.songs.empty());
        }
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        int playingRow = tab == TAB_SONGS ? MusicRows::playingIndex(detail.songs) : -1;
        std::string scrollId = "artist#" + std::to_string(id) + "#" + std::to_string(tab);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = tab == TAB_SONGS && playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("artist#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + COVER > top) {
            header(detail, left, right, y, blocked);
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            tab = Segments::draw("artist", tab, tabItems(detail), left, tabsY, blocked, width);
        }
        float bodyY = y + bodyOffset;
        if (albums != nullptr || mvs != nullptr || similar != nullptr) {
            int clicked = MusicGrid::draw("artist#grid", cards, left, bodyY, width, top, bottom, wide, blocked);
            if (clicked >= 0) {
                if (albums != nullptr) {
                    MainWindow::showAlbum(albums->items[(size_t) clicked].id);
                } else if (mvs != nullptr) {
                    MainWindow::showMv(mvs->items[(size_t) clicked].id);
                } else {
                    MainWindow::showArtist(similar->items[(size_t) clicked].id);
                }
            }
            float footY = bodyY + MusicGrid::height(cards.size(), width, wide);
            if (albums != nullptr) {
                if (MusicGrid::footer("artist#albums", albums->problem, albums->loading || albums->more, cards.empty(),
                                      "还没有专辑", left, right, footY, blocked)) {
                    Artists::moreAlbums(id);
                }
            } else if (mvs != nullptr) {
                if (MusicGrid::footer("artist#mvs", mvs->problem, mvs->loading || mvs->more, cards.empty(), "还没有 MV",
                                      left, right, footY, blocked)) {
                    Artists::moreMvs(id);
                }
            } else if (MusicGrid::footer("artist#similar", similar->problem, similar->loading, cards.empty(),
                                         "没有找到相似歌手", left, right, footY, blocked)) {
                Artists::retrySimilar(id);
            }
        } else if (tab == TAB_ABOUT) {
            float lineY = bodyY;
            if (!detail.identity.empty()) {
                UiSelection::textLine(UiFont::fitEnd(detail.identity, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width),
                                   left, lineY, ABOUT_LINE, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                lineY += ABOUT_LINE + ABOUT_GAP;
            }
            const std::vector<std::string>& lines = aboutLines(detail, width);
            if (lines.empty()) {
                UiRender::textLine("暂无歌手介绍", left, lineY, ABOUT_LINE, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            UiSelection::paragraph(lines, left, lineY, ABOUT_LINE, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, detail.brief);
            for (size_t i = 0; i < lines.size(); i++) {
                float rowY = lineY + (float) i * ABOUT_LINE;
                if (rowY + ABOUT_LINE >= top && rowY <= bottom) {
                    UiRender::textLine(lines[i], left, rowY, ABOUT_LINE, UiTheme::textSecondary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
            }
        } else {
            MusicRows::songs("artist#" + std::to_string(detail.id), detail.songs, left, bodyY, width, top, bottom,
                             blocked || locate.hovered);
            if (detail.songs.empty()) {
                if (MusicGrid::footer("artist#songs", detail.problem, detail.loading, true, "还没有歌曲", left, right,
                                      bodyY, blocked)) {
                    Artists::open(id);
                }
            }
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo(scrollId,
                           MusicRows::locateTarget(bodyOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
        if (scroll.offset + (bottom - top) <= contentH - LOAD_AHEAD) {
            return;
        }
        if (albums != nullptr && albums->more && !albums->loading && albums->problem.empty()) {
            Artists::moreAlbums(id);
        } else if (mvs != nullptr && mvs->more && !mvs->loading && mvs->problem.empty()) {
            Artists::moreMvs(id);
        }
    }
}
