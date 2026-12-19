#include "ui/imgui/screens/messages/NoticeFeed.h"
#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"
#include "app/music/Podcasts.h"
#include "app/system/Notices.h"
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
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <unordered_map>
#include <vector>

namespace NoticeFeed {

    namespace {
        constexpr float PAD = 14.0f;
        constexpr float AVATAR = 40.0f;
        constexpr float AVATAR_GAP = 12.0f;
        constexpr float HEAD_H = 22.0f;
        constexpr float LINE = 21.0f;
        constexpr float TEXT_GAP = 4.0f;
        constexpr float QUOTE_H = 30.0f;
        constexpr float SUBJECT_H = 48.0f;
        constexpr float SUBJECT_COVER = 34.0f;
        constexpr float BLOCK_GAP = 8.0f;
        constexpr float TEXT_MAX = 720.0f;
        constexpr int MAX_LINES = 4;

        struct Shape {
            float width = 0.0f;
            unsigned fonts = 0;
            std::vector<std::string> lines;
            float height = 0.0f;
        };

        std::unordered_map<std::string, Shape> shapes;

        std::tm localOf(std::int64_t ms) {
            std::time_t seconds = (std::time_t) (ms / 1000);
            std::tm out{};
#ifdef _WIN32
            localtime_s(&out, &seconds);
#else
            localtime_r(&seconds, &out);
#endif
            return out;
        }

        std::string stampOf(std::int64_t ms) {
            if (ms <= 0) {
                return std::string();
            }
            std::tm at = localOf(ms);
            std::tm today = localOf((std::int64_t) std::time(nullptr) * 1000);
            char out[32];
            if (at.tm_year == today.tm_year && at.tm_yday == today.tm_yday) {
                std::snprintf(out, sizeof(out), "%02d:%02d", at.tm_hour, at.tm_min);
            } else if (at.tm_year == today.tm_year) {
                std::snprintf(out, sizeof(out), "%02d-%02d %02d:%02d", at.tm_mon + 1, at.tm_mday, at.tm_hour,
                              at.tm_min);
            } else {
                std::snprintf(out, sizeof(out), "%04d-%02d-%02d", at.tm_year + 1900, at.tm_mon + 1, at.tm_mday);
            }
            return out;
        }

        std::string flat(const std::string& text) {
            std::string out;
            for (char c : text) {
                out += c == '\n' || c == '\r' ? ' ' : c;
            }
            return out;
        }

        int glyphOf(Messages::Target target) {
            switch (target) {
                case Messages::Target::Song: return Icon::MUSIC;
                case Messages::Target::Playlist: return Icon::LIST_MUSIC;
                case Messages::Target::Album: return Icon::ALBUM;
                case Messages::Target::Mv: return Icon::VIDEO;
                case Messages::Target::Program:
                case Messages::Target::Radio: return Icon::PODCAST;
                case Messages::Target::User: return Icon::USER;
                default: return Icon::MESSAGE;
            }
        }

        bool hasSubject(const Messages::Notice& notice) {
            return !notice.subject.empty();
        }

        float textWidth(float w) {
            return std::max(120.0f, std::min(TEXT_MAX, w - PAD * 2.0f - AVATAR - AVATAR_GAP));
        }

        const Shape& shapeOf(const Messages::Notice& notice, float w) {
            Shape& shape = shapes[notice.key];
            if (shape.width == w && shape.fonts == UiFont::generation() && shape.height > 0.0f) {
                return shape;
            }
            shape.width = w;
            shape.fonts = UiFont::generation();
            shape.lines.clear();
            if (!notice.text.empty()) {
                shape.lines = UiFont::wrap(notice.text, UiFont::MEDIUM, UiWidgets::TEXT_BODY, textWidth(w));
                if ((int) shape.lines.size() > MAX_LINES) {
                    shape.lines.resize(MAX_LINES);
                    std::string& last = shape.lines.back();
                    last = UiFont::fitEnd(last + "...", UiFont::MEDIUM, UiWidgets::TEXT_BODY, textWidth(w));
                }
            }
            float h = PAD + HEAD_H;
            if (!shape.lines.empty()) {
                h += TEXT_GAP + (float) shape.lines.size() * LINE;
            }
            if (!notice.quote.empty()) {
                h += BLOCK_GAP + QUOTE_H;
            }
            if (hasSubject(notice)) {
                h += BLOCK_GAP + SUBJECT_H;
            }
            h += PAD;
            shape.height = std::max(h, PAD * 2.0f + AVATAR);
            return shape;
        }

        bool person(const Messages::Notice& notice, const std::string& id, float x, float y, float w, float h,
                    bool blocked) {
            if (notice.user <= 0 || blocked || !NewUi::hit(x, y, w, h)) {
                return false;
            }
            UiCursor::hand();
            if (NewUi::click(x, y, w, h)) {
                UiSound::request(UiSound::TICK);
                MainWindow::showUser(notice.user);
            }
            return true;
        }

        void row(Messages::Box box, const Messages::Notice& notice, const Shape& shape, float x, float y, float w,
                 bool blocked) {
            std::string id = "notice#" + notice.key;
            bool target = notice.target != Messages::Target::None && notice.resource > 0;
            bool hovered = !blocked && NewUi::hit(x, y, w, shape.height);
            float lit = UiState::motion(id + "#lit", hovered && target ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, shape.height, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * lit)));
            }
            float ax = x + PAD;
            float ay = y + PAD;
            MusicRows::cover(notice.avatar, ax, ay, AVATAR, AVATAR * 0.5f, Icon::USER);
            bool onPerson = person(notice, id + "#avatar", ax, ay, AVATAR, AVATAR, blocked);
            float tx = ax + AVATAR + AVATAR_GAP;
            float right = x + w - PAD;
            float room = textWidth(w);
            std::string when = stampOf(notice.time);
            float whenW = UiFont::width(when, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            auto rowText = target ? UiRender::textLine : UiSelection::textLine;
            rowText(when, right - whenW, ay, HEAD_H, UiTheme::textFaint(), UiFont::MEDIUM,
                    UiWidgets::TEXT_SMALL, 0.0f);
            float headRoom = std::max(0.0f, right - whenW - 12.0f - tx);
            std::string name = notice.nickname.empty() ? std::string("网易云音乐") : notice.nickname;
            name = UiFont::fitEnd(name, UiFont::MEDIUM, UiWidgets::TEXT_BODY, headRoom * 0.6f);
            float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            bool nameHot = !blocked && notice.user > 0 && NewUi::hit(tx, ay, nameW, HEAD_H);
            auto nameText = notice.user > 0 ? UiRender::textLine : rowText;
            nameText(name, tx, ay, HEAD_H, nameHot ? UiTheme::accentText() : UiTheme::textPrimary(),
                     UiFont::MEDIUM, UiWidgets::TEXT_BODY, 0.0f);
            onPerson = person(notice, id + "#name", tx, ay, nameW, HEAD_H, blocked) || onPerson;
            std::string action = UiFont::fitEnd(notice.action, UiFont::MEDIUM, UiWidgets::TEXT_BODY,
                                                std::max(0.0f, headRoom - nameW - 8.0f));
            UiRender::textLine(action, tx + nameW + 8.0f, ay, HEAD_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_BODY);
            float cy = ay + HEAD_H;
            if (!shape.lines.empty()) {
                cy += TEXT_GAP;
                if (!target) {
                    UiSelection::paragraph(shape.lines, tx, cy, LINE, UiFont::MEDIUM, UiWidgets::TEXT_BODY, notice.text);
                }
                for (const std::string& line : shape.lines) {
                    UiRender::textLine(line, tx, cy, LINE, UiTheme::textPrimary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_BODY);
                    cy += LINE;
                }
            }
            if (!notice.quote.empty()) {
                cy += BLOCK_GAP;
                UiRender::roundRect(tx, cy, room, QUOTE_H, 6.0f, UiTheme::surfaceRaised());
                UiRender::roundRect(tx, cy + 6.0f, 3.0f, QUOTE_H - 12.0f, 1.5f,
                                    UiTheme::border(UiTheme::outlineSoft()));
                std::string quote = UiFont::fitEnd(flat(notice.quote), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                                                   std::max(0.0f, room - 24.0f));
                rowText(quote, tx + 12.0f, cy, QUOTE_H, UiTheme::textMuted(), UiFont::MEDIUM,
                        UiWidgets::TEXT_SMALL, 0.0f);
                cy += QUOTE_H;
            }
            if (hasSubject(notice)) {
                cy += BLOCK_GAP;
                UiRender::roundRect(tx, cy, room, SUBJECT_H, 8.0f, UiTheme::surfaceRaised());
                float coverX = tx + (SUBJECT_H - SUBJECT_COVER) * 0.5f;
                float coverY = cy + (SUBJECT_H - SUBJECT_COVER) * 0.5f;
                MusicRows::cover(notice.cover, coverX, coverY, SUBJECT_COVER, 6.0f, glyphOf(notice.target));
                float sx = coverX + SUBJECT_COVER + 10.0f;
                std::string subject = UiFont::fitEnd(flat(notice.subject), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                                                     std::max(0.0f, tx + room - 12.0f - sx));
                rowText(subject, sx, cy, SUBJECT_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                        UiWidgets::TEXT_SMALL, 0.0f);
            }
            if (hovered && target && !onPerson) {
                UiCursor::hand();
                if (NewUi::click(x, y, w, shape.height)) {
                    UiSound::request(UiSound::TICK);
                    open(notice);
                }
            }
            (void) box;
        }

        const char* emptyText(Messages::Box box) {
            switch (box) {
                case Messages::Box::Comments: return "还没有评论";
                case Messages::Box::Mentions: return "还没有人提到你";
                default: return "还没有通知";
            }
        }
    }

    void open(const Messages::Notice& notice) {
        std::int64_t id = notice.resource;
        if (id <= 0) {
            return;
        }
        switch (notice.target) {
            case Messages::Target::Song:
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
            case Messages::Target::Playlist: MainWindow::showPlaylist(id); break;
            case Messages::Target::Album: MainWindow::showAlbum(id); break;
            case Messages::Target::Mv: MainWindow::showMv(id); break;
            case Messages::Target::Event: MainWindow::showEvent(id); break;
            case Messages::Target::Program: Podcasts::playProgram(id); break;
            case Messages::Target::Radio: MainWindow::showRadio(id); break;
            case Messages::Target::User: MainWindow::showUser(id); break;
            default: break;
        }
    }

    void draw(Messages::Box box, float x, float y, float w, float bottom) {
        const Messages::Feed& feed = Messages::feed(box);
        bool footer = feed.loading || feed.more || !feed.problem.empty() || feed.items.empty();
        float listH = 0.0f;
        for (const Messages::Notice& notice : feed.items) {
            listH += shapeOf(notice, w).height;
        }
        float contentH = listH + MusicGrid::footerHeight(footer);
        std::string id = "messages#feed#" + std::to_string((int) box);
        Page::Scroll scroll(id, y, bottom, contentH, x, w);
        bool blocked = scroll.begin();
        float cursor = y - scroll.offset;
        bool first = true;
        for (const Messages::Notice& notice : feed.items) {
            const Shape& shape = shapeOf(notice, w);
            if (cursor + shape.height >= y && cursor <= bottom) {
                if (!first) {
                    UiRender::hLine(x + PAD, x + w - PAD, cursor, UiTheme::rowDivider(UiTheme::outlineSoft()));
                }
                row(box, notice, shape, x, cursor, w, blocked);
            }
            first = false;
            cursor += shape.height;
        }
        if (MusicGrid::footer(id + "#status", feed.problem, feed.loading || feed.more, feed.items.empty(),
                              emptyText(box), x, x + w, cursor, blocked)) {
            if (feed.loaded) {
                Messages::moreFeed(box);
            } else {
                Messages::refreshFeed(box);
            }
        }
        scroll.end();
        if (feed.more && feed.loaded && !feed.loading && feed.problem.empty() &&
            scroll.offset + (bottom - y) > contentH - 200.0f) {
            Messages::moreFeed(box);
        }
    }
}
