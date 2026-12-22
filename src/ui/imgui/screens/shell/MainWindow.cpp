#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/system/AppInfo.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "ui/imgui/screens/account/AccountPage.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/search/RecognizeDialog.h"
#include "ui/imgui/screens/search/SearchOverlay.h"
#include "ui/imgui/screens/search/SearchPage.h"
#include "ui/imgui/screens/playlist/PlaylistPage.h"
#include "ui/imgui/screens/song/SongPage.h"
#include "ui/imgui/screens/album/AlbumPage.h"
#include "ui/imgui/screens/artist/ArtistPage.h"
#include "ui/imgui/screens/user/UserPage.h"
#include "ui/imgui/screens/user/RecordPage.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/home/HomePage.h"
#include "ui/imgui/screens/follow/FollowPage.h"
#include "ui/imgui/screens/downloads/DownloadsPage.h"
#include "ui/imgui/screens/library/ShelfPages.h"
#include "ui/imgui/screens/messages/MessagesPage.h"
#include "ui/imgui/screens/podcast/PodcastPages.h"
#include "ui/imgui/screens/featured/FeaturedPage.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/playlist/CreatePlaylistDialog.h"
#include "app/music/Messages.h"
#include "app/music/Together.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "app/music/MusicSearch.h"
#include "ui/imgui/screens/mv/MvPage.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "app/player/MvPlayer.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/theme/ThemePaint.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/NavItemWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace MainWindow {

    bool closeRequested = false;
    bool minimizeRequested = false;
    bool maximizeRequested = false;
    float cornerRadius = 0.0f;

    namespace {
        constexpr float ITEM_X = 8.0f;
        constexpr float ITEM_H = 30.0f;
        constexpr float ITEM_STEP = 32.0f;
        constexpr float DRAG_START = 6.0f;
        constexpr const char* CREATED_GROUP = "sidebar#created";
        constexpr float ICON_CENTER = 16.0f;
        constexpr float LABEL_X = 31.0f;
        constexpr float LOGO_SIZE = 20.0f;
        constexpr float BRAND_SIZE = 15.0f;
        constexpr float LIST_TOP = TITLE_HEIGHT + 6.0f;
        constexpr float INNER_RADIUS = 14.0f;
        constexpr float OUTLINE_INSET = 2.0f;
        constexpr float BUTTON_SIZE = 26.0f;
        constexpr float BUTTON_MARGIN = 14.0f;
        constexpr float DIVIDER_H = 12.0f;
        constexpr float SECTION_H = 26.0f;
        constexpr float SECTION_STEP = 28.0f;
        constexpr float SECTION_TEXT = 12.0f;
        constexpr float SECTION_COUNT = 11.5f;
        constexpr float SECTION_CHEVRON = 12.0f;
        constexpr float SECTION_STROKE = 1.4f;
        constexpr float SCROLL_ROOM = 8.0f;
        constexpr float COVER_SIZE = 18.0f;
        constexpr float SIDEBAR_MIN_W = 160.0f;
        constexpr float SIDEBAR_MAX_W = 360.0f;
        constexpr float GRIP_PICK = 6.0f;
        constexpr float COVER_RADIUS = 4.0f;
        constexpr float LIST_BOTTOM = 10.0f;
        constexpr float AVATAR_SIZE = 20.0f;
        constexpr float CHIP_PAD = 4.0f;
        constexpr float CHIP_NAME_MAX = 120.0f;
        constexpr float SEARCH_GAP = 4.0f;
        constexpr float TITLE_ICON = 13.0f;
        constexpr float TITLE_STROKE = 1.2f;
        constexpr float MINIATURE_RADIUS = 10.0f;

        enum Page {
            PAGE_RECOMMEND,
            PAGE_FEATURED,
            PAGE_PODCAST,
            PAGE_FOLLOW,
            PAGE_LIKED,
            PAGE_MY_PODCAST,
            PAGE_DOWNLOADS,
            PAGE_RECENT,
            PAGE_COLLECTION,
            PAGE_CLOUD,
            PAGE_SEARCH,
            PAGE_MV,
            PAGE_SETTINGS,
            PAGE_LOCAL,
            PAGE_MESSAGES
        };
        constexpr int ACTION_ROAM = -2;
        constexpr int ACTION_CREATE = -3;
        constexpr int PLAYLIST_PAGES = 10000;
        constexpr int DETAIL_PAGES = 1000000;
        constexpr size_t HISTORY_LIMIT = 64;

        enum Detail {
            DETAIL_SONG,
            DETAIL_ALBUM,
            DETAIL_ARTIST,
            DETAIL_USER,
            DETAIL_DAILY,
            DETAIL_EVENT,
            DETAIL_RECORD,
            DETAIL_RADIO
        };

        struct Item {
            std::string id;
            int glyph;
            std::string label;
            int page;
            std::string cover;
        };

        struct Group {
            std::string id;
            std::string title;
            bool collapsible = false;
            bool* folded = nullptr;
            std::vector<Item> items;
        };

        const std::vector<Item> DISCOVER = {
                {"nav#recommend", Icon::HOME, "推荐", PAGE_RECOMMEND, ""},
                {"nav#featured", Icon::COMPASS, "精选", PAGE_FEATURED, ""},
                {"nav#podcast", Icon::PODCAST, "播客", PAGE_PODCAST, ""},
                {"nav#follow", Icon::USERS, "关注", PAGE_FOLLOW, ""},
                {"nav#roam", Icon::ORBIT, "漫游", ACTION_ROAM, ""},
        };
        const std::vector<Item> MINE = {
                {"nav#liked", Icon::HEART, "我喜欢的音乐", PAGE_LIKED, ""},
                {"nav#downloads", Icon::DOWNLOAD, "下载管理", PAGE_DOWNLOADS, ""},
                {"nav#recent", Icon::HISTORY, "最近播放", PAGE_RECENT, ""},
                {"nav#collection", Icon::BOOKMARK, "我的收藏", PAGE_COLLECTION, ""},
                {"nav#myPodcast", Icon::MIC, "我的播客", PAGE_MY_PODCAST, ""},
                {"nav#local", Icon::FOLDER_OPEN, "本地音乐", PAGE_LOCAL, ""},
                {"nav#cloud", Icon::CLOUD, "音乐网盘", PAGE_CLOUD, ""},
        };

        float layoutWidth = MIN_WIDTH;
        float layoutHeight = MIN_HEIGHT;
        bool layoutResizing = false;
        bool layoutMaximized = false;
        float sideW = SIDEBAR_WIDTH;
        float customSidebarW = 0.0f;
        bool widthLoaded = false;
        bool createdFolded = false;
        struct SideDrag {
            int press = -1;
            float pressY = 0.0f;
            bool active = false;
            int from = -1;
            float grab = 0.0f;
        };
        SideDrag sideDrag;
        bool subscribedFolded = false;
        bool resizingSidebar = false;
        bool gripMoved = false;
        bool gripHovered = false;
        float gripFromX = 0.0f;
        float gripFromW = 0.0f;
        long long gripPressAt = 0;
        class NotificationLayer final : public Overlay {
        public:
            void draw() override {
                if (MiniPlayer::active()) {
                    Notifications::renderCompact(layoutWidth, layoutHeight);
                } else {
                    UiWidgets::GlassScope glass(NewUi::overlayGlass);
                    Notifications::render(layoutWidth, layoutHeight, 0.0f, false, TITLE_HEIGHT + 6.0f);
                }
            }
        };

        NotificationLayer notificationLayer;
        PageTransition pages(PAGE_RECOMMEND);
        std::vector<Rect> titleControls;
        std::unordered_map<std::int64_t, int> playlistPages;
        int nextPlaylistPage = PLAYLIST_PAGES;
        std::map<std::pair<int, std::int64_t>, int> detailPages;
        std::unordered_map<int, std::pair<int, std::int64_t>> detailRoutes;
        int nextDetailPage = DETAIL_PAGES;
        struct Visit {
            int page = 0;
            ::Page::ScrollMemory scrolls;
            std::int64_t mv = 0;
            double mvAt = 0.0;
        };

        std::vector<Visit> history;
        bool returning = false;
        float chrome = 0.0f;
        bool previewing = false;
        float backdropLevel = 0.0f;
        float previewScale = 1.0f;

        uint32_t chromeFill(float response) {
            uint32_t light = ((uint32_t) Ui::round(255 * 0.12f * response) << 24) | 0x00FFFFFFu;
            return UiRender::mix(UiTheme::overlay(Ui::round(16 * response)), light, chrome);
        }

        bool titled() {
            return ThemePaint::custom(ThemePaintSpec::TITLEBAR);
        }

        uint32_t barInk() {
            return titled() ? UiTheme::tokenOr(UiTheme::TITLE_TEXT, UiTheme::textPrimary()) : UiTheme::textPrimary();
        }

        uint32_t barIdle() {
            return titled() ? UiTheme::tokenOr(UiTheme::TITLE_MUTED, UiTheme::textSecondary())
                            : UiTheme::textSecondary();
        }

        uint32_t barFaint() {
            if (!titled()) {
                return UiTheme::textFaint();
            }
            uint32_t ink = barIdle();
            return (ink & 0x00FFFFFFu) | ((uint32_t) Ui::round((float) (ink >> 24) * 0.5f) << 24);
        }

        uint32_t chromeInk(uint32_t hover, float response) {
            uint32_t rest = UiRender::mix(barIdle(), 0xC8FFFFFFu, chrome);
            return UiRender::mix(rest, hover, response);
        }

        float dockHeight() {
            return pages.page != PAGE_MV && PlayerBar::docked() ? PlayerBar::DOCK_HEIGHT : 0.0f;
        }

        float shellHeight() {
            return layoutHeight - dockHeight();
        }
        float listScroll = 0.0f;
        float listSmooth = 0.0f;

        const Notifications::Style& noticeStyle(Notices::Kind kind) {
            switch (kind) {
                case Notices::Kind::Done: return Notifications::DONE;
                case Notices::Kind::Failed: return Notifications::FAILED;
                default: return Notifications::INFO;
            }
        }

        float itemWidth() {
            return sideW - ITEM_X * 2.0f;
        }

        int playlistPage(std::int64_t id) {
            auto found = playlistPages.find(id);
            if (found != playlistPages.end()) {
                return found->second;
            }
            int page = nextPlaylistPage++;
            playlistPages.emplace(id, page);
            return page;
        }

        int detailPage(int kind, std::int64_t id) {
            auto found = detailPages.find({kind, id});
            if (found != detailPages.end()) {
                return found->second;
            }
            int page = nextDetailPage++;
            detailPages.emplace(std::make_pair(kind, id), page);
            detailRoutes.emplace(page, std::make_pair(kind, id));
            return page;
        }

        void navigate(int page) {
            if (MiniPlayer::active()) {
                MiniPlayer::leave();
            }
            if (LyricsPage::isOpen()) {
                LyricsPage::close();
            }
            if (page == pages.page) {
                return;
            }
            Visit visit{pages.page, ::Page::rememberScrolls()};
            if (pages.page == PAGE_MV) {
                visit.mv = MvPlayer::id();
                visit.mvAt = MvPlayer::position();
            }
            history.push_back(std::move(visit));
            if (history.size() > HISTORY_LIMIT) {
                history.erase(history.begin());
            }
            pages.go(page);
        }

        std::vector<Item> playlistItems(const std::vector<Library::Playlist>& playlists) {
            std::vector<Item> items;
            items.reserve(playlists.size());
            for (const Library::Playlist& playlist : playlists) {
                items.push_back({"nav#playlist#" + std::to_string(playlist.id), Icon::MUSIC, playlist.name,
                                 playlistPage(playlist.id), playlist.cover});
            }
            return items;
        }

        bool publicPage(int page) {
            return page == PAGE_RECOMMEND || page == PAGE_FEATURED || page == PAGE_PODCAST || page == PAGE_SEARCH ||
                    page == PAGE_MV || page == PAGE_SETTINGS || page >= PLAYLIST_PAGES;
        }

        bool communityPage(int page) {
            if (page == PAGE_FOLLOW || page == PAGE_MESSAGES) {
                return true;
            }
            if (page >= DETAIL_PAGES) {
                auto route = detailRoutes.find(page);
                return route != detailRoutes.end() && route->second.first == DETAIL_EVENT;
            }
            return false;
        }

        bool pageAllowed(int page) {
            if (Appearance::hideCommunity() && communityPage(page)) {
                return false;
            }
            return Account::signedIn() || publicPage(page);
        }

        std::vector<Group> groups() {
            std::vector<Group> all;
            bool signedIn = Account::signedIn();
            bool hideCommunity = Appearance::hideCommunity();
            std::vector<Item> discover;
            for (const Item& item : DISCOVER) {
                if (!Appearance::sidebarVisible(item.id) || (!signedIn && !publicPage(item.page)) ||
                    (hideCommunity && communityPage(item.page))) {
                    continue;
                }
                discover.push_back(item);
            }
            if (!discover.empty()) all.push_back({"", "", false, nullptr, std::move(discover)});
            if (!signedIn) {
                return all;
            }
            std::vector<Item> mine;
            for (const auto& item : MINE) {
                if (Appearance::sidebarVisible(item.id)) mine.push_back(item);
            }
            if (!mine.empty()) all.push_back({"", "", false, nullptr, std::move(mine)});
            std::vector<Item> created = playlistItems(Library::created());
            created.push_back({"nav#create", Icon::PLUS, "新建歌单", ACTION_CREATE, ""});
            if (Appearance::sidebarVisible(CREATED_GROUP))
                all.push_back({CREATED_GROUP, "我创建的歌单", true, &createdFolded, std::move(created)});
            if (Appearance::sidebarVisible("sidebar#subscribed"))
                all.push_back({"sidebar#subscribed", "我收藏的歌单", true, &subscribedFolded, playlistItems(Library::subscribed())});
            return all;
        }

        bool windowButton(const char* id, SvgIcon::Shape shape, float x, float y, bool danger) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion(id, hovered ? 1.0f : 0.0f, 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f, chromeFill(response));
            }
            uint32_t hover = danger ? UiTheme::danger() : UiRender::mix(barInk(), 0xFFFFFFFFu, chrome);
            uint32_t tint = chromeInk(hover, response);
            SvgIcon::draw(shape, cell.cx, cell.cy, cell.icon, tint, false, TITLE_STROKE);
            bool clicked = NewUi::click(cell.x, cell.y, cell.box, cell.box);
            if (clicked && danger) {
                UiSound::request(UiSound::RELEASE);
            }
            return clicked;
        }

        void maximizeButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion("window#maximize", hovered ? 1.0f : 0.0f, 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f, chromeFill(response));
            }
            uint32_t tint = chromeInk(UiRender::mix(barInk(), 0xFFFFFFFFu, chrome), response);
            SvgIcon::draw(layoutMaximized ? SvgIcon::Shape::Restore : SvgIcon::Shape::Square, cell.cx, cell.cy,
                          cell.icon, tint, false, TITLE_STROKE);
            if (NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                maximizeRequested = true;
            }
        }

        void backButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool enabled = canGoBack();
            bool hovered = enabled && NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion("window#back", hovered ? 0.6f : 0.0f, 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f,
                                    UiTheme::overlay(Ui::round(16 * response)));
            }
            uint32_t ink = enabled ? UiRender::mix(barIdle(), barInk(), response) : barFaint();
            SvgIcon::draw(SvgIcon::Shape::ChevronLeft, cell.cx, cell.cy, cell.icon, ink, false, TITLE_STROKE);
            if (hovered) {
                UiCursor::hand();
            }
            if (enabled && NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                goBack();
            }
        }

        void searchButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response =
                    UiState::motion("window#search", SearchOverlay::isOpen() ? 1.0f : (hovered ? 0.6f : 0.0f), 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f,
                                    UiTheme::overlay(Ui::round(16 * response)));
            }
            SvgIcon::draw(SvgIcon::Shape::Search, cell.cx, cell.cy, cell.icon,
                          UiRender::mix(barIdle(), barInk(), response), false, TITLE_STROKE);
            if (NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                SearchOverlay::toggle();
            }
        }

        void recognizeButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion("window#recognize",
                                             Dialog::isOpen("recognize") ? 1.0f : (hovered ? 0.6f : 0.0f), 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f,
                                    UiTheme::overlay(Ui::round(16 * response)));
            }
            SvgIcon::draw(SvgIcon::Shape::AudioLines, cell.cx, cell.cy, cell.icon,
                          UiRender::mix(barIdle(), barInk(), response), false, TITLE_STROKE);
            if (hovered) {
                ::Page::tooltip("听歌识曲", cell.x, cell.y, cell.box, cell.box);
            }
            if (NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                RecognizeDialog::open();
            }
        }

        void messagesButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion("window#messages",
                                             pages.page == PAGE_MESSAGES ? 1.0f : (hovered ? 0.6f : 0.0f), 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f,
                                    UiTheme::overlay(Ui::round(16 * response)));
            }
            SvgIcon::draw(SvgIcon::Shape::Mail, cell.cx, cell.cy, cell.icon,
                          UiRender::mix(barIdle(), barInk(), response), false, TITLE_STROKE);
            int unread = previewing ? 0 : Messages::unread();
            if (unread > 0) {
                UiRender::circle(cell.cx + cell.icon * 0.5f, cell.cy - cell.icon * 0.5f + 1.0f, 3.0f,
                                 UiTheme::danger());
            }
            if (hovered) {
                ::Page::tooltip("私信", cell.x, cell.y, cell.box, cell.box);
            }
            if (NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                showMessages(0);
            }
        }

        void searchShortcut() {
            ImGuiIO& io = ImGui::GetIO();
            if (!io.KeyCtrl || io.KeyAlt || io.KeyShift || NewUi::capturingShortcut() ||
                !ImGui::IsKeyPressed(ImGuiKey_F, false)) {
                return;
            }
            if (Dialog::active() || NewUi::popupOpen) {
                return;
            }
            bool listPage = pages.page == PAGE_LIKED || (pages.page >= PLAYLIST_PAGES && pages.page < DETAIL_PAGES);
            if (listPage && !SearchOverlay::isOpen() && PlaylistPage::find()) {
                return;
            }
            if (pages.page == PAGE_SETTINGS && !SearchOverlay::isOpen() && SettingsScreen::find()) {
                return;
            }
            SearchOverlay::toggle();
        }

        bool watching() {
            return pages.page == PAGE_MV && !LyricsPage::isOpen();
        }

        std::int64_t playlistOf(int page);
        void storeSidebarFolds();

        void sectionHeader(const Group& group, float y, float w, float open, bool blocked) {
            float x = ITEM_X;
            bool hovered = !blocked && NewUi::hit(x, y, w, SECTION_H);
            float response = UiState::motion(group.id + "#hover", hovered ? 1.0f : 0.0f, 16.0f);
            if (response > 0.001f) {
                UiRender::roundRect(x, y, w, SECTION_H, 7.0f, UiTheme::overlay(Ui::round(12 * response)));
            }
            float arrowCx = x + w - 12.0f;
            float arrowCy = y + SECTION_H * 0.5f;
            uint32_t arrowInk = UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), response);
            SvgIcon::chevron(open, arrowCx, arrowCy, SECTION_CHEVRON, arrowInk, SECTION_STROKE);
            size_t total = group.items.size();
            if (group.id == CREATED_GROUP && total > 0) {
                total--;
            }
            std::string count = std::to_string(total);
            float countW = UiFont::width(count, UiFont::MEDIUM, SECTION_COUNT);
            float countX = arrowCx - 11.0f - countW;
            float labelEnd = countX;
            uint32_t countInk = UiRender::mix(UiTheme::textFaint(), UiTheme::textMuted(), response);
            UiRender::textY(count, countX, y, SECTION_H, countInk, UiFont::MEDIUM, SECTION_COUNT);
            float labelX = x + 8.0f;
            float labelRoom = std::max(0.0f, labelEnd - labelX - 8.0f);
            std::string shown = UiFont::fitEnd(group.title, UiFont::MEDIUM, SECTION_TEXT, labelRoom);
            uint32_t titleInk = UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), response);
            UiRender::textY(shown, labelX, y, SECTION_H, titleInk, UiFont::MEDIUM, SECTION_TEXT);
            if (hovered) {
                UiCursor::hand();
                if (shown != group.title) {
                    NewUi::tooltipText = group.title;
                    NewUi::tooltipX = labelX;
                    NewUi::tooltipY = y + SECTION_H + 4.0f;
                }
            }
            if (!blocked && NewUi::click(x, y, w, SECTION_H) && group.folded != nullptr) {
                *group.folded = !*group.folded;
                storeSidebarFolds();
                UiSound::request(UiSound::TICK);
            }
        }

        void navItem(const Item& item, float y, float w, bool blocked) {
            NavItemWidget widget(item.id, Ui::glyph(item.glyph), item.label);
            widget.selected(item.page >= 0 && pages.page == item.page).bounds(ITEM_X, y, w, ITEM_H);
            if (!item.cover.empty()) {
                float k = (previewing ? previewScale : UiRender::uiScale) * UiRender::pixelScale();
                int pixels = std::max(1, (int) std::lround(COVER_SIZE * k));
                uint32_t cover = Covers::texture(item.cover, pixels);
                if (cover != 0) {
                    widget.image(cover, (float) pixels / k, COVER_RADIUS);
                }
            }
            widget.block(blocked);
            widget.paint();
            if (widget.pressed) {
                if (item.page == ACTION_ROAM) {
                    Player::roam();
                } else if (item.page == ACTION_CREATE) {
                    CreatePlaylistDialog::open();
                } else {
                    navigate(item.page);
                }
            }
            bool listPage = item.page == PAGE_LIKED || (item.page >= PLAYLIST_PAGES && item.page < DETAIL_PAGES);
            if (listPage && !blocked && NewUi::rightClick && NewUi::hit(ITEM_X, y, w, ITEM_H)) {
                NewUi::rightClick = false;
                MusicMenus::playlist(playlistOf(item.page), item.label, std::string(), NewUi::mouseX, NewUi::mouseY);
            }
        }

        void brand() {
            float logoY = (TITLE_HEIGHT - LOGO_SIZE) * 0.5f;
            Logo::draw(ITEM_X + ICON_CENTER - LOGO_SIZE * 0.5f, logoY, LOGO_SIZE);
            std::string title = UiFont::fitEnd(AppInfo::NAME, UiFont::MEDIUM, BRAND_SIZE, itemWidth() - LABEL_X);
            UiRender::textY(title, ITEM_X + LABEL_X, logoY, LOGO_SIZE, barInk(), UiFont::MEDIUM, BRAND_SIZE);
        }

        float accountChip(float right, float y) {
            const Account::Profile& profile = Account::profile();
            std::string name = Account::restoring() ? std::string("正在登录")
                    : Account::signedIn()           ? profile.nickname
                                                    : std::string("未登录");
            name = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, CHIP_NAME_MAX);
            float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float badgeW = Account::signedIn() ? AccountPage::badgeWidth(true) : 0.0f;
            float w = CHIP_PAD + AVATAR_SIZE + 7.0f + nameW + (badgeW > 0.0f ? 6.0f + badgeW : 0.0f) + CHIP_PAD + 4.0f;
            float h = BUTTON_SIZE;
            float x = right - w;
            titleControls.push_back({x, y, w, h});
            if (!previewing) {
                AccountPage::anchor(x + w, y + h);
            }
            bool open = !previewing && AccountPage::isOpen();
            bool hovered = NewUi::hit(x, y, w, h);
            float response = UiState::motion("title#account", open ? 1.0f : (hovered ? 0.6f : 0.0f), 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(x, y, w, h, 7.0f, UiTheme::overlay(Ui::round(16 * response)));
            }
            float avatarX = x + CHIP_PAD;
            float avatarY = y + (h - AVATAR_SIZE) * 0.5f;
            uint32_t avatar = 0;
            std::string avatarSource =
                    profile.avatar.empty() ? std::string() : profile.avatar + "?imageView&thumbnail=80y80&type=jpg";
            if (!avatarSource.empty()) {
                UiImages::resolve(avatarSource);
                avatar = UiImages::textureOf(avatarSource);
            }
            if (avatar != 0) {
                UiRender::roundTexture(avatar, avatarX, avatarY, AVATAR_SIZE, AVATAR_SIZE, AVATAR_SIZE * 0.5f, 0.0f, 0u,
                                       (float) UiImages::widthOf(avatarSource),
                                       (float) UiImages::heightOf(avatarSource));
            } else {
                UiRender::roundRect(avatarX, avatarY, AVATAR_SIZE, AVATAR_SIZE, AVATAR_SIZE * 0.5f,
                                    UiTheme::accentSoft(255));
                UiWidgets::icon(Ui::glyph(Icon::USER), avatarX + AVATAR_SIZE * 0.5f, avatarY + AVATAR_SIZE * 0.5f,
                                UiTheme::accentText(), 10.0f);
            }
            UiRender::textLine(name, avatarX + AVATAR_SIZE + 7.0f, y, h,
                               UiRender::mix(barIdle(), barInk(), response),
                               UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (badgeW > 0.0f) {
                AccountPage::badge(avatarX + AVATAR_SIZE + 7.0f + nameW + 6.0f, y + h * 0.5f, true);
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (NewUi::click(x, y, w, h)) {
                if (!Account::signedIn()) {
                    if (!Account::restoring()) {
                        LoginDialog::open();
                    }
                    return x;
                }
                AccountPage::toggle();
            }
            return x;
        }

        void settingsButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion("window#settings",
                                             pages.page == PAGE_SETTINGS ? 1.0f : (hovered ? 0.6f : 0.0f), 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f,
                                    UiTheme::overlay(Ui::round(16 * response)));
            }
            SvgIcon::draw(SvgIcon::Shape::Settings, cell.cx, cell.cy, cell.icon,
                          UiRender::mix(barIdle(), barInk(), response), false, TITLE_STROKE);
            if (hovered) {
                ::Page::tooltip("设置", cell.x, cell.y, cell.box, cell.box);
            }
            if (NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                navigate(PAGE_SETTINGS);
            }
        }

        void miniButton(float x, float y) {
            SvgIcon::Cell cell = SvgIcon::cell(x, y, BUTTON_SIZE, TITLE_ICON);
            titleControls.push_back({cell.x, cell.y, cell.box, cell.box});
            bool hovered = NewUi::hit(cell.x, cell.y, cell.box, cell.box);
            float response = UiState::motion("window#mini", hovered ? 0.6f : 0.0f, 18.0f);
            if (response > 0.001f) {
                UiRender::roundRect(cell.x, cell.y, cell.box, cell.box, 7.0f,
                                    UiTheme::overlay(Ui::round(16 * response)));
            }
            SvgIcon::draw(SvgIcon::Shape::PictureInPicture, cell.cx, cell.cy, cell.icon,
                          UiRender::mix(barIdle(), barInk(), response), false, TITLE_STROKE);
            if (hovered) {
                ::Page::tooltip("迷你模式", cell.x, cell.y, cell.box, cell.box);
            }
            if (NewUi::click(cell.x, cell.y, cell.box, cell.box)) {
                MiniPlayer::enter();
            }
        }

        void titleButtons(float backX, float y) {
            backButton(backX, y);
            searchButton(backX + BUTTON_SIZE + SEARCH_GAP, y);
            recognizeButton(backX + (BUTTON_SIZE + SEARCH_GAP) * 2.0f, y);
            float settingsX = backX + (BUTTON_SIZE + SEARCH_GAP) * 3.0f;
            if (Account::signedIn() && !Appearance::hideCommunity()) {
                messagesButton(settingsX, y);
                settingsX += BUTTON_SIZE + SEARCH_GAP;
            }
            settingsButton(settingsX, y);
            miniButton(settingsX + BUTTON_SIZE + SEARCH_GAP, y);
        }

        void windowButtons() {
            float y = (TITLE_HEIGHT - BUTTON_SIZE) * 0.5f;
            float right = layoutWidth - BUTTON_MARGIN;
            if (chrome < 0.5f) {
                accountChip(right - BUTTON_SIZE * 3.0f - 18.0f, y);
            }
            if (windowButton("window#minimize", SvgIcon::Shape::Minus, right - BUTTON_SIZE * 3.0f - 8.0f, y, false)) {
                minimizeRequested = true;
            }
            maximizeButton(right - BUTTON_SIZE * 2.0f - 4.0f, y);
            if (windowButton("window#close", SvgIcon::Shape::Close, right - BUTTON_SIZE, y, true)) {
                closeRequested = true;
            }
        }

        void loadSidebarWidth() {
            if (widthLoaded) {
                return;
            }
            widthLoaded = true;
            const nlohmann::json& doc = Config::data();
            if (auto it = doc.find("sidebarWidth"); it != doc.end() && it->is_number()) {
                customSidebarW = std::clamp(it->get<float>(), SIDEBAR_MIN_W, SIDEBAR_MAX_W);
            }
            if (auto it = doc.find("sidebarCreatedFolded"); it != doc.end() && it->is_boolean()) {
                createdFolded = it->get<bool>();
            }
            if (auto it = doc.find("sidebarSubscribedFolded"); it != doc.end() && it->is_boolean()) {
                subscribedFolded = it->get<bool>();
            }
        }

        float openSidebarWidth() {
            float width = customSidebarW <= 0.0f ? SIDEBAR_WIDTH : customSidebarW;
            return std::round(std::clamp(width, SIDEBAR_MIN_W, SIDEBAR_MAX_W));
        }

        void storeSidebarWidth() {
            if (customSidebarW > 0.0f) {
                Config::data()["sidebarWidth"] = customSidebarW;
            } else {
                Config::data().erase("sidebarWidth");
            }
            Config::save();
        }

        void storeSidebarFolds() {
            Config::data()["sidebarCreatedFolded"] = createdFolded;
            Config::data()["sidebarSubscribedFolded"] = subscribedFolded;
            Config::save();
        }

        void resizeGrip(bool blocked) {
            if (blocked) {
                gripHovered = false;
                if (resizingSidebar) {
                    resizingSidebar = false;
                    if (gripMoved) {
                        gripPressAt = 0;
                        storeSidebarWidth();
                    }
                    gripMoved = false;
                }
                return;
            }
            gripHovered = NewUi::hit(sideW, TITLE_HEIGHT, GRIP_PICK, shellHeight() - TITLE_HEIGHT);
            if (resizingSidebar) {
                if (NewUi::mouseDown) {
                    if (std::fabs(NewUi::mouseX - gripFromX) > 2.0f) {
                        gripMoved = true;
                    }
                    if (gripMoved) {
                        customSidebarW =
                                std::clamp(gripFromW + (NewUi::mouseX - gripFromX), SIDEBAR_MIN_W, SIDEBAR_MAX_W);
                    }
                } else {
                    resizingSidebar = false;
                    if (gripMoved) {
                        gripPressAt = 0;
                        storeSidebarWidth();
                        UiSound::request(UiSound::RELEASE);
                    }
                }
            }
            if (NewUi::pendingClick && !NewUi::clickConsumed && gripHovered) {
                NewUi::clickConsumed = true;
                long long now = Ui::millis();
                bool twice = gripPressAt != 0 && now - gripPressAt < 400;
                gripPressAt = now;
                if (twice) {
                    gripPressAt = 0;
                    resizingSidebar = false;
                    gripMoved = false;
                    customSidebarW = 0.0f;
                    storeSidebarWidth();
                    UiSound::request(UiSound::TICK);
                } else {
                    resizingSidebar = true;
                    gripMoved = false;
                    gripFromX = NewUi::mouseX;
                    gripFromW = openSidebarWidth();
                    UiSound::request(UiSound::PRESS);
                }
            }
            if (gripHovered || resizingSidebar) {
                UiCursor::resizeEW();
            }
            if (gripHovered && !resizingSidebar) {
                NewUi::tooltipText = "拖动调节宽度，双击恢复默认";
                NewUi::tooltipX = sideW + 10.0f;
                NewUi::tooltipY = NewUi::mouseY + 18.0f;
            }
        }

        void layoutSidebar(bool blocked) {
            loadSidebarWidth();
            resizeGrip(blocked);
            sideW = UiRender::snapLayout(openSidebarWidth());
        }

        bool dragCreated(const Group& group, float top, float w, bool blocked, float clipBottom) {
            int count = (int) group.items.size() - 1;
            if (count < 2) {
                sideDrag = SideDrag();
                return false;
            }
            if (!sideDrag.active) {
                if (!blocked && NewUi::pendingClick && !NewUi::clickConsumed) {
                    int index = (int) std::floor((NewUi::mouseY - top) / ITEM_STEP);
                    if (index >= 0 && index < count && NewUi::hit(ITEM_X, top + (float) index * ITEM_STEP, w, ITEM_H)) {
                        sideDrag.press = index;
                        sideDrag.pressY = NewUi::mouseY;
                    }
                }
                if (!NewUi::mouseDown && !NewUi::pendingClick) {
                    sideDrag.press = -1;
                }
                if (sideDrag.press >= 0 && NewUi::mouseDown && !NewUi::touchDown() &&
                    std::fabs(NewUi::mouseY - sideDrag.pressY) > DRAG_START) {
                    sideDrag.active = true;
                    sideDrag.from = std::min(sideDrag.press, count - 1);
                    sideDrag.grab = sideDrag.pressY - (top + (float) sideDrag.from * ITEM_STEP);
                }
                if (!sideDrag.active) {
                    return false;
                }
            }
            int from = std::min(sideDrag.from, count - 1);
            float dragY = std::clamp(NewUi::mouseY - sideDrag.grab, top, top + (float) (count - 1) * ITEM_STEP);
            int to = std::clamp((int) std::lround((dragY - top) / ITEM_STEP), 0, count - 1);
            for (int i = 0; i < count; i++) {
                if (i == from) {
                    continue;
                }
                int slot = i;
                if (from < to && i > from && i <= to) {
                    slot = i - 1;
                } else if (from > to && i >= to && i < from) {
                    slot = i + 1;
                }
                float itemY = top + (float) slot * ITEM_STEP;
                if (itemY + ITEM_H >= LIST_TOP && itemY <= clipBottom) {
                    navItem(group.items[(size_t) i], itemY, w, true);
                }
            }
            float tailY = top + (float) count * ITEM_STEP;
            if (tailY + ITEM_H >= LIST_TOP && tailY <= clipBottom) {
                navItem(group.items.back(), tailY, w, true);
            }
            UiRender::roundRect(ITEM_X, dragY, w, ITEM_H, 7.0f, UiTheme::surfaceRaised());
            UiRender::outline(ITEM_X, dragY, w, ITEM_H, 7.0f, UiTheme::border(UiTheme::outlineSoft()));
            navItem(group.items[(size_t) from], dragY, w, true);
            UiCursor::hand();
            if (!NewUi::mouseDown) {
                sideDrag = SideDrag();
                if (to != from) {
                    Library::move((size_t) from, (size_t) to);
                }
            }
            return true;
        }

        void sidebar() {
            UiRender::scissor(0, 0, sideW, shellHeight());
            brand();
            UiRender::unscissor();

            std::vector<Group> all = groups();
            std::vector<float> opens(all.size(), 1.0f);
            float contentH = 0.0f;
            bool first = true;
            for (size_t gi = 0; gi < all.size(); ++gi) {
                const Group& group = all[gi];
                if (group.items.empty()) {
                    continue;
                }
                float open = 1.0f;
                if (group.collapsible && group.folded != nullptr) {
                    float target = *group.folded ? 0.0f : 1.0f;
                    open = UiState::motionFrom(group.id + "#open", target, 16.0f, target);
                }
                opens[gi] = open;
                float fullH = (float) group.items.size() * ITEM_STEP;
                float listH = open <= 0.001f ? 0.0f : (open >= 0.999f ? fullH : fullH * open);
                float headerH = group.collapsible ? SECTION_STEP : 0.0f;
                contentH += (first ? 0.0f : DIVIDER_H) + headerH + listH;
                first = false;
            }
            float listBottom = shellHeight() - LIST_BOTTOM;
            float viewH = listBottom - LIST_TOP;
            float maxScroll = std::max(0.0f, contentH - viewH);
            if (NewUi::hit(0, LIST_TOP, sideW, viewH) && NewUi::wheel() != 0.0f) {
                listScroll -= NewUi::wheel() * ITEM_STEP;
            }
            listScroll = UiRender::clamp(listScroll, 0, maxScroll);
            listSmooth = UiRender::clamp(UiRender::approach(listSmooth, listScroll, 18.0f), 0, maxScroll);
            float room = UiState::motion("sidebar#scrollRoom", maxScroll > 0.5f ? 1.0f : 0.0f, 14.0f);
            float rowW = UiRender::snapLayout(itemWidth() - SCROLL_ROOM * room);

            UiRender::scissor(0, LIST_TOP, sideW, viewH);
            bool blocked = !NewUi::rawHit(0, LIST_TOP, sideW, viewH);
            float y = UiRender::snapLayout(LIST_TOP - listSmooth);
            first = true;
            for (size_t gi = 0; gi < all.size(); ++gi) {
                const Group& group = all[gi];
                if (group.items.empty()) {
                    continue;
                }
                if (!first) {
                    UiRender::hLine(12.0f, sideW - 12.0f, y + 5.0f, UiTheme::divider());
                    y += DIVIDER_H;
                }
                first = false;
                float open = opens[gi];
                if (group.collapsible) {
                    if (y + SECTION_H >= LIST_TOP && y <= listBottom) {
                        sectionHeader(group, y, rowW, open, blocked);
                    }
                    y += SECTION_STEP;
                }
                float fullH = (float) group.items.size() * ITEM_STEP;
                float listH = open <= 0.001f ? 0.0f : (open >= 0.999f ? fullH : fullH * open);
                if (listH > 0.5f) {
                    bool animating = group.collapsible && open < 0.999f;
                    float savedAlpha = UiRender::alphaMul;
                    if (animating) {
                        UiRender::scissor(0.0f, y, sideW, listH);
                        UiRender::alphaMul = savedAlpha * std::clamp(open * 1.4f, 0.0f, 1.0f);
                    }
                    bool itemBlocked = blocked || (animating && (open < 0.8f || !NewUi::rawHit(0.0f, y, sideW, listH)));
                    float clipBottom = animating ? std::min(listBottom, y + listH) : listBottom;
                    bool dragged = group.id == CREATED_GROUP && !animating &&
                            dragCreated(group, y, rowW, itemBlocked, clipBottom);
                    float itemY = y;
                    for (const Item& item : group.items) {
                        if (dragged) {
                            break;
                        }
                        if (itemY + ITEM_H >= LIST_TOP && itemY <= clipBottom) {
                            navItem(item, itemY, rowW, itemBlocked);
                        }
                        itemY += ITEM_STEP;
                    }
                    if (animating) {
                        UiRender::alphaMul = savedAlpha;
                        UiRender::unscissor();
                    }
                }
                y += listH;
            }
            UiRender::unscissor();

            if (maxScroll > 0.5f) {
                float dragged = NewUi::listScrollbar("sidebar#scrollbar", sideW - 7.0f, LIST_TOP + 2.0f, viewH - 4.0f,
                                                     viewH, maxScroll, listSmooth, listScroll);
                if (dragged != listScroll) {
                    listScroll = dragged;
                    listSmooth = dragged;
                }
            }
        }

        int shownPage = -1;

        std::int64_t playlistOf(int page) {
            if (page == PAGE_LIKED) {
                return Library::liked();
            }
            for (const auto& [id, value] : playlistPages) {
                if (value == page) {
                    return id;
                }
            }
            return 0;
        }

        void content() {
            if (shownPage == PAGE_MV && pages.page != PAGE_MV) {
                MvPlayer::close();
                MvPage::release();
            }
            if (shownPage == PAGE_SETTINGS && pages.page != PAGE_SETTINGS) {
                SettingsScreen::reset();
            }
            pages.begin();
            if (pages.page == PAGE_RECOMMEND) {
                HomePage::draw();
            } else if (pages.page == PAGE_FOLLOW) {
                FollowPage::draw();
            } else if (pages.page == PAGE_DOWNLOADS) {
                DownloadsPage::draw();
            } else if (pages.page == PAGE_RECENT) {
                if (pages.page != shownPage && !returning) {
                    ShelfPages::openRecent();
                }
                ShelfPages::drawRecent();
            } else if (pages.page == PAGE_CLOUD) {
                ShelfPages::drawCloud();
            } else if (pages.page == PAGE_LOCAL) {
                if (pages.page != shownPage && !returning) {
                    ShelfPages::openLocal();
                }
                ShelfPages::drawLocal();
            } else if (pages.page == PAGE_SETTINGS) {
                SettingsScreen::draw();
            } else if (pages.page == PAGE_COLLECTION) {
                if (pages.page != shownPage && !returning) {
                    ShelfPages::openCollection();
                }
                ShelfPages::drawCollection();
            } else if (pages.page == PAGE_FEATURED) {
                FeaturedPage::draw();
            } else if (pages.page == PAGE_PODCAST) {
                PodcastPages::drawDiscover();
            } else if (pages.page == PAGE_MY_PODCAST) {
                if (pages.page != shownPage && !returning) {
                    PodcastPages::openMine();
                }
                PodcastPages::drawMine();
            } else if (pages.page == PAGE_MESSAGES) {
                MessagesPage::draw();
            } else if (pages.page == PAGE_SEARCH) {
                SearchPage::draw();
            } else if (pages.page == PAGE_MV) {
                MvPage::draw();
            } else if (pages.page >= DETAIL_PAGES) {
                auto route = detailRoutes.find(pages.page);
                if (route != detailRoutes.end()) {
                    std::int64_t id = route->second.second;
                    bool entered = pages.page != shownPage && !returning;
                    switch (route->second.first) {
                        case DETAIL_SONG: SongPage::draw(id); break;
                        case DETAIL_DAILY: HomePage::drawDaily(); break;
                        case DETAIL_EVENT: FollowPage::drawEvent(id); break;
                        case DETAIL_ALBUM:
                            if (entered) {
                                AlbumPage::open(id);
                            }
                            AlbumPage::draw(id);
                            break;
                        case DETAIL_ARTIST:
                            if (entered) {
                                ArtistPage::open(id);
                            }
                            ArtistPage::draw(id);
                            break;
                        case DETAIL_USER:
                            if (entered) {
                                UserPage::open(id);
                            }
                            UserPage::draw(id);
                            break;
                        case DETAIL_RECORD:
                            if (entered) {
                                RecordPage::open(id);
                            }
                            RecordPage::draw(id);
                            break;
                        case DETAIL_RADIO:
                            if (entered) {
                                PodcastPages::openRadio(id);
                            }
                            PodcastPages::drawRadio(id);
                            break;
                        default: break;
                    }
                }
            } else if (pages.page == PAGE_LIKED || pages.page >= PLAYLIST_PAGES) {
                std::int64_t id = playlistOf(pages.page);
                if (pages.page != shownPage && !returning) {
                    PlaylistPage::open(id);
                }
                PlaylistPage::draw(id);
            }
            if (pages.page != shownPage) {
                returning = false;
            }
            shownPage = pages.page;
            pages.end();
        }

        struct Panes {
            ShaderUtil::Shape plate;
            ShaderUtil::Shape main;
            float inner = 0.0f;
        };

        Panes panes(float outer) {
            using ShaderUtil::SHELL_INNER;
            using ShaderUtil::SHELL_OUTER;
            Rect main = panel();
            float mainW = UiRender::transformW(main.w);
            float mainH = UiRender::transformW(main.h);
            Panes out;
            out.inner = ShaderUtil::styledRadius(UiRender::transformW(INNER_RADIUS), mainW, mainH);
            float rim = ShaderUtil::styledRadius(UiRender::transformW(outer), UiRender::transformW(layoutWidth),
                                                 UiRender::transformW(layoutHeight));
            bool docked = dockHeight() > 0.0f;
            int plateCodes = docked ? SHELL_OUTER | SHELL_OUTER << 2 | SHELL_OUTER << 4 | SHELL_OUTER << 6
                                    : SHELL_OUTER | SHELL_OUTER << 4;
            int mainCodes = docked ? SHELL_INNER | SHELL_OUTER << 2
                                   : SHELL_INNER | SHELL_OUTER << 2 | SHELL_INNER << 4 | SHELL_OUTER << 6;
            float plateWidth = docked ? layoutWidth : sideW + main.w * 0.5f;
            float plateRect[4] = {UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(plateWidth),
                                  UiRender::transformW(layoutHeight)};
            float mainRect[4] = {UiRender::transformX(main.x), UiRender::transformY(main.y), mainW, mainH};
            out.plate = ShaderUtil::paneShape(plateRect, plateCodes, out.inner, rim);
            out.main = ShaderUtil::paneShape(mainRect, mainCodes, out.inner, rim);
            return out;
        }

        ShaderUtil::Shape band(float x, float y, float w, float h, float topLeft, float topRight, float bottomLeft,
                               float bottomRight) {
            return {{x, y, w, h}, {topLeft, topRight, bottomLeft, bottomRight}};
        }

        void paneImage(uint32_t texture, const ShaderUtil::Shape& shape) {
            float span[2] = {1.0f, 1.0f};
            float pictureAspect = Background::aspect();
            float window = layoutWidth / std::max(1.0f, layoutHeight);
            if (pictureAspect > window) {
                span[0] = window / pictureAspect;
            } else if (pictureAspect > 0.0f) {
                span[1] = pictureAspect / window;
            }
            ShaderUtil::Paint paint;
            paint.kind = ShaderUtil::PAINT_IMAGE;
            paint.texture = texture;
            paint.frame[0] = UiRender::transformX(0);
            paint.frame[1] = UiRender::transformY(0);
            paint.frame[2] = UiRender::transformW(layoutWidth);
            paint.frame[3] = UiRender::transformW(layoutHeight);
            paint.uv[0] = span[0];
            paint.uv[1] = span[1];
            paint.uv[2] = (1.0f - span[0]) * 0.5f;
            paint.uv[3] = (1.0f - span[1]) * 0.5f;
            paint.tint = UiRender::applyAlpha(0xFFFFFFFFu);
            ShaderUtil::paint(shape, nullptr, nullptr, paint);
        }

        uint32_t shaded(uint32_t fill, float shade) {
            float alpha = UiRender::lerp((float) (fill >> 24), 255.0f * shade, backdropLevel);
            return (fill & 0x00FFFFFFu) | ((uint32_t) std::clamp(Ui::round(alpha), 0, 255) << 24);
        }

        void frame(float outer) {
            float opacity = std::clamp(UiRender::alphaMul, 0.0f, 1.0f);
            if (ThemePaint::custom(ThemePaintSpec::WINDOW)) {
                ShaderUtil::Shape window = ShaderUtil::roundShape(
                        UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(layoutWidth),
                        UiRender::transformW(layoutHeight), UiRender::transformW(cornerRadius), 0xF);
                ThemePaint::layers(ThemePaintSpec::WINDOW, window, nullptr, nullptr, opacity);
            }
            Panes shapes = panes(outer);
            const float* plate = shapes.plate.rect;
            const float* pane = shapes.main.rect;
            uint32_t sidebarFill = UiTheme::sidebar();
            uint32_t panelFill = UiTheme::panel();
            if (!previewing) {
                bool pictured = Background::ready();
                float eased = UiState::motionFrom("window#backdrop", pictured ? 1.0f : 0.0f, 7.0f, 0.0f);
                backdropLevel = pictured ? eased : 0.0f;
                if (pictured) {
                    paneImage(Background::sidebar(), shapes.plate);
                    paneImage(Background::panel(), shapes.main);
                    sidebarFill = shaded(sidebarFill, UiTheme::scalar(UiTheme::SIDEBAR_SHADE));
                    panelFill = shaded(panelFill, UiTheme::scalar(UiTheme::PANEL_SHADE));
                }
            }
            bool docked = dockHeight() > 0.0f;
            float columnW = docked ? plate[2] : pane[0] - plate[0] + shapes.inner;
            const float* rim = shapes.plate.radii;
            ShaderUtil::Shape column =
                    docked ? shapes.plate : band(plate[0], plate[1], columnW, plate[3], rim[0], 0.0f, rim[2], 0.0f);
            bool recapture = true;
            auto blurPane = [&](ThemePaintSpec::Region region, const ShaderUtil::Shape& shape,
                                const ShaderUtil::Shape* hole) {
                float amount = ThemePaint::blur(region);
                if (amount <= 0.0f || opacity <= 0.0f || shape.rect[2] <= 0.0f || shape.rect[3] <= 0.0f) {
                    return;
                }
                ShaderUtil::kawaseBlur(shape, hole, amount, UiRender::applyAlpha(0xFFFFFFFFu), recapture);
                recapture = false;
            };
            bool titleCustom = titled();
            ShaderUtil::Shape title = band(plate[0], plate[1], UiRender::transformW(layoutWidth),
                                           UiRender::transformW(TITLE_HEIGHT), rim[0], rim[0], 0.0f, 0.0f);
            if (titleCustom) {
                blurPane(ThemePaintSpec::TITLEBAR, title, nullptr);
            }
            blurPane(ThemePaintSpec::SIDEBAR, column, &shapes.main);
            blurPane(ThemePaintSpec::CONTENT, shapes.main, nullptr);

            bool sideCustom = ThemePaint::custom(ThemePaintSpec::SIDEBAR);
            bool contentCustom = ThemePaint::custom(ThemePaintSpec::CONTENT);
            if (docked) {
                using ShaderUtil::SHELL_INNER;
                using ShaderUtil::SHELL_OUTER;
                Rect pane = panel();
                float plateArea[4] = {0.0f, 0.0f, layoutWidth, layoutHeight};
                float paneArea[4] = {pane.x, pane.y, pane.w, pane.h};
                UiRender::shellPanes(plateArea, SHELL_OUTER | SHELL_OUTER << 2 | SHELL_OUTER << 4 | SHELL_OUTER << 6,
                                     paneArea, SHELL_INNER | SHELL_OUTER << 2, INNER_RADIUS, outer,
                                     sideCustom ? 0u : sidebarFill, contentCustom ? 0u : panelFill);
            } else {
                UiRender::shell(0, 0, layoutWidth, layoutHeight, sideW, INNER_RADIUS, sideCustom ? 0u : sidebarFill,
                                contentCustom ? 0u : panelFill, outer);
            }
            if (sideCustom) {
                ShaderUtil::Shape within =
                        band(plate[0] - 1.0f, plate[1] - 1.0f, columnW + 1.0f, plate[3] + 2.0f, 0.0f, 0.0f, 0.0f, 0.0f);
                ThemePaint::layers(ThemePaintSpec::SIDEBAR, shapes.plate, &within, &shapes.main, opacity);
            }
            if (contentCustom) {
                ThemePaint::layers(ThemePaintSpec::CONTENT, shapes.main, nullptr, nullptr, opacity);
            }
            Rect main = panel();
            uint32_t edge = UiTheme::border(UiTheme::tokenOr(UiTheme::SHELL_OUTLINE, UiTheme::outline()));
            if (docked) {
                UiRender::scissor(main.x, main.y, main.w, main.h);
                UiRender::outlineFade(main.x, main.y, main.w, main.h + INNER_RADIUS + 2.0f, INNER_RADIUS, edge, 1.0f,
                                      0.5f);
                UiRender::unscissor();
            } else {
                UiRender::outlineFade(main.x, main.y, main.w, main.h, INNER_RADIUS, edge, 1.0f, 0.5f);
            }
            if (titleCustom) {
                ThemePaint::layers(ThemePaintSpec::TITLEBAR, title, nullptr, nullptr, opacity);
            }
        }

        void decorate(bool above, float outer) {
            if (ThemePaintSpec::current().decorations.empty()) {
                return;
            }
            Rect main = panel();
            ThemePaint::Frames frames = {{{0.0f, 0.0f, layoutWidth, layoutHeight},
                                          {0.0f, 0.0f, layoutWidth, TITLE_HEIGHT},
                                          {0.0f, 0.0f, sideW, layoutHeight},
                                          {main.x, main.y, main.w, main.h}}};
            ShaderUtil::Shape window = ShaderUtil::roundShape(
                    UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(layoutWidth),
                    UiRender::transformW(layoutHeight), UiRender::transformW(cornerRadius), 0xF);
            ShaderUtil::Shape shellShape = ShaderUtil::roundShape(
                    UiRender::transformX(0), UiRender::transformY(0), UiRender::transformW(layoutWidth),
                    UiRender::transformW(layoutHeight), UiRender::transformW(outer), 0xF);
            ThemePaint::decorations(above, pageName(), frames, window, shellShape);
        }

        uint32_t faded(uint32_t color, uint32_t alpha) {
            return (color & 0x00FFFFFFu) | (alpha << 24);
        }

        void placeholderContent() {
            Rect main = panel();
            float x = main.x + 24.0f;
            float w = main.w - 48.0f;
            float y = TITLE_HEIGHT + 10.0f;
            uint32_t ink = faded(UiTheme::textPrimary(), 0x50);
            uint32_t faint = faded(UiTheme::textMuted(), 0x40);
            uint32_t edge = UiTheme::border(UiTheme::outlineSoft());
            UiRender::roundRect(x, y, std::min(150.0f, w * 0.35f), 16.0f, 8.0f, ink);
            y += 34.0f;
            constexpr int TILES = 4;
            constexpr float TILE_GAP = 14.0f;
            float tile = std::floor((w - TILE_GAP * (TILES - 1)) / TILES);
            for (int i = 0; i < TILES; i++) {
                float tileX = x + (float) i * (tile + TILE_GAP);
                ThemePaint::fill(ThemePaintSpec::CARD, tileX, y, tile, tile, 12.0f, 0xF, UiTheme::surface());
                UiRender::outline(tileX, y, tile, tile, 12.0f, edge);
                UiRender::roundRect(tileX, y + tile + 10.0f, tile * 0.7f, 10.0f, 5.0f, faint);
            }
            y += tile + 34.0f;
            float bottom = contentBottom() - contentInset() - 12.0f;
            float h = std::min(3.0f * 34.0f + 20.0f, bottom - y);
            if (h < 40.0f) {
                return;
            }
            ThemePaint::fill(ThemePaintSpec::CARD, x, y, w, h, 12.0f, 0xF, UiTheme::surface());
            UiRender::outline(x, y, w, h, 12.0f, edge);
            for (int row = 0; row < 3; row++) {
                float rowY = y + 16.0f + (float) row * 34.0f;
                if (rowY + 22.0f > y + h) {
                    break;
                }
                UiRender::roundRect(x + 16.0f, rowY - 4.0f, 22.0f, 22.0f, 5.0f, UiTheme::surfaceRaised());
                UiRender::roundRect(x + 50.0f, rowY + 2.0f, w * 0.32f, 10.0f, 5.0f, faint);
                if (row == 0) {
                    ThemePaint::primaryFill(x + w - 110.0f, rowY - 5.0f, 94.0f, 24.0f, 7.0f, 0.0f);
                } else {
                    UiRender::roundRect(x + w - 60.0f, rowY + 2.0f, 44.0f, 10.0f, 5.0f, faint);
                }
            }
        }

        void placeholderBar() {
            uint32_t ink = faded(UiTheme::textPrimary(), 0x60);
            uint32_t faint = faded(UiTheme::textMuted(), 0x40);
            float x = 0.0f;
            float y = layoutHeight - PlayerBar::DOCK_HEIGHT;
            float w = layoutWidth;
            float h = PlayerBar::DOCK_HEIGHT;
            if (dockHeight() <= 0.0f) {
                Rect main = panel();
                x = main.x + PlayerBar::MARGIN;
                w = main.w - PlayerBar::MARGIN * 2.0f;
                h = PlayerBar::HEIGHT;
                y = layoutHeight - PlayerBar::MARGIN - h;
                UiRender::roundRect(x, y, w, h, 14.0f, UiTheme::surfaceRaised());
                UiRender::outline(x, y, w, h, 14.0f, UiTheme::border(UiTheme::outlineSoft()));
            }
            float cy = y + h * 0.5f;
            UiRender::roundRect(x + 14.0f, cy - 20.0f, 40.0f, 40.0f, 8.0f, UiTheme::overlay(24));
            UiRender::roundRect(x + 66.0f, cy - 10.0f, 90.0f, 9.0f, 4.5f, ink);
            UiRender::roundRect(x + 66.0f, cy + 4.0f, 60.0f, 8.0f, 4.0f, faint);
            float mid = x + w * 0.5f;
            UiRender::roundRect(mid - 16.0f, cy - 16.0f, 32.0f, 32.0f, 16.0f, ink);
            UiRender::roundRect(mid - 56.0f, cy - 7.0f, 14.0f, 14.0f, 7.0f, faint);
            UiRender::roundRect(mid + 42.0f, cy - 7.0f, 14.0f, 14.0f, 7.0f, faint);
            UiRender::roundRect(x + w - 110.0f, cy - 2.0f, 90.0f, 4.0f, 2.0f, faint);
        }
    }

    void init() {
        UiOverlays::addLayer(&notificationLayer);
        Notices::show({
                [](Notices::Kind kind, const std::string& text, long long durationMs) {
                    Notifications::add(noticeStyle(kind), text, durationMs);
                },
                [](Notices::Kind kind, const std::string& text) {
                    return Notifications::live(noticeStyle(kind), text);
                },
                [](const std::string& id, Notices::Kind kind, const std::string& text, long long durationMs) {
                    Notifications::finish(id, noticeStyle(kind), text, durationMs);
                },
                [](Notices::Kind kind, const std::string& text, const std::string& label, const std::string& after,
                   std::function<void()> run, long long durationMs) {
                    Notifications::offer(noticeStyle(kind), text, label, after, std::move(run), durationMs);
                },
        });
    }

    void setSize(float width, float height, bool maximized, bool inSizeMove) {
        if (!MiniPlayer::active()) {
            width = std::max(MIN_WIDTH, width);
            height = std::max(MIN_HEIGHT, height);
        }
        layoutResizing = inSizeMove && (layoutResizing || width != layoutWidth || height != layoutHeight);
        layoutWidth = width;
        layoutHeight = height;
        layoutMaximized = maximized;
    }

    bool resizing() {
        return layoutResizing;
    }

    float width() {
        return layoutWidth;
    }

    float height() {
        return layoutHeight;
    }

    bool maximized() {
        return layoutMaximized;
    }

    float sidebarWidth() {
        return sideW;
    }

    void showPlaylist(std::int64_t id) {
        if (id > 0) {
            navigate(playlistPage(id));
        }
    }

    void showMv(std::int64_t id) {
        if (id > 0) {
            MvPlayer::open(id);
            navigate(PAGE_MV);
        }
    }

    void showSong(const MusicSearch::Song& song, bool details) {
        if (song.id > 0) {
            SongPage::open(song, details);
            navigate(detailPage(DETAIL_SONG, song.id));
        }
    }

    void showEvent(std::int64_t id) {
        if (Appearance::hideCommunity()) {
            return;
        }
        if (id > 0) {
            navigate(detailPage(DETAIL_EVENT, id));
        }
    }

    void showDaily() {
        navigate(detailPage(DETAIL_DAILY, 1));
    }

    void showSettings() {
        navigate(PAGE_SETTINGS);
    }

    void showAlbum(std::int64_t id) {
        if (id > 0) {
            navigate(detailPage(DETAIL_ALBUM, id));
        }
    }

    void showArtist(std::int64_t id) {
        if (id > 0) {
            navigate(detailPage(DETAIL_ARTIST, id));
        }
    }

    void showUser(std::int64_t id) {
        if (id > 0) {
            navigate(detailPage(DETAIL_USER, id));
        }
    }

    void showRecord(std::int64_t id) {
        if (id > 0) {
            navigate(detailPage(DETAIL_RECORD, id));
        }
    }

    void showRadio(std::int64_t id) {
        if (id > 0) {
            navigate(detailPage(DETAIL_RADIO, id));
        }
    }

    void showMessages(std::int64_t user) {
        if (Appearance::hideCommunity()) {
            return;
        }
        if (!Account::signedIn()) {
            LoginDialog::open();
            return;
        }
        if (user > 0) {
            MessagesPage::open(user);
        }
        navigate(PAGE_MESSAGES);
    }

    bool canGoBack() {
        return !history.empty();
    }

    void goBack() {
        while (!history.empty()) {
            Visit visit = std::move(history.back());
            history.pop_back();
            if (visit.page != pages.page && pageAllowed(visit.page)) {
                ::Page::restoreScrolls(visit.scrolls);
                if (visit.page == PAGE_MV && visit.mv > 0) {
                    MvPlayer::open(visit.mv, visit.mvAt);
                }
                returning = true;
                pages.go(visit.page);
                return;
            }
        }
    }

    void showSearch(const std::string& query) {
        SearchPage::open(query);
        navigate(PAGE_SEARCH);
    }

    float contentBottom() {
        return shellHeight() - OUTLINE_INSET;
    }

    float contentInset() {
        return pages.page != PAGE_MV && PlayerBar::visible() && !PlayerBar::docked() ? PlayerBar::reserved() : 0.0f;
    }

    float contentTop() {
        return TITLE_HEIGHT;
    }

    float backdrop() {
        bool layered = ThemePaint::custom(ThemePaintSpec::SIDEBAR) ||
                (ThemePaint::custom(ThemePaintSpec::WINDOW) && (UiTheme::sidebar() >> 24) < 255);
        return layered ? 1.0f : backdropLevel;
    }

    Rect panel() {
        return {sideW, 0.0f, layoutWidth - sideW, shellHeight()};
    }

    std::string pageName() {
        if (pages.page >= DETAIL_PAGES) {
            auto route = detailRoutes.find(pages.page);
            int kind = route == detailRoutes.end() ? DETAIL_SONG : route->second.first;
            return kind == DETAIL_ALBUM     ? "album"
                    : kind == DETAIL_ARTIST ? "artist"
                    : kind == DETAIL_USER   ? "user"
                    : kind == DETAIL_DAILY  ? "daily"
                    : kind == DETAIL_EVENT  ? "event"
                    : kind == DETAIL_RECORD ? "record"
                    : kind == DETAIL_RADIO  ? "radio"
                                            : "song";
        }
        if (pages.page >= PLAYLIST_PAGES) {
            return "playlist";
        }
        switch (pages.page) {
            case PAGE_FEATURED: return "featured";
            case PAGE_PODCAST: return "podcast";
            case PAGE_FOLLOW: return "follow";
            case PAGE_LIKED: return "liked";
            case PAGE_MY_PODCAST: return "myPodcast";
            case PAGE_DOWNLOADS: return "downloads";
            case PAGE_RECENT: return "recent";
            case PAGE_COLLECTION: return "collection";
            case PAGE_CLOUD: return "cloud";
            case PAGE_LOCAL: return "local";
            case PAGE_SEARCH: return "search";
            case PAGE_MV: return "mv";
            case PAGE_SETTINGS: return "settings";
            case PAGE_MESSAGES: return "messages";
            default: return "home";
        }
    }

    void togglePlayback() {
        if (watching()) {
            MvPlayer::toggle();
        } else if (Player::current() != nullptr) {
            Player::toggle();
        }
    }

    void pausePlayback() {
        if (watching()) {
            if (MvPlayer::state() == MvPlayer::State::Playing) {
                MvPlayer::toggle();
            }
        } else if (Player::state() == Player::State::Playing || Player::state() == Player::State::Loading) {
            Player::pause();
        }
    }

    void skip(bool forward) {
        if (watching() || Player::current() == nullptr) {
            return;
        }
        if (forward) {
            Player::next();
        } else {
            Player::previous();
        }
    }

    bool isDragArea(float x, float y) {
        if (MiniPlayer::active()) {
            return MiniPlayer::isDragArea(x, y);
        }
        if (NewUi::popupOpen || !UiOverlays::isEmpty()) {
            return false;
        }
        if (y < 0.0f || y >= TITLE_HEIGHT) {
            return false;
        }
        if (Appearance::systemFrameRunning() && x < sideW) {
            return false;
        }
        for (const Rect& rect : titleControls) {
            if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
                return false;
            }
        }
        return true;
    }

    void claimTitle(float x, float y, float w, float h) {
        titleControls.push_back({x, y, w, h});
    }

    float miniatureRadius(float w, float h) {
        return MINIATURE_RADIUS * std::min(w / MIN_WIDTH, h / MIN_HEIGHT);
    }

    void miniature(float x, float y, float w, float h) {
        float scale = std::min(w / MIN_WIDTH, h / MIN_HEIGHT);
        if (scale <= 0.0f) {
            return;
        }
        float savedWidth = layoutWidth;
        float savedHeight = layoutHeight;
        float savedUi = UiRender::uiScale;
        float savedX = UiRender::offsetX;
        float savedY = UiRender::offsetY;
        float savedMouseX = NewUi::mouseX;
        float savedMouseY = NewUi::mouseY;
        bool savedDown = NewUi::mouseDown;
        bool savedRight = NewUi::rightClick;
        bool savedEscape = NewUi::escapePending;
        float savedScroll = listScroll;
        float savedSmooth = listSmooth;
        float savedChrome = chrome;
        float savedCorner = cornerRadius;
        int savedPage = pages.page;
        size_t savedControls = titleControls.size();
        ::Page::ScrollScope previewScroll("miniature");

        UiRender::scissor(x, y, w, h);
        layoutWidth = w / scale;
        layoutHeight = h / scale;
        UiRender::offsetX = savedX + x * savedUi;
        UiRender::offsetY = savedY + y * savedUi;
        UiRender::uiScale = savedUi * scale;
        NewUi::mouseX = -1.0e6f;
        NewUi::mouseY = -1.0e6f;
        NewUi::mouseDown = false;
        NewUi::rightClick = false;
        NewUi::escapePending = false;
        listScroll = 0.0f;
        listSmooth = 0.0f;
        chrome = 0.0f;
        cornerRadius = MINIATURE_RADIUS;
        pages.page = PAGE_RECOMMEND;
        previewScale = savedUi;
        previewing = true;
        UiState::setFrozen(true);

        frame(MINIATURE_RADIUS);
        sidebar();
        placeholderContent();
        placeholderBar();
        float buttonY = (TITLE_HEIGHT - BUTTON_SIZE) * 0.5f;
        float backX = ::Page::left() - BUTTON_SIZE * 0.5f + TITLE_ICON * 3.0f / 24.0f + TITLE_STROKE * 0.5f;
        titleButtons(backX, buttonY);
        if (!Appearance::systemFrameRunning()) {
            windowButtons();
        } else {
            accountChip(layoutWidth - BUTTON_MARGIN, buttonY);
        }

        UiState::setFrozen(false);
        previewing = false;
        pages.page = savedPage;
        cornerRadius = savedCorner;
        chrome = savedChrome;
        listScroll = savedScroll;
        listSmooth = savedSmooth;
        layoutWidth = savedWidth;
        layoutHeight = savedHeight;
        UiRender::uiScale = savedUi;
        UiRender::offsetX = savedX;
        UiRender::offsetY = savedY;
        NewUi::mouseX = savedMouseX;
        NewUi::mouseY = savedMouseY;
        NewUi::mouseDown = savedDown;
        NewUi::rightClick = savedRight;
        NewUi::escapePending = savedEscape;
        titleControls.resize(savedControls);
        UiRender::unscissor();
    }

    void draw() {
        FileDialog::poll();
        if (!Appearance::hideCommunity()) {
            Messages::tick(pages.page == PAGE_MESSAGES, MessagesPage::active());
        }
        Together::tick();
        UiRender::reset();
        titleControls.clear();
        if (NewUi::escapePending && !SongSelection::active(SongSelection::Surface::Recognition) &&
            SongSelection::escape()) {
            NewUi::escapePending = false;
        }
        if (MiniPlayer::active()) {
            MiniPlayer::draw(layoutWidth, layoutHeight, cornerRadius);
            NewUi::tooltipGlass = !MiniPlayer::compact() || !UiTheme::isLight();
            Hotkeys::frame();
            return;
        }
        if (!pageAllowed(pages.page)) {
            pages.go(PAGE_RECOMMEND);
        }
        LyricsPage::update();
        float lyric = LyricsPage::progress();
        layoutSidebar(lyric > 0.0f);
        chrome = lyric;
        float outer = cornerRadius;
        float mouseX = NewUi::mouseX;
        float mouseY = NewUi::mouseY;
        if (lyric > 0.0f) {
            NewUi::mouseX = -100000.0f;
            NewUi::mouseY = -100000.0f;
        }
        if (!LyricsPage::covering()) {
            frame(outer);
            decorate(false, outer);
            sidebar();
            PlayerBar::shield(pages.page != PAGE_MV);
            content();
            UiSelection::exclude(0.0f, 0.0f, 0.0f, 0.0f);
            if (pages.page != PAGE_MV) {
                PlayerBar::draw();
            }
        }
        NewUi::mouseX = mouseX;
        NewUi::mouseY = mouseY;
        if (lyric > 0.0f) {
            LyricsPage::draw();
        }
        ImGuiIO& io = ImGui::GetIO();
        if (UiInput::focused.empty() && UiOverlays::isEmpty() && !io.KeyCtrl && !io.KeyAlt &&
            !NewUi::capturingShortcut() && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
            togglePlayback();
        }
        Hotkeys::frame();
        if (LyricsPage::isOpen()) {
            if (UiOverlays::isEmpty() && NewUi::takeEscape()) {
                LyricsPage::close();
            }
        } else if ((canGoBack() || pages.page != PAGE_RECOMMEND) && UiOverlays::isEmpty() && UiInput::focused.empty() &&
                   NewUi::takeEscape()) {
            if (canGoBack()) {
                goBack();
            } else {
                pages.go(PAGE_RECOMMEND);
            }
        }
        if (!LyricsPage::isOpen() && UiOverlays::isEmpty() && ImGui::IsMouseClicked(3)) {
            goBack();
        }
        if (lyric < 0.5f) {
            decorate(true, outer);
            float backX = ::Page::left() - BUTTON_SIZE * 0.5f + TITLE_ICON * 3.0f / 24.0f + TITLE_STROKE * 0.5f;
            titleButtons(backX, (TITLE_HEIGHT - BUTTON_SIZE) * 0.5f);
        }
        if (!Appearance::systemFrameRunning()) {
            windowButtons();
        } else if (lyric < 0.5f) {
            accountChip(layoutWidth - BUTTON_MARGIN, (TITLE_HEIGHT - BUTTON_SIZE) * 0.5f);
        }
        if (lyric <= 0.0f) {
            searchShortcut();
        }
        NewUi::tooltipGlass = lyric > 0.5f;
        NewUi::overlayGlass = lyric > 0.5f;
    }
}
