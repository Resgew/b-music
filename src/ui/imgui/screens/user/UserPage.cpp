#include "ui/imgui/screens/user/UserPage.h"
#include "app/music/Account.h"
#include "app/music/Messages.h"
#include "app/music/Users.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/screens/user/RecordPage.h"

#include <algorithm>
#include <string>
#include <vector>

namespace UserPage {

    namespace {
        enum Tab { TAB_CREATED, TAB_COLLECTED, TAB_FOLLOWS, TAB_FANS };

        constexpr float COVER = 172.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float TITLE_SIZE = 22.0f;
        constexpr float TITLE_H = 32.0f;
        constexpr float LINE_Y = 42.0f;
        constexpr float LINE_H = 24.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float TABS_GAP = 24.0f;
        constexpr float LIST_GAP = 14.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr float STAT_SPACE = 16.0f;

        int tab = TAB_CREATED;
        std::int64_t pendingUser = 0;
        int pendingTab = TAB_CREATED;

        bool stat(const std::string& label, std::int64_t value, float& x, float y, bool blocked) {
            float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            std::string number = std::to_string(value);
            float w = labelW + 4.0f + UiFont::width(number, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool hovered = !blocked && NewUi::hit(x, y, w, LINE_H);
            UiRender::textLine(label, x, y, LINE_H, hovered ? UiTheme::textPrimary() : UiTheme::textMuted(),
                               UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textLine(number, x + labelW + 4.0f, y, LINE_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            if (hovered) {
                UiCursor::hand();
            }
            bool clicked = !blocked && NewUi::click(x, y, w, LINE_H);
            if (clicked) {
                UiSound::request(UiSound::TICK);
            }
            x += w + STAT_SPACE;
            return clicked;
        }

        int tabOf(Section section) {
            switch (section) {
                case Section::Follows: return TAB_FOLLOWS;
                case Section::Fans: return TAB_FANS;
                default: return TAB_CREATED;
            }
        }

        bool self(std::int64_t id) {
            return Account::signedIn() && Account::profile().userId == id;
        }

        void header(const Users::Detail& detail, float left, float right, float y, bool blocked) {
            MusicRows::cover(detail.avatar, left, y, COVER, COVER * 0.5f, Icon::USER);
            float x = left + COVER + TEXT_GAP;
            float room = std::max(0.0f, right - x);
            std::string level = detail.level > 0 ? "Lv." + std::to_string(detail.level) : std::string();
            float levelW = level.empty() ? 0.0f : UiFont::width(level, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 24.0f;
            std::string name = UiFont::fitEnd(detail.nickname, UiFont::BOLD, TITLE_SIZE, std::max(0.0f, room - levelW));
            UiSelection::textLine(name, x, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            if (!level.empty()) {
                float tagX = x + UiFont::width(name, UiFont::BOLD, TITLE_SIZE) + 10.0f;
                Page::tag(level, tagX, y + TITLE_H * 0.5f - Page::ROW_H * 0.5f, UiTheme::surfaceRaised(),
                          UiTheme::textSecondary());
            }
            float lineY = y + LINE_Y;
            float statX = x;
            if (stat("关注", detail.follows, statX, lineY, blocked)) {
                tab = TAB_FOLLOWS;
            }
            if (stat("粉丝", detail.fans, statX, lineY, blocked)) {
                tab = TAB_FANS;
            }
            if (detail.listened > 0 && stat("听歌", detail.listened, statX, lineY, blocked)) {
                MainWindow::showRecord(detail.id);
            }
            lineY += LINE_H;
            if (!detail.signature.empty()) {
                std::string signature;
                for (char c : detail.signature) {
                    signature += c == '\n' || c == '\r' ? ' ' : c;
                }
                UiSelection::textLine(UiFont::fitEnd(signature, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), x, lineY,
                                   LINE_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            float actionsY = y + COVER - BUTTON_H;
            float cursor = x;
            if (!self(detail.id)) {
                bool on = detail.followed;
                std::string label = on ? "已关注" : "关注";
                int glyph = on ? Icon::CHECK : Icon::PLUS;
                float w = Page::buttonWidth(label, glyph);
                if (Page::button("user#follow", label, cursor, actionsY, w, !on, blocked, glyph, BUTTON_H)) {
                    if (!Account::signedIn()) {
                        LoginDialog::open();
                    } else {
                        Users::follow(detail.id, !on);
                    }
                }
                cursor += w + BUTTON_GAP;
                if (!Appearance::hideCommunity()) {
                    const std::string chat = "发私信";
                    float chatW = Page::buttonWidth(chat, Icon::MESSAGE);
                    if (Page::button("user#message", chat, cursor, actionsY, chatW, false, blocked, Icon::MESSAGE,
                                     BUTTON_H)) {
                        if (!Account::signedIn()) {
                            LoginDialog::open();
                        } else {
                            Messages::open(detail.id, detail.nickname, detail.avatar);
                            MainWindow::showMessages(detail.id);
                        }
                    }
                    cursor += chatW + BUTTON_GAP;
                }
            }
            if (detail.artistId > 0) {
                const std::string artist = "歌手主页";
                float w = Page::buttonWidth(artist, Icon::SINGER);
                if (Page::button("user#artist", artist, cursor, actionsY, w, false, blocked, Icon::SINGER, BUTTON_H)) {
                    MainWindow::showArtist(detail.artistId);
                }
            }
        }

        std::string counted(size_t loaded, bool more) {
            if (loaded == 0) {
                return std::string();
            }
            return std::to_string(loaded) + (more ? "+" : "");
        }

        std::vector<Segments::Item> tabItems(const Users::Detail& detail, const Users::PlaylistList& lists) {
            return {{TAB_CREATED, "创建的歌单", Icon::LIST_MUSIC, 0, counted(lists.created.size(), lists.more)},
                    {TAB_COLLECTED, "收藏的歌单", Icon::BOOKMARK, 0, counted(lists.collected.size(), lists.more)},
                    {TAB_FOLLOWS, "关注", Icon::USERS, 0, detail.follows > 0 ? std::to_string(detail.follows) : ""},
                    {TAB_FANS, "粉丝", Icon::USER, 0, detail.fans > 0 ? std::to_string(detail.fans) : ""}};
        }

        std::vector<MusicGrid::Card> playlistCards(const std::vector<MusicSearch::Playlist>& items) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Playlist& playlist : items) {
                MusicGrid::Card card;
                card.key = std::to_string(playlist.id);
                card.cover = playlist.cover;
                card.glyph = Icon::LIST_MUSIC;
                card.title = playlist.name;
                card.detail = MusicRows::counted(playlist.tracks, "首");
                card.badge = MusicRows::amount(playlist.plays);
                card.menu = MusicMenus::playlistOpener(playlist.id, playlist.name, playlist.creator);
                cards.push_back(std::move(card));
            }
            return cards;
        }
    }

    void open(std::int64_t id) {
        tab = pendingUser == id ? pendingTab : TAB_CREATED;
        pendingUser = 0;
        Users::open(id);
    }

    void show(std::int64_t id, Section section) {
        if (id <= 0) {
            return;
        }
        pendingUser = id;
        pendingTab = tabOf(section);
        MainWindow::showUser(id);
    }

    void draw(std::int64_t id) {
        if (pendingUser == id) {
            tab = pendingTab;
            pendingUser = 0;
        }
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Users::Detail& detail = Users::get(id);
        if (!detail.loaded) {
            float h = std::max(MusicGrid::STATUS_H, (bottom - top) * 0.6f);
            if (!detail.problem.empty()) {
                if (MusicGrid::footer("user#load", detail.problem, false, false, std::string(), left, right,
                                      top + (h - MusicGrid::STATUS_H) * 0.5f, false)) {
                    Users::open(id);
                }
            } else {
                Page::spinner((left + right) * 0.5f, top + h * 0.5f, 9.0f, UiTheme::accent());
            }
            return;
        }
        const Users::PlaylistList& lists = Users::playlists(id);
        const Users::People* people = tab == TAB_FOLLOWS ? &Users::follows(id)
                : tab == TAB_FANS                        ? &Users::fans(id)
                                                         : nullptr;
        float tabsOffset = COVER + TABS_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + LIST_GAP;
        std::vector<MusicGrid::Card> cards;
        bool footer = false;
        std::string problem;
        bool busy = false;
        if (people != nullptr) {
            problem = people->problem;
            busy = people->loading || people->more;
        } else {
            cards = playlistCards(tab == TAB_COLLECTED ? lists.collected : lists.created);
            if (tab == TAB_CREATED) {
                MusicGrid::Card rank;
                rank.key = "record";
                rank.title = self(id) ? "我的听歌排行" : "听歌排行";
                rank.detail =
                        detail.listened > 0 ? "累计听歌 " + std::to_string(detail.listened) + " 首" : std::string();
                rank.paint = RecordPage::paintCover;
                cards.insert(cards.begin(), std::move(rank));
            }
            problem = lists.problem;
            busy = lists.loading || lists.more;
        }
        bool empty = people != nullptr ? people->items.empty() : cards.empty();
        footer = busy || !problem.empty() || empty;
        float gridH = people != nullptr ? MusicGrid::peopleHeight(people->items.size(), width)
                                        : MusicGrid::height(cards.size(), width, false);
        float bodyH = gridH + MusicGrid::footerHeight(footer);
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        Page::Scroll scroll("user#" + std::to_string(id) + "#" + std::to_string(tab), top, bottom, contentH, left,
                            width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + COVER > top) {
            header(detail, left, right, y, blocked);
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            tab = Segments::draw("user", tab, tabItems(detail, lists), left, tabsY, blocked, width);
        }
        float bodyY = y + bodyOffset;
        int clicked = people != nullptr
                ? MusicGrid::people("user#people", people->items, left, bodyY, width, top, bottom, blocked)
                : MusicGrid::draw("user#grid", cards, left, bodyY, width, top, bottom, false, blocked);
        if (clicked >= 0) {
            if (people != nullptr) {
                MainWindow::showUser(people->items[(size_t) clicked].id);
            } else if (tab == TAB_CREATED && clicked == 0) {
                MainWindow::showRecord(id);
            } else {
                const std::vector<MusicSearch::Playlist>& items =
                        tab == TAB_COLLECTED ? lists.collected : lists.created;
                MainWindow::showPlaylist(items[(size_t) (tab == TAB_CREATED ? clicked - 1 : clicked)].id);
            }
        }
        float footY = bodyY + gridH;
        std::string none = people != nullptr ? (tab == TAB_FANS ? "还没有粉丝" : "还没有关注的人") : "还没有歌单";
        if (MusicGrid::footer("user#list", problem, busy, empty, none, left, right, footY, blocked)) {
            if (tab == TAB_FOLLOWS) {
                Users::moreFollows(id);
            } else if (tab == TAB_FANS) {
                Users::moreFans(id);
            } else {
                Users::morePlaylists(id);
            }
        }
        scroll.end();
        bool nearEnd = scroll.offset + (bottom - top) > contentH - LOAD_AHEAD;
        if (!nearEnd || !problem.empty()) {
            return;
        }
        if (tab == TAB_FOLLOWS) {
            Users::moreFollows(id);
        } else if (tab == TAB_FANS) {
            Users::moreFans(id);
        } else {
            Users::morePlaylists(id);
        }
    }
}
