#include "ui/imgui/screens/album/AlbumPage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "app/music/Account.h"
#include "app/music/Albums.h"
#include "app/music/Downloads.h"
#include "app/music/Comments.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/Icon.h"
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
#include <cmath>
#include <string>
#include <vector>

namespace AlbumPage {

    namespace {
        enum Tab { TAB_SONGS, TAB_COMMENTS, TAB_ABOUT };

        constexpr float COVER = 172.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float TITLE_SIZE = 22.0f;
        constexpr float TITLE_H = 32.0f;
        constexpr float LINE_Y = 42.0f;
        constexpr float LINE_H = 24.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float TABS_GAP = 24.0f;
        constexpr float LIST_GAP = 14.0f;
        constexpr float ABOUT_LINE = 24.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr float META_SPACE = 12.0f;

        int tab = TAB_SONGS;

        struct About {
            std::int64_t id = 0;
            float width = 0.0f;
            unsigned fonts = 0;
            std::vector<std::string> lines;
        };

        About about;

        const std::vector<std::string>& aboutLines(const Albums::Detail& detail, float width) {
            if (about.id != detail.id || about.width != width || about.fonts != UiFont::generation()) {
                about.id = detail.id;
                about.width = width;
                about.fonts = UiFont::generation();
                about.lines.clear();
                std::string clean;
                for (char c : detail.description) {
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

        void header(const Albums::Detail& detail, float left, float right, float y, bool blocked) {
            MusicRows::cover(detail.cover, left, y, COVER, COVER_RADIUS, Icon::ALBUM);
            float x = left + COVER + TEXT_GAP;
            float room = std::max(0.0f, right - x);
            UiSelection::textLine(UiFont::fitEnd(detail.name, UiFont::BOLD, TITLE_SIZE, room), x, y, TITLE_H,
                               UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            float lineY = y + LINE_Y;
            MusicRows::artistLinks("album#artists", detail.artistNames, detail.artistIds, x, lineY, LINE_H, room,
                                   UiWidgets::TEXT_CONTROL, UiTheme::textSecondary(), UiTheme::textPrimary(), blocked);
            lineY += LINE_H;
            float metaX = x;
            std::string day = MusicRows::day(detail.published);
            if (!day.empty()) {
                std::string text = day + " 发行";
                UiSelection::textLine(text, metaX, lineY, LINE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
                metaX += UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + META_SPACE;
            }
            for (const std::string& part : {detail.kind, detail.company}) {
                if (part.empty() || metaX >= right) {
                    continue;
                }
                std::string text = UiFont::fitEnd(part, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, right - metaX);
                UiSelection::textLine(text, metaX, lineY, LINE_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
                metaX += UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + META_SPACE;
            }
            float actionsY = y + COVER - BUTTON_H;
            const std::string play = "播放全部";
            float playW = Page::buttonWidth(play, Icon::PLAY);
            if (Page::button("album#play", play, x, actionsY, playW, true, blocked || detail.tracks.empty(), Icon::PLAY,
                             BUTTON_H)) {
                Player::playAll(detail.tracks);
            }
            bool on = detail.subscribed;
            std::string count = MusicRows::amount(detail.subscribers);
            std::string label = std::string(on ? "已收藏" : "收藏") + (count.empty() ? "" : " " + count);
            int glyph = on ? Icon::CHECK : Icon::FOLDER_PLUS;
            float w = Page::buttonWidth(label, glyph);
            if (Page::button("album#subscribe", label, x + playW + BUTTON_GAP, actionsY, w, false, blocked, glyph,
                             BUTTON_H)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Albums::subscribe(detail.id, !on);
                }
            }
            const std::string download = "下载全部";
            float downloadW = Page::buttonWidth(download, Icon::DOWNLOAD);
            if (Page::button("album#download", download, x + playW + BUTTON_GAP + w + BUTTON_GAP, actionsY, downloadW,
                             false, blocked || detail.tracks.empty(), Icon::DOWNLOAD, BUTTON_H)) {
                Downloads::add(detail.tracks);
            }
            const std::string share = "分享";
            float shareX = x + playW + BUTTON_GAP + w + BUTTON_GAP + downloadW + BUTTON_GAP;
            float shareW = Page::buttonWidth(share, Icon::SHARE);
            if (tab == TAB_SONGS && shareX + shareW + BUTTON_GAP + 68 <= right) {
                SongSelection::entry("album", shareX + shareW + BUTTON_GAP, actionsY, blocked, BUTTON_H);
            }
            if (Page::button("album#share", share, shareX, actionsY, shareW, false, blocked, Icon::SHARE, BUTTON_H)) {
                MusicMenus::share(Share::Kind::Album, detail.id, detail.name, detail.artists, detail.cover, shareX,
                                  actionsY + BUTTON_H + 4.0f);
            }
        }

        std::vector<Segments::Item> tabItems(const Albums::Detail& detail) {
            int songs = detail.tracks.empty() ? detail.size : (int) detail.tracks.size();
            return {{TAB_SONGS, "歌曲", Icon::MUSIC, 0, songs > 0 ? std::to_string(songs) : ""},
                    {TAB_COMMENTS, "评论", Icon::COMMENTS, 0, MusicRows::amount(detail.comments)},
                    {TAB_ABOUT, "专辑详情", Icon::INFO, 0, ""}};
        }
    }

    void open(std::int64_t id) {
        tab = TAB_SONGS;
        Albums::open(id);
    }

    void draw(std::int64_t id) {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Albums::Detail& detail = Albums::get(id);
        if (!detail.loaded) {
            float h = std::max(MusicGrid::STATUS_H, (bottom - top) * 0.6f);
            if (!detail.problem.empty()) {
                if (MusicGrid::footer("album#load", detail.problem, false, false, std::string(), left, right,
                                      top + (h - MusicGrid::STATUS_H) * 0.5f, false)) {
                    Albums::open(id);
                }
            } else {
                Page::spinner((left + right) * 0.5f, top + h * 0.5f, 9.0f, UiTheme::accent());
            }
            return;
        }
        float tabsOffset = COVER + TABS_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + LIST_GAP;
        float bodyH = 0.0f;
        if (tab == TAB_COMMENTS) {
            bodyH = CommentSection::height(Comments::Kind::Album, id, width);
        } else if (tab == TAB_ABOUT) {
            const std::vector<std::string>& lines = aboutLines(detail, width);
            bodyH = std::max<float>(1.0f, (float) lines.size()) * ABOUT_LINE + MusicGrid::END_GAP;
        } else {
            bodyH = (float) detail.tracks.size() * MusicRows::ROW_H + MusicGrid::footerHeight(detail.tracks.empty());
        }
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        int playingRow = tab == TAB_SONGS ? MusicRows::playingIndex(detail.tracks) : -1;
        std::string scrollId = "album#" + std::to_string(id) + "#" + std::to_string(tab);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        bool canLocate = tab == TAB_SONGS && playingRow >= 0 && maxScroll > 1.0f;
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("album#locate", right, safeBottom, canLocate, false, Page::occluded());
        float y = top - scroll.offset;
        if (y + COVER > top) {
            header(detail, left, right, y, blocked);
        }
        float tabsY = y + tabsOffset;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            tab = Segments::draw("album", tab, tabItems(detail), left, tabsY, blocked, width);
        }
        float bodyY = y + bodyOffset;
        if (tab == TAB_COMMENTS) {
            CommentSection::draw(Comments::Kind::Album, id, left, right, bodyY, top, bottom, blocked);
        } else if (tab == TAB_ABOUT) {
            const std::vector<std::string>& lines = aboutLines(detail, width);
            if (lines.empty()) {
                UiRender::textLine("暂无专辑介绍", left, bodyY, ABOUT_LINE, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
            UiSelection::paragraph(lines, left, bodyY, ABOUT_LINE, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                   detail.description);
            for (size_t i = 0; i < lines.size(); i++) {
                float lineY = bodyY + (float) i * ABOUT_LINE;
                if (lineY + ABOUT_LINE >= top && lineY <= bottom) {
                    UiRender::textLine(lines[i], left, lineY, ABOUT_LINE, UiTheme::textSecondary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
            }
        } else {
            MusicRows::songs("album#" + std::to_string(detail.id), detail.tracks, left, bodyY, width, top, bottom,
                             blocked || locate.hovered);
            if (detail.tracks.empty()) {
                MusicGrid::footer("album#songs", std::string(), false, true, "专辑里还没有歌曲", left, right, bodyY,
                                  blocked);
            }
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            Page::scrollTo(scrollId,
                           MusicRows::locateTarget(bodyOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
            MusicRows::flashPlaying();
        }
        if (tab == TAB_COMMENTS && scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            CommentSection::loadMore(Comments::Kind::Album, id);
        }
    }
}
