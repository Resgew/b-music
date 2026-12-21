#include "ui/imgui/screens/follow/FollowPage.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/Events.h"
#include "ui/imgui/screens/shell/TextArea.h"
#include "ui/imgui/menu/MenuItems.h"
#include "app/music/Shelf.h"
#include "app/player/Player.h"
#include "app/system/Notices.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/comments/CommentSection.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/widget/InputWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace FollowPage {

    namespace {
        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 16.0f;
        constexpr float CARD_GAP = 16.0f;
        constexpr float CARD_RADIUS = 12.0f;
        constexpr float PAD = 20.0f;
        constexpr float AVATAR = 44.0f;
        constexpr float NAME_H = 22.0f;
        constexpr float DATE_H = 18.0f;
        constexpr float BODY_GAP = 14.0f;
        constexpr float LINE = 24.0f;
        constexpr float BLOCK_GAP = 12.0f;
        constexpr float RESOURCE_H = 64.0f;
        constexpr float RESOURCE_W = 380.0f;
        constexpr float RESOURCE_COVER = 48.0f;
        constexpr float PICTURE_MAX = 360.0f;
        constexpr float THUMB = 120.0f;
        constexpr float THUMB_GAP = 6.0f;
        constexpr float ACTION_H = 24.0f;
        constexpr float ACTION_GAP = 36.0f;
        constexpr float FORWARD_PAD = 12.0f;
        constexpr float SECTION_GAP = 28.0f;
        constexpr float SECTION_H = 28.0f;
        constexpr float SECTION_SIZE = 16.0f;
        constexpr float LOAD_AHEAD = 800.0f;
        constexpr float DIALOG_W = 440.0f;
        constexpr float BOX_H = 140.0f;
        constexpr float TOOL_GAP = 10.0f;
        constexpr float TOOL_HIT = 28.0f;
        constexpr float DIALOG_H = Dialog::HEADER + BOX_H + TOOL_GAP + TOOL_HIT + Dialog::GAP + Dialog::FOOTER;
        constexpr float EMOJI_CELL = 36.0f;
        constexpr float EMOJI_PAD = 8.0f;
        constexpr float EMOJI_MAX_H = 168.0f;
        constexpr size_t MUSIC_CHOICES = 9;
        const std::string DIALOG = "follow#publish";
        const std::string INPUT = "follow#publish#input";

        struct Wrapped {
            float width = 0.0f;
            unsigned fonts = 0;
            std::string text;
            std::vector<std::string> lines;
        };

        std::unordered_map<std::string, Wrapped> wraps;
        std::unordered_map<std::int64_t, Events::Item> opened;
        struct Attachment {
            std::string type;
            std::int64_t id = 0;
            std::string name;
            std::string artists;
        };

        std::optional<Attachment> attached;
        bool emojiOpen = false;
        float emojiScroll = 0.0f;
        float emojiButtonX = 0.0f;
        float emojiButtonY = 0.0f;

        const std::vector<std::string>& linesOf(const std::string& key, const std::string& text, float width) {
            Wrapped& entry = wraps[key];
            if (entry.width != width || entry.fonts != UiFont::generation() || entry.text != text) {
                entry.width = width;
                entry.fonts = UiFont::generation();
                entry.text = text;
                entry.lines.clear();
                std::string clean;
                for (char c : text) {
                    if (c != '\r') {
                        clean += c;
                    }
                }
                for (const std::string& line : UiFont::wrap(clean, UiFont::MEDIUM, UiWidgets::TEXT_BODY, width)) {
                    entry.lines.push_back(line);
                }
            }
            return entry.lines;
        }

        std::string forwardText(const Events::Item& item) {
            if (item.forwardUser.empty()) {
                return std::string();
            }
            return item.forwardUser + "：" + item.forwardMessage;
        }

        float pictureHeight(const Events::Item& item, float width) {
            if (item.pictures.empty()) {
                return 0.0f;
            }
            if (item.pictures.size() == 1) {
                const Events::Picture& picture = item.pictures.front();
                float maxW = std::min(width, PICTURE_MAX);
                if (picture.width <= 0 || picture.height <= 0) {
                    return maxW;
                }
                float scale = std::min(maxW / (float) picture.width, PICTURE_MAX / (float) picture.height);
                return std::round((float) picture.height * scale);
            }
            float thumb = std::min(THUMB, (width - THUMB_GAP * 2.0f) / 3.0f);
            int rows = ((int) item.pictures.size() + 2) / 3;
            return (float) rows * thumb + (float) (rows - 1) * THUMB_GAP;
        }

        float bodyHeight(const Events::Item& item, float width) {
            float h = 0.0f;
            auto add = [&h](float part) {
                if (part <= 0.0f) {
                    return;
                }
                h += (h > 0.0f ? BLOCK_GAP : 0.0f) + part;
            };
            if (!item.message.empty()) {
                add((float) linesOf("m" + std::to_string(item.id), item.message, width).size() * LINE);
            }
            std::string forward = forwardText(item);
            if (!forward.empty()) {
                add((float) linesOf("f" + std::to_string(item.id), forward, width - FORWARD_PAD * 2.0f).size() * LINE +
                    FORWARD_PAD * 2.0f);
            }
            if (!item.resource.empty() && item.resourceId > 0) {
                add(RESOURCE_H);
            }
            add(pictureHeight(item, width));
            return h;
        }

        float cardHeight(const Events::Item& item, float width) {
            float bodyW = width - PAD * 2.0f;
            float body = bodyHeight(item, bodyW);
            return PAD + AVATAR + (body > 0.0f ? BODY_GAP + body : 0.0f) + BODY_GAP + ACTION_H + PAD;
        }

        void openResource(const Events::Item& item) {
            if (item.resource == "song" && item.song.id > 0) {
                Player::play({item.song}, 0);
            } else if (item.resource == "playlist") {
                MainWindow::showPlaylist(item.resourceId);
            } else if (item.resource == "album") {
                MainWindow::showAlbum(item.resourceId);
            } else if (item.resource == "mv") {
                MainWindow::showMv(item.resourceId);
            }
        }

        void resourceCard(const Events::Item& item, float x, float y, float width, bool blocked) {
            float w = std::min(width, RESOURCE_W);
            auto [missing, locked] = MusicRows::copyrightHint(item.resource == "song" ? &item.song : nullptr);
            if (locked && !blocked && NewUi::hit(x, y, w, RESOURCE_H)) {
                Page::tooltip("无版权", x, y, w, RESOURCE_H);
            }
            blocked = blocked || locked;
            bool hovered = !blocked && NewUi::hit(x, y, w, RESOURCE_H);
            float lit = UiState::motion("follow#res#" + std::to_string(item.id), hovered ? 1.0f : 0.0f, 18.0f);
            UiRender::roundRect(x, y, w, RESOURCE_H, 10.0f, UiTheme::overlay(10 + Ui::round(8 * lit)));
            float coverY = y + (RESOURCE_H - RESOURCE_COVER) * 0.5f;
            int glyph = item.resource == "song" ? Icon::MUSIC
                    : item.resource == "album"  ? Icon::ALBUM
                    : item.resource == "mv"     ? Icon::VIDEO
                                                : Icon::LIST_MUSIC;
            MusicRows::cover(item.resourceCover, x + 8.0f, coverY, RESOURCE_COVER, 6.0f, glyph);
            float textX = x + 8.0f + RESOURCE_COVER + 12.0f;
            float room = std::max(0.0f, x + w - 12.0f - textX);
            auto title = MusicRows::songTitle(item.resourceName, missing, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            UiRender::textLine(title, textX, y + 12.0f, 22.0f, locked ? UiTheme::textFaint() : UiTheme::textPrimary(),
                               UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            if (!item.resourceDetail.empty()) {
                UiRender::textLine(UiFont::fitEnd(item.resourceDetail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room),
                                   textX, y + 34.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, RESOURCE_H)) {
                UiSound::request(UiSound::TICK);
                openResource(item);
            }
        }

        void picture(const std::string& url, float x, float y, float w, float h) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pw = std::max(1, (int) std::lround(w * k));
            int ph = std::max(1, (int) std::lround(h * k));
            uint32_t texture = Covers::texture(url, pw, ph);
            if (texture == 0) {
                UiRender::roundRect(x, y, w, h, 8.0f, UiTheme::surfaceSunken());
                return;
            }
            UiRender::textureRound(texture, x, y, w, h, 8.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu, 0xF);
        }

        void pictures(const Events::Item& item, float x, float y, float width) {
            if (item.pictures.size() == 1) {
                const Events::Picture& one = item.pictures.front();
                float h = pictureHeight(item, width);
                float w = one.width > 0 && one.height > 0 ? std::round(h * (float) one.width / (float) one.height)
                                                          : std::min(width, PICTURE_MAX);
                picture(one.url, x, y, std::min(w, width), h);
                return;
            }
            float thumb = std::min(THUMB, (width - THUMB_GAP * 2.0f) / 3.0f);
            for (size_t i = 0; i < item.pictures.size(); i++) {
                float px = x + (float) (i % 3) * (thumb + THUMB_GAP);
                float py = y + (float) (i / 3) * (thumb + THUMB_GAP);
                picture(item.pictures[i].square.empty() ? item.pictures[i].url : item.pictures[i].square, px, py, thumb,
                        thumb);
            }
        }

        bool action(const std::string& id, int glyph, const std::string& label, float x, float cy, bool active,
                    bool blocked, float& width) {
            float textW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            width = 16.0f + 6.0f + textW;
            float y = cy - ACTION_H * 0.5f;
            bool hovered = !blocked && NewUi::hit(x - 4.0f, y, width + 8.0f, ACTION_H);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            uint32_t ink =
                    active ? UiTheme::accentText() : UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit);
            UiWidgets::icon(Ui::glyph(glyph), x + 8.0f, cy, ink, 12.0f);
            UiRender::textLine(label, x + 22.0f, y, ACTION_H, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x - 4.0f, y, width + 8.0f, ACTION_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        std::string count(int value, const std::string& fallback) {
            return value > 0 ? MusicRows::amount(value) : fallback;
        }

        void card(const Events::Item& item, float x, float y, float width, bool detail, bool blocked) {
            float h = cardHeight(item, width);
            UiRender::roundRect(x, y, width, h, CARD_RADIUS, UiTheme::surfaceRaised());
            float avatarX = x + PAD;
            float avatarY = y + PAD;
            MusicRows::cover(item.avatar, avatarX, avatarY, AVATAR, AVATAR * 0.5f, Icon::USER);
            bool overAvatar = !blocked && item.userId > 0 && NewUi::hit(avatarX, avatarY, AVATAR, AVATAR);
            if (overAvatar) {
                UiCursor::hand();
            }
            if (overAvatar && NewUi::click(avatarX, avatarY, AVATAR, AVATAR)) {
                MainWindow::showUser(item.userId);
            }
            float nameX = avatarX + AVATAR + 12.0f;
            float room = std::max(0.0f, x + width - PAD - nameX);
            std::string key = std::to_string(item.id);
            if (MusicRows::textLink("follow#user#" + key, item.nickname, nameX, avatarY + 1.0f, NAME_H, room,
                                    UiWidgets::TEXT_BODY, UiTheme::textSecondary(), UiTheme::textPrimary(), blocked) &&
                item.userId > 0) {
                MainWindow::showUser(item.userId);
            }
            if (!item.action.empty()) {
                float actionX = nameX +
                        UiFont::width(UiFont::fitEnd(item.nickname, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room),
                                      UiFont::MEDIUM, UiWidgets::TEXT_BODY) +
                        8.0f;
                if (actionX < x + width - PAD) {
                    UiRender::textLine(item.action, actionX, avatarY + 1.0f, NAME_H, UiTheme::textMuted(),
                                       UiFont::MEDIUM, UiWidgets::TEXT_SMALL, UiWidgets::TEXT_BODY);
                }
            }
            std::string when = MusicRows::moment(item.time);
            if (!item.location.empty()) {
                when += (when.empty() ? "" : "  ") + std::string("IP属地：") + item.location;
            }
            UiSelection::textLine(UiFont::fitEnd(when, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), nameX,
                               avatarY + NAME_H + 2.0f, DATE_H, UiTheme::textFaint(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            float bodyX = x + PAD;
            float bodyW = width - PAD * 2.0f;
            float cursor = avatarY + AVATAR;
            float body = bodyHeight(item, bodyW);
            if (body > 0.0f) {
                cursor += BODY_GAP;
                bool first = true;
                auto gap = [&first, &cursor]() {
                    if (!first) {
                        cursor += BLOCK_GAP;
                    }
                    first = false;
                };
                if (!item.message.empty()) {
                    gap();
                    const std::vector<std::string>& lines = linesOf("m" + key, item.message, bodyW);
                    UiSelection::paragraph(lines, bodyX, cursor, LINE, UiFont::MEDIUM, UiWidgets::TEXT_BODY, item.message);
                    for (const std::string& line : lines) {
                        UiRender::textLine(line, bodyX, cursor, LINE, UiTheme::textPrimary(), UiFont::MEDIUM,
                                           UiWidgets::TEXT_BODY);
                        cursor += LINE;
                    }
                }
                std::string forward = forwardText(item);
                if (!forward.empty()) {
                    gap();
                    const std::vector<std::string>& lines = linesOf("f" + key, forward, bodyW - FORWARD_PAD * 2.0f);
                    float panelH = (float) lines.size() * LINE + FORWARD_PAD * 2.0f;
                    UiRender::roundRect(bodyX, cursor, bodyW, panelH, 10.0f, UiTheme::overlay(8));
                    float lineY = cursor + FORWARD_PAD;
                    UiSelection::paragraph(lines, bodyX + FORWARD_PAD, lineY, LINE, UiFont::MEDIUM,
                                           UiWidgets::TEXT_BODY, forward);
                    for (const std::string& line : lines) {
                        UiRender::textLine(line, bodyX + FORWARD_PAD, lineY, LINE, UiTheme::textSecondary(),
                                           UiFont::MEDIUM, UiWidgets::TEXT_BODY);
                        lineY += LINE;
                    }
                    cursor += panelH;
                }
                if (!item.resource.empty() && item.resourceId > 0) {
                    gap();
                    resourceCard(item, bodyX, cursor, bodyW, blocked);
                    cursor += RESOURCE_H;
                }
                float picturesH = pictureHeight(item, bodyW);
                if (picturesH > 0.0f) {
                    gap();
                    pictures(item, bodyX, cursor, bodyW);
                    cursor += picturesH;
                }
            }
            float actionCy = cursor + BODY_GAP + ACTION_H * 0.5f;
            float actionX = bodyX;
            float used = 0.0f;
            if (action("follow#like#" + key, Icon::THUMBS_UP, count(item.likes, "赞"), actionX, actionCy, item.liked,
                       blocked, used)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Events::like(item.id, !item.liked);
                    auto found = opened.find(item.id);
                    if (found != opened.end()) {
                        found->second.liked = !item.liked;
                        found->second.likes = std::max(0, item.likes + (item.liked ? -1 : 1));
                    }
                }
            }
            actionX += used + ACTION_GAP;
            if (action("follow#share#" + key, Icon::SHARE, count(item.shares, "分享"), actionX, actionCy, false,
                       blocked, used)) {
                UiInput::setClipboard(Events::link(item));
                Notices::add(Notices::Kind::Done, "链接已复制", 2000);
            }
            actionX += used + ACTION_GAP;
            if (action("follow#comment#" + key, Icon::MESSAGE, count(item.comments, "评论"), actionX, actionCy, false,
                       blocked || detail, used)) {
                openEvent(item.id);
                MainWindow::showEvent(item.id);
            }
        }

        void songMenu(float x, float y) {
            NewUi::openMenu(
                    "follow#publish#music",
                    [] {
                        MenuItems items;
                        std::vector<MusicSearch::Song> candidates;
                        if (const MusicSearch::Song* current = Player::current()) {
                            candidates.push_back(*current);
                        }
                        for (const Shelf::Played& played : Shelf::recent().items) {
                            if (candidates.size() >= MUSIC_CHOICES) {
                                break;
                            }
                            bool seen = std::any_of(
                                    candidates.begin(), candidates.end(),
                                    [&played](const MusicSearch::Song& song) { return song.id == played.song.id; });
                            if (!seen) {
                                candidates.push_back(played.song);
                            }
                        }
                        for (size_t i = 0; i < candidates.size(); i++) {
                            MusicSearch::Song song = candidates[i];
                            std::string label = song.name + (song.artists.empty() ? "" : "  " + song.artists);
                            items.push_back(MusicMenus::coverItem(label, song.cover, Icon::MUSIC, [song] {
                                attached = Attachment{"song", song.id, song.name, song.artists};
                            }));
                        }
                        return items;
                    },
                    x, y, 300.0f);
        }

        void emojiPanel(float x, float y, float w, bool blocked) {
            const auto& codes = Comments::emoticonCodes();
            int columns = std::max(1, (int) ((w - EMOJI_PAD * 2.0f) / EMOJI_CELL));
            int rows = ((int) codes.size() + columns - 1) / columns;
            float h = std::min(EMOJI_MAX_H, (float) rows * EMOJI_CELL + EMOJI_PAD * 2.0f);
            UiRender::shadow(x, y, w, h, 10.0f, 16.0f, 4.0f, UiRender::color(0, 0, 0, 70));
            UiRender::roundRect(x, y, w, h, 10.0f, UiTheme::menu());
            UiRender::outline(x, y, w, h, 10.0f, UiTheme::border(UiTheme::outlineSoft()));
            NewUi::markOverlayUnion(x, y, w, h);
            float& scroll = emojiScroll;
            float maxScroll = std::max(0.0f, (float) rows * EMOJI_CELL + EMOJI_PAD * 2.0f - h);
            if (!blocked && NewUi::hit(x, y, w, h) && NewUi::wheel() != 0.0f) {
                scroll = std::clamp(scroll - NewUi::wheel() * EMOJI_CELL * 1.5f, 0.0f, maxScroll);
            }
            UiRender::scissor(x, y + 2.0f, w, h - 4.0f);
            for (size_t i = 0; i < codes.size(); i++) {
                int column = (int) i % columns;
                int row = (int) i / columns;
                float cellX = x + EMOJI_PAD + (float) column * EMOJI_CELL;
                float cellY = y + EMOJI_PAD + (float) row * EMOJI_CELL - scroll;
                if (cellY + EMOJI_CELL < y || cellY > y + h) {
                    continue;
                }
                bool hovered = !blocked && NewUi::hit(cellX, cellY, EMOJI_CELL, EMOJI_CELL);
                if (hovered) {
                    UiRender::roundRect(cellX, cellY, EMOJI_CELL, EMOJI_CELL, 7.0f, UiTheme::overlay(20));
                    UiCursor::hand();
                    ::Page::tooltip(codes[i].first, cellX, cellY, EMOJI_CELL, EMOJI_CELL);
                }
                float glyphW = UiFont::width(codes[i].second, UiFont::MEDIUM, 18.0f);
                UiRender::textLine(codes[i].second, cellX + (EMOJI_CELL - glyphW) * 0.5f, cellY, EMOJI_CELL,
                                   UiTheme::textPrimary(), UiFont::MEDIUM, 18.0f);
                if (hovered && NewUi::click(cellX, cellY, EMOJI_CELL, EMOJI_CELL)) {
                    UiSound::request(UiSound::TICK);
                    std::string code = "[" + codes[i].first + "]";
                    if (UiInput::utf8Length(UiInput::get(INPUT)) + UiInput::utf8Length(code) <= Events::MAX_LENGTH) {
                        UiInput::snapshot(INPUT, false);
                        UiInput::replaceSelection(INPUT, code);
                    }
                }
            }
            UiRender::unscissor();
            if (!blocked && NewUi::pendingClick && !NewUi::hit(x, y, w, h) &&
                !NewUi::hit(emojiButtonX, emojiButtonY, TOOL_HIT, TOOL_HIT)) {
                emojiOpen = false;
            }
        }

        bool tool(const std::string& id, int glyph, const std::string& hint, float x, float y, bool active,
                  bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, TOOL_HIT, TOOL_HIT);
            float lit = UiState::motion(id + "#hover", hovered || active ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(x, y, TOOL_HIT, TOOL_HIT, 7.0f, UiTheme::overlay(Ui::round(16 * lit)));
            }
            UiWidgets::icon(Ui::glyph(glyph), x + TOOL_HIT * 0.5f, y + TOOL_HIT * 0.5f,
                            UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit), 13.0f);
            if (hovered) {
                UiCursor::hand();
                ::Page::tooltip(hint, x, y, TOOL_HIT, TOOL_HIT);
            }
            if (!blocked && NewUi::click(x, y, TOOL_HIT, TOOL_HIT)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        void musicTool(float x, float y, float w, bool blocked) {
            float cy = y + TOOL_HIT * 0.5f;
            if (attached) {
                UiWidgets::icon(Ui::glyph(Icon::LIST_MUSIC), x + 8.0f, cy, UiTheme::accentText(), 13.0f);
                float textX = x + 22.0f;
                float room = std::max(0.0f, x + w - textX - 28.0f);
                std::string name = UiFont::fitEnd(attached->name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                UiSelection::textLine(name, textX, y, TOOL_HIT, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                float nameW = UiFont::width(name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                float artistX = textX + nameW + 6.0f;
                float artistRoom = std::max(0.0f, x + w - artistX - 28.0f);
                std::string artists =
                        UiFont::fitEnd(attached->artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, artistRoom);
                if (!artists.empty() && artistRoom > 12.0f) {
                    UiSelection::textLine(artists, artistX, y, TOOL_HIT, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                }
                float closeX = std::min(
                        x + w, artistX + UiFont::width(artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 16.0f);
                if (MusicRows::glyphButton("follow#publish#unmusic", Icon::CLOSE, "移除", closeX, cy, 10.0f,
                                           UiTheme::textFaint(), UiTheme::textPrimary(), true, blocked)) {
                    attached.reset();
                }
                return;
            }
            const std::string label = "添加音乐";
            float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float hitW = 8.0f + 13.0f + 6.0f + labelW + 8.0f;
            bool hovered = !blocked && NewUi::hit(x, y, hitW, TOOL_HIT);
            float lit = UiState::motion("follow#publish#music#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(x, y, hitW, TOOL_HIT, 7.0f, UiTheme::overlay(Ui::round(16 * lit)));
            }
            uint32_t ink = UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), lit);
            UiWidgets::icon(Ui::glyph(Icon::LIST_MUSIC), x + 8.0f + 6.5f, cy, ink, 13.0f);
            UiRender::textLine(label, x + 8.0f + 13.0f + 6.0f, y, TOOL_HIT, ink, UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, hitW, TOOL_HIT)) {
                UiSound::request(UiSound::TICK);
                songMenu(x, y + TOOL_HIT + 4.0f);
            }
        }

        void publishBody(float x, float y, float w, float h) {
            if (Dialog::header(DIALOG, "发动态", x, y, w)) {
                emojiOpen = false;
                return;
            }
            bool blocked = emojiOpen;
            float boxX = x + Dialog::PAD;
            float boxW = w - Dialog::PAD * 2.0f;
            float boxY = y + Dialog::HEADER;
            UiRender::roundRect(boxX, boxY, boxW, BOX_H, Dialog::FIELD_RADIUS, UiTheme::surfaceRaised());
            if (UiInput::isFocused(INPUT)) {
                UiRender::outline(boxX, boxY, boxW, BOX_H, Dialog::FIELD_RADIUS,
                                  UiTheme::border(UiTheme::outlineSoft()));
            }
            TextArea::draw(INPUT, boxX + 4.0f, boxY + 6.0f, boxW - 8.0f, BOX_H - 12.0f, "一起聊聊音乐吧",
                           Events::MAX_LENGTH, blocked, false);
            float toolY = boxY + BOX_H + TOOL_GAP;
            emojiButtonX = boxX - 4.0f;
            emojiButtonY = toolY;
            if (tool("follow#publish#emoji", Icon::SMILE, "表情", emojiButtonX, emojiButtonY, emojiOpen, false)) {
                emojiOpen = !emojiOpen;
                emojiScroll = 0.0f;
            }
            int remaining = std::max(0, Events::MAX_LENGTH - UiInput::utf8Length(UiInput::get(INPUT)));
            std::string counter = std::to_string(remaining);
            float counterW = UiFont::width(counter, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textLine(counter, boxX + boxW - counterW, toolY, TOOL_HIT,
                               remaining == 0 ? UiTheme::danger() : UiTheme::textFaint(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
            float musicX = emojiButtonX + TOOL_HIT + 6.0f;
            musicTool(musicX, toolY, std::max(0.0f, boxX + boxW - counterW - 16.0f - musicX), blocked);
            Dialog::fit(toolY + TOOL_HIT);
            std::string text = Ui::trim(UiInput::get(INPUT));
            bool posting = Events::feed().posting;
            bool ready = !text.empty() || attached.has_value();
            int pressed =
                    Dialog::footer(x, y, w, h, {{"follow#publish#send", "发布", true, !ready || blocked, posting}});
            if (pressed == 0 && ready && !posting) {
                std::string type = attached ? attached->type : std::string("noresource");
                std::int64_t resource = attached ? attached->id : 0;
                Events::share(type, resource, text, [](bool ok) {
                    if (ok) {
                        UiInput::set(INPUT, "");
                        attached.reset();
                        Dialog::close();
                    }
                });
            }
            if (emojiOpen) {
                emojiPanel(boxX, toolY + TOOL_HIT + 4.0f, boxW, false);
            }
        }

        void openPublish() {
            if (!Account::signedIn()) {
                LoginDialog::open();
                return;
            }
            emojiOpen = false;
            Shelf::recent();
            Dialog::open(DIALOG, DIALOG_W, DIALOG_H, publishBody, [] { emojiOpen = false; });
            UiInput::focus(INPUT, Events::MAX_LENGTH);
        }
    }

    void shareSong(const MusicSearch::Song& song) {
        if (song.id <= 0) {
            return;
        }
        openPublish();
        if (Account::signedIn()) {
            attached = Attachment{"song", song.id, song.name, song.artists};
        }
    }

    void sharePlaylist(std::int64_t id, const std::string& name, const std::string& creator) {
        if (id <= 0) {
            return;
        }
        openPublish();
        if (Account::signedIn()) {
            attached = Attachment{"playlist", id, name, creator};
        }
    }

    void draw() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        if (wraps.size() > 2000) {
            wraps.clear();
        }
        bool signedIn = Account::signedIn();
        const Events::Feed& feed = Events::feed();
        float listOffset = TITLE_H + TITLE_GAP;
        float listH = 0.0f;
        for (const Events::Item& item : feed.items) {
            listH += cardHeight(item, width) + CARD_GAP;
        }
        bool footer = !signedIn || feed.loading || feed.more || !feed.problem.empty() || feed.items.empty();
        float contentH = listOffset + listH + MusicGrid::footerHeight(footer) + MainWindow::contentInset();
        Page::Scroll scroll("follow", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + TITLE_H > top) {
            UiRender::textLine("关注", left, y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
            const std::string publish = "发布";
            float publishW = Page::buttonWidth(publish, Icon::PENCIL);
            if (Page::button("follow#publish", publish, right - publishW, y + (TITLE_H - 32.0f) * 0.5f, publishW, true,
                             blocked, Icon::PENCIL, 32.0f)) {
                openPublish();
            }
        }
        float cursor = y + listOffset;
        for (const Events::Item& item : feed.items) {
            float h = cardHeight(item, width);
            if (cursor + h >= top && cursor <= bottom) {
                card(item, left, cursor, width, false, blocked);
            }
            cursor += h + CARD_GAP;
        }
        if (!signedIn) {
            const std::string text = "登录后查看关注的人的动态";
            const std::string login = "登录";
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float buttonW = Page::buttonWidth(login);
            float startX = (left + right - textW - 12.0f - buttonW) * 0.5f;
            UiRender::textLine(text, startX, cursor, MusicGrid::STATUS_H, UiTheme::textMuted(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (Page::button("follow#login", login, startX + textW + 12.0f,
                             cursor + (MusicGrid::STATUS_H - 28.0f) * 0.5f, buttonW, true, blocked, 0, 28.0f)) {
                LoginDialog::open();
            }
        } else if (MusicGrid::footer("follow#status", feed.problem, feed.loading || feed.more, feed.items.empty(),
                                     "关注的人还没有动态", left, right, cursor, blocked)) {
            Events::more();
        }
        scroll.end();
        if (signedIn && feed.problem.empty() && scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            Events::more();
        }
    }

    void openEvent(std::int64_t id) {
        const Events::Item* item = Events::find(id);
        if (item != nullptr) {
            opened[id] = *item;
        }
        Comments::reset(Comments::Kind::Event, id);
    }

    void drawEvent(std::int64_t id) {
        auto found = opened.find(id);
        if (found == opened.end()) {
            return;
        }
        if (const Events::Item* live = Events::find(id)) {
            found->second = *live;
        }
        const Events::Item& item = found->second;
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom();
        float cardH = cardHeight(item, width);
        float sectionOffset = cardH + SECTION_GAP;
        float bodyOffset = sectionOffset + SECTION_H + 6.0f;
        float bodyH = CommentSection::height(Comments::Kind::Event, id, width);
        float contentH = bodyOffset + bodyH + MainWindow::contentInset();
        Page::Scroll scroll("event#" + std::to_string(id), top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + cardH > top) {
            card(item, left, y, width, true, blocked);
        }
        float sectionY = y + sectionOffset;
        if (sectionY + SECTION_H > top && sectionY < bottom) {
            const std::string title = "评论";
            UiRender::textLine(title, left, sectionY, SECTION_H, UiTheme::textPrimary(), UiFont::BOLD, SECTION_SIZE);
            int total = std::max(item.comments, Comments::thread(Comments::Kind::Event, id).total);
            if (total > 0) {
                UiRender::textLine(MusicRows::amount(total),
                                   left + UiFont::width(title, UiFont::BOLD, SECTION_SIZE) + 8.0f, sectionY, SECTION_H,
                                   UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
        }
        CommentSection::draw(Comments::Kind::Event, id, left, right, y + bodyOffset, top, bottom, blocked);
        scroll.end();
        if (scroll.offset + (bottom - top) > contentH - 600.0f) {
            CommentSection::loadMore(Comments::Kind::Event, id);
        }
    }
}
