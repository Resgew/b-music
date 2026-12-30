#include "ui/imgui/screens/home/HomePage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/Account.h"
#include "app/music/Downloads.h"
#include "app/music/Home.h"
#include "app/player/Player.h"
#include "app/system/Pixels.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/EmbeddedImages.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace HomePage {

    namespace {
        constexpr float GREETING_SIZE = 24.0f;
        constexpr float GREETING_H = 36.0f;
        constexpr float GREETING_GAP = 14.0f;
        constexpr float CARD_H = 116.0f;
        constexpr float TITLE_TOP = 14.0f;
        constexpr float TITLE_LINE = 24.0f;
        constexpr float PREVIEW_TOP = 46.0f;
        constexpr float PREVIEW_LINE = 21.0f;
        constexpr size_t PREVIEW_ROWS = 3;
        constexpr float CARD_GAP = 16.0f;
        constexpr float CARD_RADIUS = 12.0f;
        constexpr float CARD_TITLE_SIZE = 15.0f;
        constexpr float SECTION_GAP = 32.0f;
        constexpr float SECTION_H = 28.0f;
        constexpr float SECTION_SIZE = 18.0f;
        constexpr float SECTION_BODY = 12.0f;
        constexpr float SONG_CELL = 300.0f;
        constexpr float SONG_GAP = 12.0f;
        constexpr int SONG_COLUMNS = 3;
        constexpr float DAILY_COVER = 172.0f;
        constexpr float DAILY_TEXT_GAP = 28.0f;
        constexpr float DAILY_TITLE_SIZE = 22.0f;
        constexpr float DAILY_TITLE_H = 32.0f;
        constexpr float DAILY_BUTTON_H = 30.0f;
        constexpr float DAILY_LIST_GAP = 24.0f;

        uint32_t calendarTexture = 0;
        bool calendarTried = false;

        std::tm now() {
            std::time_t stamp = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &stamp);
#else
            localtime_r(&stamp, &local);
#endif
            return local;
        }

        std::string greeting() {
            int hour = now().tm_hour;
            if (hour < 5) {
                return "夜深了";
            }
            if (hour < 11) {
                return "早上好";
            }
            if (hour < 13) {
                return "中午好";
            }
            if (hour < 18) {
                return "下午好";
            }
            return "晚上好";
        }

        enum class Hit { None, Open };

        void tile(bool calendarArt, const std::string& cover, float x, float y) {
            if (calendarArt) {
                calendar(x, y, CARD_H, CARD_RADIUS, 1 | 4, false);
                return;
            }
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pixels = std::max(1, (int) std::lround(CARD_H * k));
            uint32_t texture = cover.empty() ? 0 : Covers::texture(cover, pixels);
            if (texture != 0) {
                UiRender::textureRound(texture, x, y, CARD_H, CARD_H, CARD_RADIUS, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu,
                                       1 | 4);
                return;
            }
            UiRender::roundRect(x, y, CARD_H, CARD_H, CARD_RADIUS, UiTheme::surfaceSunken(), 1 | 4);
            UiWidgets::icon(Ui::glyph(Icon::LIST_MUSIC), x + CARD_H * 0.5f, y + CARD_H * 0.5f, UiTheme::textFaint(),
                            22.0f);
        }

        Hit feature(const std::string& id, float x, float y, float w, const std::string& title,
                    const std::vector<MusicSearch::Song>& songs, const std::string& note, bool calendarArt,
                    const std::string& cover, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, CARD_H);
            float lit = UiState::motion("home#" + id + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
            UiRender::roundRect(x, y, w, CARD_H, CARD_RADIUS, UiTheme::surfaceRaised());
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, CARD_H, CARD_RADIUS, UiTheme::overlay(Ui::round(12 * lit)));
            }
            tile(calendarArt, cover, x, y);
            float textX = x + CARD_H + 18.0f;
            float room = std::max(0.0f, x + w - 16.0f - textX);
            UiRender::textLine(UiFont::fitEnd(title, UiFont::BOLD, CARD_TITLE_SIZE, room), textX, y + TITLE_TOP,
                               TITLE_LINE, UiTheme::textPrimary(), UiFont::BOLD, CARD_TITLE_SIZE);
            if (songs.empty()) {
                if (!note.empty()) {
                    UiRender::textLine(UiFont::fitEnd(note, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                                       y + PREVIEW_TOP, PREVIEW_LINE, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                }
            }
            for (size_t i = 0; i < songs.size() && i < PREVIEW_ROWS; i++) {
                float lineY = y + PREVIEW_TOP + (float) i * PREVIEW_LINE;
                auto [missing, locked] = MusicRows::copyrightHint(&songs[i]);
                auto name = MusicRows::songTitle(songs[i].name, missing, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                auto ink = locked ? UiTheme::textFaint() : UiTheme::textSecondary();
                UiRender::textLine(name, textX, lineY, PREVIEW_LINE, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                float artistX = textX + UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 8.0f;
                float artistRoom = textX + room - artistX;
                if (!songs[i].artists.empty() && artistRoom > 24.0f) {
                    UiRender::textLine(
                            UiFont::fitEnd(songs[i].artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, artistRoom),
                            artistX, lineY, PREVIEW_LINE, UiTheme::textFaint(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                            UiWidgets::TEXT_CONTROL);
                }
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, CARD_H)) {
                UiSound::request(UiSound::TICK);
                return Hit::Open;
            }
            return Hit::None;
        }

        void features(float left, float right, float y, bool blocked) {
            float w = (right - left - CARD_GAP) * 0.5f;
            bool signedIn = Account::signedIn();
            static const std::vector<MusicSearch::Song> none;
            const Home::Daily& daily = Home::daily();
            std::string dailyNote = !signedIn ? std::string("登录后查看") : !daily.problem.empty() ? daily.problem : "";
            Hit hit = feature("daily", left, y, w, "每日歌曲推荐", signedIn ? daily.songs : none, dailyNote, true,
                              std::string(), blocked);
            if (hit != Hit::None && !signedIn) {
                LoginDialog::open();
            } else if (hit == Hit::Open) {
                MainWindow::showDaily();
            }
            const Home::Radar& radar = Home::radar();
            std::string radarNote = !signedIn ? std::string("登录后查看") : radar.hint;
            hit = feature("radar", left + w + CARD_GAP, y, w, "私人雷达", signedIn ? radar.songs : none, radarNote,
                          false, radar.cover, blocked);
            if (hit != Hit::None && !signedIn) {
                LoginDialog::open();
            } else if (hit == Hit::Open) {
                MainWindow::showPlaylist(radar.id > 0 ? radar.id : Home::RADAR);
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

        int songColumns(float width) {
            return std::clamp((int) ((width + SONG_GAP) / (SONG_CELL + SONG_GAP)), 1, SONG_COLUMNS);
        }

        float songsHeight(size_t count, float width) {
            int columns = songColumns(width);
            int rows = ((int) count + columns - 1) / columns;
            return (float) rows * MusicRows::ROW_H;
        }

        void songGrid(const Home::Section& section, float left, float right, float y, float top, float bottom,
                      bool blocked) {
            float width = right - left;
            int columns = songColumns(width);
            float cellW = (width - SONG_GAP * (float) (columns - 1)) / (float) columns;
            SongSelection::List selection("home#" + section.code, section.songs);
            for (size_t i = 0; i < section.songs.size(); i++) {
                int column = (int) i % columns;
                int row = (int) i / columns;
                float cellX = left + (float) column * (cellW + SONG_GAP);
                float cellY = y + (float) row * MusicRows::ROW_H;
                if (cellY + MusicRows::ROW_H < top || cellY > bottom) {
                    continue;
                }
                MusicRows::Row item = MusicRows::songRow(section.songs[i]);
                item.key = "home#" + item.key;
                item.stat.clear();
                if (MusicRows::row(item, cellX, cellY, cellW, MusicRows::ROW_H, 0, 1, std::string(), blocked,
                                   &selection, (int) i)) {
                    Player::play(section.songs, i);
                }
            }
        }

        float sectionHeight(const Home::Section& section, float width) {
            float body = section.songs.empty() ? MusicGrid::height(section.playlists.size(), width, false)
                                               : songsHeight(section.songs.size(), width);
            return SECTION_GAP + SECTION_H + SECTION_BODY + body;
        }
    }

    void calendar(float x, float y, float size, float radius, int corners, bool selectable) {
        if (!calendarTried) {
            calendarTried = true;
            std::shared_ptr<const Pixels> image =
                    Pixels::decode(EmbeddedImages::calendarBg, EmbeddedImages::calendarBgSize);
            if (image && image->width > 0 && image->height > 0) {
                calendarTexture = UiImages::upload(image->rgba.data(), image->width, image->height);
            }
        }
        if (calendarTexture != 0) {
            UiRender::textureRound(calendarTexture, x, y, size, size, radius, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu,
                                   corners);
        } else {
            UiRender::roundRect(x, y, size, size, radius, UiTheme::accent());
        }
        float icon = size * 0.84f;
        float cx = x + size * 0.5f;
        float cy = y + size * 0.5f;
        SvgIcon::draw(SvgIcon::Shape::Calendar, cx, cy, icon, 0xFFFFFFFFu, false, size / 40.0f);
        char day[8];
        std::snprintf(day, sizeof(day), "%02d", now().tm_mday);
        float numberSize = size * 0.27f;
        float numberW = UiFont::width(day, UiFont::MEDIUM, numberSize);
        float numberCy = cy + icon * 1.7f / 24.0f;
        auto drawDay = selectable ? UiSelection::textLine : UiRender::textLine;
        drawDay(day, cx - numberW * 0.5f, numberCy - numberSize, numberSize * 2.0f, 0xFFFFFFFFu,
                UiFont::MEDIUM, numberSize, 0.0f);
    }

    void draw() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Home::State& state = Home::state();
        float featuresOffset = GREETING_H + GREETING_GAP;
        float sectionsOffset = featuresOffset + CARD_H;
        float sectionsH = 0.0f;
        for (const Home::Section& section : state.sections) {
            sectionsH += sectionHeight(section, width);
        }
        bool footer = state.loading || !state.problem.empty();
        float contentH = sectionsOffset + sectionsH + (footer ? SECTION_GAP + MusicGrid::STATUS_H : SECTION_GAP) +
                MainWindow::contentInset();
        Page::Scroll scroll("home", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + GREETING_H > top) {
            UiRender::textLine(greeting(), left, y, GREETING_H, UiTheme::textPrimary(), UiFont::BOLD, GREETING_SIZE);
        }
        float featuresY = y + featuresOffset;
        if (featuresY + CARD_H > top && featuresY < bottom) {
            features(left, right, featuresY, blocked);
        }
        float cursor = y + sectionsOffset;
        for (const Home::Section& section : state.sections) {
            float h = sectionHeight(section, width);
            if (!section.songs.empty() && (cursor + h < top || cursor > bottom)) {
                SongSelection::List hidden("home#" + section.code, section.songs.size(),
                                           [&section](size_t i) -> const auto& { return section.songs[i]; }, 0,
                                           SongSelection::Surface::Page, false);
            }
            if (cursor + h >= top && cursor <= bottom) {
                float titleY = cursor + SECTION_GAP;
                UiSelection::textLine(UiFont::fitEnd(section.title, UiFont::BOLD, SECTION_SIZE, width), left, titleY,
                                   SECTION_H, UiTheme::textPrimary(), UiFont::BOLD, SECTION_SIZE);
                float bodyY = titleY + SECTION_H + SECTION_BODY;
                if (!section.songs.empty()) {
                    SongSelection::entry(section.code, right - 68, titleY, blocked);
                    songGrid(section, left, right, bodyY, top, bottom, blocked);
                } else {
                    int clicked = MusicGrid::draw("home#" + section.code, playlistCards(section.playlists), left, bodyY,
                                                  width, top, bottom, false, blocked);
                    if (clicked >= 0) {
                        MainWindow::showPlaylist(section.playlists[(size_t) clicked].id);
                    }
                }
            }
            cursor += h;
        }
        if (footer) {
            if (MusicGrid::footer("home#status", state.problem, state.loading, false, std::string(), left, right,
                                  cursor + SECTION_GAP, blocked)) {
                Home::refresh();
            }
        }
        scroll.end();
    }

    void drawDaily() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        bool signedIn = Account::signedIn();
        const Home::Daily& daily = Home::daily();
        float listOffset = DAILY_COVER + DAILY_LIST_GAP;
        bool footer = !signedIn || daily.loading || !daily.problem.empty() || daily.songs.empty();
        float listH = (float) daily.songs.size() * MusicRows::ROW_H + MusicGrid::footerHeight(footer);
        float contentH = listOffset + listH + MainWindow::contentInset();
        int playingRow = MusicRows::playingIndex(daily.songs);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll("daily", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("daily#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + DAILY_COVER > top) {
            calendar(left, y, DAILY_COVER, 12.0f, 0xF, true);
            float x = left + DAILY_COVER + DAILY_TEXT_GAP;
            float room = std::max(0.0f, right - x);
            UiSelection::textLine("每日歌曲推荐", x, y, DAILY_TITLE_H, UiTheme::textPrimary(), UiFont::BOLD,
                               DAILY_TITLE_SIZE);
            UiSelection::textLine(
                    UiFont::fitEnd("根据你的口味生成，每天6点更新", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                    y + 42.0f, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            const std::string play = "播放全部";
            float playW = Page::buttonWidth(play, Icon::PLAY);
            if (Page::button("daily#play", play, x, y + DAILY_COVER - DAILY_BUTTON_H, playW, true,
                             blocked || daily.songs.empty(), Icon::PLAY, DAILY_BUTTON_H)) {
                Player::playAll(daily.songs);
            }
            const std::string download = "下载全部";
            float downloadW = Page::buttonWidth(download, Icon::DOWNLOAD);
            SongSelection::entry("daily", x + playW + downloadW + 20, y + DAILY_COVER - DAILY_BUTTON_H, blocked,
                                 DAILY_BUTTON_H);
            if (Page::button("daily#download", download, x + playW + 10.0f, y + DAILY_COVER - DAILY_BUTTON_H, downloadW,
                             false, blocked || daily.songs.empty(), Icon::DOWNLOAD, DAILY_BUTTON_H)) {
                Downloads::add(daily.songs);
            }
        }
        float listY = y + listOffset;
        MusicRows::songs("daily", daily.songs, left, listY, width, top, bottom, blocked || locate.hovered);
        float footY = listY + (float) daily.songs.size() * MusicRows::ROW_H;
        if (!signedIn) {
            const std::string text = "登录后查看每日推荐";
            const std::string login = "登录";
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float buttonW = Page::buttonWidth(login);
            float startX = (left + right - textW - 12.0f - buttonW) * 0.5f;
            UiRender::textLine(text, startX, footY, MusicGrid::STATUS_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (Page::button("daily#login", login, startX + textW + 12.0f, footY + (MusicGrid::STATUS_H - 28.0f) * 0.5f,
                             buttonW, true, blocked, 0, 28.0f)) {
                LoginDialog::open();
            }
        } else if (MusicGrid::footer("daily#status", daily.problem, daily.loading, daily.songs.empty(), "暂时没有推荐",
                                     left, right, footY, blocked)) {
            Home::refresh();
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo("daily",
                           MusicRows::locateTarget(listOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
    }
}
