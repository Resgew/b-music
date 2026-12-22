#include "ui/imgui/screens/search/SearchPage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/music/MusicSearch.h"
#include "app/music/Podcasts.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/screens/music/MusicRows.h"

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

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <vector>

namespace SearchPage {

    namespace {
        using MusicSearch::Kind;

        enum Tab {
            TAB_ALL,
            TAB_SONGS,
            TAB_PLAYLISTS,
            TAB_PODCASTS,
            TAB_ALBUMS,
            TAB_ARTISTS,
            TAB_MVS,
            TAB_USERS,
            TAB_LYRICS,
            TAB_VOICES,
            TAB_COUNT
        };

        const char* const TAB_LABELS[TAB_COUNT] = {"综合", "单曲", "歌单", "播客", "专辑",
                                                   "歌手", "MV",   "用户", "歌词", "声音"};

        const int TAB_GLYPHS[TAB_COUNT] = {Icon::LAYERS, Icon::MUSIC, Icon::LIST_MUSIC, Icon::PODCAST, Icon::ALBUM,
                                           Icon::SINGER, Icon::VIDEO, Icon::USERS,      Icon::LYRICS,  Icon::VOLUME};

        constexpr float TITLE_H = 32.0f;
        constexpr float TITLE_SIZE = 22.0f;
        constexpr float TITLE_GAP = 12.0f;
        constexpr float TABS_GAP = 14.0f;
        constexpr float ACTION_STEP = 24.0f;
        constexpr float BEST_H = 88.0f;
        constexpr float BEST_COVER = 64.0f;
        constexpr float BEST_GAP = 12.0f;
        constexpr float ICON_RADIUS = 8.0f;
        constexpr float PAD = 12.0f;
        constexpr float STATUS_H = 56.0f;
        constexpr float END_GAP = 16.0f;
        constexpr float HEAD_H = 28.0f;
        constexpr float HEAD_GAP = 8.0f;
        constexpr float SECTION_GAP = 22.0f;
        constexpr size_t SECTION_ROWS = 5;
        constexpr float LOAD_AHEAD = 320.0f;

        int tab = TAB_ALL;
        std::string query;

        Kind kindOf(int index) {
            switch (index) {
                case TAB_PLAYLISTS: return Kind::Playlists;
                case TAB_PODCASTS: return Kind::Podcasts;
                case TAB_ALBUMS: return Kind::Albums;
                case TAB_ARTISTS: return Kind::Artists;
                case TAB_MVS: return Kind::Mvs;
                case TAB_USERS: return Kind::Users;
                case TAB_LYRICS: return Kind::Lyrics;
                case TAB_VOICES: return Kind::Voices;
                default: return Kind::Songs;
            }
        }

        void loadOverview() {
            MusicSearch::load(Kind::Songs);
            MusicSearch::load(Kind::Playlists);
            MusicSearch::load(Kind::Albums);
            MusicSearch::load(Kind::Artists);
        }

        void select(int next) {
            tab = next;
            if (tab == TAB_ALL) {
                loadOverview();
            } else {
                MusicSearch::load(kindOf(tab));
            }
        }

        using MusicRows::amount;
        using MusicRows::clock;
        using MusicRows::counted;
        using MusicRows::cover;
        using MusicRows::day;
        using MusicRows::GLYPH_HIT;
        using MusicRows::glyphButton;
        using MusicRows::joined;
        using MusicRows::LYRIC_ROW_H;
        using MusicRows::Row;
        using MusicRows::ROW_H;
        using MusicRows::songRow;

        float marked(const std::string& text, float x, float y, float h, float room, float size, uint32_t ink,
                     int family = UiFont::MEDIUM) {
            return MusicRows::marked(text, query, x, y, h, room, size, ink, family);
        }

        Row playlistRow(const MusicSearch::Playlist& playlist) {
            Row row;
            row.key = "playlist#" + std::to_string(playlist.id);
            row.cover = playlist.cover;
            row.glyph = Icon::LIST_MUSIC;
            row.title = playlist.name;
            row.detail = playlist.creator;
            row.extra = counted(playlist.tracks, "首");
            row.stat = amount(playlist.plays);
            row.statGlyph = Icon::PLAY;
            row.playlist = playlist.id;
            return row;
        }

        Row albumRow(const MusicSearch::Album& album) {
            Row row;
            row.key = "album#" + std::to_string(album.id);
            row.cover = album.cover;
            row.glyph = Icon::ALBUM;
            row.title = album.name;
            row.detail = album.artists;
            row.extra = day(album.published);
            row.stat = counted(album.tracks, "首");
            row.album = album.id;
            return row;
        }

        Row artistRow(const MusicSearch::Artist& artist) {
            Row row;
            row.key = "artist#" + std::to_string(artist.id);
            row.cover = artist.avatar;
            row.round = true;
            row.glyph = Icon::USER;
            row.title = artist.name;
            row.note = artist.alias;
            std::string songs = artist.songs > 0 ? "单曲 " + std::to_string(artist.songs) : std::string();
            std::string albums = artist.albums > 0 ? "专辑 " + std::to_string(artist.albums) : std::string();
            row.detail = joined({songs, albums});
            row.artist = artist.id;
            return row;
        }

        std::vector<Row> rowsOf(int index) {
            const MusicSearch::Listing& state = MusicSearch::listing(kindOf(index));
            std::vector<Row> rows;
            switch (index) {
                case TAB_SONGS:
                case TAB_LYRICS:
                    for (const MusicSearch::Song& song : state.songs) {
                        Row row = songRow(song);
                        if (index == TAB_SONGS) {
                            row.lyric.clear();
                        }
                        rows.push_back(std::move(row));
                    }
                    break;
                case TAB_PLAYLISTS:
                    for (const MusicSearch::Playlist& playlist : state.playlists) {
                        rows.push_back(playlistRow(playlist));
                    }
                    break;
                case TAB_ALBUMS:
                    for (const MusicSearch::Album& album : state.albums) {
                        rows.push_back(albumRow(album));
                    }
                    break;
                case TAB_ARTISTS:
                    for (const MusicSearch::Artist& artist : state.artists) {
                        rows.push_back(artistRow(artist));
                    }
                    break;
                case TAB_MVS:
                    for (const MusicSearch::Mv& mv : state.mvs) {
                        Row row;
                        row.key = "mv#" + std::to_string(mv.id);
                        row.cover = mv.cover;
                        row.glyph = Icon::VIDEO;
                        row.title = mv.name;
                        row.detail = mv.artist;
                        row.extra = clock(mv.durationMs);
                        row.stat = amount(mv.plays);
                        row.statGlyph = Icon::PLAY;
                        row.mv = mv.id;
                        rows.push_back(std::move(row));
                    }
                    break;
                case TAB_USERS:
                    for (const MusicSearch::User& user : state.users) {
                        Row row;
                        row.key = "user#" + std::to_string(user.id);
                        row.cover = user.avatar;
                        row.round = true;
                        row.glyph = Icon::USER;
                        row.title = user.nickname;
                        row.detail = user.signature;
                        row.user = user.id;
                        rows.push_back(std::move(row));
                    }
                    break;
                case TAB_PODCASTS:
                    for (const MusicSearch::Podcast& podcast : state.podcasts) {
                        Row row;
                        row.key = "podcast#" + std::to_string(podcast.id);
                        row.cover = podcast.cover;
                        row.glyph = Icon::PODCAST;
                        row.title = podcast.name;
                        row.detail = podcast.host;
                        row.extra = joined({counted(podcast.programs, "期"), podcast.description});
                        row.stat = amount(podcast.subscribers);
                        row.statGlyph = Icon::USER;
                        row.radio = podcast.id;
                        rows.push_back(std::move(row));
                    }
                    break;
                case TAB_VOICES:
                    for (const MusicSearch::Voice& voice : state.voices) {
                        Row row;
                        row.key = "voice#" + std::to_string(voice.id);
                        row.cover = voice.cover;
                        row.glyph = Icon::MIC;
                        row.title = voice.name;
                        row.detail = voice.host;
                        row.stat = clock(voice.durationMs);
                        row.voice = voice.id;
                        rows.push_back(std::move(row));
                    }
                    break;
                default: break;
            }
            return rows;
        }

        void rows(const std::vector<Row>& items, float x, float y, float w, float h, float top, float bottom,
                  bool blocked, const std::vector<MusicSearch::Song>* songs = nullptr) {
            std::optional<SongSelection::List> selection;
            if (tab == TAB_SONGS && songs && !items.empty() && items.size() <= songs->size()) {
                selection.emplace("search#" + std::to_string(tab) + "#" + query, items.size(),
                                  [songs](size_t i) -> const auto& { return (*songs)[i]; });
            }
            int clicked = MusicRows::list(items, x, y, w, h, top, bottom, query, blocked,
                                          selection ? &*selection : nullptr);
            if (clicked < 0) {
                return;
            }
            const Row& item = items[(size_t) clicked];
            if (item.playlist > 0 || item.mv > 0 || item.album > 0 || item.artist > 0 || item.user > 0 ||
                item.radio > 0) {
                MusicRows::open(item);
            } else if (item.voice > 0) {
                Podcasts::playProgram(item.voice);
            } else if (item.song > 0 && songs != nullptr && (size_t) clicked < songs->size()) {
                Player::play(*songs, (size_t) clicked);
            }
        }

        void message(const std::string& text, uint32_t ink, float left, float right, float y, float h) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, (left + right - w) * 0.5f, y, h, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }

        void failure(const std::string& problem, Kind kind, float left, float right, float y, float h, bool blocked) {
            const std::string retry = "重试";
            float textW = UiFont::width(problem, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float buttonW = Page::buttonWidth(retry, Icon::REFRESH);
            float x = (left + right - textW - 12.0f - buttonW) * 0.5f;
            UiRender::textLine(problem, x, y, h, UiTheme::danger(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (Page::button("search#retry", retry, x + textW + 12.0f, y + (h - Segments::HEIGHT) * 0.5f, buttonW,
                             false, blocked, Icon::REFRESH, Segments::HEIGHT)) {
                MusicSearch::retry(kind);
            }
        }

        void table(int index, float left, float right, float top, float bottom) {
            Kind kind = kindOf(index);
            const MusicSearch::Listing& state = MusicSearch::listing(kind);
            std::vector<Row> items = rowsOf(index);
            float rowH = index == TAB_LYRICS ? LYRIC_ROW_H : ROW_H;
            float width = right - left;
            if (items.empty()) {
                float y = top;
                float h = std::max(STATUS_H, (bottom - top) * 0.6f);
                if (!state.problem.empty()) {
                    failure(state.problem, kind, left, right, y, h, false);
                } else if (state.loading || !state.started) {
                    Page::spinner((left + right) * 0.5f, y + h * 0.5f, 9.0f, UiTheme::accent());
                } else {
                    message("没有找到相关结果", UiTheme::textMuted(), left, right, y, h);
                }
                return;
            }
            float listH = (float) items.size() * rowH;
            bool footer = state.loading || !state.problem.empty();
            float contentH = listH + (footer ? STATUS_H : END_GAP) + MainWindow::contentInset();
            int playingRow = (index == TAB_SONGS || index == TAB_LYRICS) ? MusicRows::playingIndex(state.songs) : -1;
            std::string scrollId = "search#" + std::to_string(index);
            float safeBottom = bottom - MainWindow::contentInset();
            float viewH = std::max(0.0f, safeBottom - top);
            float maxScroll = std::max(0.0f, contentH - (bottom - top));
            bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
            Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
            bool blocked = scroll.begin();
            MusicRows::Locate locate =
                    MusicRows::prepareLocate("search#locate", right, safeBottom, canLocate, false, Page::occluded());
            float y = top - scroll.offset;
            rows(items, left, y, width, rowH, top, bottom, blocked || locate.hovered,
                 index == TAB_SONGS || index == TAB_LYRICS ? &state.songs : nullptr);
            if (state.loading) {
                Page::spinner((left + right) * 0.5f, y + listH + STATUS_H * 0.5f, 7.0f, UiTheme::accent());
            } else if (!state.problem.empty()) {
                failure(state.problem, kind, left, right, y + listH, STATUS_H, blocked);
            }
            bool loadAll = index == TAB_SONGS && SongSelection::loading(state.more, !state.problem.empty());
            scroll.end();
            if (MusicRows::drawLocate(locate, Page::occluded())) {
                Page::scrollTo(scrollId, MusicRows::locateTarget(0.0f, playingRow, rowH, viewH, maxScroll));
                MusicRows::flashPlaying();
            }
            if (state.more && !state.loading && state.problem.empty() && state.started &&
                (loadAll || scroll.offset + (bottom - top) > contentH - LOAD_AHEAD)) {
                MusicSearch::more(kind);
            }
        }

        struct Best {
            std::string key;
            std::string cover;
            bool round = false;
            int glyph = Icon::MUSIC;
            std::string title;
            std::string detail;
            std::int64_t playlist = 0;
            std::int64_t album = 0;
            std::int64_t artist = 0;
        };

        std::vector<Best> bests() {
            const MusicSearch::BestMatch& match = MusicSearch::best();
            std::vector<Best> out;
            if (!match.artists.empty()) {
                const MusicSearch::Artist& artist = match.artists.front();
                std::string detail = artist.songs > 0 ? "单曲 " + std::to_string(artist.songs) : std::string();
                if (artist.albums > 0) {
                    detail += (detail.empty() ? "" : " ") + std::string("专辑 ") + std::to_string(artist.albums);
                }
                out.push_back({"best#artist", artist.avatar, true, Icon::USER, "歌手：" + artist.name, detail, 0, 0,
                               artist.id});
            }
            if (!match.albums.empty()) {
                const MusicSearch::Album& album = match.albums.front();
                out.push_back({"best#album", album.cover, false, Icon::ALBUM, "专辑：" + album.name, album.artists, 0,
                               album.id});
            }
            if (!match.playlists.empty() && out.size() < 2) {
                const MusicSearch::Playlist& playlist = match.playlists.front();
                out.push_back({"best#playlist", playlist.cover, false, Icon::LIST_MUSIC, "歌单：" + playlist.name,
                               joined({playlist.creator, counted(playlist.tracks, "首")}), playlist.id});
            }
            if (out.size() > 2) {
                out.resize(2);
            }
            return out;
        }

        void bestCard(const Best& card, float x, float y, float w, bool blocked) {
            Page::card(x, y, w, BEST_H);
            bool hovered = !blocked && NewUi::hit(x, y, w, BEST_H);
            float lit = UiState::motion("search#" + card.key + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, BEST_H, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * lit)));
            }
            float coverY = y + (BEST_H - BEST_COVER) * 0.5f;
            cover(card.cover, x + PAD, coverY, BEST_COVER, card.round ? BEST_COVER * 0.5f : ICON_RADIUS, card.glyph);
            float textX = x + PAD + BEST_COVER + 16.0f;
            float room = x + w - PAD - textX;
            marked(card.title, textX, coverY + 8.0f, 24.0f, room, 16.0f, UiTheme::textPrimary(), UiFont::BOLD);
            if (!card.detail.empty()) {
                UiRender::textLine(UiFont::fitEnd(card.detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                                   coverY + 38.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (!blocked && NewUi::click(x, y, w, BEST_H)) {
                UiSound::request(UiSound::TICK);
                if (card.playlist > 0) {
                    MainWindow::showPlaylist(card.playlist);
                } else if (card.album > 0) {
                    MainWindow::showAlbum(card.album);
                } else if (card.artist > 0) {
                    MainWindow::showArtist(card.artist);
                }
            }
        }

        float bestGroup(float left, float right, float y, bool draw, bool blocked) {
            std::vector<Best> cards = bests();
            if (cards.empty()) {
                return y;
            }
            float cardW = (right - left - BEST_GAP) * 0.5f;
            for (size_t i = 0; i < cards.size() && draw; i++) {
                bestCard(cards[i], left + (float) i * (cardW + BEST_GAP), y, cardW, blocked);
            }
            return y + BEST_H + SECTION_GAP;
        }

        bool overviewLoading() {
            return MusicSearch::best().loading || MusicSearch::listing(Kind::Songs).loading ||
                    MusicSearch::listing(Kind::Playlists).loading || MusicSearch::listing(Kind::Albums).loading ||
                    MusicSearch::listing(Kind::Artists).loading;
        }

        void heading(const std::string& text, int target, float left, float right, float y, bool blocked) {
            UiSelection::textLine(text, left + 2.0f, y, HEAD_H, UiTheme::textPrimary(), UiFont::MEDIUM, Page::TITLE_SIZE);
            if (glyphButton("search#more#" + std::to_string(target), Icon::CHEVRON_RIGHT, "查看全部",
                            right - GLYPH_HIT * 0.5f, y + HEAD_H * 0.5f, 11.0f, UiTheme::textMuted(),
                            UiTheme::textPrimary(), true, blocked)) {
                select(target);
            }
        }

        float group(const std::string& title, int target, const std::vector<Row>& items, float left, float right,
                    float y, float top, float bottom, bool draw, bool blocked) {
            if (items.empty()) {
                return y;
            }
            if (draw && y + HEAD_H > top && y < bottom) {
                heading(title, target, left, right, y, blocked);
            }
            y += HEAD_H + HEAD_GAP;
            if (draw) {
                rows(items, left, y, right - left, ROW_H, top, bottom, blocked,
                     target == TAB_SONGS ? &MusicSearch::listing(Kind::Songs).songs : nullptr);
            }
            return y + (float) items.size() * ROW_H + SECTION_GAP;
        }

        std::vector<Row> firstRows(int index) {
            std::vector<Row> items = rowsOf(index);
            if (items.size() > SECTION_ROWS) {
                items.resize(SECTION_ROWS);
            }
            return items;
        }

        float overview(float left, float right, float y, float top, float bottom, bool draw, bool blocked) {
            float start = y;
            y = bestGroup(left, right, y, draw, blocked);
            y = group("单曲", TAB_SONGS, firstRows(TAB_SONGS), left, right, y, top, bottom, draw, blocked);
            y = group("歌单", TAB_PLAYLISTS, firstRows(TAB_PLAYLISTS), left, right, y, top, bottom, draw, blocked);
            y = group("专辑", TAB_ALBUMS, firstRows(TAB_ALBUMS), left, right, y, top, bottom, draw, blocked);
            y = group("歌手", TAB_ARTISTS, firstRows(TAB_ARTISTS), left, right, y, top, bottom, draw, blocked);
            return y == start ? start : y - SECTION_GAP + END_GAP;
        }

        std::vector<Segments::Item> tabItems() {
            std::vector<Segments::Item> items;
            for (int i = 0; i < TAB_COUNT; i++) {
                items.push_back({i, TAB_LABELS[i], TAB_GLYPHS[i], 0, std::string()});
            }
            return items;
        }

        float actionsWidth() {
            return 2 * ACTION_STEP + GLYPH_HIT;
        }

        void actions(float right, float cy) {
            float collect = right - GLYPH_HIT * 0.5f;
            glyphButton("search#collectAll", Icon::FOLDER_PLUS, "收藏全部", collect, cy, 13.0f, UiTheme::textFaint(),
                        UiTheme::textFaint(), false, false);
            const std::vector<MusicSearch::Song>& songs = MusicSearch::listing(Kind::Songs).songs;
            bool selecting = SongSelection::active();
            if (glyphButton("search#multi", Icon::LIST_CHECKS, selecting ? "取消多选" : "多选",
                            collect - 2 * ACTION_STEP, cy, 13.0f,
                            songs.empty() ? UiTheme::textFaint() : selecting ? UiTheme::accent() : UiTheme::textMuted(),
                            UiTheme::textPrimary(), !songs.empty(), false)) {
                SongSelection::toggle(SongSelection::Surface::Page);
            }
            if (glyphButton("search#playAll", Icon::PLAY, "播放全部", collect - ACTION_STEP, cy, 12.0f,
                            songs.empty() ? UiTheme::textFaint() : UiTheme::textMuted(), UiTheme::textPrimary(),
                            !songs.empty(), false)) {
                Player::playAll(songs);
            }
        }
    }

    void open(const std::string& text) {
        query = Ui::trim(text);
        tab = TAB_ALL;
        MusicSearch::begin(query);
        loadOverview();
    }

    void draw() {
        float left = Page::left();
        float right = Page::right();
        float titleY = Page::top();
        std::string title = UiFont::fitEnd(query, UiFont::BOLD, TITLE_SIZE, std::max(0.0f, right - left));
        UiSelection::textLine(title, left, titleY, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        float tabsY = titleY + TITLE_H + TITLE_GAP;
        float controls = tab == TAB_SONGS ? actionsWidth() + 16.0f : 0.0f;
        float room = right - left - controls;
        int next = Segments::draw("search", tab, tabItems(), left, tabsY, false, room);
        if (next != tab) {
            select(next);
        }
        if (tab == TAB_SONGS) {
            actions(right, tabsY + Segments::HEIGHT * 0.5f);
        }
        float top = tabsY + Segments::HEIGHT + TABS_GAP;
        float bottom = MainWindow::contentBottom();
        if (tab != TAB_ALL) {
            table(tab, left, right, top, bottom);
            return;
        }
        float contentH = overview(left, right, 0.0f, 0.0f, 0.0f, false, true);
        if (contentH <= 0.0f) {
            float h = std::max(STATUS_H, (bottom - top) * 0.6f);
            if (overviewLoading()) {
                Page::spinner((left + right) * 0.5f, top + h * 0.5f, 9.0f, UiTheme::accent());
            } else {
                const std::string& problem = MusicSearch::listing(Kind::Songs).problem;
                if (problem.empty()) {
                    message("没有找到相关结果", UiTheme::textMuted(), left, right, top, h);
                } else {
                    failure(problem, Kind::Songs, left, right, top, h, false);
                }
            }
            return;
        }
        contentH += MainWindow::contentInset();
        Page::Scroll scroll("search#overview", top, bottom, contentH, left, right - left);
        bool blocked = scroll.begin();
        overview(left, right, top - scroll.offset, top, bottom, true, blocked);
        scroll.end();
    }
}
