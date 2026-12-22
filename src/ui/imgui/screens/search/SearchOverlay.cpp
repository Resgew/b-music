#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/screens/search/SearchOverlay.h"
#include "app/system/Notices.h"
#include "app/music/MusicApi.h"
#include "app/music/Links.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/MusicSearch.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/widget/InputWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace SearchOverlay {

    namespace {
        constexpr size_t PASTE_JUMP = 8;
        std::string lastQuery;

        void go(Links::Target target) {
            switch (target.kind) {
                case Links::Kind::Song: {
                    std::int64_t id = target.id;
                    MusicApi::request<b_music_base_ncm::MusicDetail>(
                            [id](MusicApi::Client& client) { return client.get_song_detail(id); },
                            [](MusicApi::Result<b_music_base_ncm::MusicDetail> result) {
                                if (result && result->song_id > 0) {
                                    MainWindow::showSong(MusicSearch::songFrom(*result));
                                } else {
                                    Notices::add(Notices::Kind::Failed, "没找到这首歌", 2000);
                                }
                            });
                    break;
                }
                case Links::Kind::Playlist: MainWindow::showPlaylist(target.id); break;
                case Links::Kind::Album: MainWindow::showAlbum(target.id); break;
                case Links::Kind::Artist: MainWindow::showArtist(target.id); break;
                case Links::Kind::User: MainWindow::showUser(target.id); break;
                case Links::Kind::Mv: MainWindow::showMv(target.id); break;
                default: Notices::add(Notices::Kind::Failed, "没能识别这个链接", 2000); break;
            }
        }

        void openLink(const std::string& text) {
            Links::Target target = Links::parse(text);
            if (target.kind != Links::Kind::None) {
                go(target);
            } else {
                Links::resolve(text, go);
            }
        }

        const std::string INPUT = "search#input";
        constexpr float BAR_H = 44.0f;
        constexpr float MARGIN = 10.0f;
        constexpr float PANEL_RADIUS = 12.0f;
        constexpr float CARD_RADIUS = 10.0f;
        constexpr float CAPTION_H = 20.0f;
        constexpr float CAPTION_GAP = 2.0f;
        constexpr float SECTION_GAP = 12.0f;
        constexpr float ROW_H = 48.0f;
        constexpr float THUMB = 32.0f;
        constexpr float THUMB_X = 12.0f;
        constexpr float TEXT_X = THUMB_X + THUMB + 12.0f;
        constexpr float STATUS_H = 28.0f;
        constexpr int INPUT_LIMIT = 60;
        constexpr float HOT_ROW_H = 40.0f;
        constexpr float HOT_RANK_W = 30.0f;
        constexpr float HOT_GAP = 12.0f;
        constexpr float HOT_TWO_COLUMNS = 560.0f;
        constexpr size_t HOT_LEAD = 3;

        bool opened = false;
        bool typing = false;
        float scroll = 0.0f;
        float scrollSmooth = 0.0f;
        float maxScroll = 0.0f;
        float contentH = 0.0f;
        float rectX = 0.0f;
        float rectY = 0.0f;
        float rectW = 0.0f;
        float rectH = 0.0f;

        void paint();

        void release() {
            opened = false;
            if (UiInput::isFocused(INPUT)) {
                UiInput::blur();
            }
        }

        class Layer final : public Overlay {
        public:
            bool isOpen() override {
                return opened;
            }

            void release() override {
                SearchOverlay::release();
            }

            void draw() override {
                paint();
            }

            bool scroll(double amount) override {
                SearchOverlay::scroll = std::clamp(SearchOverlay::scroll - (float) amount * 36.0f, 0.0f, maxScroll);
                return true;
            }

            bool bounded() override {
                return true;
            }

            bool contains(float x, float y) override {
                return x >= rectX && x <= rectX + rectW && y >= rectY && y <= rectY + rectH;
            }
        };

        Layer layer;
        bool registered = false;

        std::string duration(std::int64_t ms) {
            if (ms <= 0) {
                return std::string();
            }
            std::int64_t seconds = ms / 1000;
            std::string tail = std::to_string(seconds % 60);
            return std::to_string(seconds / 60) + ":" + (tail.size() < 2 ? "0" + tail : tail);
        }

        void thumb(const std::string& url, float x, float y, float radius, int glyph) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pixels = std::max(1, (int) std::lround(THUMB * k));
            uint32_t texture = Covers::texture(url, pixels);
            if (UiRender::scaleFactor == 1.0f) {
                x = UiRender::snapLayout(x);
                y = UiRender::snapLayout(y);
            }
            if (texture == 0) {
                UiRender::roundRect(x, y, THUMB, THUMB, radius, UiTheme::surfaceRaised());
                UiWidgets::icon(Ui::glyph(glyph), x + THUMB * 0.5f, y + THUMB * 0.5f, UiTheme::textFaint(), 11.0f);
                return;
            }
            float shown = (float) pixels / k;
            UiRender::roundTexture(texture, x, y, shown, shown, radius, 0.0f, 0u, shown, shown);
        }

        struct Row {
            std::string id;
            std::string cover;
            float radius = 6.0f;
            int glyph = Icon::MUSIC;
            std::string title;
            std::string detail;
            std::string trail;
            std::string note;
            std::string extra;
            MusicRows::CopyrightHint copyright;
        };

        bool row(const Row& item, int index, int count, float x, float y, float w, bool blocked) {
            if (item.copyright.locked && !blocked && NewUi::hit(x, y, w, ROW_H)) {
                Page::tooltip("无版权", x, y, w, ROW_H);
            }
            blocked = blocked || item.copyright.locked;
            bool hovered = !blocked && NewUi::hit(x, y, w, ROW_H);
            float lit = UiState::motion("search#row#" + item.id, hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, ROW_H, CARD_RADIUS, UiTheme::overlay(Ui::round(12 * lit)),
                                    Page::rowCorners(index, count));
            }
            if (index > 0) {
                UiRender::hLine(x + 12.0f, x + w - 12.0f, y, UiTheme::rowDivider(UiTheme::outlineSoft()));
            }
            thumb(item.cover, x + THUMB_X, y + (ROW_H - THUMB) * 0.5f, item.radius, item.glyph);
            float trailW = item.trail.empty()
                    ? 0.0f
                    : UiFont::width(item.trail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 16.0f;
            float room = w - TEXT_X - 14.0f - trailW;
            bool single = item.detail.empty() && item.extra.empty();
            float titleY = single ? y : y + 7.0f;
            float titleH = single ? ROW_H : 18.0f;
            auto title = MusicRows::songTitle(item.title, item.copyright.missing, UiFont::MEDIUM,
                                              UiWidgets::TEXT_CONTROL, room);
            auto ink = item.copyright.locked ? UiTheme::textFaint() : UiTheme::textPrimary();
            UiRender::textLine(title, x + TEXT_X, titleY, titleH, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float noteX = x + TEXT_X + UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 6.0f;
            float textEnd = x + TEXT_X + room;
            if (!item.note.empty() && noteX + 12.0f < textEnd) {
                UiRender::textLine(UiFont::fitEnd(item.note, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, textEnd - noteX),
                                   noteX, titleY, titleH, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            if (!single) {
                float cursor = x + TEXT_X;
                if (!item.detail.empty()) {
                    std::string lead = UiFont::fitEnd(item.detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
                    UiRender::textLine(lead, cursor, y + 25.0f, 16.0f,
                                       UiRender::mix(UiTheme::textMuted(), UiTheme::textSecondary(), 0.35f),
                                       UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    cursor += UiFont::width(lead + " ", UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
                if (!item.extra.empty() && cursor + 12.0f < textEnd) {
                    UiRender::textLine(
                            UiFont::fitEnd(item.extra, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, textEnd - cursor), cursor,
                            y + 25.0f, 16.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
            }
            if (!item.trail.empty()) {
                UiRender::textLine(item.trail, x + w - 14.0f - (trailW - 16.0f), y, ROW_H, UiTheme::textFaint(),
                                   UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (!blocked && NewUi::click(x, y, w, ROW_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        float section(const std::string& caption, const std::vector<Row>& rows, float x, float cursor, float w,
                      float top, float bottom, bool blocked, const std::function<void(size_t)>& pick = nullptr,
                      const SongSelection::List* selection = nullptr) {
            if (rows.empty()) {
                return cursor;
            }
            if (cursor + CAPTION_H > top - 40.0f && cursor < bottom + 40.0f) {
                UiRender::textLine(caption, x + 6.0f, cursor, CAPTION_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
            }
            cursor += CAPTION_H + CAPTION_GAP;
            float cardH = (float) rows.size() * ROW_H;
            if (cursor + cardH > top - 60.0f && cursor < bottom + 60.0f) {
                UiRender::roundRect(x, cursor, w, cardH, CARD_RADIUS, UiTheme::surface());
                UiRender::outline(x, cursor, w, cardH, CARD_RADIUS, UiTheme::outline());
                for (size_t i = 0; i < rows.size(); i++) {
                    float y = cursor + (float) i * ROW_H;
                    if (y + ROW_H < top || y > bottom) {
                        continue;
                    }
                    bool busy = selection ? selection->input(i, x, y, w, ROW_H, blocked) : blocked;
                    if (row(rows[i], (int) i, (int) rows.size(), x, y, w, busy) && pick) {
                        pick(i);
                    }
                    if (selection) {
                        selection->mark(i, x + THUMB_X + THUMB / 2, y + ROW_H / 2, THUMB);
                    }
                }
            }
            return cursor + cardH + SECTION_GAP;
        }

        std::vector<Row> songRows(const MusicSearch::Results& results) {
            std::vector<Row> rows;
            for (const MusicSearch::Song& song : results.songs) {
                Row row{"song#" + std::to_string(song.id),
                        song.cover,
                        6.0f,
                        Icon::MUSIC,
                        song.name,
                        song.artists,
                        duration(song.durationMs),
                        song.translation,
                        std::string()};
                row.copyright = MusicRows::copyrightHint(&song);
                if (song.album != song.name) {
                    row.extra = song.album;
                }
                rows.push_back(std::move(row));
            }
            return rows;
        }

        std::vector<Row> artistRows(const MusicSearch::Results& results) {
            std::vector<Row> rows;
            for (const MusicSearch::Artist& artist : results.artists) {
                rows.push_back({"artist#" + std::to_string(artist.id), artist.avatar, THUMB * 0.5f, Icon::USER,
                                artist.name, artist.alias, std::string(), std::string(), std::string()});
            }
            return rows;
        }

        std::vector<Row> albumRows(const MusicSearch::Results& results) {
            std::vector<Row> rows;
            for (const MusicSearch::Album& album : results.albums) {
                rows.push_back({"album#" + std::to_string(album.id), album.cover, 6.0f, Icon::ALBUM, album.name,
                                album.artists, album.tracks > 0 ? std::to_string(album.tracks) + " 首" : std::string(),
                                std::string(), std::string()});
            }
            return rows;
        }

        std::vector<Row> playlistRows(const MusicSearch::Results& results) {
            std::vector<Row> rows;
            for (const MusicSearch::Playlist& playlist : results.playlists) {
                rows.push_back({"playlist#" + std::to_string(playlist.id), playlist.cover, 6.0f, Icon::LIST_MUSIC,
                                playlist.name, playlist.creator,
                                playlist.tracks > 0 ? std::to_string(playlist.tracks) + " 首" : std::string(),
                                std::string(), std::string()});
            }
            return rows;
        }

        bool hotRow(const MusicSearch::HotWord& item, size_t rank, int index, int count, float x, float y, float w,
                    bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, HOT_ROW_H);
            float lit = UiState::motion("search#hot#" + item.word, hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, HOT_ROW_H, CARD_RADIUS, UiTheme::overlay(Ui::round(12 * lit)),
                                    Page::rowCorners(index, count));
            }
            if (index > 0) {
                UiRender::hLine(x + 12.0f, x + w - 12.0f, y, UiTheme::rowDivider(UiTheme::outlineSoft()));
            }
            std::string number = std::to_string(rank + 1);
            float numberW = UiFont::width(number, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(number, x + 12.0f + (HOT_RANK_W - 12.0f - numberW) * 0.5f, y, HOT_ROW_H,
                               rank < HOT_LEAD ? UiTheme::accentText() : UiTheme::textFaint(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            float textX = x + 12.0f + HOT_RANK_W;
            float room = std::max(0.0f, x + w - 14.0f - textX);
            std::string word = UiFont::fitEnd(item.word, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            UiRender::textLine(word, textX, y, HOT_ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            float cursor = textX + UiFont::width(word, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 8.0f;
            if (item.marked && cursor + 24.0f < x + w - 14.0f) {
                cursor += Page::tag("热", cursor, y, UiTheme::accentSoft(40), UiTheme::accentText()) + 8.0f;
            }
            if (!item.note.empty() && cursor + 24.0f < x + w - 14.0f) {
                UiRender::textLine(
                        UiFont::fitEnd(item.note, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, x + w - 14.0f - cursor),
                        cursor, y, HOT_ROW_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, HOT_ROW_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        float hotList(float x, float top, float w, float listTop, float listBottom, bool blocked) {
            const std::vector<MusicSearch::HotWord>& words = MusicSearch::hotWords();
            if (words.empty()) {
                return top;
            }
            float cursor = top;
            if (cursor + CAPTION_H > listTop - 40.0f && cursor < listBottom + 40.0f) {
                UiRender::textLine("热搜榜", x + 6.0f, cursor, CAPTION_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
            }
            cursor += CAPTION_H + CAPTION_GAP;
            int columns = w >= HOT_TWO_COLUMNS ? 2 : 1;
            size_t perColumn = (words.size() + (size_t) columns - 1) / (size_t) columns;
            float columnW = (w - HOT_GAP * (float) (columns - 1)) / (float) columns;
            std::string picked;
            for (int c = 0; c < columns; c++) {
                size_t first = (size_t) c * perColumn;
                size_t last = std::min(words.size(), first + perColumn);
                if (first >= last) {
                    continue;
                }
                float cx = x + (float) c * (columnW + HOT_GAP);
                float h = (float) (last - first) * HOT_ROW_H;
                if (cursor + h > listTop - 60.0f && cursor < listBottom + 60.0f) {
                    UiRender::roundRect(cx, cursor, columnW, h, CARD_RADIUS, UiTheme::surface());
                    UiRender::outline(cx, cursor, columnW, h, CARD_RADIUS, UiTheme::outline());
                }
                for (size_t i = first; i < last; i++) {
                    float y = cursor + (float) (i - first) * HOT_ROW_H;
                    if (y + HOT_ROW_H < listTop || y > listBottom) {
                        continue;
                    }
                    if (hotRow(words[i], i, (int) (i - first), (int) (last - first), cx, y, columnW, blocked)) {
                        picked = words[i].word;
                    }
                }
            }
            if (!picked.empty()) {
                close();
                MainWindow::showSearch(picked);
            }
            return cursor + (float) perColumn * HOT_ROW_H + SECTION_GAP;
        }

        std::vector<Row> suggestionRows(const MusicSearch::Results& results) {
            std::vector<Row> rows;
            for (const std::string& word : results.suggestions) {
                rows.push_back({"suggest#" + word, std::string(), 6.0f, Icon::SEARCH, word, std::string(),
                                std::string(), std::string(), std::string()});
            }
            return rows;
        }

        float results(float x, float top, float w, float listTop, float listBottom, bool blocked) {
            const MusicSearch::Results& found = MusicSearch::results();
            float cursor = top;
            cursor = section("搜索建议", suggestionRows(found), x, cursor, w, listTop, listBottom, blocked,
                             [&found](size_t i) {
                                 std::string word = found.suggestions[i];
                                 close();
                                 MainWindow::showSearch(word);
                             });
            std::vector<Row> songs = songRows(found);
            if (!songs.empty() && cursor >= listTop && cursor + CAPTION_H < listBottom) {
                SongSelection::entry("suggest", x + w - 68, cursor, blocked, CAPTION_H);
            }
            SongSelection::List selection("suggest#" + lastQuery, found.songs.size(),
                                          [&](size_t i) -> const auto& { return found.songs[i]; }, 0,
                                          SongSelection::Surface::Suggestions);
            cursor = section("单曲", songs, x, cursor, w, listTop, listBottom, blocked, [&found](size_t i) {
                Player::play(found.songs, i);
                close();
            }, &selection);
            cursor = section("歌手", artistRows(found), x, cursor, w, listTop, listBottom, blocked);
            cursor = section("专辑", albumRows(found), x, cursor, w, listTop, listBottom, blocked);
            cursor = section("歌单", playlistRows(found), x, cursor, w, listTop, listBottom, blocked,
                             [&found](size_t i) {
                                 std::int64_t id = found.playlists[i].id;
                                 close();
                                 MainWindow::showPlaylist(id);
                             });
            bool empty =
                    found.songs.empty() && found.artists.empty() && found.albums.empty() && found.playlists.empty();
            if (!empty) {
                return cursor;
            }
            if (MusicSearch::searching()) {
                return top;
            } else {
                const std::string& problem = MusicSearch::problem();
                UiRender::textLine(problem.empty() ? std::string("没有找到相关结果") : problem, x + 6.0f, top, STATUS_H,
                                   problem.empty() ? UiTheme::textFaint() : UiTheme::danger(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            return top + STATUS_H;
        }

        void paint() {
            float open = UiState::motionFrom("search#open", opened ? 1.0f : 0.0f, 12.0f, 0.0f);
            if (open < 0.002f) {
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            float savedAlpha = UiRender::alphaMul;
            float savedScale = UiRender::scaleFactor;
            float savedPivotX = UiRender::pivotX;
            float savedPivotY = UiRender::pivotY;
            float windowW = MainWindow::width();
            float windowH = MainWindow::height();
            UiRender::alphaMul = savedAlpha * open;
            UiRender::blur(0.0f, 0.0f, windowW, windowH, MainWindow::cornerRadius, 12.0f, true);
            UiRender::roundRect(0.0f, 0.0f, windowW, windowH, MainWindow::cornerRadius, UiRender::color(0, 0, 0, 60));
            NewUi::markOverlayUnion(0.0f, 0.0f, windowW, windowH);

            std::string query = Ui::trim(UiInput::get(INPUT));
            if (opened) {
                bool link = Links::parse(query).kind != Links::Kind::None || Links::shortened(query);
                bool pasted = query.size() >= lastQuery.size() + PASTE_JUMP;
                lastQuery = query;
                MusicSearch::query(link ? std::string() : query);
                bool entered =
                        ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
                if (link && (pasted || (typing && entered))) {
                    openLink(query);
                    UiInput::set(INPUT, "");
                    lastQuery.clear();
                    close();
                } else if (typing && entered && !query.empty()) {
                    MainWindow::showSearch(query);
                    close();
                } else if (typing && entered && !MusicSearch::hintQuery().empty()) {
                    MainWindow::showSearch(MusicSearch::hintQuery());
                    close();
                }
            }
            MainWindow::Rect content = MainWindow::panel();
            float px = content.x + MARGIN;
            float py = MARGIN;
            float sizeX = content.w - MARGIN * 2.0f;
            float maxList = windowH - MARGIN * 2.0f - BAR_H;
            bool showing = !query.empty() || !MusicSearch::hotWords().empty();
            float listTarget = !showing || contentH <= 0.0f ? 0.0f : std::min(maxList, contentH + 12.0f);
            float listH = UiState::motion("search#height", listTarget, 16.0f);
            float sizeY = BAR_H + listH;
            rectX = px;
            rectY = py;
            rectW = sizeX;
            rectH = sizeY;

            UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
            UiRender::pivotX = (px + sizeX * 0.5f) * UiRender::uiScale;
            UiRender::pivotY = py * UiRender::uiScale;

            UiWidgets::overlayPanel(px, py, sizeX, sizeY, PANEL_RADIUS, UiTheme::surface(), 0xF);
            UiWidgets::icon(Ui::glyph(Icon::SEARCH), px + 22.0f, py + BAR_H * 0.5f, UiTheme::textMuted(), 13.0f);
            InputWidget input(INPUT);
            input.area(px + 42.0f, sizeX - 96.0f, UiWidgets::TEXT_BODY, 16.0f)
                    .limit(INPUT_LIMIT)
                    .hint(MusicSearch::hintWord().empty() ? std::string("搜索歌曲、歌手、专辑、歌单")
                                                          : MusicSearch::hintWord())
                    .bounds(px + 34.0f, py, sizeX - 78.0f, BAR_H);
            input.paint();
            float closeX = px + sizeX - 40.0f;
            float closeY = py + (BAR_H - 26.0f) * 0.5f;
            bool closeHover = NewUi::hit(closeX, closeY, 26.0f, 26.0f);
            float closeLit = UiState::motion("search#close", closeHover ? 1.0f : 0.0f, 18.0f);
            if (closeLit > 0.001f) {
                UiRender::roundRect(closeX, closeY, 26.0f, 26.0f, 8.0f, UiTheme::overlay(Ui::round(18 * closeLit)));
            }
            UiWidgets::icon(Ui::glyph(Icon::CLOSE), closeX + 13.0f, py + BAR_H * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), closeLit), 13.0f);
            bool closing = NewUi::click(closeX, closeY, 26.0f, 26.0f);

            float listTop = py + BAR_H;
            float listBottom = py + sizeY;
            float contentTop = listTop + 8.0f;
            if (listH > 1.0f) {
                UiRender::hLine(px + 14.0f, px + sizeX - 14.0f, listTop, UiTheme::surfaceRaised());
                UiRender::scissor(px, listTop + 1.0f, sizeX, std::max(0.0f, listH - 3.0f));
                bool overBar = SongSelection::active(SongSelection::Surface::Suggestions) &&
                        NewUi::mouseY > listBottom - SongSelection::SPACE;
                bool blocked = overBar || !NewUi::rawHit(px, listTop, sizeX, listH);
                float end = query.empty()
                        ? hotList(px + 14.0f, contentTop - scrollSmooth, sizeX - 28.0f, listTop, listBottom, blocked)
                        : results(px + 14.0f, contentTop - scrollSmooth, sizeX - 28.0f, listTop, listBottom, blocked);
                contentH = end - (contentTop - scrollSmooth);
                if (SongSelection::active(SongSelection::Surface::Suggestions)) {
                    contentH += SongSelection::SPACE;
                    SongSelection::toolbar(SongSelection::Surface::Suggestions, px + 14, listBottom, sizeX - 28, false);
                }
                UiRender::unscissor();
            } else if (showing) {
                float visible = UiRender::alphaMul;
                UiRender::alphaMul = 0.0f;
                float end = query.empty() ? hotList(px + 14.0f, contentTop, sizeX - 28.0f, listTop, listTop, true)
                                          : results(px + 14.0f, contentTop, sizeX - 28.0f, listTop, listTop, true);
                contentH = end - contentTop;
                UiRender::alphaMul = visible;
            } else {
                contentH = 0.0f;
            }
            maxScroll = std::max(0.0f, contentH + 12.0f - listH);
            scroll = UiRender::clamp(scroll, 0.0f, maxScroll);
            scrollSmooth = UiRender::clamp(UiRender::approach(scrollSmooth, scroll, 18.0f), 0.0f, maxScroll);
            if (maxScroll > 0.5f && listH > 1.0f) {
                float dragged = NewUi::listScrollbar("search#scrollbar", px + sizeX - 8.0f, listTop + 6.0f,
                                                     listH - 12.0f, listH, maxScroll, scrollSmooth, scroll);
                if (dragged != scroll) {
                    scroll = dragged;
                    scrollSmooth = dragged;
                }
            }

            typing = opened && UiInput::isFocused(INPUT);
            UiRender::alphaMul = savedAlpha;
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedPivotX;
            UiRender::pivotY = savedPivotY;

            bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
            if (escape && SongSelection::active(SongSelection::Surface::Suggestions) && SongSelection::escape()) {
                escape = false;
            }
            if (opened && (closing || escape)) {
                close();
            }
        }
    }

    void open() {
        if (!registered) {
            registered = true;
            UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        }
        if (opened) {
            return;
        }
        NewUi::closeAllOverlays();
        UiOverlays::openOn(nullptr, &layer);
        UiInput::set(INPUT, "");
        UiInput::focus(INPUT, INPUT_LIMIT);
        typing = true;
        MusicSearch::clear();
        scroll = 0.0f;
        scrollSmooth = 0.0f;
        contentH = 0.0f;
        UiState::remove("search#height");
        opened = true;
    }

    void close() {
        if (!opened) {
            return;
        }
        UiOverlays::close(&layer);
        release();
    }

    void toggle() {
        if (opened) {
            close();
        } else {
            open();
        }
    }

    bool isOpen() {
        return opened;
    }
}
