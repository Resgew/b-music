#include "ui/imgui/screens/library/ShelfPages.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/LocalDatabase.h"
#include "app/music/LocalIndex.h"
#include "app/music/LocalMusic.h"
#include "app/music/Shelf.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace ShelfPages {

    namespace {
        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 14.0f;
        constexpr float USAGE_H = 30.0f;
        constexpr float USAGE_BAR = 4.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr int PREFETCH = 8;

        std::string amount(std::int64_t bytes) {
            char text[32];
            double value = (double) std::max<std::int64_t>(0, bytes);
            if (value >= 1073741824.0) {
                std::snprintf(text, sizeof(text), "%.1f GB", value / 1073741824.0);
            } else if (value >= 1048576.0) {
                std::snprintf(text, sizeof(text), "%.1f MB", value / 1048576.0);
            } else {
                std::snprintf(text, sizeof(text), "%.0f KB", value / 1024.0);
            }
            return text;
        }

        float heading(const std::string& title, const std::string& count, float left, float right, float y,
                      const std::vector<MusicSearch::Song>& songs, const std::string& id, bool blocked) {
            UiSelection::textLine(title, left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            if (!count.empty()) {
                float countX = left + UiFont::width(title, UiFont::BOLD, TITLE_SIZE) + 10.0f;
                UiSelection::textLine(count, countX, y + 4.0f, TITLE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            const std::string play = "播放全部";
            float playW = Page::buttonWidth(play, Icon::PLAY);
            if (Page::button(id + "#play", play, right - playW, y + (TITLE_H - BUTTON_H) * 0.5f, playW, true,
                             blocked || songs.empty(), Icon::PLAY, BUTTON_H)) {
                Player::playAll(songs);
            }
            SongSelection::entry(id, right - playW - 78, y + (TITLE_H - BUTTON_H) / 2, blocked, BUTTON_H);
            return right - playW - 78;
        }

        void rows(const std::vector<MusicRows::Row>& items, const std::vector<MusicSearch::Song>& songs, float x,
                  float y, float w, float top, float bottom, bool blocked) {
            auto source = items.empty() ? 0 : items.front().source;
            SongSelection::Resource resource;
            if (source == MusicMenus::CLOUD) {
                resource = [](size_t i) { return Shelf::cloud().items[i].cloudId; };
            }
            SongSelection::List selection(items.empty() ? "shelf" : items.front().key, songs.size(),
                                          [&songs](size_t i) -> const auto& { return songs[i]; }, source,
                                          SongSelection::Surface::Page, true, resource);
            int count = (int) items.size();
            MusicRows::card(x, y, w, MusicRows::ROW_H, count, top, bottom);
            int first = std::max(0, (int) std::floor((top - y) / MusicRows::ROW_H));
            int last = std::min(count - 1, (int) std::ceil((bottom - y) / MusicRows::ROW_H));
            for (int i = first; i <= last; i++) {
                if (MusicRows::row(items[(size_t) i], x, y + (float) i * MusicRows::ROW_H, w, MusicRows::ROW_H, i,
                                   count, std::string(), blocked, &selection)) {
                    Player::play(songs, (size_t) i);
                }
            }
            for (int i = std::max(0, first - PREFETCH); i <= std::min(count - 1, last + PREFETCH); i++) {
                if (i < first || i > last) {
                    MusicRows::prefetch(songs[(size_t) i].cover);
                }
            }
        }
    }

    namespace {
        enum CollectionTab { TAB_ALBUMS, TAB_ARTISTS, TAB_MVS };

        int collectionTab = TAB_ALBUMS;

        std::string countOf(int value, bool more) {
            if (value <= 0) {
                return std::string();
            }
            return std::to_string(value) + (more ? "+" : "");
        }
    }

    void openCollection() {
        Shelf::refreshCollection();
    }

    void drawCollection() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const auto& albums = Shelf::albums();
        const auto& artists = Shelf::artists();
        const auto& mvs = Shelf::mvs();
        std::vector<MusicGrid::Card> cards;
        bool wide = false;
        std::string problem;
        bool busy = false;
        std::string none;
        if (collectionTab == TAB_ARTISTS) {
            for (const MusicSearch::Artist& artist : artists.items) {
                MusicGrid::Card card;
                card.key = std::to_string(artist.id);
                card.cover = artist.avatar;
                card.round = true;
                card.glyph = Icon::SINGER;
                card.title = artist.name;
                card.detail = artist.albums > 0 ? "专辑 " + std::to_string(artist.albums) : artist.alias;
                cards.push_back(std::move(card));
            }
            problem = artists.problem;
            busy = artists.loading || artists.more;
            none = "还没有收藏歌手";
        } else if (collectionTab == TAB_MVS) {
            for (const MusicSearch::Mv& mv : mvs.items) {
                MusicGrid::Card card;
                card.key = std::to_string(mv.id);
                card.cover = mv.cover;
                card.glyph = Icon::VIDEO;
                card.title = mv.name;
                card.detail = mv.artist;
                card.badge = MusicRows::amount(mv.plays);
                cards.push_back(std::move(card));
            }
            wide = true;
            problem = mvs.problem;
            busy = mvs.loading || mvs.more;
            none = "还没有收藏 MV";
        } else {
            for (const MusicSearch::Album& album : albums.items) {
                MusicGrid::Card card;
                card.key = std::to_string(album.id);
                card.cover = album.cover;
                card.glyph = Icon::ALBUM;
                card.title = album.name;
                card.detail = album.artists;
                cards.push_back(std::move(card));
            }
            problem = albums.problem;
            busy = albums.loading || albums.more;
            none = "还没有收藏专辑";
        }
        float tabsOffset = TITLE_H + TITLE_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + TITLE_GAP;
        bool footer = busy || !problem.empty() || cards.empty();
        float gridH = MusicGrid::height(cards.size(), width, wide);
        float contentH = bodyOffset + gridH + MusicGrid::footerHeight(footer) + MainWindow::contentInset();
        Page::Scroll scroll("collection#" + std::to_string(collectionTab), top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            UiSelection::textLine("我的收藏", left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            std::vector<Segments::Item> tabs = {
                    {TAB_ALBUMS, "专辑", Icon::ALBUM, 0,
                     countOf(albums.total, albums.more && albums.total <= (int) albums.items.size())},
                    {TAB_ARTISTS, "歌手", Icon::SINGER, 0, countOf(artists.total, artists.more)},
                    {TAB_MVS, "MV", Icon::VIDEO, 0, countOf(mvs.total, mvs.more)}};
            collectionTab = Segments::draw("collection", collectionTab, tabs, left, tabsY, blocked, width);
        }
        float gridY = y + bodyOffset;
        int clicked = MusicGrid::draw("collection#grid", cards, left, gridY, width, top, bottom, wide, blocked);
        if (clicked >= 0) {
            if (collectionTab == TAB_ARTISTS) {
                MainWindow::showArtist(artists.items[(size_t) clicked].id);
            } else if (collectionTab == TAB_MVS) {
                MainWindow::showMv(mvs.items[(size_t) clicked].id);
            } else {
                MainWindow::showAlbum(albums.items[(size_t) clicked].id);
            }
        }
        if (MusicGrid::footer("collection#status", problem, busy, cards.empty(), none, left, right, gridY + gridH,
                              blocked)) {
            if (collectionTab == TAB_ARTISTS) {
                Shelf::moreArtists();
            } else if (collectionTab == TAB_MVS) {
                Shelf::moreMvs();
            } else {
                Shelf::moreAlbums();
            }
        }
        scroll.end();
        if (problem.empty() && scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            if (collectionTab == TAB_ARTISTS) {
                Shelf::moreArtists();
            } else if (collectionTab == TAB_MVS) {
                Shelf::moreMvs();
            } else {
                Shelf::moreAlbums();
            }
        }
    }

    void openRecent() {
        Shelf::refreshRecent();
    }

    void drawRecent() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Shelf::Recent& recent = Shelf::recent();
        std::vector<MusicSearch::Song> songs;
        std::vector<MusicRows::Row> items;
        for (const Shelf::Played& played : recent.items) {
            songs.push_back(played.song);
            MusicRows::Row row = MusicRows::songRow(played.song);
            row.key = "recent#" + row.key;
            if (played.playedAt > 0) {
                row.stat = MusicRows::moment(played.playedAt);
            }
            items.push_back(std::move(row));
        }
        float listOffset = TITLE_H + TITLE_GAP;
        bool footer = recent.loading || !recent.problem.empty() || items.empty();
        float contentH = listOffset + (float) items.size() * MusicRows::ROW_H + MusicGrid::footerHeight(footer) +
                MainWindow::contentInset();
        int playingRow = MusicRows::playingIndex(songs);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll("recent", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("recent#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            heading("最近播放", items.empty() ? std::string() : std::to_string(items.size()) + " 首", left, right, y,
                    songs, "recent", blocked);
        }
        float listY = y + listOffset;
        rows(items, songs, left, listY, width, top, bottom, blocked || locate.hovered);
        float footY = listY + (float) items.size() * MusicRows::ROW_H;
        if (MusicGrid::footer("recent#status", recent.problem, recent.loading && items.empty(), items.empty(),
                              "还没有播放记录", left, right, footY, blocked)) {
            Shelf::refreshRecent();
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo("recent",
                           MusicRows::locateTarget(listOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
    }

    void drawCloud() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Shelf::Cloud& cloud = Shelf::cloud();
        std::vector<MusicSearch::Song> songs;
        std::vector<MusicRows::Row> items;
        for (const Shelf::Stored& stored : cloud.items) {
            songs.push_back(stored.song);
            MusicRows::Row row = MusicRows::songRow(stored.song, MusicMenus::CLOUD);
            row.key = "cloud#" + row.key;
            row.stat = amount(stored.size);
            std::int64_t song = stored.cloudId;
            row.remove = [song](float x, float y) {
                NewUi::openMenu(
                        "cloud#remove",
                        [song] {
                            MenuItems items;
                            items.push_back(
                                    ActionMenuItem::make("从网盘删除", Icon::TRASH, [song] { Shelf::remove(song); })
                                            ->dangerous()
                                            ->confirmFirst());
                            return items;
                        },
                        x - 150.0f, y + 4.0f, 160.0f);
            };
            items.push_back(std::move(row));
        }
        float usageOffset = TITLE_H + 6.0f;
        float listOffset = usageOffset + USAGE_H + TITLE_GAP;
        bool footer = cloud.loading || cloud.more || !cloud.problem.empty() || items.empty();
        float contentH = listOffset + (float) items.size() * MusicRows::ROW_H + MusicGrid::footerHeight(footer) +
                MainWindow::contentInset();
        int playingRow = MusicRows::playingIndex(songs);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll("cloud", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("cloud#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            float playX = heading("音乐网盘", cloud.count > 0 ? std::to_string(cloud.count) + " 首" : std::string(),
                                  left, right, y, songs, "cloud", blocked);
            const std::string upload =
                    cloud.uploading > 0 ? "正在上传 " + std::to_string(cloud.uploading) + " 首" : "上传歌曲";
            float uploadW = Page::buttonWidth("正在上传 99 首", Icon::UPLOAD);
            if (Page::button("cloud#upload", upload, playX - 10.0f - uploadW, y + (TITLE_H - BUTTON_H) * 0.5f, uploadW,
                             false, blocked, Icon::UPLOAD, BUTTON_H)) {
                FileDialog::openFiles("选择要上传到网盘的歌曲",
                                      {{"音频文件", {"mp3", "flac", "m4a", "wav", "ogg", "ape", "aac"}}}, true,
                                      [](const std::vector<std::filesystem::path>& files) { Shelf::upload(files); });
            }
        }
        float usageY = y + usageOffset;
        if (cloud.capacity > 0 && usageY + USAGE_H > top) {
            std::string usage = "已用 " + amount(cloud.used) + "，共 " + amount(cloud.capacity);
            UiSelection::textLine(usage, left, usageY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float barW = std::min(320.0f, width);
            float barY = usageY + 22.0f;
            UiRender::roundRect(left, barY, barW, USAGE_BAR, USAGE_BAR * 0.5f, UiTheme::overlay(26));
            float fraction = std::clamp((float) ((double) cloud.used / (double) cloud.capacity), 0.0f, 1.0f);
            if (fraction > 0.0f) {
                UiRender::roundRect(left, barY, std::max(USAGE_BAR, barW * fraction), USAGE_BAR, USAGE_BAR * 0.5f,
                                    UiTheme::accent());
            }
        }
        float listY = y + listOffset;
        rows(items, songs, left, listY, width, top, bottom, blocked || locate.hovered);
        if (SongSelection::loading(cloud.more, !cloud.problem.empty()) && !cloud.loading) {
            Shelf::moreCloud();
        }
        float footY = listY + (float) items.size() * MusicRows::ROW_H;
        if (MusicGrid::footer("cloud#status", cloud.problem, cloud.loading || cloud.more, items.empty(),
                              "网盘里还没有歌曲", left, right, footY, blocked)) {
            Shelf::moreCloud();
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo("cloud",
                           MusicRows::locateTarget(listOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
        if (cloud.problem.empty() && scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            Shelf::moreCloud();
        }
    }

    namespace {
        constexpr const char* FOLDER_DIALOG = "local#folders";
        constexpr float FOLDER_W = 420.0f;
        constexpr float CHECK_SIZE = 16.0f;

        enum LocalFilter {
            LOCAL_ALL,
            LOCAL_OFFICIAL_BOUND,
            LOCAL_OWN_DOWNLOAD,
            LOCAL_MANUAL_BOUND,
            LOCAL_UNBOUND
        };

        std::vector<LocalMusic::Folder> pendingFolders;
        float folderTargetScroll = 0.0f;
        float folderShownScroll = 0.0f;
        std::vector<MusicRows::Row> localRows;
        std::vector<MusicSearch::Song> localFilteredSongs;
        int localRevision = -1;
        int localIndexRevision = -1;
        int localFilter = LOCAL_ALL;
        int localBuiltFilter = -1;
        int localCountAll = 0;
        int localCountOfficial = 0;
        int localCountOwn = 0;
        int localCountManual = 0;
        int localCountUnbound = 0;
        bool indexErrorNotified = false;

        float folderListHeight() {
            float overhead = Dialog::HEADER + Dialog::GAP + Dialog::FOOTER;
            float maxList = std::max(Dialog::ROW_H * 3.0f, MainWindow::height() - 48.0f - overhead);
            return std::min((float) pendingFolders.size() * Dialog::ROW_H, maxList);
        }

        float folderHeight() {
            return Dialog::HEADER + folderListHeight() + Dialog::GAP + Dialog::FOOTER;
        }

        void checkBox(float x, float cy, bool checked, float lit) {
            float y = cy - CHECK_SIZE * 0.5f;
            if (checked) {
                UiRender::roundRect(x, y, CHECK_SIZE, CHECK_SIZE, 4.0f, UiTheme::accent());
                UiWidgets::icon(Ui::glyph(Icon::CHECK), x + CHECK_SIZE * 0.5f, cy, UiTheme::onAccent(), 10.0f);
            } else {
                UiRender::outline(x, y, CHECK_SIZE, CHECK_SIZE, 4.0f,
                                  UiRender::mix(UiTheme::textFaint(), UiTheme::textSecondary(), lit));
            }
        }

        void folderRow(size_t index, float x, float y, float w, bool blocked) {
            LocalMusic::Folder& folder = pendingFolders[index];
            std::string id = "local#folder#" + std::to_string(index);
            float cy = y + Dialog::ROW_H * 0.5f;
            float removeX = x + w - 10.0f;
            bool overRemove = !blocked && folder.custom && NewUi::hit(removeX - 14.0f, cy - 14.0f, 28.0f, 28.0f);
            bool hovered = !blocked && !overRemove && NewUi::hit(x, y, w, Dialog::ROW_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            checkBox(x, cy, folder.checked, lit);
            float textX = x + CHECK_SIZE + 12.0f;
            float room = std::max(0.0f, (folder.custom ? removeX - 20.0f : x + w) - textX);
            UiRender::textLine(UiFont::fitEnd(folder.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room), textX, y,
                               Dialog::ROW_H, UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit),
                               UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (folder.custom &&
                MusicRows::glyphButton(id + "#remove", Icon::CLOSE, "移除", removeX, cy, 11.0f, UiTheme::textFaint(),
                                       UiTheme::textPrimary(), true, blocked)) {
                pendingFolders.erase(pendingFolders.begin() + (std::ptrdiff_t) index);
                return;
            }
            if (hovered) {
                UiCursor::hand();
                if (NewUi::click(x, y, w, Dialog::ROW_H)) {
                    UiSound::request(UiSound::TICK);
                    folder.checked = !folder.checked;
                }
            }
        }

        void addFolders(const std::vector<std::filesystem::path>& paths) {
            for (const std::filesystem::path& path : paths) {
                std::u8string text = path.u8string();
                LocalMusic::Folder folder = LocalMusic::custom(std::string(text.begin(), text.end()));
                bool known = std::any_of(pendingFolders.begin(), pendingFolders.end(),
                                         [&](const LocalMusic::Folder& item) { return item.key == folder.key; });
                if (!known) {
                    pendingFolders.push_back(std::move(folder));
                }
            }
        }

        void folderBody(float x, float y, float w, float h) {
            if (Dialog::header(FOLDER_DIALOG, "选择本地文件夹", x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float listTop = y + Dialog::HEADER;
            float contentH = (float) pendingFolders.size() * Dialog::ROW_H;
            float listH = folderListHeight();
            float limit = std::max(0.0f, contentH - listH);
            if (limit > 0.5f) {
                if (NewUi::hit(left, listTop, width, listH) && NewUi::wheel() != 0.0f) {
                    folderTargetScroll -= NewUi::wheel() * Dialog::ROW_H * 2.0f;
                }
                folderTargetScroll = std::clamp(folderTargetScroll, 0.0f, limit);
                folderShownScroll =
                        std::clamp(UiRender::approach(folderShownScroll, folderTargetScroll, 18.0f), 0.0f, limit);
                if (std::fabs(folderShownScroll - folderTargetScroll) > 0.1f) {
                    UiState::keepAnimating();
                }
                float dragged = NewUi::listScrollbar("local#folders#scroll", left + width - 6.0f, listTop + 2.0f,
                                                     listH - 4.0f, listH, limit, folderShownScroll, folderTargetScroll);
                if (dragged != folderTargetScroll) {
                    folderTargetScroll = dragged;
                    folderShownScroll = dragged;
                }
                float offset = UiRender::snapLayout(folderShownScroll);
                float rowW = std::max(0.0f, width - 12.0f);
                bool live = NewUi::hit(left, listTop, rowW, listH);
                UiRender::scissor(left, listTop, rowW, listH);
                float cy = listTop - offset;
                for (size_t i = 0; i < pendingFolders.size(); i++) {
                    if (cy + Dialog::ROW_H >= listTop && cy <= listTop + listH) {
                        size_t before = pendingFolders.size();
                        folderRow(i, left, cy, rowW, !live);
                        if (pendingFolders.size() != before) {
                            break;
                        }
                    }
                    cy += Dialog::ROW_H;
                }
                UiRender::unscissor();
            } else {
                folderTargetScroll = 0.0f;
                folderShownScroll = 0.0f;
                float cy = listTop;
                for (size_t i = 0; i < pendingFolders.size(); i++) {
                    size_t before = pendingFolders.size();
                    folderRow(i, left, cy, width, false);
                    if (pendingFolders.size() != before) {
                        break;
                    }
                    cy += Dialog::ROW_H;
                }
            }
            Dialog::fit(listTop + listH);
            const std::string add = "添加文件夹";
            if (Dialog::button("local#folders#add", add, left, Dialog::footerTop(y, h),
                               Dialog::buttonWidth(add, Icon::FOLDER_PLUS), false, false, false, Icon::FOLDER_PLUS)) {
                FileDialog::openFolder("选择要扫描的文件夹", addFolders);
            }
            if (Dialog::footer(x, y, w, h, {{"local#folders#confirm", "确认", true}}) == 0) {
                LocalMusic::apply(pendingFolders);
                localRevision = -1;
                Dialog::close();
            }
        }

        void openFolders() {
            pendingFolders = LocalMusic::folders();
            folderTargetScroll = 0.0f;
            folderShownScroll = 0.0f;
            Dialog::open(FOLDER_DIALOG, FOLDER_W, folderHeight(), folderBody);
        }

        int availableSiblingCount(std::int64_t songId) {
            if (songId <= 0) {
                return 0;
            }
            int count = 0;
            for (const LocalIndex::IndexedFile& sib : LocalIndex::findBySongId(songId)) {
                if (sib.file.available) {
                    count++;
                }
            }
            return count;
        }

        void syncLocalRows() {
            if (localRevision == LocalMusic::revision() && localIndexRevision == LocalIndex::revision() &&
                localBuiltFilter == localFilter) {
                return;
            }
            localRevision = LocalMusic::revision();
            localIndexRevision = LocalIndex::revision();
            localBuiltFilter = localFilter;
            localRows.clear();
            localFilteredSongs.clear();
            localCountAll = 0;
            localCountOfficial = 0;
            localCountOwn = 0;
            localCountManual = 0;
            localCountUnbound = 0;

            const std::vector<MusicSearch::Song>& songs = LocalMusic::songs();
            const std::vector<std::int64_t>& sizes = LocalMusic::sizes();
            localRows.reserve(songs.size());
            localFilteredSongs.reserve(songs.size());

            for (size_t i = 0; i < songs.size(); i++) {
                const MusicSearch::Song& song = songs[i];
                LocalIndex::EntryPtr entry =
                        song.file.empty() ? nullptr : LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(song.file));
                bool isManual = entry != nullptr && entry->binding &&
                        entry->binding->bindSource == LocalDatabase::BindSource::Manual;
                bool isOwn = entry != nullptr && entry->file.sourceKind == LocalDatabase::SourceKind::OwnDownload;
                bool isBound = entry != nullptr ? entry->bound() : song.id > 0;
                bool isOfficial = entry != nullptr
                        ? (entry->file.sourceKind == LocalDatabase::SourceKind::OfficialDb ||
                           entry->file.sourceKind == LocalDatabase::SourceKind::Ncm163Key)
                        : song.id > 0;

                LocalFilter bucket = LOCAL_UNBOUND;
                if (!isBound) {
                    bucket = LOCAL_UNBOUND;
                    localCountUnbound++;
                } else if (isManual) {
                    bucket = LOCAL_MANUAL_BOUND;
                    localCountManual++;
                } else if (isOwn) {
                    bucket = LOCAL_OWN_DOWNLOAD;
                    localCountOwn++;
                } else if (isOfficial) {
                    bucket = LOCAL_OFFICIAL_BOUND;
                    localCountOfficial++;
                } else {
                    bucket = LOCAL_MANUAL_BOUND;
                    localCountManual++;
                }
                localCountAll++;

                bool matches = localFilter == LOCAL_ALL || localFilter == bucket;
                if (!matches) {
                    continue;
                }

                MusicRows::Row row = MusicRows::songRow(song, MusicMenus::LOCAL);
                row.key = "local#" + std::to_string(localFilter) + "#" + std::to_string(i);
                row.local = true;
                if (entry != nullptr && row.mvLink <= 0) {
                    if (entry->preferred() && availableSiblingCount(entry->songId()) > 1) {
                        row.badge = "首选";
                        row.accent = true;
                    } else if (entry->file.qualityLevel >= (int) Player::Quality::Lossless) {
                        row.badge = Player::qualityName((Player::Quality) entry->file.qualityLevel);
                        row.accent = false;
                    }
                }
                if (i < sizes.size() && song.durationMs <= 0) {
                    row.stat = amount(sizes[i]);
                }
                localFilteredSongs.push_back(song);
                localRows.push_back(std::move(row));
            }
        }
        struct LocalHeaderLayout {
            float height = TITLE_H;
            float titleW = 0.0f;
            float playW = 0.0f;
            float chooseW = 0.0f;
            float syncW = 0.0f;
            float playX = 0.0f;
            float playY = 0.0f;
            float multiX = 0.0f;
            float multiY = 0.0f;
            float chooseX = 0.0f;
            float chooseY = 0.0f;
            float syncX = 0.0f;
            float syncY = 0.0f;
            float refreshX = 0.0f;
            float refreshY = 0.0f;
        };

        LocalHeaderLayout layoutLocalHeader(float left, float right, const std::string& statusText) {
            constexpr float ACTION_GAP = 10.0f;
            constexpr float WRAP_GAP = 8.0f;
            constexpr float MULTI_W = 68.0f;
            constexpr float REFRESH_SIZE = 28.0f;

            LocalHeaderLayout layout;
            float width = std::max(0.0f, right - left);
            layout.titleW = UiFont::width("本地音乐", UiFont::BOLD, TITLE_SIZE);
            float statusW = statusText.empty()
                    ? 0.0f
                    : 10.0f + UiFont::width(statusText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            layout.playW = Page::buttonWidth("播放全部", Icon::PLAY);
            layout.chooseW = Page::buttonWidth("选择目录", Icon::FOLDER_OPEN);
            layout.syncW = Page::buttonWidth("同步网易云下载", Icon::IMPORT);
            float actionsW = layout.playW + ACTION_GAP + MULTI_W + ACTION_GAP + layout.chooseW + ACTION_GAP +
                    layout.syncW + ACTION_GAP + REFRESH_SIZE;

            if (layout.titleW + statusW + 16.0f + actionsW <= width) {
                float buttonY = (TITLE_H - BUTTON_H) * 0.5f;
                layout.height = TITLE_H;
                layout.playX = right - layout.playW;
                layout.playY = buttonY;
                layout.multiX = layout.playX - ACTION_GAP - MULTI_W;
                layout.multiY = buttonY;
                layout.chooseX = layout.multiX - ACTION_GAP - layout.chooseW;
                layout.chooseY = buttonY;
                layout.syncX = layout.chooseX - ACTION_GAP - layout.syncW;
                layout.syncY = buttonY;
                layout.refreshX = layout.syncX - ACTION_GAP - REFRESH_SIZE;
                layout.refreshY = (TITLE_H - REFRESH_SIZE) * 0.5f;
                return layout;
            }

            layout.refreshX = right - REFRESH_SIZE;
            layout.refreshY = (TITLE_H - REFRESH_SIZE) * 0.5f;
            float actionRight = std::max(left, layout.refreshX - ACTION_GAP);
            float cx = left;
            float cy = TITLE_H + WRAP_GAP;
            auto place = [&](float itemW, float itemH, float& outX, float& outY) {
                if (cx > left && cx + itemW > actionRight) {
                    cx = left;
                    cy += BUTTON_H + WRAP_GAP;
                }
                outX = cx;
                outY = cy + (BUTTON_H - itemH) * 0.5f;
                cx += itemW + WRAP_GAP;
            };
            place(layout.playW, BUTTON_H, layout.playX, layout.playY);
            place(MULTI_W, BUTTON_H, layout.multiX, layout.multiY);
            place(layout.chooseW, BUTTON_H, layout.chooseX, layout.chooseY);
            place(layout.syncW, BUTTON_H, layout.syncX, layout.syncY);
            layout.height = cy + BUTTON_H;
            return layout;
        }
    }

    void openLocal() {
        if (!LocalMusic::scanning()) {
            LocalMusic::refresh();
        }
    }

    void drawLocal() {
        if (!LocalMusic::scanned() && !LocalMusic::scanning()) {
            LocalMusic::refresh();
        }
        if (LocalIndex::available()) {
            indexErrorNotified = false;
        } else if (LocalIndex::ready() && !indexErrorNotified) {
            indexErrorNotified = true;
            Notifications::keyed("local#index#error", Notifications::FAILED,
                                 "本地音乐记录无法打开，这次只做临时扫描", 5000);
        }
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        syncLocalRows();
        bool busy = LocalMusic::scanning();
        bool syncingOfficial = LocalMusic::syncingOfficial();
        LocalIndex::CloudSyncStats cloudStats = LocalIndex::cloudSyncStats();
        std::string statusText;
        if (busy) {
            statusText = "正在同步 (" + std::to_string(LocalMusic::found()) + ")";
        } else if (cloudStats.syncing && cloudStats.totalSongs > 0) {
            statusText = "正在补全歌曲信息 " + std::to_string(cloudStats.syncedSongs) + "/" +
                    std::to_string(cloudStats.totalSongs);
        } else if (!localFilteredSongs.empty()) {
            statusText = std::to_string(localFilteredSongs.size()) + " 首";
        }
        LocalHeaderLayout header = layoutLocalHeader(left, right, statusText);
        float tabsOffset = header.height + TITLE_GAP;
        float listOffset = tabsOffset + Segments::HEIGHT + TITLE_GAP;
        bool footer = (busy && localRows.empty()) || localRows.empty();
        float contentH = listOffset + (float) localRows.size() * MusicRows::ROW_H + MusicGrid::footerHeight(footer) +
                MainWindow::contentInset();
        int playingRow = MusicRows::playingIndex(localFilteredSongs, true);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = playingRow >= 0 && maxScroll > 1.0f;
        std::string scrollId = "local#" + std::to_string(localFilter);
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("local#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + header.height > top && y < bottom) {
            UiSelection::textLine("本地音乐", left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            if (!statusText.empty()) {
                float countX = left + header.titleW + 10.0f;
                float countRoom = std::max(0.0f, header.refreshX - 12.0f - countX);
                std::string shown = UiFont::fitEnd(statusText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, countRoom);
                UiSelection::textLine(shown, countX, y + 4.0f, TITLE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                      UiWidgets::TEXT_CONTROL);
                if (shown != statusText && !blocked && NewUi::hit(countX, y, countRoom, TITLE_H)) {
                    Page::tooltip(statusText, countX, y, countRoom, TITLE_H);
                }
            }
            if (Page::button("local#play", "播放全部", header.playX, y + header.playY, header.playW, true,
                             blocked || localFilteredSongs.empty(), Icon::PLAY, BUTTON_H)) {
                Player::playAll(localFilteredSongs);
            }
            SongSelection::entry("local", header.multiX, y + header.multiY, blocked, BUTTON_H);
            if (Page::button("local#choose", "选择目录", header.chooseX, y + header.chooseY, header.chooseW, false,
                             blocked, Icon::FOLDER_OPEN, BUTTON_H)) {
                openFolders();
            }
            if (Page::button("local#syncOfficial", "同步网易云下载", header.syncX, y + header.syncY, header.syncW,
                             false, blocked || syncingOfficial, Icon::IMPORT, BUTTON_H, syncingOfficial)) {
                LocalMusic::syncOfficial();
            }
            if (Page::iconButton("local#refresh", Icon::REFRESH, "重新扫描", header.refreshX, y + header.refreshY,
                                 blocked || busy)) {
                LocalMusic::refresh();
            }
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            std::vector<Segments::Item> tabs = {
                    {LOCAL_ALL, "全部", 0, 0, countOf(localCountAll, false)},
                    {LOCAL_OFFICIAL_BOUND, "网易云下载", 0, 0, countOf(localCountOfficial, false)},
                    {LOCAL_OWN_DOWNLOAD, "B Music 下载", 0, 0, countOf(localCountOwn, false)},
                    {LOCAL_MANUAL_BOUND, "手动绑定", 0, 0, countOf(localCountManual, false)},
                    {LOCAL_UNBOUND, "未绑定", 0, 0, countOf(localCountUnbound, false)}};
            localFilter = Segments::draw("local#filter", localFilter, tabs, left, tabsY, blocked, width);
        }
        float listY = y + listOffset;
        rows(localRows, localFilteredSongs, left, listY, width, top, bottom, blocked || locate.hovered);
        float footY = listY + (float) localRows.size() * MusicRows::ROW_H;
        std::string emptyText;
        if (LocalMusic::scanned()) {
            switch (localFilter) {
                case LOCAL_OFFICIAL_BOUND: emptyText = "没有网易云下载的歌曲"; break;
                case LOCAL_OWN_DOWNLOAD: emptyText = "没有在 B Music 下载的歌曲"; break;
                case LOCAL_MANUAL_BOUND: emptyText = "没有手动绑定的本地歌曲"; break;
                case LOCAL_UNBOUND: emptyText = "没有未绑定的本地歌曲"; break;
                default: emptyText = "没有找到本地音乐"; break;
            }
        }
        if (MusicGrid::footer("local#status", std::string(), busy && localRows.empty(), localRows.empty(), emptyText,
                              left, right, footY, blocked)) {
            LocalMusic::refresh();
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo(scrollId,
                           MusicRows::locateTarget(listOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
    }
}
