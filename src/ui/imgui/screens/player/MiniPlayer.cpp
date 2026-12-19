#include "ui/imgui/screens/player/MiniPlayer.h"

#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace MiniPlayer {

    namespace {
        constexpr float PAD = 10.0f;
        constexpr float COVER = 44.0f;
        constexpr float COVER_RADIUS = 6.0f;
        constexpr float SIDE = 32.0f;
        constexpr float ICON = 15.0f;
        constexpr float PLAY = 17.0f;
        constexpr float STEP = 38.0f;
        constexpr float HIT = 30.0f;
        constexpr float SMALL = 12.0f;
        constexpr float ROW_H = 40.0f;
        constexpr float LINE = 2.0f;
        constexpr float LINE_HOVER = 4.0f;
        constexpr float PROGRESS_HIT = 10.0f;
        constexpr float FADE_W = 12.0f;
        constexpr double DOUBLE_CLICK = 0.35;
        constexpr double LYRIC_TRANS_SEC = 0.28;

        struct LyricSnapshot {
            std::int64_t songId = 0;
            unsigned revision = 0;
            int lineIndex = -1;
            std::string primary;
            std::string translation;
            float primaryShift = 0.0f;
            float translationShift = 0.0f;
            bool primaryOverflowLeft = false;
            bool primaryOverflowRight = false;
            bool transOverflowLeft = false;
            bool transOverflowRight = false;
        };

        bool on = false;
        bool listed = false;
        bool changed = false;
        bool center = false;
        bool progressDragging = false;
        float progressValue = 0.0f;
        float progressHoverFrac = 0.0f;
        int lyricsState = -1;
        int hideTaskbarState = -1;
        bool hideTaskbarSupported = true;
        float offset = 0.0f;
        float smooth = 0.0f;
        size_t lastRow = (size_t) -1;
        double lastClick = 0.0;
        double lyricSwitchAt = -10.0;
        LyricSnapshot currentLyric;
        LyricSnapshot prevLyric;
        std::vector<MainWindow::Rect> controls;

        void claim(float cx, float cy, float size) {
            controls.push_back({cx - size * 0.5f, cy - size * 0.5f, size, size});
        }

        void toggleList() {
            listed = !listed;
            changed = true;
            center = listed;
        }

        void textBlock(const MusicSearch::Song* song, float x, float room, float alpha) {
            if (alpha <= 0.001f) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;
            std::string title = song != nullptr ? song->name : std::string("B Music");
            std::string artists = song != nullptr ? song->artists : std::string("没有正在播放的歌曲");
            bool locked = song && Player::copyrightLocked(*song);
            title = MusicRows::songTitle(title, locked, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            UiRender::textLine(title, x, 12.0f, 20.0f, locked ? UiTheme::textFaint() : UiTheme::textPrimary(),
                               UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            UiRender::textLine(UiFont::fitEnd(artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), x, 33.0f, 18.0f,
                               UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::alphaMul = saved;
        }

        float lyricScrollOffset(const std::string& text, float fontSize, float room, int nowMs, int startMs, int spanMs,
                                bool& scrolling, bool& overflowLeft, bool& overflowRight) {
            float textW = UiFont::width(text, UiFont::MEDIUM, fontSize);
            if (textW <= room || room <= 1.0f) {
                overflowLeft = false;
                overflowRight = false;
                return 0.0f;
            }
            float overflow = textW - room;
            double dur = spanMs > 0 ? (double) spanMs : std::max(2500.0, (double) overflow / 40.0 * 1000.0);
            float p = std::clamp((float) ((nowMs - startMs) / std::max(dur, 1000.0)), 0.0f, 1.0f);
            float t = std::clamp((p - 0.15f) / 0.70f, 0.0f, 1.0f);
            if (Player::state() == Player::State::Playing && p > 0.12f && p < 0.88f) {
                scrolling = true;
            }
            float shift = overflow * t;
            overflowLeft = shift > 1.0f;
            overflowRight = overflow - shift > 1.0f;
            return shift;
        }

        void drawLyricEntry(const std::string& primary, const std::string& trans, float primaryShift, float transShift,
                            float x, float dy, float entryAlpha) {
            if (entryAlpha <= 0.001f) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * entryAlpha;
            if (!trans.empty()) {
                UiRender::textLine(primary, x - primaryShift, 12.0f + dy, 20.0f, UiTheme::textPrimary(),
                                   UiFont::MEDIUM, UiWidgets::TEXT_BODY);
                UiRender::textLine(trans, x - transShift, 33.0f + dy, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            } else {
                UiRender::textLine(primary, x - primaryShift, dy, BAR - LINE, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_BODY);
            }
            UiRender::alphaMul = saved;
        }

        void infoBlock(const MusicSearch::Song* song, float x, float room, float alpha) {
            if (room <= 0.0f) {
                return;
            }
            if (!showLyrics() || song == nullptr || Lyrics::state() != Lyrics::State::Ready ||
                Lyrics::song() != song->id || !Lyrics::synced()) {
                currentLyric.lineIndex = -1;
                prevLyric.lineIndex = -1;
                textBlock(song, x, room, alpha);
                return;
            }
            const std::vector<Lyrics::Line>& lines = Lyrics::lines();
            if (lines.empty()) {
                currentLyric.lineIndex = -1;
                prevLyric.lineIndex = -1;
                textBlock(song, x, room, alpha);
                return;
            }
            if (Player::state() == Player::State::Playing) {
                UiState::keepLive();
            }
            int nowMs = (int) std::floor(Player::position() * 1000.0);
            int activeIdx = -1;
            for (int i = 0; i < (int) lines.size(); i++) {
                if (lines[(size_t) i].credit) {
                    continue;
                }
                if (lines[(size_t) i].start <= nowMs) {
                    activeIdx = i;
                } else {
                    break;
                }
            }
            if (activeIdx < 0 || lines[(size_t) activeIdx].interlude || lines[(size_t) activeIdx].text.empty()) {
                currentLyric.lineIndex = -1;
                prevLyric.lineIndex = -1;
                textBlock(song, x, room, alpha);
                return;
            }
            const Lyrics::Line& line = lines[(size_t) activeIdx];
            bool showTrans = Json::boolean(Config::data(), "lyricTranslation", true);
            std::string trans = showTrans ? line.translation : std::string();
            int spanMs = line.duration;
            if (spanMs <= 0) {
                for (size_t j = (size_t) activeIdx + 1; j < lines.size(); j++) {
                    if (!lines[j].credit) {
                        spanMs = lines[j].start - line.start;
                        break;
                    }
                }
            }
            bool scrolling = false;
            bool primaryLeft = false;
            bool primaryRight = false;
            bool transLeft = false;
            bool transRight = false;
            float primaryShift = lyricScrollOffset(line.text, UiWidgets::TEXT_BODY, room, nowMs, line.start, spanMs,
                                                   scrolling, primaryLeft, primaryRight);
            float transShift = trans.empty()
                    ? 0.0f
                    : lyricScrollOffset(trans, UiWidgets::TEXT_SMALL, room, nowMs, line.start, spanMs, scrolling,
                                        transLeft, transRight);
            std::int64_t songId = Lyrics::song();
            unsigned rev = Lyrics::revision();
            double nowTime = ImGui::GetTime();
            if (currentLyric.lineIndex != activeIdx || currentLyric.songId != songId || currentLyric.revision != rev) {
                if (currentLyric.lineIndex >= 0 && currentLyric.songId == songId && currentLyric.revision == rev) {
                    prevLyric = currentLyric;
                    lyricSwitchAt = nowTime;
                } else {
                    prevLyric.lineIndex = -1;
                }
                currentLyric.songId = songId;
                currentLyric.revision = rev;
                currentLyric.lineIndex = activeIdx;
            }
            currentLyric.primary = line.text;
            currentLyric.translation = trans;
            currentLyric.primaryShift = primaryShift;
            currentLyric.translationShift = transShift;
            currentLyric.primaryOverflowLeft = primaryLeft;
            currentLyric.primaryOverflowRight = primaryRight;
            currentLyric.transOverflowLeft = transLeft;
            currentLyric.transOverflowRight = transRight;

            float transT = prevLyric.lineIndex >= 0
                    ? std::clamp((float) ((nowTime - lyricSwitchAt) / LYRIC_TRANS_SEC), 0.0f, 1.0f)
                    : 1.0f;
            float ease = 1.0f - std::pow(1.0f - transT, 3.0f);
            if (transT >= 1.0f) {
                prevLyric.lineIndex = -1;
            }
            if (alpha <= 0.001f) {
                return;
            }
            if (scrolling || transT < 1.0f) {
                UiState::keepLive();
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;
            UiRender::scissor(x, 0.0f, room, BAR - LINE);
            float fadeW = std::min(FADE_W, room * 0.2f);
            uint32_t opaque = UiTheme::shell();
            uint32_t clear = opaque & 0x00FFFFFFu;
            auto drawBandFade = [&](float fy, float fh, bool left, bool right) {
                if (fadeW <= 1.0f || fh <= 0.0f) {
                    return;
                }
                if (left) {
                    UiRender::gradientH(x, fy, fadeW, fh, opaque, clear);
                }
                if (right) {
                    UiRender::gradientH(x + room - fadeW, fy, fadeW, fh, clear, opaque);
                }
            };
            auto drawEntryFade = [&](const LyricSnapshot& entry, float dy, float entryAlpha) {
                if (entryAlpha <= 0.001f) {
                    return;
                }
                if (!entry.translation.empty()) {
                    drawBandFade(11.0f + dy, 21.0f, entry.primaryOverflowLeft, entry.primaryOverflowRight);
                    drawBandFade(32.5f + dy, 19.5f, entry.transOverflowLeft, entry.transOverflowRight);
                } else {
                    float fy = prevLyric.lineIndex >= 0 ? 19.0f + dy : 0.0f;
                    float fh = prevLyric.lineIndex >= 0 ? 24.0f : BAR - LINE;
                    drawBandFade(fy, fh, entry.primaryOverflowLeft, entry.primaryOverflowRight);
                }
            };
            if (prevLyric.lineIndex >= 0) {
                drawLyricEntry(prevLyric.primary, prevLyric.translation, prevLyric.primaryShift,
                               prevLyric.translationShift, x, -14.0f * ease, 1.0f - ease);
                drawEntryFade(prevLyric, -14.0f * ease, 1.0f - ease);
            }
            float curDy = prevLyric.lineIndex >= 0 ? 14.0f * (1.0f - ease) : 0.0f;
            float curAlpha = prevLyric.lineIndex >= 0 ? ease : 1.0f;
            drawLyricEntry(currentLyric.primary, currentLyric.translation, currentLyric.primaryShift,
                           currentLyric.translationShift, x, curDy, curAlpha);
            drawEntryFade(currentLyric, curDy, curAlpha);
            UiRender::unscissor();
            UiRender::alphaMul = saved;
        }

        void buttons(const MusicSearch::Song* song, float left, float right, float alpha, bool blocked) {
            if (alpha <= 0.001f) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;
            float cy = BAR * 0.5f;
            float cx = (left + right) * 0.5f;
            uint32_t rest = UiTheme::textSecondary();
            uint32_t hover = UiTheme::textPrimary();
            bool idle = song == nullptr;
            float heartX = cx - STEP * 2.0f;
            claim(heartX, cy, HIT);
            bool liked = song != nullptr && Library::likes(song->id);
            if (song != nullptr && song->id > 0) {
                if (MusicRows::heartButton("mini#like", liked, heartX, cy, ICON, blocked)) {
                    if (!Account::signedIn()) {
                        leave();
                        LoginDialog::open();
                    } else {
                        Library::like(song->id, !liked, song->name);
                    }
                }
            } else {
                SvgIcon::draw(SvgIcon::Shape::Heart, heartX, cy, ICON, UiTheme::textFaint());
            }
            claim(cx - STEP, cy, HIT);
            if (MusicRows::shapeButton("mini#previous", (int) SvgIcon::Shape::Previous, "上一首", cx - STEP, cy, ICON,
                                       rest, hover, blocked || idle)) {
                MainWindow::skip(false);
            }
            claim(cx, cy, HIT);
            if (Player::waiting()) {
                Page::spinner(cx, cy, 7.0f, rest);
            } else if (MusicRows::morphButton("mini#play", Player::state() == Player::State::Playing, cx, cy, PLAY,
                                              hover, hover, blocked)) {
                MainWindow::togglePlayback();
            }
            claim(cx + STEP, cy, HIT);
            if (MusicRows::shapeButton("mini#next", (int) SvgIcon::Shape::Next, "下一首", cx + STEP, cy, ICON, rest,
                                       hover, blocked || idle)) {
                MainWindow::skip(true);
            }
            claim(cx + STEP * 2.0f, cy, HIT);
            if (MusicRows::shapeButton("mini#list", (int) SvgIcon::Shape::ListMusic,
                                       listed ? "收起播放列表" : "播放列表", cx + STEP * 2.0f, cy, ICON,
                                       listed ? hover : rest, hover, blocked)) {
                toggleList();
            }
            UiRender::alphaMul = saved;
        }

        void side(float w, bool blocked) {
            float cx = w - SIDE * 0.5f - 2.0f;
            float closeY = 17.0f;
            float backY = 41.0f;
            claim(cx, closeY, 24.0f);
            claim(cx, backY, 24.0f);
            if (MusicRows::glyphButton("mini#close", Icon::CLOSE, "关闭", cx, closeY, SMALL, UiTheme::textMuted(),
                                       UiTheme::textPrimary(), true, blocked)) {
                MainWindow::closeRequested = true;
            }
            if (MusicRows::glyphButton("mini#restore", Icon::MAXIMIZE_2, "返回完整模式", cx, backY, SMALL,
                                       UiTheme::textMuted(), UiTheme::textPrimary(), true, blocked)) {
                leave();
            }
        }

        void cover(const MusicSearch::Song* song, bool blocked) {
            float y = (BAR - COVER) * 0.5f;
            MusicRows::cover(song != nullptr ? song->cover : std::string(), PAD, y, COVER, COVER_RADIUS, Icon::MUSIC);
            controls.push_back({PAD, y, COVER, COVER});
            if (song != nullptr && !blocked && NewUi::hooks.openMenu && NewUi::hit(PAD, y, COVER, COVER) &&
                NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(*song, 0, NewUi::mouseX, NewUi::mouseY);
            }
        }

        void progress(float w, float radius, bool blocked) {
            float hitY = BAR - PROGRESS_HIT;
            float hitH = listed ? PROGRESS_HIT + 2.0f : PROGRESS_HIT;
            controls.push_back({0.0f, hitY, w, hitH});
            double total = Player::duration();
            bool usable = total > 0.0 && !blocked;
            bool hovered = usable && NewUi::hit(0.0f, hitY, w, hitH);
            if (usable && NewUi::press(0.0f, hitY, w, hitH)) {
                progressDragging = true;
            }
            bool released = false;
            if (progressDragging) {
                if (total <= 0.0) {
                    progressDragging = false;
                } else {
                    progressValue = std::clamp(NewUi::mouseX / std::max(w, 1.0f), 0.0f, 1.0f);
                    if (!NewUi::mouseDown) {
                        progressDragging = false;
                        released = true;
                    }
                }
            }
            float done = (progressDragging || released)
                    ? progressValue
                    : (total > 0.0 ? std::clamp((float) (Player::position() / total), 0.0f, 1.0f) : 0.0f);
            float lit = UiState::motion("mini#progress#lit", hovered || progressDragging ? 1.0f : 0.0f, 18.0f);
            float thickness = LINE + (LINE_HOVER - LINE) * lit;
            float barTop = BAR - thickness;
            auto fill = [&](float frac, uint32_t color) {
                frac = std::clamp(frac, 0.0f, 1.0f);
                if (frac <= 0.0f) {
                    return;
                }
                if (!listed) {
                    UiRender::scissor(0.0f, barTop, w * frac, thickness);
                    UiRender::roundRect(0.0f, 0.0f, w, BAR, radius, color);
                    UiRender::unscissor();
                } else {
                    UiRender::rect(0.0f, barTop, w * frac, thickness, color);
                }
            };
            fill(1.0f, UiTheme::overlay(22));
            fill(Player::buffered(), UiTheme::overlay(42));
            fill(done, UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit));
            if (hovered || progressDragging) {
                UiCursor::hand();
            }
            if (progressDragging) {
                progressHoverFrac = progressValue;
            } else if (hovered) {
                progressHoverFrac = std::clamp(NewUi::mouseX / std::max(w, 1.0f), 0.0f, 1.0f);
            }
            if (released && total > 0.0) {
                Player::seek((double) progressValue * total);
            }
            if (total > 0.0 && lit > 0.01f) {
                float pointerFrac = progressHoverFrac;
                std::string label = PlayerBar::clock((double) pointerFrac * total) + " / " + PlayerBar::clock(total);
                float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
                float bubbleW = labelW + 14.0f;
                float bubbleH = 20.0f;
                float bubbleX = std::clamp(pointerFrac * w - bubbleW * 0.5f, 6.0f, std::max(6.0f, w - bubbleW - 6.0f));
                float bubbleY = barTop - bubbleH - 4.0f;
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * lit;
                UiRender::roundRect(bubbleX, bubbleY, bubbleW, bubbleH, 6.0f, UiTheme::surfaceRaised());
                UiRender::outline(bubbleX, bubbleY, bubbleW, bubbleH, 6.0f, UiTheme::border(UiTheme::outlineSoft()));
                UiRender::textLine(label, bubbleX + 7.0f, bubbleY, bubbleH, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
                UiRender::alphaMul = saved;
            }
        }

        bool row(size_t place, size_t index, const MusicSearch::Song& song, float y, float w, float top, float bottom) {
            bool hovered =
                    NewUi::hit(6.0f, std::max(y, top), w - 12.0f, std::min(y + ROW_H, bottom) - std::max(y, top)) &&
                    y + ROW_H > top && y < bottom;
            float lit = UiState::motion("mini#row#" + std::to_string(song.id) + "#" + std::to_string(index),
                                        hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(6.0f, y + 2.0f, w - 12.0f, ROW_H - 4.0f, 8.0f,
                                    UiTheme::overlay(Ui::round(14 * lit)));
            }
            bool current = index == Player::index();
            float cy = y + ROW_H * 0.5f;
            if (hovered) {
                if (MusicRows::glyphButton("mini#play#" + std::to_string(index), Icon::PLAY, "播放", 26.0f, cy,
                                           12.0f, UiTheme::textMuted(), UiTheme::textPrimary(), true, false)) {
                    Player::jump(index);
                    return true;
                }
            } else if (current) {
                UiWidgets::icon(Ui::glyph(Icon::VOLUME), 26.0f, cy, UiTheme::textPrimary(), 10.0f);
            } else {
                std::string number = std::to_string(place + 1);
                float numberW = UiFont::width(number, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
                UiRender::textLine(number, 26.0f - numberW * 0.5f, y, ROW_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
            }
            float textX = 46.0f;
            std::string length = MusicRows::clock(song.durationMs);
            float lengthW = UiFont::width(length, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
            float room = std::max(0.0f, w - 16.0f - lengthW - 12.0f - textX);
            bool locked = Player::copyrightLocked(song);
            int font = current ? UiFont::BOLD : UiFont::MEDIUM;
            auto name = MusicRows::songTitle(song.name, locked, font, UiWidgets::TEXT_CONTROL, room);
            float nameW = UiFont::width(name, font, UiWidgets::TEXT_CONTROL);
            UiRender::textLine(name, textX, y, ROW_H, locked ? UiTheme::textFaint() : UiTheme::textPrimary(), font,
                               UiWidgets::TEXT_CONTROL);
            float artistRoom = room - nameW - 8.0f;
            if (artistRoom > 24.0f && !song.artists.empty()) {
                UiRender::textLine(UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, artistRoom),
                                   textX + nameW + 8.0f, y, ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            UiRender::textLine(length, w - 16.0f - lengthW, y, ROW_H, UiTheme::textFaint(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CAPTION);
            if (hovered && NewUi::hooks.openMenu && NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(song, 0, NewUi::mouseX, NewUi::mouseY);
            }
            if (hovered && NewUi::click(6.0f, y, w - 12.0f, ROW_H)) {
                double now = ImGui::GetTime();
                bool twice = lastRow == index && now - lastClick < DOUBLE_CLICK;
                lastRow = twice ? (size_t) -1 : index;
                lastClick = now;
                if (twice) {
                    UiSound::request(UiSound::TICK);
                    Player::jump(index);
                    return true;
                }
            }
            return false;
        }

        void list(float w, float h) {
            float top = BAR + 4.0f;
            float bottom = h - 6.0f;
            if (bottom <= top) {
                return;
            }
            const std::vector<MusicSearch::Song>& songs = Player::queue();
            float view = bottom - top;
            float maxOffset = std::max(0.0f, (float) songs.size() * ROW_H - view);
            if (center) {
                center = false;
                offset = std::clamp((float) Player::place() * ROW_H - view * 0.5f + ROW_H * 0.5f, 0.0f, maxOffset);
                smooth = offset;
            }
            if (NewUi::hit(0.0f, top, w, view) && NewUi::wheel() != 0.0f) {
                offset -= NewUi::wheel() * ROW_H * 2.0f;
            }
            offset = std::clamp(offset, 0.0f, maxOffset);
            smooth = UiRender::snapLayout(UiRender::approach(smooth, offset, 18.0f));
            if (songs.empty()) {
                const char* empty = "播放列表是空的";
                float textW = UiFont::width(empty, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(empty, (w - textW) * 0.5f, top, view, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                return;
            }
            UiRender::scissor(0.0f, top, w, view);
            size_t first = (size_t) std::max(0.0f, std::floor(smooth / ROW_H));
            for (size_t i = first; i < songs.size(); i++) {
                float y = top - smooth + (float) i * ROW_H;
                if (y > bottom) {
                    break;
                }
                size_t index = Player::slot(i);
                if (index >= songs.size() || row(i, index, songs[index], y, w, top, bottom)) {
                    break;
                }
            }
            UiRender::unscissor();
        }
    }

    bool active() {
        return on;
    }

    void enter() {
        if (on) {
            return;
        }
        on = true;
        listed = false;
        changed = true;
        progressDragging = false;
        progressHoverFrac = 0.0f;
        currentLyric = {};
        prevLyric = {};
        Notifications::clearNonFailed();
        QueuePanel::close();
        VolumePopup::close();
        PlayerBar::closeOverflow();
        NewUi::closeMenu();
    }

    void leave() {
        if (!on) {
            return;
        }
        on = false;
        changed = true;
        progressDragging = false;
        progressHoverFrac = 0.0f;
        NewUi::closeMenu();
    }

    float height() {
        return listed ? BAR + LIST : BAR;
    }

    void refresh() {
        changed = true;
    }

    bool takeChange() {
        bool was = changed;
        changed = false;
        return was;
    }

    bool isDragArea(float x, float y) {
        if (!on || progressDragging || NewUi::popupOpen || !UiOverlays::isEmpty() || UiOverlays::blocks(x, y) ||
            y < 0.0f || y >= BAR) {
            return false;
        }
        for (const MainWindow::Rect& rect : controls) {
            if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
                return false;
            }
        }
        return true;
    }

    void draw(float w, float h, float radius) {
        controls.clear();
        UiRender::roundRect(0.0f, 0.0f, w, h, radius, UiTheme::shell());
        const MusicSearch::Song* song = Player::current();
        bool blocked = !UiOverlays::isEmpty();
        bool over = !blocked && NewUi::hit(0.0f, 0.0f, w, BAR);
        float reveal = UiState::motion("mini#reveal", over ? 1.0f : 0.0f, 14.0f);
        cover(song, blocked);
        float textX = PAD + COVER + 12.0f;
        float right = w - SIDE - 4.0f;
        infoBlock(song, textX, std::max(0.0f, right - textX), 1.0f - reveal);
        buttons(song, textX, right, reveal, blocked || reveal < 0.5f);
        side(w, blocked);
        progress(w, radius, blocked);
        if (listed) {
            list(w, h);
        }
        if (UiInput::focused.empty() && UiOverlays::isEmpty() && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt &&
            ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
            MainWindow::togglePlayback();
        }
        if (UiOverlays::isEmpty() && NewUi::takeEscape() && listed) {
            toggleList();
        }
    }

    bool showLyrics() {
        if (lyricsState < 0) {
            lyricsState = Json::boolean(Config::data(), "miniPlayerLyrics", true) ? 1 : 0;
        }
        return lyricsState == 1;
    }

    void setShowLyrics(bool value) {
        lyricsState = value ? 1 : 0;
        Config::data()["miniPlayerLyrics"] = value;
        Config::save();
    }

    bool hideFromTaskbar() {
        if (hideTaskbarState < 0) {
            hideTaskbarState = Json::boolean(Config::data(), "miniPlayerHideTaskbar", true) ? 1 : 0;
        }
        return hideTaskbarState == 1;
    }

    void setHideFromTaskbar(bool value) {
        int next = value ? 1 : 0;
        int was = hideFromTaskbar() ? 1 : 0;
        hideTaskbarState = next;
        Config::data()["miniPlayerHideTaskbar"] = value;
        Config::save();
        if (on && next != was) {
            changed = true;
        }
    }

    bool canHideFromTaskbar() {
        return hideTaskbarSupported;
    }

    void setCanHideFromTaskbar(bool supported) {
        hideTaskbarSupported = supported;
    }
}
