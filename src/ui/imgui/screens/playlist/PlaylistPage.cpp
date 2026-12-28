#include "ui/imgui/screens/playlist/PlaylistPage.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/Playlists.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/comments/CommentSection.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"

#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/widget/InputWidget.h"
#include "ui/imgui/screens/shell/FileDialog.h"
#include "ui/imgui/screens/shell/TextArea.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/theme/ThemeStyle.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace PlaylistPage {

    namespace {
        enum Tab { TAB_SONGS, TAB_COMMENTS, TAB_SUBSCRIBERS, TAB_EDIT };

        constexpr float COVER = 172.0f;
        constexpr float COVER_RADIUS = 12.0f;
        constexpr float TEXT_GAP = 28.0f;
        constexpr float TITLE_SIZE = 22.0f;
        constexpr float TITLE_H = 32.0f;
        constexpr float CREATOR_Y = 44.0f;
        constexpr float CREATOR_H = 24.0f;
        constexpr float AVATAR = 20.0f;
        constexpr float ABOUT_Y = 84.0f;
        constexpr float ABOUT_LINE = 20.0f;
        constexpr size_t ABOUT_FOLDED = 2;
        constexpr float ACTIONS_GAP = 18.0f;
        constexpr float ACTIONS_WRAP_GAP = 10.0f;
        constexpr float BUTTON_H = 30.0f;
        constexpr float BUTTON_GAP = 10.0f;
        constexpr float BUTTON_ROW_GAP = 8.0f;
        constexpr float ACTION_SPEED = 18.0f;
        constexpr float PLAYS_H = 20.0f;
        constexpr float PLAYS_INSET = 8.0f;
        constexpr float TABS_GAP = 24.0f;
        constexpr float LIST_GAP = 14.0f;
        constexpr float STATUS_H = 56.0f;
        constexpr float END_GAP = 16.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr int PREFETCH = 8;
        constexpr float FIND_W = 220.0f;
        constexpr float FIND_MIN = 132.0f;
        constexpr float FIND_GAP = 16.0f;
        constexpr float FIND_LEAD = 12.0f;
        constexpr int FIND_LIMIT = 60;
        const std::string FIND_INPUT = "playlist#find";

        struct About {
            std::int64_t id = 0;
            float width = 0.0f;
            unsigned fonts = 0;
            std::string text;
            std::vector<std::string> lines;
        };

        struct Finder {
            std::int64_t id = 0;
            std::string key;
            size_t seen = 0;
            std::vector<int> hits;
            bool wanted = false;
            bool held = false;
        };

        enum ActionId { ACT_PLAY, ACT_SUBSCRIBE, ACT_DOWNLOAD, ACT_SHARE, ACT_COUNT };

        struct ActionButton {
            ActionId id = ACT_PLAY;
            std::string label;
            int glyph = 0;
            float width = 0.0f;
            float targetX = 0.0f;
            float targetY = 0.0f;
            float x = 0.0f;
            float y = 0.0f;
            bool disabled = false;
            bool subscribed = false;
        };

        struct ButtonPosition {
            bool active = false;
            float x = 0.0f;
            float y = 0.0f;
        };

        struct ActionAnim {
            std::int64_t id = 0;
            unsigned fonts = 0;
            int lastFrame = -10;
            ButtonPosition buttons[ACT_COUNT];
        };

        struct HeaderLayout {
            float x = 0.0f;
            float room = 0.0f;
            bool foldable = false;
            bool folded = false;
            size_t shown = 0;
            float height = COVER;
            std::vector<ActionButton> actions;
        };

        int tab = TAB_SONGS;
        Finder finder;
        About about;
        ActionAnim actionAnim;
        std::unordered_set<std::int64_t> unfolded;
        std::int64_t locatingPlaylist = 0;
        std::int64_t locatingSong = 0;

        std::string titleOf(const Playlists::Detail& detail) {
            return detail.id == Library::liked() ? std::string("我喜欢的音乐") : detail.name;
        }

        std::vector<std::string> wrapped(const std::string& text, int family, float size, float width) {
            std::string clean;
            for (char c : text) {
                if (c != '\r') {
                    clean += c;
                }
            }
            std::vector<std::string> out;
            bool gap = false;
            for (const std::string& line : UiFont::wrap(clean, family, size, width)) {
                if (Ui::trim(line).empty()) {
                    gap = !out.empty();
                    continue;
                }
                if (gap) {
                    out.push_back(std::string());
                    gap = false;
                }
                out.push_back(line);
            }
            return out;
        }

        const std::vector<std::string>& aboutLines(const Playlists::Detail& detail, float width) {
            if (about.id != detail.id || about.width != width || about.fonts != UiFont::generation() ||
                about.text != detail.description) {
                about.id = detail.id;
                about.width = width;
                about.fonts = UiFont::generation();
                about.text = detail.description;
                about.lines = wrapped(detail.description, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, width);
            }
            return about.lines;
        }

        void message(const std::string& text, float left, float right, float y, float h) {
            float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(text, (left + right - w) * 0.5f, y, h, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
        }

        bool failure(const std::string& problem, float left, float right, float y, float h, bool blocked) {
            const std::string retry = "重试";
            float textW = UiFont::width(problem, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float buttonW = Page::buttonWidth(retry, Icon::REFRESH);
            float x = (left + right - textW - 12.0f - buttonW) * 0.5f;
            UiRender::textLine(problem, x, y, h, UiTheme::danger(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            return Page::button("playlist#retry", retry, x + textW + 12.0f, y + (h - 28.0f) * 0.5f, buttonW, false,
                                blocked, Icon::REFRESH, 28.0f);
        }

        void spinner(float left, float right, float y) {
            Page::spinner((left + right) * 0.5f, y + STATUS_H * 0.5f, 7.0f, UiTheme::accent());
        }

        void plays(const Playlists::Detail& detail, float left, float y) {
            std::string count = MusicRows::amount(detail.plays);
            if (count.empty()) {
                return;
            }
            float textW = UiFont::width(count, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float w = 7.0f + 9.0f + 5.0f + textW + 8.0f;
            float x = left + COVER - PLAYS_INSET - w;
            float top = y + PLAYS_INSET;
            UiRender::roundRect(x, top, w, PLAYS_H, PLAYS_H * 0.5f, 0x8C000000u);
            UiWidgets::icon(Ui::glyph(Icon::PLAY), x + 7.0f + 4.5f, top + PLAYS_H * 0.5f, 0xFFFFFFFFu, 8.0f);
            UiRender::textLine(count, x + 7.0f + 9.0f + 5.0f, top, PLAYS_H, 0xFFFFFFFFu, UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
        }

        void positionActions(HeaderLayout& layout, std::int64_t id, float aboutEnd) {
            constexpr float pitch = BUTTON_H + BUTTON_ROW_GAP;
            int frame = ImGui::GetFrameCount();
            bool animate = !UiState::frozen() && ThemeStyle::animations() && actionAnim.id == id &&
                    actionAnim.fonts == UiFont::generation() && frame - actionAnim.lastFrame <= 2;
            auto& actions = layout.actions;
            for (size_t first = 0; first < actions.size();) {
                size_t end = first + 1;
                while (end < actions.size() && actions[end].targetY == actions[first].targetY) {
                    end++;
                }
                const ActionButton& last = actions[end - 1];
                float spare = std::max(0.0f, layout.room - last.targetX - last.width);
                for (size_t i = first; i < end; i++) {
                    ActionButton& item = actions[i];
                    const ButtonPosition& old = actionAnim.buttons[item.id];
                    float fromX = animate && old.active ? old.x : item.targetX;
                    float fromY = animate && old.active ? std::max(item.targetY, old.y) : item.targetY;
                    float right = item.targetX + spare;
                    item.x = UiRender::approach(std::min(fromX, right), item.targetX, ACTION_SPEED);
                    item.y = UiRender::approach(fromY, item.targetY, ACTION_SPEED);
                    // A returning button can slide underneath its neighbours only while it has a free row.
                    for (size_t j = first; j < i; j++) {
                        const ActionButton& prev = actions[j];
                        float left = prev.x + prev.width + BUTTON_GAP;
                        if (end == actions.size() && fromY >= prev.y + pitch && item.x < left - BUTTON_GAP * 0.5f) {
                            item.y = std::max(item.y, prev.y + pitch);
                        } else {
                            item.x = std::max(item.x, left);
                        }
                    }
                }
                first = end;
            }

            ActionAnim next;
            next.id = id;
            next.fonts = UiFont::generation();
            next.lastFrame = frame;
            float bottom = 0.0f;
            // Keep lower rows in place when the window is resized again during the transition.
            for (size_t i = actions.size(); i-- > 0;) {
                ActionButton& item = actions[i];
                for (size_t j = i + 1; j < actions.size(); j++) {
                    const ActionButton& below = actions[j];
                    if (below.targetY > item.targetY && item.x < below.x + below.width + BUTTON_GAP &&
                        below.x < item.x + item.width + BUTTON_GAP) {
                        item.y = std::min(item.y, below.y - pitch);
                    }
                }
                next.buttons[item.id] = {true, item.x, item.y};
                bottom = std::max(bottom, item.y + BUTTON_H);
            }
            if (!UiState::frozen()) {
                actionAnim = next;
            }
            float gap = std::max(ACTIONS_WRAP_GAP, ACTIONS_GAP - (bottom - BUTTON_H));
            float top = std::max(COVER - bottom, aboutEnd + gap);
            layout.height = top + bottom;
            for (ActionButton& item : actions) {
                item.y += top;
            }
        }

        HeaderLayout layoutHeader(const Playlists::Detail& detail, float left, float right) {
            HeaderLayout layout;
            layout.x = left + COVER + TEXT_GAP;
            layout.room = std::max(0.0f, right - layout.x);
            const std::vector<std::string>& lines = aboutLines(detail, layout.room);
            layout.foldable = lines.size() > ABOUT_FOLDED;
            layout.folded = layout.foldable && unfolded.count(detail.id) == 0;
            layout.shown = layout.folded ? ABOUT_FOLDED : lines.size();
            float aboutEndRel = lines.empty() ? CREATOR_Y + CREATOR_H
                                              : ABOUT_Y + (float) layout.shown * ABOUT_LINE +
                            (layout.foldable && !layout.folded ? ABOUT_LINE : 0.0f);

            layout.actions.reserve(ACT_COUNT);
            auto add = [&](ActionId id, const char* label, int glyph) -> ActionButton& {
                ActionButton& item = layout.actions.emplace_back();
                item.id = id;
                item.label = label;
                item.glyph = glyph;
                item.width = Page::buttonWidth(item.label, glyph);
                return item;
            };
            add(ACT_PLAY, "播放全部", Icon::PLAY).disabled = detail.tracks.empty();
            bool mine =
                    Library::owns(detail.id) || (Account::signedIn() && detail.creatorId == Account::profile().userId);
            if (!mine) {
                bool on = Library::subscribes(detail.id);
                add(ACT_SUBSCRIBE, on ? "已收藏" : "收藏", on ? Icon::CHECK : Icon::FOLDER_PLUS).subscribed = on;
            }
            add(ACT_DOWNLOAD, "下载全部", Icon::DOWNLOAD).disabled = detail.tracks.empty();
            add(ACT_SHARE, "分享", Icon::SHARE);

            float cursorX = 0.0f;
            int row = 0;
            for (ActionButton& item : layout.actions) {
                if (cursorX > 0.0f && cursorX + item.width > layout.room) {
                    cursorX = 0.0f;
                    row++;
                }
                item.targetX = cursorX;
                item.targetY = (float) row * (BUTTON_H + BUTTON_ROW_GAP);
                cursorX += item.width + BUTTON_GAP;
            }
            positionActions(layout, detail.id, aboutEndRel);
            return layout;
        }

        void drawActions(const Playlists::Detail& detail, const HeaderLayout& layout, float headerY, bool blocked) {
            for (int i = (int) layout.actions.size() - 1; i >= 0; --i) {
                const ActionButton& item = layout.actions[(size_t) i];
                float bx = layout.x + item.x;
                float by = headerY + item.y;
                switch (item.id) {
                    case ACT_PLAY:
                        if (Page::button("playlist#play", item.label, bx, by, item.width, true,
                                         blocked || item.disabled, item.glyph, BUTTON_H)) {
                            Player::playAll(detail.tracks);
                        }
                        break;
                    case ACT_SUBSCRIBE:
                        if (Page::button("playlist#subscribe", item.label, bx, by, item.width, false, blocked,
                                         item.glyph, BUTTON_H)) {
                            if (!Account::signedIn()) {
                                LoginDialog::open();
                            } else {
                                Library::subscribe({detail.id, detail.name, detail.cover}, !item.subscribed);
                            }
                        }
                        break;
                    case ACT_DOWNLOAD:
                        if (Page::button("playlist#download", item.label, bx, by, item.width, false,
                                         blocked || item.disabled, item.glyph, BUTTON_H)) {
                            Downloads::add(detail.tracks);
                        }
                        break;
                    case ACT_SHARE:
                        if (Page::button("playlist#share", item.label, bx, by, item.width, false, blocked, item.glyph,
                                         BUTTON_H)) {
                            MusicMenus::share(Share::Kind::Playlist, detail.id, detail.name, detail.creator,
                                              detail.cover, bx, by + BUTTON_H + 4.0f);
                        }
                        break;
                    default: break;
                }
            }
        }

        bool toggle(const std::string& label, float x, float y, bool blocked) {
            float w = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool hovered = !blocked && NewUi::hit(x - 4.0f, y, w + 8.0f, ABOUT_LINE);
            UiRender::textLine(label, x, y, ABOUT_LINE, hovered ? UiTheme::textPrimary() : UiTheme::accentText(),
                               UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x - 4.0f, y, w + 8.0f, ABOUT_LINE)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        void drawHeader(const Playlists::Detail& detail, const HeaderLayout& layout, float left, float right, float y,
                        bool blocked) {
            float x = layout.x;
            float room = layout.room;
            const std::vector<std::string>& lines = aboutLines(detail, room);
            bool foldable = layout.foldable;
            bool folded = layout.folded;
            size_t shown = layout.shown;
            MusicRows::cover(detail.cover, left, y, COVER, COVER_RADIUS, Icon::LIST_MUSIC);
            plays(detail, left, y);
            UiSelection::textLine(UiFont::fitEnd(titleOf(detail), UiFont::BOLD, TITLE_SIZE, room), x, y, TITLE_H,
                               UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            float creatorY = y + CREATOR_Y;
            if (!detail.creator.empty()) {
                MusicRows::cover(detail.creatorAvatar, x, creatorY + (CREATOR_H - AVATAR) * 0.5f, AVATAR, AVATAR * 0.5f,
                                 Icon::USER);
                float nameX = x + AVATAR + 8.0f;
                std::string name = UiFont::fitEnd(detail.creator, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                                  std::max(0.0f, room - AVATAR - 8.0f));
                if (detail.creatorId > 0) {
                    float avatarY = creatorY + (CREATOR_H - AVATAR) * 0.5f;
                    bool overAvatar = !blocked && NewUi::hit(x, avatarY, AVATAR, AVATAR);
                    if (overAvatar) {
                        UiCursor::hand();
                    }
                    bool avatarClick = !blocked && NewUi::click(x, avatarY, AVATAR, AVATAR);
                    if (MusicRows::textLink("playlist#creator", name, nameX, creatorY, CREATOR_H, room,
                                            UiWidgets::TEXT_CONTROL, UiTheme::textSecondary(), UiTheme::textPrimary(),
                                            blocked) ||
                        avatarClick) {
                        MainWindow::showUser(detail.creatorId);
                    }
                } else {
                    UiSelection::textLine(name, nameX, creatorY, CREATOR_H, UiTheme::textSecondary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
                std::string made = MusicRows::day(detail.created);
                float madeX = nameX + UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 12.0f;
                if (!made.empty() && madeX < right) {
                    UiSelection::textLine(
                            UiFont::fitEnd(made + " 创建", UiFont::MEDIUM, UiWidgets::TEXT_SMALL, right - madeX), madeX,
                            creatorY, CREATOR_H, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                            UiWidgets::TEXT_CONTROL);
                }
            }
            UiSelection::paragraph(std::span(lines).first(folded ? shown - 1 : shown), x, y + ABOUT_Y, ABOUT_LINE,
                                   UiFont::MEDIUM, UiWidgets::TEXT_SMALL, detail.description);
            for (size_t i = 0; i < shown; i++) {
                float lineY = y + ABOUT_Y + (float) i * ABOUT_LINE;
                if (folded && i + 1 == shown) {
                    const std::string label = "展开";
                    float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    std::string line = UiFont::fitEnd(lines[i] + " " + lines[i + 1], UiFont::MEDIUM,
                                                      UiWidgets::TEXT_SMALL, std::max(0.0f, room - labelW - 10.0f));
                    UiSelection::textLine(line, x, lineY, ABOUT_LINE, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                    float toggleX = x + UiFont::width(line, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 10.0f;
                    if (toggle(label, toggleX, lineY, blocked)) {
                        unfolded.insert(detail.id);
                    }
                    continue;
                }
                UiRender::textLine(lines[i], x, lineY, ABOUT_LINE, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            if (foldable && !folded && toggle("收起", x, y + ABOUT_Y + (float) shown * ABOUT_LINE, blocked)) {
                unfolded.erase(detail.id);
            }
            drawActions(detail, layout, y, blocked);
        }

        bool editable(const Playlists::Detail& detail) {
            if (detail.id == Library::liked() || !Account::signedIn()) {
                return false;
            }
            return Library::owns(detail.id) || detail.creatorId == Account::profile().userId;
        }

        std::vector<Segments::Item> tabItems(const Playlists::Detail& detail) {
            std::vector<Segments::Item> items = {
                    {TAB_SONGS, "歌曲", Icon::MUSIC, 0, detail.trackCount > 0 ? std::to_string(detail.trackCount) : ""},
                    {TAB_COMMENTS, "评论", Icon::COMMENTS, 0, MusicRows::amount(detail.commentCount)},
                    {TAB_SUBSCRIBERS, "收藏者", Icon::USERS, 0, MusicRows::amount(detail.subscribedCount)}};
            if (editable(detail)) {
                items.push_back({TAB_EDIT, "编辑", Icon::PENCIL, 0, std::string()});
            }
            return items;
        }

        struct MultiButton {
            static constexpr float PAD = 12.0f;
            static constexpr float ICON_W = 20.0f;

            float x = 0.0f;
            float y = 0.0f;
            float width = 0.0f;
            bool compact = false;
            bool hovered = false;

            void measure(float room) {
                float label = std::max(UiFont::width("多选", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL),
                                       UiFont::width("取消", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
                float full = PAD * 2.0f + ICON_W + label;
                compact = full > room;
                width = compact ? 40.0f : full;
            }

            void input(float right, float top, bool blocked) {
                x = right - width - 2.0f;
                y = top;
                hovered = !blocked && NewUi::hit(x, y, width, Segments::HEIGHT);
                if (hovered && NewUi::click(x, y, width, Segments::HEIGHT)) {
                    UiSound::request(UiSound::TICK);
                    SongSelection::toggle(SongSelection::Surface::Page);
                }
            }

            void draw(bool selecting) const {
                if (width <= 0.0f) {
                    return;
                }
                float cx = x + (compact ? width * 0.5f : PAD + 7.0f);
                float cy = y + Segments::HEIGHT * 0.5f;
                uint32_t color = selecting ? UiTheme::accentText()
                                           : hovered ? UiTheme::textSecondary() : UiTheme::textMuted();
                if (selecting) {
                    UiWidgets::icon(Ui::glyph(Icon::CLOSE), cx, cy, color, 11.0f);
                } else {
                    for (float line : {cy - 3.0f, cy + 3.0f}) {
                        UiRender::checkMark(cx - 3.5f, line, 5.0f, 1.2f, color);
                        UiRender::roundRect(cx, line - 0.6f, 6.0f, 1.2f, 0.6f, color);
                    }
                }
                if (!compact) {
                    UiRender::textLine(selecting ? "取消" : "多选", x + PAD + ICON_W, y, Segments::HEIGHT, color,
                                       UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                }
                if (hovered) {
                    UiCursor::hand();
                    if (compact) {
                        Page::tooltip(selecting ? "取消多选" : "多选", x, y, width, Segments::HEIGHT);
                    }
                }
            }
        };

        std::string folded(const std::string& text) {
            std::string out = text;
            for (char& c : out) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return out;
        }

        const std::vector<int>& hitsFor(const Playlists::Detail& detail, const std::string& key) {
            if (finder.key == key && finder.seen == detail.tracks.size()) {
                return finder.hits;
            }
            finder.key = key;
            finder.seen = detail.tracks.size();
            finder.hits.clear();
            std::vector<std::string> terms;
            size_t start = 0;
            while (start < key.size()) {
                size_t end = key.find(' ', start);
                if (end == std::string::npos) {
                    end = key.size();
                }
                if (end > start) {
                    terms.push_back(key.substr(start, end - start));
                }
                start = end + 1;
            }
            for (size_t i = 0; i < detail.tracks.size(); i++) {
                const MusicSearch::Song& song = detail.tracks[i];
                std::string hay = folded(song.name + "\n" + song.translation + "\n" + song.artists + "\n" + song.album);
                bool match = true;
                for (const std::string& term : terms) {
                    if (hay.find(term) == std::string::npos) {
                        match = false;
                        break;
                    }
                }
                if (match) {
                    finder.hits.push_back((int) i);
                }
            }
            return finder.hits;
        }

        void findField(float x, float y, float w, bool blocked) {
            float h = Segments::HEIGHT;
            bool focused = UiInput::isFocused(FIND_INPUT);
            bool filled = !UiInput::get(FIND_INPUT).empty();
            bool hovered = !blocked && NewUi::hit(x, y, w, h);
            UiRender::roundRect(x, y, w, h, 8.0f, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, h, 8.0f, UiTheme::accent());
            } else if (hovered) {
                UiRender::outline(x, y, w, h, 8.0f, UiTheme::border(UiTheme::outlineSoft()));
            }
            UiWidgets::icon(Ui::glyph(Icon::SEARCH), x + 15.0f, y + h * 0.5f, UiTheme::textMuted(), 12.0f);
            float clearW = filled ? 22.0f : 0.0f;
            InputWidget input(FIND_INPUT);
            input.area(x + 28.0f, std::max(20.0f, w - 38.0f - clearW), UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(FIND_LIMIT)
                    .hint("搜索歌单内歌曲")
                    .bounds(x, y, w - clearW - 6.0f, h)
                    .block(blocked);
            input.paint();
            if (filled && MusicRows::glyphButton("playlist#find#clear", Icon::CLOSE, "清除", x + w - 15.0f, y + h * 0.5f,
                                                 10.0f, UiTheme::textFaint(), UiTheme::textPrimary(), true, blocked)) {
                UiInput::set(FIND_INPUT, "");
            }
        }

        float songsHeight(const Playlists::Detail& detail, const std::vector<int>* hits) {
            size_t count = hits != nullptr ? hits->size() : detail.tracks.size();
            float listH = (float) count * MusicRows::ROW_H;
            bool footer = detail.more() || detail.fetching || !detail.problem.empty() || count == 0;
            return listH + (footer ? STATUS_H : END_GAP);
        }

        MusicRows::TrackDrag trackDrag;

        bool reorderable(const Playlists::Detail& detail, const std::vector<int>* hits) {
            if (hits != nullptr || !Account::signedIn() || detail.tracks.size() < 2) {
                return false;
            }
            return detail.id == Library::liked() || Library::owns(detail.id) ||
                    detail.creatorId == Account::profile().userId;
        }

        bool dragTracks(const Playlists::Detail& detail, float left, float width, float y, float top, float bottom,
                        bool blocked) {
            int count = (int) detail.tracks.size();
            if (!blocked && NewUi::pendingClick && NewUi::mouseY >= top && NewUi::mouseY <= bottom) {
                int index = (int) std::floor((NewUi::mouseY - y) / MusicRows::ROW_H);
                float rowY = y + (float) index * MusicRows::ROW_H;
                if (index >= 0 && index < count && NewUi::hit(left, rowY, width, MusicRows::ROW_H)) {
                    trackDrag.press(detail.id, index, rowY);
                }
            }
            if (!trackDrag.update(detail.id, count, !UiOverlays::isEmpty())) {
                return false;
            }
            MusicRows::card(left, y, width, MusicRows::ROW_H, count, top, bottom);
            MusicRows::TrackFrame frame{left, top, width, bottom, MusicRows::ROW_H};
            auto move = trackDrag.draw(frame, y, count, false, [&](int source, int place, float rowY) {
                MusicRows::row(MusicRows::songRow(detail.tracks[(size_t) source], detail.id), left, rowY, width,
                               MusicRows::ROW_H, place, count, std::string(), true);
            });
            if (move) {
                Playlists::moveTrack(detail.id, move->from, move->to);
            }
            return true;
        }

        void songs(const Playlists::Detail& detail, const std::vector<int>* hits, const std::string& query, float left,
                   float right, float y, float top, float bottom, bool blocked, const MultiButton& multi) {
            float width = right - left;
            int count = hits != nullptr ? (int) hits->size() : (int) detail.tracks.size();
            auto at = [&](int i) { return hits != nullptr ? (size_t) (*hits)[(size_t) i] : (size_t) i; };
            SongSelection::List selection(
                    "playlist#" + std::to_string(detail.id) + "#" + query, count,
                    [&](size_t i) -> const auto& { return detail.tracks[at((int) i)]; }, detail.id);
            if (SongSelection::loading(detail.more(), !detail.problem.empty()) && !detail.fetching) {
                Playlists::more(detail.id);
            }
            bool canDrag = !selection.active() && !SongSelection::modified() && reorderable(detail, hits);
            if (!canDrag) {
                trackDrag = {};
            }
            bool dragging = canDrag && dragTracks(detail, left, width, y, top, bottom, blocked);
            if (!dragging) {
                MusicRows::card(left, y, width, MusicRows::ROW_H, count, top, bottom);
            }
            int first = std::max(0, (int) std::floor((top - y) / MusicRows::ROW_H));
            int last = dragging ? -1 : std::min(count - 1, (int) std::ceil((bottom - y) / MusicRows::ROW_H));
            for (int i = first; i <= last; i++) {
                if (MusicRows::row(MusicRows::songRow(detail.tracks[at(i)], detail.id), left,
                                   y + (float) i * MusicRows::ROW_H, width, MusicRows::ROW_H, i, count, query, blocked,
                                   &selection)) {
                    Player::play(detail.tracks, at(i));
                }
            }
            for (int i = std::max(0, first - PREFETCH); i <= std::min(count - 1, last + PREFETCH); i++) {
                if (i < first || i > last) {
                    MusicRows::prefetch(detail.tracks[at(i)].cover);
                }
            }
            float footY = y + (float) count * MusicRows::ROW_H;
            if (!detail.problem.empty()) {
                if (failure(detail.problem, left, right, footY, STATUS_H, blocked)) {
                    Playlists::more(detail.id);
                }
            } else if (detail.more() || detail.fetching) {
                spinner(left, right, footY);
            } else if (count == 0) {
                message(hits != nullptr ? "没有找到相关歌曲" : "歌单里还没有歌曲", left, right, footY, STATUS_H);
            }
            multi.draw(selection.active());
        }

        float subscribersHeight(const Playlists::Subscribers& list, float width) {
            bool footer = list.loading || !list.problem.empty() || list.items.empty() || list.more;
            return MusicGrid::peopleHeight(list.items.size(), width) + (footer ? STATUS_H : END_GAP);
        }

        void subscribers(std::int64_t id, const Playlists::Subscribers& list, float left, float right, float y,
                         float top, float bottom, bool blocked) {
            float width = right - left;
            int clicked = MusicGrid::people("playlist#user", list.items, left, y, width, top, bottom, blocked);
            if (clicked >= 0) {
                MainWindow::showUser(list.items[(size_t) clicked].id);
            }
            float footY = y + MusicGrid::peopleHeight(list.items.size(), width);
            if (!list.problem.empty()) {
                if (failure(list.problem, left, right, footY, STATUS_H, blocked)) {
                    Playlists::moreSubscribers(id);
                }
            } else if (list.loading || list.more) {
                spinner(left, right, footY);
            } else if (list.items.empty()) {
                message("还没有人收藏", left, right, footY, STATUS_H);
            }
        }

        constexpr float EDIT_LABEL_W = 64.0f;
        constexpr float EDIT_FORM_MAX = 560.0f;
        constexpr float EDIT_COVER = 180.0f;
        constexpr float EDIT_COVER_GAP = 40.0f;
        constexpr float EDIT_ROW_GAP = 20.0f;
        constexpr float EDIT_FIELD_H = 40.0f;
        constexpr float EDIT_AREA_H = 200.0f;
        constexpr float EDIT_CHIP_H = 26.0f;
        constexpr float EDIT_CHIP_GAP = 8.0f;
        constexpr float EDIT_GROUP_H = 22.0f;
        constexpr float EDIT_GROUP_GAP = 12.0f;
        constexpr float EDIT_BUTTON_W = 96.0f;
        constexpr float EDIT_BUTTON_H = 36.0f;
        constexpr float EDIT_PANEL_PAD = 18.0f;
        constexpr float EDIT_PRIVACY_H = 56.0f;
        const std::string NAME_INPUT = "playlist#edit#name";
        const std::string DESC_INPUT = "playlist#edit#desc";

        struct Draft {
            std::int64_t id = 0;
            std::vector<std::string> tags;
        };

        Draft draft;

        void prepare(const Playlists::Detail& detail) {
            if (draft.id == detail.id) {
                return;
            }
            draft.id = detail.id;
            draft.tags = detail.tags;
            UiInput::set(NAME_INPUT, detail.name);
            UiInput::set(DESC_INPUT, detail.description);
        }

        void discard(const Playlists::Detail& detail) {
            draft.id = 0;
            prepare(detail);
        }

        bool changed(const Playlists::Detail& detail) {
            return Ui::trim(UiInput::get(NAME_INPUT)) != detail.name ||
                    UiInput::get(DESC_INPUT) != detail.description || draft.tags != detail.tags;
        }

        float label(const std::string& text, float x, float y, float h, bool paint) {
            if (paint) {
                UiRender::textLine(text, x, y, h, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            return h;
        }

        void nameField(float x, float y, float w, bool blocked) {
            bool focused = UiInput::isFocused(NAME_INPUT);
            bool hovered = !blocked && NewUi::hit(x, y, w, EDIT_FIELD_H);
            UiRender::roundRect(x, y, w, EDIT_FIELD_H, 9.0f, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, EDIT_FIELD_H, 9.0f, UiTheme::accent());
            } else if (hovered) {
                UiRender::outline(x, y, w, EDIT_FIELD_H, 9.0f, UiTheme::border(UiTheme::outlineSoft()));
            }
            std::string counter = std::to_string(UiInput::utf8Length(UiInput::get(NAME_INPUT))) + "/" +
                    std::to_string(Playlists::NAME_LIMIT);
            float counterW = UiFont::width(counter, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            InputWidget input(NAME_INPUT);
            input.area(x + 12.0f, std::max(20.0f, w - 36.0f - counterW), UiWidgets::TEXT_CONTROL, 15.0f)
                    .limit(Playlists::NAME_LIMIT)
                    .hint("歌单名称")
                    .bounds(x, y, w, EDIT_FIELD_H)
                    .block(blocked);
            input.paint();
            UiRender::textLine(counter, x + w - 12.0f - counterW, y, EDIT_FIELD_H, UiTheme::textFaint(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
        }

        float chipWidth(const std::string& text) {
            return UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 24.0f;
        }

        bool chip(const std::string& id, const std::string& text, float x, float y, bool selected, bool enabled,
                  bool blocked) {
            float w = chipWidth(text);
            bool hovered = enabled && !blocked && NewUi::hit(x, y, w, EDIT_CHIP_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            float savedAlpha = UiRender::alphaMul;
            if (!enabled) {
                UiRender::alphaMul = savedAlpha * 0.4f;
            }
            uint32_t fill = selected ? UiTheme::accentSoft(60) : UiTheme::surfaceRaised();
            UiRender::roundRect(x, y, w, EDIT_CHIP_H, EDIT_CHIP_H * 0.5f, fill);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, EDIT_CHIP_H, EDIT_CHIP_H * 0.5f, UiTheme::overlay(Ui::round(14 * lit)));
            }
            UiRender::textLine(text, x + 12.0f, y, EDIT_CHIP_H,
                               selected ? UiTheme::accentText() : UiTheme::textSecondary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            UiRender::alphaMul = savedAlpha;
            if (hovered) {
                UiCursor::hand();
            }
            if (enabled && !blocked && NewUi::click(x, y, w, EDIT_CHIP_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        float tagPicker(float x, float y, float w, bool paint, bool blocked) {
            const Playlists::Catalogue& catalogue = Playlists::catalogue();
            float cursorY = y;
            if (!catalogue.loaded) {
                if (paint) {
                    std::string text = catalogue.problem.empty() ? std::string("正在加载标签") : catalogue.problem;
                    UiRender::textLine(text, x, cursorY, EDIT_CHIP_H,
                                       catalogue.problem.empty() ? UiTheme::textMuted() : UiTheme::danger(),
                                       UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
                return EDIT_CHIP_H;
            }
            bool full = draft.tags.size() >= Playlists::TAG_LIMIT;
            for (size_t group = 0; group < catalogue.groups.size(); group++) {
                bool any = false;
                for (const Playlists::Tag& tag : catalogue.tags) {
                    any = any || tag.group == (int) group;
                }
                if (!any) {
                    continue;
                }
                if (cursorY > y) {
                    cursorY += EDIT_GROUP_GAP;
                }
                if (paint) {
                    UiRender::textLine(catalogue.groups[group], x, cursorY, EDIT_GROUP_H, UiTheme::textMuted(),
                                       UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
                cursorY += EDIT_GROUP_H + 4.0f;
                float chipX = x;
                for (const Playlists::Tag& tag : catalogue.tags) {
                    if (tag.group != (int) group) {
                        continue;
                    }
                    float chipW = chipWidth(tag.name);
                    if (chipX > x && chipX + chipW > x + w) {
                        chipX = x;
                        cursorY += EDIT_CHIP_H + EDIT_CHIP_GAP;
                    }
                    if (paint) {
                        auto found = std::find(draft.tags.begin(), draft.tags.end(), tag.name);
                        bool selected = found != draft.tags.end();
                        if (chip("playlist#tag#" + tag.name, tag.name, chipX, cursorY, selected, selected || !full,
                                 blocked)) {
                            if (selected) {
                                draft.tags.erase(found);
                            } else {
                                draft.tags.push_back(tag.name);
                            }
                        }
                    }
                    chipX += chipW + EDIT_CHIP_GAP;
                }
                cursorY += EDIT_CHIP_H;
            }
            return cursorY - y;
        }

        void pickCover(std::int64_t id) {
            FileDialog::openFiles("选择封面图片", {{"图片", {"jpg", "jpeg", "png"}}}, false,
                                  [id](const std::vector<std::filesystem::path>& files) {
                                      Playlists::changeCover(id, files.front());
                                  });
        }

        void coverPicker(const Playlists::Detail& detail, float x, float y, bool blocked) {
            MusicRows::cover(detail.cover, x, y, EDIT_COVER, 12.0f, Icon::LIST_MUSIC);
            bool busy = Playlists::saving(detail.id);
            bool hovered = !blocked && NewUi::hit(x, y, EDIT_COVER, EDIT_COVER);
            float lit = UiState::motion("playlist#edit#cover", hovered || busy ? 1.0f : 0.0f, 18.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, EDIT_COVER, EDIT_COVER, 12.0f,
                                    UiRender::color(0, 0, 0, Ui::round(120 * lit)));
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * lit;
                if (busy) {
                    Page::spinner(x + EDIT_COVER * 0.5f, y + EDIT_COVER * 0.5f, 9.0f, 0xFFFFFFFFu);
                } else {
                    UiWidgets::icon(Ui::glyph(Icon::IMAGE), x + EDIT_COVER * 0.5f, y + EDIT_COVER * 0.5f - 12.0f,
                                    0xFFFFFFFFu, 16.0f);
                    Page::centredText("更换封面", x + EDIT_COVER * 0.5f, y + EDIT_COVER * 0.5f + 4.0f, 22.0f,
                                      0xFFFFFFFFu, UiWidgets::TEXT_CONTROL);
                }
                UiRender::alphaMul = savedAlpha;
            }
            if (hovered && !busy) {
                UiCursor::hand();
            }
            if (!blocked && !busy && NewUi::click(x, y, EDIT_COVER, EDIT_COVER)) {
                UiSound::request(UiSound::TICK);
                pickCover(detail.id);
            }
        }

        float editBody(const Playlists::Detail& detail, float left, float right, float y, bool paint, bool blocked) {
            prepare(detail);
            float width = right - left;
            bool coverShown = width >= EDIT_LABEL_W + 320.0f + EDIT_COVER_GAP + EDIT_COVER;
            float formW =
                    std::min(EDIT_FORM_MAX, width - EDIT_LABEL_W - (coverShown ? EDIT_COVER_GAP + EDIT_COVER : 0.0f));
            float fieldX = left + EDIT_LABEL_W;
            float cursor = y;
            label("名称", left, cursor, EDIT_FIELD_H, paint);
            if (paint) {
                nameField(fieldX, cursor, formW, blocked);
                if (coverShown) {
                    coverPicker(detail, fieldX + formW + EDIT_COVER_GAP, cursor, blocked);
                }
            }
            cursor += EDIT_FIELD_H + EDIT_ROW_GAP;
            label("简介", left, cursor, EDIT_FIELD_H, paint);
            if (paint) {
                TextArea::draw(DESC_INPUT, fieldX, cursor, formW, EDIT_AREA_H, "介绍一下这个歌单",
                               Playlists::DESCRIPTION_LIMIT, blocked);
            }
            cursor += EDIT_AREA_H + EDIT_ROW_GAP;
            label("标签", left, cursor, EDIT_CHIP_H, paint);
            if (paint) {
                std::string count =
                        "已选 " + std::to_string(draft.tags.size()) + "/" + std::to_string(Playlists::TAG_LIMIT);
                UiRender::textLine(count, fieldX, cursor, EDIT_CHIP_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            cursor += EDIT_CHIP_H + 8.0f;
            cursor += tagPicker(fieldX, cursor, formW, paint, blocked) + EDIT_ROW_GAP + 8.0f;
            if (!coverShown) {
                label("封面", left, cursor, EDIT_FIELD_H, paint);
                if (paint) {
                    const std::string choose = Playlists::saving(detail.id) ? "处理中" : "更换封面";
                    float chooseW = Page::buttonWidth("更换封面", Icon::IMAGE);
                    if (Page::button("playlist#edit#coverButton", choose, fieldX,
                                     cursor + (EDIT_FIELD_H - 30.0f) * 0.5f, chooseW, false,
                                     blocked || Playlists::saving(detail.id), Icon::IMAGE, 30.0f)) {
                        pickCover(detail.id);
                    }
                }
                cursor += EDIT_FIELD_H + EDIT_ROW_GAP;
            }
            if (paint) {
                bool busy = Playlists::saving(detail.id);
                std::string name = Ui::trim(UiInput::get(NAME_INPUT));
                bool ready = !busy && !name.empty() && changed(detail);
                float savedAlpha = UiRender::alphaMul;
                if (!ready) {
                    UiRender::alphaMul = savedAlpha * 0.45f;
                }
                if (Page::button("playlist#edit#save", busy ? "保存中" : "保存", fieldX, cursor, EDIT_BUTTON_W, true,
                                 blocked || !ready, 0, EDIT_BUTTON_H)) {
                    std::int64_t id = detail.id;
                    Playlists::update(id, name, UiInput::get(DESC_INPUT), draft.tags, [id](bool ok) {
                        if (ok && draft.id == id) {
                            draft.id = 0;
                        }
                    });
                }
                UiRender::alphaMul = savedAlpha;
                if (Page::button("playlist#edit#cancel", "取消", fieldX + EDIT_BUTTON_W + 12.0f, cursor, EDIT_BUTTON_W,
                                 false, blocked, 0, EDIT_BUTTON_H)) {
                    discard(detail);
                    tab = TAB_SONGS;
                }
            }
            cursor += EDIT_BUTTON_H;
            if (detail.secret) {
                cursor += EDIT_ROW_GAP + 12.0f;
                if (paint) {
                    float panelW = right - left;
                    UiRender::roundRect(left, cursor, panelW, EDIT_PRIVACY_H, 12.0f, UiTheme::overlay(10));
                    bool busy = Playlists::saving(detail.id);
                    const std::string publish = busy ? "处理中" : "公开歌单";
                    float publishW = std::max(Page::buttonWidth("公开歌单"), 104.0f);
                    float buttonX = left + panelW - EDIT_PANEL_PAD - publishW;
                    float buttonH = 32.0f;
                    if (Page::button("playlist#edit#publish", publish, buttonX,
                                     cursor + (EDIT_PRIVACY_H - buttonH) * 0.5f, publishW, false, blocked || busy, 0,
                                     buttonH)) {
                        Playlists::publish(detail.id);
                    }
                    float textX = left + EDIT_PANEL_PAD;
                    const std::string title = "隐私歌单";
                    UiRender::textLine(title, textX, cursor, EDIT_PRIVACY_H, UiTheme::textPrimary(), UiFont::BOLD,
                                       15.0f);
                    float noteX = textX + UiFont::width(title, UiFont::BOLD, 15.0f) + 14.0f;
                    float room = std::max(0.0f, buttonX - 16.0f - noteX);
                    UiRender::textLine(UiFont::fitEnd("只有你能看到，公开后不能再改回隐私", UiFont::MEDIUM,
                                                      UiWidgets::TEXT_CONTROL, room),
                                       noteX, cursor, EDIT_PRIVACY_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_CONTROL);
                }
                cursor += EDIT_PRIVACY_H;
            }
            return cursor - y + END_GAP * 2.0f;
        }
    }

    void open(std::int64_t id) {
        tab = TAB_SONGS;
        Segments::reset("playlist");
        draft.id = 0;
        actionAnim = {};
        locatingPlaylist = 0;
        locatingSong = 0;
        finder = Finder();
        finder.id = id;
        UiInput::set(FIND_INPUT, "");
        Playlists::open(id);
    }

    bool find() {
        if (UiInput::isFocused(FIND_INPUT)) {
            UiInput::blur();
            return false;
        }
        finder.wanted = true;
        return true;
    }

    void draw(std::int64_t id) {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        const Playlists::Detail& detail = Playlists::get(id);
        if (!detail.loaded) {
            float h = std::max(STATUS_H, (bottom - top) * 0.6f);
            if (!detail.problem.empty()) {
                if (failure(detail.problem, left, right, top, h, false)) {
                    Playlists::open(id);
                }
            } else {
                Page::spinner((left + right) * 0.5f, top + h * 0.5f, 9.0f, UiTheme::accent());
            }
            return;
        }
        if (finder.wanted || (tab == TAB_EDIT && !editable(detail))) {
            tab = TAB_SONGS;
        }
        HeaderLayout headerLayout = layoutHeader(detail, left, right);
        float headerH = headerLayout.height;
        float tabsOffset = headerH + TABS_GAP;
        float bodyOffset = tabsOffset + Segments::HEIGHT + LIST_GAP;
        if (finder.id != id) {
            Segments::reset("playlist");
            bool wanted = finder.wanted;
            finder = Finder();
            finder.id = id;
            finder.wanted = wanted;
            UiInput::set(FIND_INPUT, "");
        }
        if (finder.wanted) {
            finder.wanted = false;
            UiInput::focus(FIND_INPUT, FIND_LIMIT);
            UiInput::selectAll(FIND_INPUT);
            std::string key = "playlist#" + std::to_string(id) + "#" + std::to_string(tab);
            if (Page::scrollOffset(key) > tabsOffset - FIND_LEAD) {
                Page::scrollTo(key, std::max(0.0f, tabsOffset - FIND_LEAD));
            }
        }
        if (finder.held && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            UiInput::set(FIND_INPUT, "");
        }
        finder.held = UiInput::isFocused(FIND_INPUT);
        std::string query = tab == TAB_SONGS ? Ui::trim(UiInput::get(FIND_INPUT)) : std::string();
        const std::vector<int>* hits = query.empty() ? nullptr : &hitsFor(detail, folded(query));
        bool commenting = tab == TAB_COMMENTS;
        bool editing = tab == TAB_EDIT;
        const Playlists::Subscribers* subscriberList = tab == TAB_SUBSCRIBERS ? &Playlists::subscribers(id) : nullptr;
        float bodyH = editing               ? editBody(detail, left, right, 0.0f, false, true)
                : commenting                ? CommentSection::height(Comments::Kind::Playlist, id, width)
                : subscriberList != nullptr ? subscribersHeight(*subscriberList, width)
                                            : songsHeight(detail, hits);
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        int playingRow = -1;
        if (tab == TAB_SONGS) {
            if (hits != nullptr) {
                for (size_t i = 0; i < hits->size(); i++) {
                    if (MusicRows::isPlaying(detail.tracks[(size_t) (*hits)[i]])) {
                        playingRow = (int) i;
                        break;
                    }
                }
            } else {
                playingRow = MusicRows::playingIndex(detail.tracks);
            }
        }
        const MusicSearch::Song* current = Player::current();
        bool deferred = tab == TAB_SONGS && playingRow < 0 && hits == nullptr && detail.more() && current != nullptr &&
                current->id > 0 &&
                std::find(detail.trackIds.begin(), detail.trackIds.end(), current->id) != detail.trackIds.end();
        std::string scrollId = "playlist#" + std::to_string(id) + "#" + std::to_string(tab);
        float safeBottom = bottom - MainWindow::contentInset();
        float viewH = std::max(0.0f, safeBottom - top);
        float maxScroll = std::max(0.0f, contentH - (bottom - top));
        if (locatingPlaylist == id && locatingSong > 0) {
            if (tab != TAB_SONGS || hits != nullptr || current == nullptr || current->id != locatingSong ||
                !detail.problem.empty()) {
                locatingPlaylist = 0;
                locatingSong = 0;
            } else if (playingRow >= 0) {
                Page::scrollTo(scrollId,
                               MusicRows::locateTarget(bodyOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
                MusicRows::flashPlaying();
                locatingPlaylist = 0;
                locatingSong = 0;
            } else if (detail.more()) {
                if (!detail.fetching) {
                    Playlists::more(id);
                }
            } else if (!detail.fetching) {
                locatingPlaylist = 0;
                locatingSong = 0;
            }
        }
        bool locating = locatingPlaylist == id && locatingSong > 0;
        bool canLocate = tab == TAB_SONGS && ((playingRow >= 0 && maxScroll > 1.0f) || deferred);
        Page::Scroll scroll(scrollId, top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        MusicRows::Locate locate =
                MusicRows::prepareLocate("playlist#locate", right, safeBottom, canLocate, locating, Page::occluded());
        float y = top - scroll.offset;
        if (y + headerH > top) {
            drawHeader(detail, headerLayout, left, right, y, blocked);
        }
        float tabsY = y + tabsOffset;
        MultiButton multi;
        if (tabsY + Segments::HEIGHT > top && tabsY < bottom) {
            std::vector<Segments::Item> items = tabItems(detail);
            bool searchable = tab == TAB_SONGS && (!detail.tracks.empty() || !query.empty());
            float room = searchable ? width - std::min(FIND_MIN, width * 0.4f) - FIND_GAP : width;
            if (searchable && !detail.tracks.empty() && (hits == nullptr || !hits->empty())) {
                multi.measure(room - Segments::width(items));
            }
            float drawn = 0.0f;
            tab = Segments::draw("playlist", tab, items, left, tabsY, blocked, room, &drawn, multi.width);
            if (multi.width > 0.0f) {
                multi.input(left + drawn, tabsY, blocked);
            }
            if (searchable) {
                float findW = std::min(FIND_W, width - drawn - FIND_GAP);
                findField(right - findW, tabsY, findW, blocked);
            }
        }
        float bodyY = y + bodyOffset;
        if (editing) {
            editBody(detail, left, right, bodyY, true, blocked);
        } else if (commenting) {
            CommentSection::draw(Comments::Kind::Playlist, id, left, right, bodyY, top, bottom, blocked);
        } else if (subscriberList != nullptr) {
            subscribers(id, *subscriberList, left, right, bodyY, top, bottom, blocked);
        } else {
            songs(detail, hits, query, left, right, bodyY, top, bottom, blocked || locate.hovered, multi);
        }
        scroll.end();
        if (MusicRows::drawLocate(locate, Page::occluded())) {
            if (playingRow >= 0) {
                locatingPlaylist = 0;
                locatingSong = 0;
                Page::scrollTo(scrollId,
                               MusicRows::locateTarget(bodyOffset, playingRow, MusicRows::ROW_H, viewH, maxScroll));
                MusicRows::flashPlaying();
            } else if (deferred && current != nullptr) {
                locatingPlaylist = id;
                locatingSong = current->id;
                Playlists::more(id);
            }
        }
        if (hits != nullptr && detail.more() && !detail.fetching && detail.problem.empty()) {
            Playlists::more(id);
            return;
        }
        bool nearEnd = scroll.offset + (bottom - top) > contentH - LOAD_AHEAD;
        if (!nearEnd) {
            return;
        }
        if (commenting) {
            CommentSection::loadMore(Comments::Kind::Playlist, id);
        } else if (subscriberList != nullptr) {
            if (subscriberList->more && !subscriberList->loading && subscriberList->problem.empty()) {
                Playlists::moreSubscribers(id);
            }
        } else if (detail.more() && !detail.fetching && detail.problem.empty()) {
            Playlists::more(id);
        }
    }
}
