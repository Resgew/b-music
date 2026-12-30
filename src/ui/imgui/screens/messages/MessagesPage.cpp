#include "ui/imgui/screens/messages/MessagesPage.h"
#include "ui/imgui/screens/messages/NoticeFeed.h"
#include "app/music/Account.h"
#include "app/music/Messages.h"
#include "app/music/MusicSearch.h"
#include "app/music/Podcasts.h"
#include "app/music/Together.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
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
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/widget/InputWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

namespace MessagesPage {

    namespace {
        constexpr float TITLE_SIZE = 24.0f;
        constexpr float TITLE_H = 36.0f;
        constexpr float TITLE_GAP = 14.0f;
        constexpr float LIST_MIN = 240.0f;
        constexpr float LIST_MAX = 320.0f;
        constexpr float PANE_GAP = 16.0f;
        constexpr float PANE_RADIUS = 12.0f;
        constexpr float ROW_H = 64.0f;
        constexpr float ROW_AVATAR = 40.0f;
        constexpr float ROW_PAD = 10.0f;
        constexpr float HEAD_H = 52.0f;
        constexpr float HEAD_AVATAR = 28.0f;
        constexpr float INNER = 18.0f;
        constexpr float AVATAR = 32.0f;
        constexpr float AVATAR_GAP = 10.0f;
        constexpr float BUBBLE_PAD = 10.0f;
        constexpr float BUBBLE_RADIUS = 10.0f;
        constexpr float LINE = 21.0f;
        constexpr float CARD_H = 52.0f;
        constexpr float CARD_COVER = 38.0f;
        constexpr float CARD_W = 260.0f;
        constexpr float CARD_GAP = 8.0f;
        constexpr float MESSAGE_GAP = 14.0f;
        constexpr float STAMP_H = 30.0f;
        constexpr float MORE_H = 36.0f;
        constexpr float COMPOSER_H = 40.0f;
        constexpr float COMPOSER_PAD = 12.0f;
        constexpr float SEND_H = 28.0f;
        constexpr float SEND_INSET = 6.0f;
        constexpr float FIELD_RADIUS = 9.0f;
        constexpr float BADGE_H = 16.0f;
        constexpr std::int64_t STAMP_GAP_MS = 5 * 60 * 1000;
        constexpr const char* INVITE_TEXT = "加入一起听";
        constexpr const char* LIST_KEY = "messagesListWidth";
        constexpr float SPLIT_MIN = 220.0f;
        constexpr float SPLIT_MAX = 520.0f;
        constexpr float THREAD_MIN = 360.0f;
        constexpr long long DOUBLE_MS = 400;

        float customListW = 0.0f;
        bool splitLoaded = false;
        bool splitting = false;
        bool splitMoved = false;
        float splitFromX = 0.0f;
        float splitFromW = 0.0f;
        long long splitPressAt = 0;
        constexpr const char* INPUT = "messages#input";

        std::int64_t selected = 0;
        bool focusedLast = false;
        int box = 0;

        struct Layout {
            bool stamp = false;
            std::vector<std::string> title;
            std::vector<std::string> lines;
            bool card = false;
            bool invite = false;
            float bubbleW = 0.0f;
            float bubbleH = 0.0f;
            float height = 0.0f;
        };

        struct View {
            std::int64_t user = 0;
            int revision = -1;
            float width = 0.0f;
            float contentH = 0.0f;
            std::int64_t firstId = 0;
            bool stick = true;
            bool placed = false;
            std::vector<Layout> layouts;
            unsigned fonts = 0;
        };

        View view;

        std::tm localOf(std::int64_t ms) {
            std::time_t seconds = (std::time_t) (ms / 1000);
            std::tm local{};
#if defined(_WIN32)
            localtime_s(&local, &seconds);
#else
            localtime_r(&seconds, &local);
#endif
            return local;
        }

        std::string stampOf(std::int64_t ms, bool brief) {
            if (ms <= 0) {
                return std::string();
            }
            std::tm at = localOf(ms);
            std::tm today = localOf((std::int64_t) std::time(nullptr) * 1000);
            char out[32];
            if (at.tm_year == today.tm_year && at.tm_yday == today.tm_yday) {
                std::snprintf(out, sizeof(out), "%02d:%02d", at.tm_hour, at.tm_min);
            } else if (at.tm_year == today.tm_year) {
                if (brief) {
                    std::snprintf(out, sizeof(out), "%02d-%02d", at.tm_mon + 1, at.tm_mday);
                } else {
                    std::snprintf(out, sizeof(out), "%02d-%02d %02d:%02d", at.tm_mon + 1, at.tm_mday, at.tm_hour,
                                  at.tm_min);
                }
            } else if (brief) {
                std::snprintf(out, sizeof(out), "%04d-%02d-%02d", at.tm_year + 1900, at.tm_mon + 1, at.tm_mday);
            } else {
                std::snprintf(out, sizeof(out), "%04d-%02d-%02d %02d:%02d", at.tm_year + 1900, at.tm_mon + 1,
                              at.tm_mday, at.tm_hour, at.tm_min);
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

        bool hasCard(const Messages::Content& content) {
            if (content.kind == "general" || content.kind == "promotion") {
                return !content.name.empty() || !content.cover.empty();
            }
            return !content.kind.empty() && !content.name.empty();
        }

        std::string cardTitle(const Messages::Content& content) {
            return content.name.empty() ? content.title : content.name;
        }

        Layout layoutOf(const Messages::Message& message, const Messages::Message* previous, float maxW) {
            Layout out;
            out.stamp = previous == nullptr || message.time - previous->time > STAMP_GAP_MS;
            float textRoom = std::max(40.0f, maxW - BUBBLE_PAD * 2.0f);
            const Messages::Content& content = message.content;
            out.card = hasCard(content);
            float widest = 0.0f;
            if (content.kind == "general" && !content.title.empty() && content.title != content.text) {
                out.title = UiFont::wrap(content.title, UiFont::BOLD, UiWidgets::TEXT_CONTROL, textRoom);
                for (const std::string& line : out.title) {
                    widest = std::max(widest, UiFont::width(line, UiFont::BOLD, UiWidgets::TEXT_CONTROL));
                }
            }
            std::string text;
            for (char c : content.text) {
                if (c != '\r') {
                    text += c;
                }
            }
            if (!text.empty()) {
                out.lines = UiFont::wrap(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, textRoom);
                for (const std::string& line : out.lines) {
                    widest = std::max(widest, UiFont::width(line, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
                }
            }
            if (out.lines.empty() && out.title.empty() && !out.card) {
                out.lines.push_back(Messages::preview(content));
                widest = UiFont::width(out.lines.back(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            out.invite = !message.mine && Together::recognizes(content.text);
            if (out.invite) {
                widest = std::max(widest, UiFont::width(INVITE_TEXT, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
            }
            float cardW = out.card ? std::min(CARD_W, textRoom) : 0.0f;
            out.bubbleW = std::max(widest, cardW) + BUBBLE_PAD * 2.0f;
            float textH = (float) (out.title.size() + out.lines.size() + (out.invite ? 1 : 0)) * LINE;
            out.bubbleH = BUBBLE_PAD * 2.0f + textH + (out.card ? CARD_H + (textH > 0.0f ? CARD_GAP : 0.0f) : 0.0f);
            out.height = (out.stamp ? STAMP_H : 0.0f) + std::max(AVATAR, out.bubbleH) + MESSAGE_GAP;
            return out;
        }

        bool joinable(const Messages::Message& message) {
            return !message.mine && message.content.kind == "general" && Together::recognizes(message.content.link);
        }

        bool webLink(const Messages::Content& content) {
            return (content.kind == "general" || content.kind == "promotion") && content.web.rfind("http", 0) == 0 &&
                    content.link.find("listenTogether") == std::string::npos;
        }

        bool opens(const Messages::Message& message) {
            const Messages::Content& content = message.content;
            return joinable(message) || webLink(content) ||
                    (content.resource > 0 && content.kind != "general" && content.kind != "promotion");
        }

        void openResource(const Messages::Content& content) {
            if (content.resource <= 0) {
                return;
            }
            if (content.kind == "song") {
                MusicSearch::Song song;
                song.id = content.resource;
                song.name = content.name;
                song.artists = content.detail;
                song.cover = content.cover;
                song.sourceType = "msg";
                Player::playNow(song);
            } else if (content.kind == "album") {
                MainWindow::showAlbum(content.resource);
            } else if (content.kind == "playlist") {
                MainWindow::showPlaylist(content.resource);
            } else if (content.kind == "mv") {
                MainWindow::showMv(content.resource);
            } else if (content.kind == "program") {
                Podcasts::playProgram(content.resource);
            }
        }

        void avatar(const std::string& url, float x, float y, float size) {
            MusicRows::cover(url, x, y, size, size * 0.5f, Icon::USER);
        }

        void badge(int count, float right, float cy) {
            std::string text = count > 99 ? std::string("99+") : std::to_string(count);
            float w = std::max(BADGE_H, UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL - 1.0f) + 10.0f);
            UiRender::roundRect(right - w, cy - BADGE_H * 0.5f, w, BADGE_H, BADGE_H * 0.5f, UiTheme::danger());
            float textX = right - w * 0.5f - UiFont::inkCenter(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL - 1.0f);
            UiRender::textLine(text, textX, cy - BADGE_H * 0.5f, BADGE_H, 0xFFFFFFFFu, UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL - 1.0f);
        }

        float listWidth(float width) {
            if (!splitLoaded) {
                splitLoaded = true;
                const nlohmann::json& doc = Config::data();
                if (auto it = doc.find(LIST_KEY); it != doc.end() && it->is_number()) {
                    customListW = it->get<float>();
                }
            }
            float wanted = customListW > 0.0f ? customListW : std::clamp(width * 0.34f, LIST_MIN, LIST_MAX);
            float most = std::max(SPLIT_MIN, std::min(SPLIT_MAX, width - PANE_GAP - THREAD_MIN));
            return std::round(std::clamp(wanted, SPLIT_MIN, most));
        }

        void storeSplit() {
            if (customListW > 0.0f) {
                Config::data()[LIST_KEY] = customListW;
            } else {
                Config::data().erase(LIST_KEY);
            }
            Config::save();
        }

        void splitter(float x, float y, float h, float width) {
            bool hovered = NewUi::hit(x, y, PANE_GAP, h);
            if (splitting) {
                if (NewUi::mouseDown) {
                    if (std::fabs(NewUi::mouseX - splitFromX) > 2.0f) {
                        splitMoved = true;
                    }
                    if (splitMoved) {
                        float most = std::max(SPLIT_MIN, std::min(SPLIT_MAX, width - PANE_GAP - THREAD_MIN));
                        customListW = std::clamp(splitFromW + (NewUi::mouseX - splitFromX), SPLIT_MIN, most);
                    }
                } else {
                    splitting = false;
                    if (splitMoved) {
                        splitPressAt = 0;
                        storeSplit();
                        UiSound::request(UiSound::RELEASE);
                    }
                }
            }
            if (NewUi::press(x, y, PANE_GAP, h)) {
                long long at = Ui::millis();
                bool twice = splitPressAt != 0 && at - splitPressAt < DOUBLE_MS;
                splitPressAt = at;
                if (twice) {
                    splitPressAt = 0;
                    splitting = false;
                    splitMoved = false;
                    customListW = 0.0f;
                    storeSplit();
                    UiSound::request(UiSound::TICK);
                } else {
                    splitting = true;
                    splitMoved = false;
                    splitFromX = NewUi::mouseX;
                    splitFromW = listWidth(width);
                    UiSound::request(UiSound::PRESS);
                }
            }
            if (hovered || splitting) {
                UiCursor::resizeEW();
            }
            if (hovered && !splitting) {
                NewUi::tooltipText = "拖动调节宽度，双击恢复默认";
                NewUi::tooltipX = NewUi::mouseX + 12.0f;
                NewUi::tooltipY = NewUi::mouseY + 18.0f;
            }
        }

        void conversations(float x, float y, float w, float bottom) {
            const Messages::Inbox& inbox = Messages::inbox();
            bool footer = inbox.loading || inbox.more || !inbox.problem.empty() || inbox.items.empty();
            float listH = (float) inbox.items.size() * ROW_H;
            float contentH = listH + MusicGrid::footerHeight(footer);
            Page::Scroll scroll("messages#list", y, bottom, contentH, x, w);
            bool blocked = scroll.begin();
            float top = y;
            float cursor = y - scroll.offset;
            for (const Messages::Conversation& item : inbox.items) {
                if (cursor + ROW_H >= top && cursor <= bottom) {
                    bool active = item.user == selected;
                    bool hovered = !blocked && NewUi::hit(x, cursor, w, ROW_H);
                    float lit = UiState::motion("messages#row#" + std::to_string(item.user),
                                                active ? 1.0f : (hovered ? 0.6f : 0.0f), 20.0f);
                    if (lit > 0.001f) {
                        UiRender::roundRect(x, cursor, w, ROW_H, Page::CARD_RADIUS,
                                            UiTheme::overlay(Ui::round(18 * lit)));
                    }
                    avatar(item.avatar, x + ROW_PAD, cursor + (ROW_H - ROW_AVATAR) * 0.5f, ROW_AVATAR);
                    float textX = x + ROW_PAD + ROW_AVATAR + 12.0f;
                    float right = x + w - ROW_PAD;
                    std::string when = stampOf(item.time, true);
                    float whenW = UiFont::width(when, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    float lineY = cursor + 12.0f;
                    UiRender::textLine(when, right - whenW, lineY, 20.0f, UiTheme::textFaint(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                    std::string name = UiFont::fitEnd(item.nickname, UiFont::MEDIUM, UiWidgets::TEXT_BODY,
                                                      std::max(0.0f, right - whenW - 8.0f - textX));
                    UiRender::textLine(name, textX, lineY, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_BODY);
                    float previewRight = right;
                    if (item.unread > 0) {
                        badge(item.unread, right, cursor + 42.0f);
                        previewRight -= 30.0f;
                    }
                    std::string preview = UiFont::fitEnd(flat(item.preview), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                                                         std::max(0.0f, previewRight - textX));
                    UiRender::textLine(preview, textX, cursor + 33.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                    if (hovered) {
                        UiCursor::hand();
                    }
                    if (!blocked && NewUi::click(x, cursor, w, ROW_H) && !active) {
                        UiSound::request(UiSound::TICK);
                        open(item.user);
                    }
                }
                cursor += ROW_H;
            }
            if (MusicGrid::footer("messages#list#status", inbox.problem, inbox.loading || inbox.more,
                                  inbox.items.empty(), "还没有私信", x, x + w, cursor, blocked)) {
                if (inbox.loaded) {
                    Messages::moreInbox();
                } else {
                    Messages::refreshInbox();
                }
            }
            scroll.end();
            if (inbox.more && !inbox.loading && inbox.problem.empty() &&
                scroll.offset + (bottom - top) > contentH - 200.0f) {
                Messages::moreInbox();
            }
        }

        void bubble(const Messages::Message& message, const Layout& layout, float x, float y, bool blocked,
                    const std::string& key) {
            uint32_t fill = message.mine ? UiTheme::accentSoft(48) : UiTheme::surfaceRaised();
            UiRender::roundRect(x, y, layout.bubbleW, layout.bubbleH, BUBBLE_RADIUS, fill);
            float lineY = y + BUBBLE_PAD;
            float textX = x + BUBBLE_PAD;
            UiSelection::paragraph(layout.title, textX, lineY, LINE, UiFont::BOLD, UiWidgets::TEXT_CONTROL,
                                   message.content.title);
            for (const std::string& line : layout.title) {
                UiRender::textLine(line, textX, lineY, LINE, UiTheme::textPrimary(), UiFont::BOLD,
                                   UiWidgets::TEXT_CONTROL);
                lineY += LINE;
            }
            UiSelection::paragraph(layout.lines, textX, lineY, LINE, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                   message.content.text);
            for (const std::string& line : layout.lines) {
                UiRender::textLine(line, textX, lineY, LINE, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                lineY += LINE;
            }
            if (layout.invite) {
                float inviteW = UiFont::width(INVITE_TEXT, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                if (MusicRows::textLink(key + "#together", INVITE_TEXT, textX, lineY, LINE, inviteW + 2.0f,
                                        UiWidgets::TEXT_CONTROL, UiTheme::accentText(), UiTheme::textPrimary(), blocked,
                                        UiFont::MEDIUM)) {
                    Together::join(message.content.text);
                }
                lineY += LINE;
            }
            if (!layout.card) {
                return;
            }
            if (lineY > y + BUBBLE_PAD) {
                lineY += CARD_GAP;
            }
            const Messages::Content& content = message.content;
            float cardW = layout.bubbleW - BUBBLE_PAD * 2.0f;
            MusicSearch::Song song;
            song.id = content.resource;
            auto [missing, locked] = MusicRows::copyrightHint(content.kind == "song" ? &song : nullptr);
            if (locked && !blocked && NewUi::hit(textX, lineY, cardW, CARD_H)) {
                Page::tooltip("无版权", textX, lineY, cardW, CARD_H);
            }
            bool link = !locked && opens(message);
            bool hovered = link && !blocked && NewUi::hit(textX, lineY, cardW, CARD_H);
            float lit = UiState::motion(key + "#card", hovered ? 1.0f : 0.0f, 20.0f);
            UiRender::roundRect(textX, lineY, cardW, CARD_H, 8.0f, UiTheme::overlay(Ui::round(10 + 10 * lit)));
            int glyph = content.kind == "song"   ? Icon::MUSIC
                    : content.kind == "album"    ? Icon::ALBUM
                    : content.kind == "playlist" ? Icon::LIST_MUSIC
                    : content.kind == "program"  ? Icon::MIC
                    : content.kind == "mv"       ? Icon::VIDEO
                                                 : Icon::INFO;
            MusicRows::cover(content.cover, textX + 7.0f, lineY + (CARD_H - CARD_COVER) * 0.5f, CARD_COVER, 6.0f,
                             glyph);
            float infoX = textX + 7.0f + CARD_COVER + 10.0f;
            float room = std::max(0.0f, textX + cardW - 8.0f - infoX);
            auto title =
                    MusicRows::songTitle(cardTitle(content), missing, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            auto ink = locked ? UiTheme::textFaint() : UiTheme::textPrimary();
            auto cardText = link ? UiRender::textLine : UiSelection::textLine;
            if (content.detail.empty()) {
                cardText(title, infoX, lineY, CARD_H, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, 0.0f);
            } else {
                cardText(title, infoX, lineY + 7.0f, 20.0f, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, 0.0f);
                cardText(UiFont::fitEnd(flat(content.detail), UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), infoX,
                         lineY + 27.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL, 0.0f);
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (link && !blocked && NewUi::click(textX, lineY, cardW, CARD_H)) {
                UiSound::request(UiSound::TICK);
                if (joinable(message)) {
                    Together::join(content.link);
                } else if (webLink(content)) {
                    NewUi::openLink(content.web);
                } else {
                    openResource(content);
                }
            }
        }

        void composer(const Messages::Thread& thread, float x, float y, float w, bool blocked) {
            bool focused = UiInput::isFocused(INPUT);
            bool hovered = !blocked && NewUi::hit(x, y, w, COMPOSER_H);
            UiRender::roundRect(x, y, w, COMPOSER_H, FIELD_RADIUS, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, COMPOSER_H, FIELD_RADIUS, UiTheme::accent());
            } else if (hovered) {
                UiRender::outline(x, y, w, COMPOSER_H, FIELD_RADIUS, UiTheme::border(UiTheme::outlineSoft()));
            }
            std::string text = UiInput::get(INPUT);
            bool ready = !thread.sending && !Ui::trim(text).empty();
            const std::string label = thread.sending ? "发送中" : "发送";
            float buttonW = std::max(Page::buttonWidth("发送中"), 64.0f);
            float buttonX = x + w - SEND_INSET - buttonW;
            float textX = x + 12.0f;
            float room = std::max(20.0f, buttonX - 8.0f - textX);
            InputWidget field(INPUT);
            field.area(textX, room, UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(Messages::MAX_LENGTH)
                    .hint("发送私信")
                    .bounds(x, y, buttonX - x - 4.0f, COMPOSER_H)
                    .block(blocked);
            field.paint();
            float savedAlpha = UiRender::alphaMul;
            if (!ready) {
                UiRender::alphaMul = savedAlpha * 0.45f;
            }
            bool pressed = Page::button("messages#send", label, buttonX, y + (COMPOSER_H - SEND_H) * 0.5f, buttonW,
                                        true, blocked || !ready, 0, SEND_H);
            UiRender::alphaMul = savedAlpha;
            bool entered = focusedLast &&
                    (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
            if ((pressed || entered) && ready) {
                std::string content = Ui::trim(text);
                view.stick = true;
                Messages::send(thread.user, content, [](bool ok) {
                    if (ok) {
                        UiInput::set(INPUT, "");
                    }
                });
            }
            focusedLast = UiInput::isFocused(INPUT);
        }

        void relayout(const Messages::Thread& thread, float bubbleMax) {
            view.layouts.clear();
            view.contentH = thread.more ? MORE_H : 0.0f;
            for (size_t i = 0; i < thread.messages.size(); i++) {
                const Messages::Message* previous = i == 0 ? nullptr : &thread.messages[i - 1];
                view.layouts.push_back(layoutOf(thread.messages[i], previous, bubbleMax));
                view.contentH += view.layouts.back().height;
            }
        }

        void conversation(float x, float y, float w, float h) {
            UiRender::roundRect(x, y, w, h, PANE_RADIUS, UiTheme::surface());
            UiRender::outline(x, y, w, h, PANE_RADIUS, UiTheme::border(UiTheme::outlineSoft()));
            if (selected <= 0) {
                const std::string hint = "选择一个对话开始聊天";
                float hintW = UiFont::width(hint, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(hint, x + (w - hintW) * 0.5f, y, h, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                return;
            }
            const Messages::Thread& thread = Messages::thread(selected);
            float headX = x + INNER;
            float headCy = y + HEAD_H * 0.5f;
            avatar(thread.avatar, headX, headCy - HEAD_AVATAR * 0.5f, HEAD_AVATAR);
            float nameX = headX + HEAD_AVATAR + 10.0f;
            if (MusicRows::textLink("messages#head", thread.nickname, nameX, y, HEAD_H,
                                    std::max(0.0f, x + w - INNER - nameX), UiWidgets::TEXT_BODY, UiTheme::textPrimary(),
                                    UiTheme::accentText(), false, UiFont::MEDIUM)) {
                MainWindow::showUser(thread.user);
            }
            UiRender::hLine(x + 1.0f, x + w - 1.0f, y + HEAD_H, UiTheme::divider());
            float composerY = y + h - COMPOSER_PAD - COMPOSER_H;
            float areaTop = y + HEAD_H + 1.0f;
            float areaBottom = composerY - COMPOSER_PAD;
            float innerX = x + INNER;
            float innerW = std::max(80.0f, w - INNER * 2.0f);
            float bubbleMax = std::max(120.0f, std::min(460.0f, (innerW - AVATAR - AVATAR_GAP) * 0.72f));
            std::string key = "messages#thread#" + std::to_string(thread.user);
            std::int64_t firstId = thread.messages.empty() ? 0 : thread.messages.front().id;
            if (view.user != thread.user) {
                view = View();
                view.user = thread.user;
            }
            if (view.revision != thread.revision || view.width != bubbleMax || view.fonts != UiFont::generation() ||
                view.layouts.size() != thread.messages.size()) {
                float oldH = view.contentH;
                bool prepended = view.revision >= 0 && view.firstId != 0 && firstId != view.firstId;
                relayout(thread, bubbleMax);
                float pad = 16.0f;
                float viewH = areaBottom - areaTop;
                float maxScroll = std::max(0.0f, view.contentH + pad - viewH);
                if (prepended) {
                    float target = std::clamp(Page::scrollOffset(key) + (view.contentH - oldH), 0.0f, maxScroll);
                    Page::jumpTo(key, target);
                } else if (!view.placed) {
                    Page::jumpTo(key, maxScroll);
                    view.placed = !thread.messages.empty();
                } else if (view.stick) {
                    Page::scrollTo(key, maxScroll);
                }
                view.revision = thread.revision;
                view.width = bubbleMax;
                view.fonts = UiFont::generation();
                view.firstId = firstId;
            }
            float contentH = view.contentH + 16.0f;
            if (!thread.loaded) {
                if (!thread.problem.empty()) {
                    if (MusicGrid::footer("messages#thread#status", thread.problem, false, false, std::string(), innerX,
                                          innerX + innerW,
                                          areaTop + (areaBottom - areaTop - MusicGrid::STATUS_H) * 0.5f, false)) {
                        Messages::open(thread.user, thread.nickname, thread.avatar);
                    }
                } else {
                    Page::spinner(x + w * 0.5f, (areaTop + areaBottom) * 0.5f, 9.0f, UiTheme::accent());
                }
            } else {
                Page::Scroll scroll(key, areaTop, areaBottom, contentH, innerX, innerW);
                bool blocked = scroll.begin();
                float cursor = areaTop - scroll.offset + 8.0f;
                if (thread.more) {
                    if (cursor + MORE_H > areaTop && cursor < areaBottom) {
                        if (thread.loading) {
                            Page::spinner(innerX + innerW * 0.5f, cursor + MORE_H * 0.5f, 7.0f, UiTheme::accent());
                        } else {
                            const std::string more = "查看更早的消息";
                            float moreW = UiFont::width(more, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                            if (MusicRows::textLink("messages#older", more, innerX + (innerW - moreW) * 0.5f, cursor,
                                                    MORE_H, moreW + 2.0f, UiWidgets::TEXT_SMALL, UiTheme::accentText(),
                                                    UiTheme::textPrimary(), blocked, UiFont::MEDIUM)) {
                                Messages::older(thread.user);
                            }
                        }
                    }
                    cursor += MORE_H;
                }
                for (size_t i = 0; i < thread.messages.size() && i < view.layouts.size(); i++) {
                    const Messages::Message& message = thread.messages[i];
                    const Layout& layout = view.layouts[i];
                    if (cursor + layout.height >= areaTop && cursor <= areaBottom) {
                        float rowY = cursor;
                        if (layout.stamp) {
                            std::string stamp = stampOf(message.time, false);
                            float stampW = UiFont::width(stamp, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                            UiSelection::textLine(stamp, innerX + (innerW - stampW) * 0.5f, rowY, STAMP_H,
                                               UiTheme::textFaint(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                            rowY += STAMP_H;
                        }
                        std::string id = "messages#msg#" + std::to_string(message.id);
                        if (message.mine) {
                            float avatarX = innerX + innerW - AVATAR;
                            avatar(Account::profile().avatar, avatarX, rowY, AVATAR);
                            bubble(message, layout, avatarX - AVATAR_GAP - layout.bubbleW, rowY, blocked, id);
                        } else {
                            avatar(thread.avatar, innerX, rowY, AVATAR);
                            bool overAvatar = !blocked && NewUi::hit(innerX, rowY, AVATAR, AVATAR);
                            if (overAvatar) {
                                UiCursor::hand();
                            }
                            if (overAvatar && NewUi::click(innerX, rowY, AVATAR, AVATAR)) {
                                MainWindow::showUser(thread.user);
                            }
                            bubble(message, layout, innerX + AVATAR + AVATAR_GAP, rowY, blocked, id);
                        }
                    }
                    cursor += layout.height;
                }
                scroll.end();
                float maxScroll = std::max(0.0f, contentH - (areaBottom - areaTop));
                view.stick = scroll.offset >= maxScroll - 48.0f;
                if (thread.more && !thread.loading && thread.problem.empty() && scroll.offset < 4.0f &&
                    maxScroll > 0.5f) {
                    Messages::older(thread.user);
                }
            }
            composer(thread, x + COMPOSER_PAD, composerY, w - COMPOSER_PAD * 2.0f, false);
        }
    }

    void open(std::int64_t user) {
        if (user <= 0) {
            return;
        }
        std::string nickname;
        std::string picture;
        for (const Messages::Conversation& item : Messages::inbox().items) {
            if (item.user == user) {
                nickname = item.nickname;
                picture = item.avatar;
            }
        }
        if (selected != user) {
            UiInput::set(INPUT, "");
        }
        box = 0;
        selected = user;
        view = View();
        Messages::open(user, nickname, picture);
    }

    std::int64_t active() {
        return selected;
    }

    void draw() {
        float left = Page::left();
        float right = Page::right();
        float width = right - left;
        float top = Page::top();
        float bottom = MainWindow::contentBottom() - MainWindow::contentInset() - 12.0f;
        UiRender::textLine("消息", left, top, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        float paneTop = top + TITLE_H + TITLE_GAP;
        float paneH = std::max(120.0f, bottom - paneTop);
        const Messages::Counts& counts = Messages::counts();
        std::vector<Segments::Item> tabs = {{0, "私信", Icon::MESSAGE, (size_t) counts.messages},
                                            {1, "评论", Icon::COMMENTS, (size_t) counts.comments},
                                            {2, "提及我", Icon::AT_SIGN, (size_t) counts.mentions},
                                            {3, "通知", Icon::BELL, (size_t) counts.notices}};
        float tabsX = left + UiFont::width("消息", UiFont::BOLD, TITLE_SIZE) + 20.0f;
        int picked = Segments::draw("messages", box, tabs, tabsX, top + (TITLE_H - Segments::HEIGHT) * 0.5f, false,
                                    std::max(0.0f, right - tabsX));
        if (picked != box) {
            box = picked;
            if (box > 0 && tabs[(size_t) box].count > 0) {
                Messages::refreshFeed((Messages::Box) (box - 1));
            }
        }
        if (box > 0) {
            NoticeFeed::draw((Messages::Box) (box - 1), left, paneTop, width, paneTop + paneH);
            return;
        }
        float listW = listWidth(width);
        splitter(left + listW, paneTop, paneH, width);
        listW = listWidth(width);
        conversations(left, paneTop, listW, paneTop + paneH);
        float threadX = left + listW + PANE_GAP;
        conversation(threadX, paneTop, std::max(160.0f, right - threadX), paneH);
    }
}
