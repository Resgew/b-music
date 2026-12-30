#include "ui/imgui/screens/song/SongPage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/Account.h"
#include "app/music/Albums.h"
#include "app/music/Comments.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/LocalIndex.h"
#include "app/music/MusicSearch.h"
#include "app/music/SongInfo.h"
#include "app/player/Player.h"
#include "app/system/Platform.h"
#include "app/system/Text.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/comments/CommentSection.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace SongPage {

    namespace {
        constexpr float COVER = 172.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float TITLE_SIZE = 22.0f;
        constexpr float TITLE_H = 32.0f;
        constexpr float ARTIST_Y = 42.0f;
        constexpr float LINE_H = 24.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float SECTION_GAP = 30.0f;
        constexpr float SECTION_H = 28.0f;
        constexpr float LIST_GAP = 6.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr float FACT_LABEL = 88.0f;
        constexpr float FACT_ROW = 40.0f;
        constexpr float FACT_LINE = 34.0f;
        constexpr float PILL_H = 26.0f;
        constexpr float PILL_PAD = 10.0f;
        constexpr float PILL_GAP = 8.0f;
        constexpr float PART_TITLE_H = 28.0f;
        constexpr float PART_GAP = 10.0f;
        constexpr float PART_SPACE = 28.0f;
        constexpr int TAB_COMMENTS = 0;
        constexpr int TAB_WIKI = 1;
        constexpr int TAB_SIMILAR = 2;

        std::unordered_map<std::int64_t, MusicSearch::Song> songs;
        std::unordered_map<std::int64_t, int> tabs;

        float pillWidth(const std::string& text) {
            return UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + PILL_PAD * 2.0f;
        }

        int factLines(const SongInfo::Fact& fact, float width) {
            float room = std::max(80.0f, width - FACT_LABEL);
            int lines = 1;
            float used = 0.0f;
            for (const std::string& value : fact.values) {
                float w = std::min(pillWidth(value), room);
                if (used > 0.0f && used + w > room) {
                    lines++;
                    used = 0.0f;
                }
                used += w + PILL_GAP;
            }
            return lines;
        }

        float factHeight(const SongInfo::Fact& fact, float width) {
            return FACT_ROW + (float) (factLines(fact, width) - 1) * FACT_LINE;
        }

        float factsHeight(const SongInfo::Info& info, float width) {
            float h = 0.0f;
            for (const SongInfo::Fact& fact : info.facts) {
                h += factHeight(fact, width);
            }
            return h;
        }

        void facts(const SongInfo::Info& info, float left, float right, float y, float top, float bottom) {
            float width = right - left;
            float room = std::max(80.0f, width - FACT_LABEL);
            for (const SongInfo::Fact& fact : info.facts) {
                float h = factHeight(fact, width);
                if (y + h > top && y < bottom) {
                    UiSelection::textLine(
                            UiFont::fitEnd(fact.title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, FACT_LABEL - 12.0f),
                            left, y, FACT_ROW, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                    float x = left + FACT_LABEL;
                    float lineY = y;
                    for (const std::string& value : fact.values) {
                        float w = std::min(pillWidth(value), room);
                        if (x > left + FACT_LABEL && x + w > right) {
                            x = left + FACT_LABEL;
                            lineY += FACT_LINE;
                        }
                        float pillY = lineY + (FACT_ROW - PILL_H) * 0.5f;
                        UiRender::roundRect(x, pillY, w, PILL_H, PILL_H * 0.5f, UiTheme::surfaceRaised());
                        std::string text =
                                UiFont::fitEnd(value, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, w - PILL_PAD * 2.0f);
                        UiSelection::textLine(text, x + PILL_PAD, pillY, PILL_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                           UiWidgets::TEXT_SMALL);
                        x += w + PILL_GAP;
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

        void partTitle(const std::string& title, float left, float y) {
            UiSelection::textLine(title, left, y, PART_TITLE_H, UiTheme::textPrimary(), UiFont::BOLD,
                               UiWidgets::TEXT_CONTROL + 1.0f);
        }

        float similarHeight(const SongInfo::Info& info, const std::vector<MusicGrid::Card>& cards, float width) {
            float h = 0.0f;
            if (!info.similar.empty()) {
                h += PART_TITLE_H + PART_GAP + (float) info.similar.size() * MusicRows::ROW_H;
            }
            if (!cards.empty()) {
                if (h > 0.0f) {
                    h += PART_SPACE;
                }
                h += PART_TITLE_H + PART_GAP + MusicGrid::height(cards.size(), width, false);
            }
            return h;
        }

        void similar(std::int64_t id, const SongInfo::Info& info, const std::vector<MusicGrid::Card>& cards, float left,
                     float right, float y, float top, float bottom, bool blocked) {
            float width = right - left;
            if (!info.similar.empty()) {
                if (y + PART_TITLE_H > top && y < bottom) {
                    partTitle("相似歌曲", left, y);
                    SongSelection::entry("similar", left + width - 68, y, blocked);
                }
                y += PART_TITLE_H + PART_GAP;
                MusicRows::songs("song#similar#" + std::to_string(id), info.similar, left, y, width, top, bottom,
                                 blocked);
                y += (float) info.similar.size() * MusicRows::ROW_H + PART_SPACE;
            }
            if (!cards.empty()) {
                if (y + PART_TITLE_H > top && y < bottom) {
                    partTitle("包含这首歌的歌单", left, y);
                }
                y += PART_TITLE_H + PART_GAP;
                int clicked = MusicGrid::draw("song#playlists#" + std::to_string(id), cards, left, y, width, top,
                                              bottom, false, blocked);
                if (clicked >= 0) {
                    MainWindow::showPlaylist(info.playlists[(size_t) clicked].id);
                }
            }
        }

        void albumLine(const MusicSearch::Song& song, float x, float y, float room, bool blocked) {
            std::string name = Ui::trim(song.album);
            if (name.empty() && song.albumId > 0) {
                name = Ui::trim(Albums::get(song.albumId).name);
            }
            if (name.empty()) {
                return;
            }
            std::replace_if(name.begin(), name.end(), [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
            const std::string prefix = "专辑：";
            float prefixW = UiFont::width(prefix, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float available = room - prefixW;
            std::string shown = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, available);
            if (shown.empty()) {
                return;
            }
            UiRender::textLine(prefix, x, y, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            x += prefixW;
            if (song.albumId > 0) {
                if (MusicRows::textLink("song#album", shown, x, y, LINE_H, available, UiWidgets::TEXT_CONTROL,
                                        UiTheme::textMuted(), UiTheme::textPrimary(), blocked)) {
                    MainWindow::showAlbum(song.albumId);
                }
            } else {
                UiSelection::textLine(shown, x, y, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                      UiWidgets::TEXT_CONTROL);
            }
            if (!blocked && shown != name) {
                float w = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                if (NewUi::hit(x, y, w, LINE_H)) {
                    Page::tooltip(name, x, y, w, LINE_H);
                }
            }
        }

        void header(const MusicSearch::Song& song, float left, float right, float y, bool blocked) {
            MusicRows::cover(song.cover, left, y, COVER, COVER_RADIUS, Icon::MUSIC);
            float x = left + COVER + TEXT_GAP;
            float room = std::max(0.0f, right - x);
            auto [missing, locked] = MusicRows::copyrightHint(&song);
            auto title = MusicRows::songTitle(song.name, missing, UiFont::BOLD, TITLE_SIZE, room);
            UiSelection::textLine(title, x, y, TITLE_H, locked ? UiTheme::textFaint() : UiTheme::textPrimary(),
                                  UiFont::BOLD, TITLE_SIZE);
            float lineY = y + ARTIST_Y;
            if (!song.translation.empty()) {
                UiSelection::textLine(UiFont::fitEnd(song.translation, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                                   lineY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                lineY += LINE_H;
            }
            if (!song.artists.empty()) {
                if (MusicRows::linked(song.artistIds)) {
                    MusicRows::artistLinks("song#artists", song.artistNames, song.artistIds, x, lineY, LINE_H, room,
                                           UiWidgets::TEXT_CONTROL, UiTheme::textSecondary(), UiTheme::textPrimary(),
                                           blocked);
                } else {
                    UiSelection::textLine(UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), x,
                                       lineY, LINE_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
                lineY += LINE_H;
            }
            albumLine(song, x, lineY, room, blocked);
            float actionsY = y + COVER - BUTTON_H;
            float playW = std::max(Page::buttonWidth("播放", Icon::PLAY), Page::buttonWidth("暂停", Icon::PAUSE));
            float likeW = Page::buttonWidth("已喜欢", Icon::HEART);
            float downloadW = Page::buttonWidth("本地已有", Icon::CHECK);
            float shareW = Page::buttonWidth("分享", Icon::SHARE);
            float mvW = song.mvId > 0 ? Page::buttonWidth("MV", Icon::VIDEO) : 0.0f;
            float total = playW + likeW + downloadW + shareW + mvW + BUTTON_GAP * (song.mvId > 0 ? 4 : 3);
            for (float* w : {&mvW, &shareW, &downloadW, &likeW, &playW}) {
                if (total > room && *w > BUTTON_H) {
                    total -= *w - BUTTON_H;
                    *w = BUTTON_H;
                }
            }
            auto action = [&](const std::string& id, const std::string& label, float left, float width, int glyph,
                              bool primary = false, bool disabled = false) {
                bool compact = width == BUTTON_H;
                float savedAlpha = UiRender::alphaMul;
                if (disabled) {
                    UiRender::alphaMul *= 0.45f;
                }
                bool clicked = Page::button(id, compact ? "" : label, left, actionsY, width, primary && !disabled,
                                            blocked || disabled, glyph, BUTTON_H);
                UiRender::alphaMul = savedAlpha;
                if (!blocked && (compact || disabled) && NewUi::hit(left, actionsY, width, BUTTON_H)) {
                    Page::tooltip(disabled ? "无版权" : label, left, actionsY, width, BUTTON_H);
                }
                return clicked;
            };
            const MusicSearch::Song* current = Player::current();
            bool isCurrent = current != nullptr && current->id == song.id;
            bool playing = isCurrent && Player::state() == Player::State::Playing;
            bool disabled = isCurrent ? Player::toggleLocked(locked) : locked;
            std::string play = playing ? "暂停" : "播放";
            int playGlyph = playing ? Icon::PAUSE : Icon::PLAY;
            if (action("song#play", play, x, playW, playGlyph, true, disabled)) {
                if (isCurrent) {
                    Player::toggle();
                } else {
                    Player::play({song}, 0);
                }
            }
            bool liked = Library::likes(song.id);
            std::string like = liked ? "已喜欢" : "喜欢";
            if (action("song#like", like, x + playW + BUTTON_GAP, likeW, Icon::HEART)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Library::like(song.id, !liked, song.name);
                }
            }
            float extraX = x + playW + BUTTON_GAP + likeW + BUTTON_GAP;
            bool downloaded = Downloads::downloaded(song.id);
            bool saved = downloaded || LocalIndex::hasLocal(song.id);
            bool pending = !saved && Downloads::pending(song.id);
            std::string download = downloaded ? "已下载" : saved ? "本地已有" : pending ? "下载中" : "下载";
            if (action("song#download", download, extraX, downloadW, saved ? Icon::CHECK : Icon::DOWNLOAD, false,
                       locked && !saved)) {
                if (saved && !downloaded) {
                    std::string path = LocalIndex::bestPath(song.id);
                    if (!path.empty()) {
                        Platform::reveal(Text::toPath(path));
                    }
                } else {
                    Downloads::add(song);
                }
            }
            extraX += downloadW + BUTTON_GAP;
            if (action("song#share", "分享", extraX, shareW, Icon::SHARE)) {
                MusicMenus::shareSong(song, extraX, actionsY + BUTTON_H + 4.0f);
            }
            extraX += shareW + BUTTON_GAP;
            if (song.mvId > 0 && action("song#mv", "MV", extraX, mvW, Icon::VIDEO)) {
                MainWindow::showMv(song.mvId);
            }
        }

        int section(std::int64_t id, int tab, const Comments::Thread& thread, float left, float y, float width,
                    bool blocked) {
            Segments::Item comments{TAB_COMMENTS, "评论"};
            if (thread.total > 0) {
                comments.detail = MusicRows::amount(thread.total);
            }
            std::vector<Segments::Item> items = {comments, {TAB_WIKI, "百科"}, {TAB_SIMILAR, "相似推荐"}};
            float segY = y + (SECTION_H - Segments::HEIGHT) * 0.5f;
            return Segments::draw("song#" + std::to_string(id), tab, items, left, segY, blocked, width);
        }
    }

    void open(const MusicSearch::Song& song, bool details) {
        if (song.id <= 0) {
            return;
        }
        songs[song.id] = song;
        tabs[song.id] = details ? TAB_WIKI : TAB_COMMENTS;
        Comments::reset(Comments::Kind::Song, song.id);
    }

    void draw(std::int64_t id) {
        auto found = songs.find(id);
        if (found == songs.end()) {
            return;
        }
        const MusicSearch::Song& song = found->second;
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        int tab = tabs[id];
        float sectionOffset = COVER + SECTION_GAP;
        float bodyOffset = sectionOffset + SECTION_H + LIST_GAP + (tab == TAB_COMMENTS ? 0.0f : PART_GAP);
        const SongInfo::Info* info = tab == TAB_COMMENTS ? nullptr : &SongInfo::info(id);
        std::vector<MusicGrid::Card> cards;
        float bodyH = 0.0f;
        bool status = false;
        if (tab == TAB_COMMENTS) {
            bodyH = CommentSection::height(Comments::Kind::Song, id, width);
        } else if (tab == TAB_WIKI) {
            bodyH = factsHeight(*info, width);
            status = info->facts.empty();
        } else {
            cards = playlistCards(info->playlists);
            bodyH = similarHeight(*info, cards, width);
            status = info->similar.empty() && cards.empty();
        }
        if (status) {
            bodyH += MusicGrid::footerHeight(true);
        }
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        std::string scrollId = "song#" + std::to_string(id) + (tab == TAB_COMMENTS ? "" : "#" + std::to_string(tab));
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + COVER > top) {
            header(song, left, right, y, blocked);
        }
        float sectionY = y + sectionOffset;
        if (sectionY + SECTION_H > top && sectionY < bottom) {
            tabs[id] = section(id, tab, Comments::thread(Comments::Kind::Song, id), left, sectionY, width, blocked);
        }
        float bodyY = y + bodyOffset;
        if (tab == TAB_COMMENTS) {
            CommentSection::draw(Comments::Kind::Song, id, left, right, bodyY, top, bottom, blocked);
        } else if (tab == TAB_WIKI) {
            facts(*info, left, right, bodyY, top, bottom);
        } else {
            similar(id, *info, cards, left, right, bodyY, top, bottom, blocked);
        }
        if (status) {
            const char* none = tab == TAB_WIKI ? "这首歌暂时没有百科信息" : "暂时没有相似推荐";
            bool busy = info->pending > 0 || !info->loaded;
            if (MusicGrid::footer(scrollId + "#status", info->problem, busy, true, none, left, right,
                                  bodyY + bodyH - MusicGrid::footerHeight(true), blocked)) {
                SongInfo::reload(id);
            }
        }
        scroll.end();
        if (tab == TAB_COMMENTS && scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            CommentSection::loadMore(Comments::Kind::Song, id);
        }
    }
}
