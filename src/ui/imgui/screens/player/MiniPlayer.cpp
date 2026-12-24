#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/music/SongSelection.h"

#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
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
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsScroll.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/MiniBar.h"
#include "ui/imgui/screens/player/MiniLyrics.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/player/QueueRows.h"
#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/theme/ThemeStyle.h"

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace MiniPlayer {

    namespace {
        enum class Mode { Card, Cover, Lyrics, Queue };

        constexpr float WIDTH = 344.0f;
        constexpr float CARD_H = 178.0f;
        constexpr float COVER_H = 344.0f;
        constexpr float TALL_H = 588.0f;
        constexpr float SMALL_COVER = 56.0f;
        constexpr float SMALL_COVER_X = 18.0f;
        constexpr float SMALL_COVER_Y = 20.0f;
        constexpr float SMALL_COVER_RADIUS = 6.0f;
        constexpr float FOOTER_H = 84.0f;
        constexpr float HEADER_BOTTOM = 86.0f;
        constexpr float QUEUE_ROW_H = 44.0f;
        constexpr float COVER_FADE_SEC = 0.35f;
        constexpr float SUBTITLE_SIZE = 13.5f;
        constexpr float SUBTITLE_SLIDE = 10.0f;
        constexpr double SUBTITLE_SEC = 0.28;
        constexpr double MOVE_SEC = 0.28;
        constexpr float MIX_SEC = 0.22f;
        constexpr float BODY_MIN = 24.0f;

        struct Subtitle {
            std::int64_t song = 0;
            int index = -1;
            std::string text;
            float shift = 0.0f;
            bool left = false;
            bool right = false;
        };

        bool on = false;
        int compactState = -1;
        Mode mode = Mode::Card;
        bool changed = false;
        bool moveOn = false;
        float moveFrom = 0.0f;
        double moveAt = 0.0;
        bool windowFollows = false;
        bool canRise = true;
        Mode bodyMode = Mode::Card;
        float bodyMix = 0.0f;
        float coverMix = 0.0f;
        bool queueCenter = false;
        bool progressDragging = false;
        float progressValue = 0.0f;
        bool volumeOpen = false;
        bool volumeDragging = false;
        int hideTaskbarState = -1;
        bool hideTaskbarSupported = true;
        float queueOffset = 0.0f;
        float queueSmooth = 0.0f;
        QueueRows queueRows;
        double lastToggleAt = -10.0;
        std::string marqueeKey;
        double marqueeElapsed = 0.0;
        double marqueeSeenAt = 0.0;
        Subtitle subtitle;
        Subtitle previousSubtitle;
        double subtitleSwitchAt = -10.0;

        std::string bigCoverUrl;
        std::string bigCoverPrevUrl;
        int bigCoverPixels = 0;
        int bigCoverPrevPixels = 0;
        float bigCoverMix = 1.0f;

        LyricsScroll::View lyricsView;

        std::vector<MainWindow::Rect> controls;

        uint32_t white(float alpha) {
            int a = Ui::round(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        void claimRect(float x, float y, float w, float h) {
            controls.push_back({x, y, w, h});
        }

        bool hitsControl(float x, float y) {
            for (const MainWindow::Rect& rect : controls) {
                if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) {
                    return true;
                }
            }
            return false;
        }

        double steadyNow() {
            return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        float smooth(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        void resetLyrics() {
            lyricsView.release();
            lyricsView.clear();
        }

        void resetScenes() {
            queueRows = {};
            resetLyrics();
            moveOn = false;
            bodyMode = Mode::Card;
            bodyMix = 0.0f;
            coverMix = 0.0f;
        }

        void advanceScenes() {
            float dt = std::clamp(UiRender::deltaTime(), 0.0f, 0.05f);
            float step = ThemeStyle::animations() ? dt / MIX_SEC : 1.0f;
            bool body = mode == Mode::Lyrics || mode == Mode::Queue;
            bool cover = mode == Mode::Cover;
            if (body && bodyMode != mode) {
                if (bodyMode == Mode::Lyrics) {
                    resetLyrics();
                }
                bodyMode = mode;
                bodyMix = 0.0f;
            }
            bodyMix = std::clamp(bodyMix + (body ? step : -step), 0.0f, 1.0f);
            coverMix = std::clamp(coverMix + (cover ? step : -step), 0.0f, 1.0f);
            if (!body && bodyMix <= 0.0f && bodyMode != Mode::Card) {
                if (bodyMode == Mode::Lyrics) {
                    resetLyrics();
                }
                bodyMode = Mode::Card;
            }
            if (bodyMix != (body ? 1.0f : 0.0f) || coverMix != (cover ? 1.0f : 0.0f)) {
                UiState::keepLive();
            }
        }

        void setMode(Mode next) {
            if (mode == next) {
                return;
            }
            if (mode == Mode::Lyrics) {
                lyricsView.release();
            }
            beginMove();
            queueRows = {};
            mode = next;
            changed = true;
            progressDragging = false;
            volumeOpen = false;
            volumeDragging = false;
            VolumePopup::close();
            NewUi::closeMenu();
            if (mode == Mode::Queue) {
                queueCenter = true;
            }
        }

        std::string miniClock(double seconds, bool negative) {
            int total = std::max(0, (int) std::floor(seconds + 0.5));
            int hrs = total / 3600;
            int mins = (total % 3600) / 60;
            int secs = total % 60;
            char buf[24];
            if (hrs > 0) {
                std::snprintf(buf, sizeof(buf), "%s%d:%02d:%02d", negative ? "-" : "", hrs, mins, secs);
            } else {
                std::snprintf(buf, sizeof(buf), "%s%d:%02d", negative ? "-" : "", mins, secs);
            }
            return buf;
        }

        struct CardPalette {
            uint32_t top = 0;
            uint32_t bottom = 0;
        };

        CardPalette cardPalette(const MusicSearch::Song* song) {
            uint32_t raw = song != nullptr && !song->cover.empty() ? MusicRows::coverTint(song->cover, SMALL_COVER) : 0;
            float tr = 0.34f;
            float tg = 0.35f;
            float tb = 0.39f;
            if (raw != 0) {
                float r = ((raw >> 16) & 0xFF) / 255.0f;
                float g = ((raw >> 8) & 0xFF) / 255.0f;
                float b = (raw & 0xFF) / 255.0f;
                float gray = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                r = gray + (r - gray) * 0.58f;
                g = gray + (g - gray) * 0.58f;
                b = gray + (b - gray) * 0.58f;
                float luma = std::max(0.001f, 0.2126f * r + 0.7152f * g + 0.0722f * b);
                float targetLuma = std::clamp(0.24f + 0.24f * gray, 0.24f, 0.46f);
                float gain = targetLuma / luma;
                r = std::clamp(r * gain, 0.0f, 1.0f);
                g = std::clamp(g * gain, 0.0f, 1.0f);
                b = std::clamp(b * gain, 0.0f, 1.0f);
                float peak = std::max({r, g, b});
                if (peak > 0.62f) {
                    float scale = 0.62f / peak;
                    r *= scale;
                    g *= scale;
                    b *= scale;
                }
                tr = r;
                tg = g;
                tb = b;
            }
            float mr = UiState::motion("mini#tint#r", tr * 255.0f, 7.0f);
            float mg = UiState::motion("mini#tint#g", tg * 255.0f, 7.0f);
            float mb = UiState::motion("mini#tint#b", tb * 255.0f, 7.0f);
            auto tone = [&](float mul) {
                return UiRender::color(std::clamp(Ui::round(mr * mul), 0, 255), std::clamp(Ui::round(mg * mul), 0, 255),
                                       std::clamp(Ui::round(mb * mul), 0, 255), 255);
            };
            return {tone(1.05f), tone(0.92f)};
        }

        void drawWindowButtons(float w, bool windowHovered, bool claimControls, float alpha, bool blocked) {
            float cy = 14.0f;
            float boxW = 26.0f;
            float boxH = 20.0f;
            float closeCx = w - 18.0f;
            float restoreCx = w - 48.0f;
            float minCx = w - 78.0f;
            if (claimControls) {
                claimRect(minCx - boxW * 0.5f, cy - boxH * 0.5f, boxW, boxH);
                claimRect(restoreCx - boxW * 0.5f, cy - boxH * 0.5f, boxW, boxH);
                claimRect(closeCx - boxW * 0.5f, cy - boxH * 0.5f, boxW, boxH);
            }
            if (alpha <= 0.001f) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;
            float restAlpha = windowHovered ? 0.48f : 0.20f;
            auto winBtn = [&](const char* id, int shapeOrGlyph, bool useGlyph, const char* hint, float cx,
                              float iconSize, bool danger) {
                float bx = cx - boxW * 0.5f;
                float by = cy - boxH * 0.5f;
                bool hov = !blocked && NewUi::hit(bx, by, boxW, boxH);
                float lit = UiState::motion(id, hov ? 1.0f : 0.0f, 18.0f);
                if (lit > 0.01f) {
                    uint32_t bg = danger ? UiRender::color(232, 65, 65, Ui::round(210.0f * lit)) : white(0.14f * lit);
                    UiRender::roundRect(bx, by, boxW, boxH, 5.0f, bg);
                }
                uint32_t ink = white(restAlpha + (0.96f - restAlpha) * lit);
                if (useGlyph) {
                    UiWidgets::icon(Ui::glyph(shapeOrGlyph), cx, cy, ink, iconSize);
                } else {
                    SvgIcon::draw((SvgIcon::Shape) shapeOrGlyph, cx, cy, iconSize, ink, false, 1.5f);
                }
                if (hov) {
                    UiCursor::hand();
                    Page::tooltip(hint, bx, by, boxW, boxH);
                }
                return !blocked && NewUi::click(bx, by, boxW, boxH);
            };
            if (winBtn("mini#winMin", (int) SvgIcon::Shape::Minus, false, "最小化", minCx, 11.5f, false)) {
                MainWindow::minimizeRequested = true;
            }
            if (winBtn("mini#winRestore", Icon::MAXIMIZE_2, true, "返回完整模式", restoreCx, 11.0f, false)) {
                leave();
            }
            if (winBtn("mini#winClose", (int) SvgIcon::Shape::Close, false, "关闭", closeCx, 11.5f, true)) {
                UiSound::request(UiSound::RELEASE);
                MainWindow::closeRequested = true;
            }
            UiRender::alphaMul = saved;
        }

        void syncMarquee(const MusicSearch::Song* song, const std::string& title, const std::string& credits) {
            std::string key = std::to_string(song != nullptr ? song->id : 0) + "\n" + title + "\n" + credits;
            double now = ImGui::GetTime();
            if (key != marqueeKey) {
                marqueeKey = std::move(key);
                marqueeElapsed = 0.0;
            } else if (Player::state() == Player::State::Playing) {
                marqueeElapsed += std::clamp(now - marqueeSeenAt, 0.0, 0.25);
            }
            marqueeSeenAt = now;
        }

        void drawMarqueeText(const std::string& text, float x, float y, float h, float room, uint32_t color, int font,
                             float size) {
            if (text.empty() || room <= 1.0f) {
                return;
            }
            float tw = UiFont::width(text, font, size);
            if (tw <= room) {
                UiRender::textLine(text, x + (room - tw) * 0.5f, y, h, color, font, size);
                return;
            }
            constexpr float GAP = 42.0f;
            constexpr double HOLD_SEC = 2.0;
            constexpr double SPEED_PX = 30.0;
            double cycle = (double) (tw + GAP);
            double period = HOLD_SEC + cycle / SPEED_PX;
            constexpr double WAKE_SEC = 0.15;
            double phase = std::fmod(marqueeElapsed, period);
            float shift = phase <= HOLD_SEC ? 0.0f : (float) ((phase - HOLD_SEC) * SPEED_PX);
            if (Player::state() == Player::State::Playing && phase > HOLD_SEC - WAKE_SEC) {
                UiState::keepLive();
            }

            UiRender::scissor(x, y, room, h);
            UiFont::Fade fade;
            fade.left = shift > 1.0f ? x : -10000.0f;
            fade.top = -10000.0f;
            fade.right = x + room;
            fade.bottom = 10000.0f;
            fade.band = std::min(14.0f, room * 0.2f);
            fade.strength = 1.0f;
            UiFont::setFade(fade);
            UiFont::setSlide(-shift);

            UiRender::textLine(text, x - shift, y, h, color, font, size);
            if (x - shift + tw + GAP < x + room) {
                UiRender::textLine(text, x - shift + tw + GAP, y, h, color, font, size);
            }

            UiFont::setSlide(0.0f);
            UiFont::clearFade();
            UiRender::unscissor();
        }

        void drawSubtitle(const Subtitle& entry, float x, float y, float h, float room, float alpha, float slide) {
            if (alpha <= 0.001f || entry.text.empty()) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;
            uint32_t ink = white(0.70f);
            UiFont::setShift(slide);
            if (!entry.left && !entry.right) {
                drawMarqueeText(entry.text, x, y + slide, h, room, ink, UiFont::MEDIUM, SUBTITLE_SIZE);
            } else {
                UiFont::Fade fade;
                fade.left = entry.left ? x : -10000.0f;
                fade.top = -10000.0f;
                fade.right = entry.right ? x + room : 10000.0f;
                fade.bottom = 10000.0f;
                fade.band = std::min(14.0f, room * 0.2f);
                fade.strength = 1.0f;
                UiFont::setFade(fade);
                UiFont::setSlide(-entry.shift);
                UiRender::textLine(entry.text, x - entry.shift, y + slide, h, ink, UiFont::MEDIUM, SUBTITLE_SIZE);
                UiFont::setSlide(0.0f);
                UiFont::clearFade();
            }
            UiFont::setShift(0.0f);
            UiRender::alphaMul = saved;
        }

        void drawSubtitleRow(const MusicSearch::Song* song, const std::string& credits, float x, float y, float h,
                             float room) {
            if (room <= 1.0f) {
                return;
            }
            Subtitle next;
            next.song = song != nullptr ? song->id : 0;
            next.text = credits;
            bool moving = false;
            double nowMs = MiniLyrics::now();
            MiniLyrics::Cue cue;
            if (mode != Mode::Lyrics && MiniLyrics::find(song, nowMs, cue)) {
                next.index = cue.index;
                next.text = cue.text;
                next.shift =
                        MiniLyrics::scroll(cue, cue.text, SUBTITLE_SIZE, room, nowMs, moving, next.left, next.right);
            }
            double now = ImGui::GetTime();
            if (next.song != subtitle.song) {
                previousSubtitle = {};
            } else if (next.index != subtitle.index) {
                previousSubtitle = subtitle;
                subtitleSwitchAt = now;
            }
            subtitle = std::move(next);
            float t = previousSubtitle.text.empty()
                    ? 1.0f
                    : std::clamp((float) ((now - subtitleSwitchAt) / SUBTITLE_SEC), 0.0f, 1.0f);
            if (t < 1.0f || moving) {
                UiState::keepLive();
            }
            if (t >= 1.0f) {
                previousSubtitle = {};
            }
            float ease = 1.0f - std::pow(1.0f - t, 3.0f);
            UiRender::scissor(x, y, room, h);
            drawSubtitle(previousSubtitle, x, y, h, room, 1.0f - ease, -SUBTITLE_SLIDE * ease);
            drawSubtitle(subtitle, x, y, h, room, ease, SUBTITLE_SLIDE * (1.0f - ease));
            UiRender::unscissor();
        }

        void drawLike(const MusicSearch::Song* song, float cx, float cy, bool claimControls, bool blocked) {
            if (song == nullptr) {
                return;
            }
            constexpr float BOX = 28.0f;
            float bx = cx - BOX * 0.5f;
            float by = cy - BOX * 0.5f;
            if (claimControls) {
                claimRect(bx, by, BOX, BOX);
            }
            if (song->id <= 0) {
                SvgIcon::draw(SvgIcon::Shape::Heart, cx, cy, 17.0f, white(0.28f), false, 1.75f);
                return;
            }
            bool liked = Library::likes(song->id);
            bool hov = !blocked && NewUi::hit(bx, by, BOX, BOX);
            float lit = UiState::motion("mini#like", hov ? 1.0f : 0.0f, 18.0f);
            uint32_t ink =
                    liked ? UiRender::mix(UiTheme::danger(), 0xFFFFFFFFu, 0.12f * lit) : white(0.78f + 0.22f * lit);
            SvgIcon::draw(SvgIcon::Shape::Heart, cx, cy, 17.0f, ink, liked, 1.75f);
            if (hov) {
                UiCursor::hand();
                Page::tooltip(liked ? "取消喜欢" : "喜欢", bx, by, BOX, BOX);
            }
            if (blocked || !NewUi::click(bx, by, BOX, BOX)) {
                return;
            }
            UiSound::request(UiSound::TICK);
            if (Account::signedIn()) {
                Library::like(song->id, !liked, song->name);
            } else {
                leave();
                LoginDialog::open();
            }
        }

        bool menusFit() {
            return static_cast<bool>(NewUi::hooks.openMenu) || mode != Mode::Card;
        }

        void drawCardHeader(const MusicSearch::Song* song, float w, bool blocked) {
            UiRender::shadow(SMALL_COVER_X, SMALL_COVER_Y + 1.0f, SMALL_COVER, SMALL_COVER, SMALL_COVER_RADIUS, 10.0f,
                             2.0f, UiRender::color(0, 0, 0, 52));
            MusicRows::CoverBox box = MusicRows::cover(song != nullptr ? song->cover : std::string(), SMALL_COVER_X,
                                                       SMALL_COVER_Y, SMALL_COVER, SMALL_COVER_RADIUS, Icon::MUSIC);
            claimRect(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER);
            bool coverHov = !blocked && NewUi::hit(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER);
            float coverLit = UiState::motion("mini#smallCover", coverHov ? 1.0f : 0.0f, 18.0f);
            if (coverLit > 0.01f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * coverLit;
                UiRender::roundRect(box.x, box.y, box.size, box.size, SMALL_COVER_RADIUS,
                                    UiRender::color(0, 0, 0, 110));
                SvgIcon::draw(SvgIcon::Shape::ChevronUp, box.x + box.size * 0.5f, box.y + box.size * 0.5f, 18.0f,
                              0xF5FFFFFFu);
                UiRender::alphaMul = saved;
            }
            if (coverHov) {
                UiCursor::hand();
                Page::tooltip("切换大封面", SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER);
            }
            if (!blocked && NewUi::click(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER)) {
                UiSound::request(UiSound::TICK);
                setMode(Mode::Cover);
            }
            if (song != nullptr && !blocked && menusFit() &&
                NewUi::hit(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER) && NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(*song, 0, NewUi::mouseX, NewUi::mouseY);
            }

            float textX = SMALL_COVER_X + SMALL_COVER + 14.0f;
            float textRoom = std::max(0.0f, w - textX - (song != nullptr ? 52.0f : 18.0f));
            auto [missing, locked] = MusicRows::copyrightHint(song);
            std::string title = song ? MusicRows::songTitle(song->name, missing) : "B Music";
            std::string credits;
            if (song == nullptr) {
                credits = "没有正在播放的歌曲";
            } else if (!song->album.empty() && !song->artists.empty()) {
                credits = song->artists + " — " + song->album;
            } else if (!song->artists.empty()) {
                credits = song->artists;
            } else {
                credits = song->album;
            }

            syncMarquee(song, title, credits);
            drawMarqueeText(title, textX, 29.0f, 21.0f, textRoom, locked ? white(0.52f) : white(0.98f), UiFont::BOLD,
                            14.5f);
            drawSubtitleRow(song, credits, textX, 50.0f, 19.0f, textRoom);
            drawLike(song, w - 28.0f, 49.0f, true, blocked);
        }

        void drawTransportFooter(const MusicSearch::Song* song, float w, float h, float alpha, bool claimControls,
                                 bool blocked) {
            float footerTop = h - FOOTER_H;
            float seekCy = footerTop + 17.0f;
            float trackX = 62.0f;
            float trackW = std::max(60.0f, w - 124.0f);
            float btnCy = footerTop + 53.0f;
            float volCx = 34.0f;
            float moreCx = 76.0f;
            float prevCx = w * 0.5f - 40.0f;
            float playCx = w * 0.5f;
            float nextCx = w * 0.5f + 40.0f;
            float lyricCx = w - 76.0f;
            float queueCx = w - 34.0f;

            if (claimControls) {
                claimRect(trackX - 6.0f, seekCy - 9.0f, trackW + 12.0f, 18.0f);
                claimRect(volCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
                claimRect(moreCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
                claimRect(prevCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
                claimRect(playCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
                claimRect(nextCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
                claimRect(lyricCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
                claimRect(queueCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
            }

            double total = Player::duration();
            bool overVolPop = volumeOpen && NewUi::rawHit(16.0f, btnCy - 50.0f, 168.0f, 30.0f);
            bool buttonsBlocked = blocked || alpha < 0.45f;
            bool seekUsable = total > 0.0 && !buttonsBlocked && !overVolPop;
            bool seekHov = seekUsable && NewUi::hit(trackX - 6.0f, seekCy - 9.0f, trackW + 12.0f, 18.0f);
            if (seekUsable && NewUi::press(trackX - 6.0f, seekCy - 9.0f, trackW + 12.0f, 18.0f)) {
                progressDragging = true;
            }
            bool seekReleased = false;
            if (progressDragging) {
                if (total <= 0.0) {
                    progressDragging = false;
                } else {
                    progressValue = std::clamp((NewUi::mouseX - trackX) / std::max(trackW, 1.0f), 0.0f, 1.0f);
                    if (!NewUi::mouseDown) {
                        progressDragging = false;
                        seekReleased = true;
                    }
                }
            }
            if (seekReleased && total > 0.0) {
                Player::seek((double) progressValue * total);
            }

            if (alpha <= 0.001f) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * alpha;

            double pos = Player::position();
            float done = (progressDragging || seekReleased)
                    ? progressValue
                    : (total > 0.0 ? std::clamp((float) (pos / total), 0.0f, 1.0f) : 0.0f);
            double shownSec = (progressDragging || seekReleased) ? (double) progressValue * total : pos;
            std::string elapsed = miniClock(shownSec, false);
            std::string remaining = miniClock(std::max(0.0, total - shownSec), true);
            UiRender::textLine(elapsed, 18.0f, seekCy - 9.0f, 18.0f, white(0.72f), UiFont::MEDIUM, 12.0f);
            float remW = UiFont::width(remaining, UiFont::MEDIUM, 12.0f);
            UiRender::textLine(remaining, w - 18.0f - remW, seekCy - 9.0f, 18.0f, white(0.72f), UiFont::MEDIUM, 12.0f);

            float seekLit = UiState::motion("mini#seek#lit", seekHov || progressDragging ? 1.0f : 0.0f, 18.0f);
            float trackH = 3.0f + 2.0f * seekLit;
            float trackTop = seekCy - trackH * 0.5f;
            UiRender::roundRect(trackX, trackTop, trackW, trackH, trackH * 0.5f, white(0.22f));
            float buf = std::clamp(Player::buffered(), 0.0f, 1.0f);
            if (buf > 0.0f) {
                UiRender::roundRect(trackX, trackTop, std::max(trackH, trackW * buf), trackH, trackH * 0.5f,
                                    white(0.14f));
            }
            if (done > 0.0f) {
                UiRender::roundRect(trackX, trackTop, std::max(trackH, trackW * done), trackH, trackH * 0.5f,
                                    white(0.95f));
            }
            if (seekHov || progressDragging) {
                UiCursor::hand();
            }

            constexpr float TOOL_REST = 0.62f;
            constexpr float SKIP_REST = 0.78f;
            auto iconBtn = [&](const char* id, SvgIcon::Shape shape, const std::string& hint, float cx, float size,
                               bool active, bool disabled, float restA) {
                float boxW = 38.0f;
                float boxH = 28.0f;
                float bx = cx - boxW * 0.5f;
                float by = btnCy - boxH * 0.5f;
                bool hov = !buttonsBlocked && !disabled && NewUi::hit(bx, by, boxW, boxH);
                float lit = UiState::motion(id, hov || active ? 1.0f : 0.0f, 18.0f);
                float inkA = disabled ? 0.32f : restA + (1.0f - restA) * lit;
                SvgIcon::draw(shape, cx, btnCy, size, white(inkA), false, 1.75f);
                if (hov) {
                    UiCursor::hand();
                    if (!hint.empty()) {
                        Page::tooltip(hint, bx, by, boxW, boxH);
                    }
                }
                if (!buttonsBlocked && !disabled && NewUi::click(bx, by, boxW, boxH)) {
                    UiSound::request(UiSound::TICK);
                    return true;
                }
                return false;
            };

            bool volHovered = !buttonsBlocked && NewUi::hit(volCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f);
            bool volScrolled = volHovered && NewUi::wheel() != 0.0f;
            if (volScrolled) {
                float base = Player::muted() ? 0.0f : Player::volume();
                Player::setVolume(std::clamp(base + NewUi::wheel() * 0.05f, 0.0f, 1.0f));
                if (Player::muted()) {
                    Player::setMuted(false);
                }
                Player::remember();
            }
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            SvgIcon::Shape volShape = silent
                    ? SvgIcon::Shape::VolumeMute
                    : (Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh);
            int volPercent = silent ? 0 : (int) std::lround(std::min(Player::volume(), 1.0f) * 100.0f);
            std::string volHint = volumeOpen ? std::string() : std::to_string(volPercent) + "%";
            bool volToggled = iconBtn("mini#btnVol", volShape, volHint, volCx, 17.5f, volumeOpen, false, TOOL_REST);
            if (volHovered && !volumeOpen) {
                NewUi::tooltipKey = "mini#volume";
                if (volScrolled) {
                    NewUi::tooltipImmediate("mini#volume");
                }
            }
            if (volToggled) {
                volumeOpen = !volumeOpen;
            }

            bool idle = song == nullptr;
            if (menusFit() &&
                iconBtn("mini#btnMore", SvgIcon::Shape::Ellipsis, "更多", moreCx, 16.5f, false, idle, TOOL_REST) &&
                song != nullptr) {
                NewUi::closeMenu();
                MusicMenus::song(*song, 0, moreCx, btnCy - 14.0f);
            }

            if (iconBtn("mini#btnPrev", SvgIcon::Shape::Previous, "上一首", prevCx, 16.5f, false, idle, SKIP_REST)) {
                MainWindow::skip(false);
            }

            bool playLocked = Player::toggleLocked() || idle;
            if (Player::waiting()) {
                Page::spinner(playCx, btnCy, 7.5f, white(0.95f));
            } else {
                bool playing = Player::state() == Player::State::Playing;
                float morphT = UiState::motion("mini#playMorph", playing ? 0.0f : 1.0f, 14.0f);
                float playBox = 38.0f;
                float pbx = playCx - playBox * 0.5f;
                float pby = btnCy - 14.0f;
                bool playHov = !buttonsBlocked && !playLocked && NewUi::hit(pbx, pby, playBox, 28.0f);
                float playLit = UiState::motion("mini#btnPlay", playHov ? 1.0f : 0.0f, 18.0f);
                SvgIcon::morph(morphT, playCx, btnCy, 19.5f, white(playLocked ? 0.32f : (0.90f + 0.10f * playLit)));
                if (playHov) {
                    UiCursor::hand();
                    Page::tooltip(playing ? "暂停" : "播放", pbx, pby, playBox, 28.0f);
                }
                if (!buttonsBlocked && !playLocked && NewUi::click(pbx, pby, playBox, 28.0f)) {
                    UiSound::request(UiSound::TICK);
                    MainWindow::togglePlayback();
                }
            }

            if (iconBtn("mini#btnNext", SvgIcon::Shape::Next, "下一首", nextCx, 16.5f, false, idle, SKIP_REST)) {
                MainWindow::skip(true);
            }

            bool lyricsActive = mode == Mode::Lyrics;
            if (iconBtn("mini#btnLyrics", SvgIcon::Shape::Captions, lyricsActive ? "收起歌词" : "显示歌词", lyricCx,
                        17.0f, lyricsActive, false, TOOL_REST)) {
                setMode(lyricsActive ? Mode::Card : Mode::Lyrics);
            }

            bool queueActive = mode == Mode::Queue;
            if (iconBtn("mini#btnQueue", SvgIcon::Shape::ListMusic, queueActive ? "收起播放列表" : "播放列表", queueCx,
                        17.0f, queueActive, false, TOOL_REST)) {
                setMode(queueActive ? Mode::Card : Mode::Queue);
            }

            UiRender::alphaMul = saved;
        }

        void drawVolumePopover(float h, bool blocked) {
            constexpr float POP_W = 168.0f;
            constexpr float POP_H = 30.0f;
            constexpr float PAD = 16.0f;
            constexpr float TRACK_H = 4.0f;
            float footerTop = h - FOOTER_H;
            float btnCy = footerTop + 53.0f;
            float volCx = 34.0f;
            float popX = 16.0f;
            float popY = btnCy - 50.0f;
            if (volumeOpen && !volumeDragging && NewUi::pendingClick && !NewUi::rawHit(popX, popY, POP_W, POP_H) &&
                !NewUi::rawHit(volCx - 19.0f, btnCy - 14.0f, 38.0f, 28.0f)) {
                volumeOpen = false;
            }
            float open = UiState::motion("mini#volOpen", volumeOpen ? 1.0f : 0.0f, 16.0f);
            if (open < 0.01f) {
                return;
            }
            claimRect(popX, popY, POP_W, POP_H);
            float drawY = popY + (1.0f - open) * 6.0f;
            float drawCy = drawY + POP_H * 0.5f;
            float trackX = popX + PAD;
            float trackW = POP_W - PAD * 2.0f;
            bool live = !blocked && volumeOpen;
            if (live && NewUi::hit(popX, popY, POP_W, POP_H)) {
                UiCursor::hand();
                if (NewUi::wheel() != 0.0f) {
                    float base = Player::muted() ? 0.0f : Player::volume();
                    Player::setVolume(std::clamp(base + NewUi::wheel() * 0.05f, 0.0f, 1.0f));
                    Player::setMuted(false);
                    Player::remember();
                }
            }
            if (live && NewUi::press(popX, popY, POP_W, POP_H)) {
                volumeDragging = true;
            }
            float val = Player::muted() ? 0.0f : std::clamp(Player::volume(), 0.0f, 1.0f);
            if (volumeDragging) {
                if (!NewUi::mouseDown) {
                    volumeDragging = false;
                    Player::remember();
                } else {
                    val = std::clamp((NewUi::mouseX - trackX) / trackW, 0.0f, 1.0f);
                    Player::setVolume(val);
                    Player::setMuted(false);
                }
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiRender::blur(popX, drawY, POP_W, POP_H, POP_H * 0.5f, 16.0f, true);
            UiRender::roundRect(popX, drawY, POP_W, POP_H, POP_H * 0.5f, UiRender::color(0, 0, 0, 77));
            UiRender::outline(popX, drawY, POP_W, POP_H, POP_H * 0.5f, white(0.08f), 0xF, 0.5f);
            UiRender::roundRect(trackX, drawCy - TRACK_H * 0.5f, trackW, TRACK_H, TRACK_H * 0.5f, white(0.22f));
            if (val > 0.0f) {
                UiRender::roundRect(trackX, drawCy - TRACK_H * 0.5f, std::max(TRACK_H, trackW * val), TRACK_H,
                                    TRACK_H * 0.5f, white(0.92f));
            }
            UiRender::alphaMul = saved;
        }

        LyricsScroll::Metrics lyricMetrics(float width) {
            LyricsScroll::Metrics metrics = LyricsScroll::metricsFor(width);
            metrics.size = 21.5f;
            metrics.rowH = 30.0f;
            metrics.gap = 22.0f;
            metrics.extraSize = 14.5f;
            metrics.extraRowH = 21.0f;
            metrics.extraGap = 4.0f;
            metrics.creditSize = 13.5f;
            metrics.creditRowH = 20.0f;
            metrics.creditGap = 8.0f;
            metrics.noteSize = 12.5f;
            metrics.noteRowH = 18.0f;
            return metrics;
        }

        void drawLyricsBody(const MusicSearch::Song* song, float w, float h, bool blocked) {
            float viewTop = HEADER_BOTTOM + 4.0f;
            float viewBottom = h - FOOTER_H - 4.0f;
            float viewH = viewBottom - viewTop;
            if (viewH < BODY_MIN) {
                return;
            }
            float padX = 26.0f;
            float midY = viewTop + viewH * 0.45f;

            auto noteLine = [&](const char* note) {
                UiRender::textLine(note, padX, midY - 12.0f, 24.0f, white(0.62f), UiFont::BOLD, 17.0f);
            };

            if (song == nullptr) {
                lyricsView.release();
                noteLine("没有正在播放的歌曲");
                return;
            }
            Lyrics::State state = Lyrics::state();
            if (state == Lyrics::State::Loading || (Lyrics::song() != song->id && state != Lyrics::State::Failed)) {
                lyricsView.release();
                Page::spinner(w * 0.5f, midY, 10.0f, white(0.75f));
                return;
            }
            if (state == Lyrics::State::Failed) {
                lyricsView.release();
                const char* retry = "歌词加载失败，点此重试";
                float rw = UiFont::width(retry, UiFont::MEDIUM, 14.0f);
                float rx = padX;
                float ry = midY - 15.0f;
                float boxW = rw + 24.0f;
                float boxH = 30.0f;
                claimRect(rx, ry, boxW, boxH);
                bool hov = !blocked && NewUi::hit(rx, ry, boxW, boxH);
                UiRender::roundRect(rx, ry, boxW, boxH, 8.0f, white(hov ? 0.22f : 0.14f));
                UiRender::textLine(retry, rx + 12.0f, ry, boxH, white(hov ? 0.98f : 0.80f), UiFont::MEDIUM, 14.0f);
                if (hov) {
                    UiCursor::hand();
                }
                if (!blocked && NewUi::click(rx, ry, boxW, boxH)) {
                    UiSound::request(UiSound::TICK);
                    Lyrics::retry();
                }
                return;
            }

            if (state != Lyrics::State::Ready || Lyrics::lines().empty()) {
                lyricsView.release();
                noteLine(state == Lyrics::State::Instrumental ? "纯音乐，请欣赏" : "暂无歌词");
                return;
            }

            constexpr float TOOL = 30.0f;
            constexpr float TOOL_GAP = 6.0f;
            float transX = w - 18.0f - TOOL;
            float toolY = viewBottom - TOOL - 4.0f;
            bool translated = Lyrics::translated();
            bool romanized = Lyrics::romanized();
            float romanX = translated ? transX - TOOL - TOOL_GAP : transX;
            claimRect(0.0f, viewTop, w, viewH);
            LyricsScroll::Frame frame;
            frame.x = padX - LyricsScroll::PAD_X;
            frame.y = viewTop;
            frame.w = w - 12.0f;
            frame.h = viewH;
            frame.anchor = 56.0f;
            frame.delta = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
            frame.blocked = blocked;
            frame.covered = (translated && NewUi::rawHit(transX, toolY, TOOL, TOOL)) ||
                    (romanized && NewUi::rawHit(romanX, toolY, TOOL, TOOL));
            frame.compact = true;
            LyricsScroll::Result result = lyricsView.draw(frame, lyricMetrics(frame.w));
            if (result.moving || (Player::state() == Player::State::Playing && Lyrics::synced())) {
                UiState::keepLive();
            }
            if (translated) {
                LyricsView::translationButton(transX, toolY, blocked);
            }
            if (romanized) {
                LyricsView::romanizationButton(romanX, toolY, blocked);
            }
        }

        bool drawQueueRow(size_t place, size_t index, const MusicSearch::Song& song, float y, float w, float top,
                          float bottom, bool blocked) {
            float hitTop = std::max(y, top);
            float hitBot = std::min(y + QUEUE_ROW_H, bottom);
            bool hovered = !blocked && hitBot > hitTop && NewUi::hit(10.0f, hitTop, w - 20.0f, hitBot - hitTop);
            float lit = UiState::motion("mini#qrow#" + std::to_string(song.id) + "#" + std::to_string(index),
                                        hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(10.0f, y + 2.0f, w - 20.0f, QUEUE_ROW_H - 4.0f, 8.0f, white(0.11f * lit));
            }
            bool current = index == Player::index();
            auto [missing, locked] = MusicRows::copyrightHint(&song);
            float cy = y + QUEUE_ROW_H * 0.5f;
            float thumbSize = 30.0f;
            float thumbX = 18.0f;
            float thumbY = cy - thumbSize * 0.5f;
            MusicRows::CoverBox box = MusicRows::cover(song.cover, thumbX, thumbY, thumbSize, 5.0f, Icon::MUSIC);
            float boxCx = box.x + box.size * 0.5f;
            float boxCy = box.y + box.size * 0.5f;
            if (hovered && !locked) {
                UiRender::roundRect(box.x, box.y, box.size, box.size, 5.0f, UiRender::color(0, 0, 0, 115));
                SvgIcon::draw(SvgIcon::Shape::Play, boxCx + 0.6f, boxCy, 11.0f, 0xFFFFFFFFu, true);
                if (NewUi::click(thumbX, thumbY, thumbSize, thumbSize)) {
                    UiSound::request(UiSound::TICK);
                    Player::jump(index);
                    return true;
                }
            } else if (current) {
                UiRender::roundRect(box.x, box.y, box.size, box.size, 5.0f, UiRender::color(0, 0, 0, 105));
                UiWidgets::icon(Ui::glyph(Icon::VOLUME), boxCx, boxCy, 0xFFFFFFFFu, 11.0f);
            }

            float textX = thumbX + thumbSize + 10.0f;
            std::string length = MusicRows::clock(song.durationMs);
            float lengthW = UiFont::width(length, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
            float room = std::max(0.0f, w - 20.0f - lengthW - 10.0f - textX);
            int font = current ? UiFont::BOLD : UiFont::MEDIUM;
            std::string title = MusicRows::songTitle(song.name, missing, font, UiWidgets::TEXT_CONTROL, room);
            UiRender::textLine(title, textX, y + 4.0f, 19.0f, locked ? white(0.42f) : white(current ? 0.99f : 0.92f),
                               font, UiWidgets::TEXT_CONTROL);
            if (!song.artists.empty()) {
                std::string artist = UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION, room);
                UiRender::textLine(artist, textX, y + 22.0f, 17.0f, white(0.62f), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
            }
            UiRender::textLine(length, w - 20.0f - lengthW, y, QUEUE_ROW_H, white(0.55f), UiFont::MEDIUM,
                               UiWidgets::TEXT_CAPTION);
            if (hovered && NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(song, 0, NewUi::mouseX, NewUi::mouseY);
            }
            if (hovered && !NewUi::rawHit(thumbX, thumbY, thumbSize, thumbSize)) {
                queueRows.press(place, y);
            }
            if (hovered && !locked && NewUi::click(10.0f, hitTop, w - 20.0f, hitBot - hitTop)) {
                if (queueRows.doubleClick(index)) {
                    UiSound::request(UiSound::TICK);
                    Player::jump(index);
                    return true;
                }
            }
            return false;
        }

        void drawQueueBody(float w, float h, bool blocked, uint32_t raised) {
            float top = HEADER_BOTTOM + 4.0f;
            float bottom = h - FOOTER_H - 4.0f;
            if (bottom - top < BODY_MIN) {
                queueRows = {};
                return;
            }
            UiRender::hLine(18.0f, w - 18.0f, top - 2.0f, white(0.12f));
            const std::vector<MusicSearch::Song>& songs = Player::queue();
            float view = bottom - top;
            float room = std::max(view, TALL_H - FOOTER_H - 4.0f - top);
            float maxOffset = std::max(0.0f, (float) songs.size() * QUEUE_ROW_H - room +
                    (SongSelection::active(SongSelection::Surface::Queue) ? SongSelection::SPACE : 0));
            if (queueCenter) {
                queueCenter = false;
                queueOffset = std::clamp((float) Player::place() * QUEUE_ROW_H - room * 0.5f + QUEUE_ROW_H * 0.5f, 0.0f,
                                         maxOffset);
                queueSmooth = queueOffset;
            }
            if (!blocked && NewUi::hit(0.0f, top, w, view) && NewUi::wheel() != 0.0f) {
                queueOffset -= NewUi::wheel() * QUEUE_ROW_H * 2.0f;
            }
            queueOffset = std::clamp(queueOffset, 0.0f, maxOffset);
            queueSmooth = UiRender::snapLayout(UiRender::approach(queueSmooth, queueOffset, 18.0f));
            if (songs.empty()) {
                queueRows = {};
                const char* empty = "播放列表是空的";
                float textW = UiFont::width(empty, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(empty, (w - textW) * 0.5f, top, view, white(0.62f), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                return;
            }
            claimRect(10.0f, top, w - 20.0f, std::min(view, (float) songs.size() * QUEUE_ROW_H));
            UiRender::scissor(0.0f, top, w, view);
            MusicRows::TrackFrame frame{10.0f, top, w - 20.0f, bottom, QUEUE_ROW_H, raised, white(0.18f)};
            queueRows.draw(frame, queueSmooth, queueOffset, maxOffset, blocked || mode != Mode::Queue,
                           [&](size_t place, size_t index, float y, bool busy) {
                               return drawQueueRow(place, index, songs[index], y, w, top, bottom, busy);
                           });
            UiRender::unscissor();
        }

        void prefetchBigCovers(int pixels) {
            const std::vector<MusicSearch::Song>& queue = Player::queue();
            if (queue.size() < 2) {
                return;
            }
            size_t at = Player::index();
            size_t count = queue.size();
            Covers::texture(queue[(at + count - 1) % count].cover, pixels);
            if (Player::mode() != Player::Mode::Shuffle) {
                Covers::texture(queue[(at + 1) % count].cover, pixels);
            }
        }

        void drawBigArtwork(const MusicSearch::Song* song, float w, float h, float radius) {
            float dt = std::clamp(UiRender::deltaTime(), 0.0f, 0.05f);
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pixels = std::max(1, (int) std::lround(w * k));
            int fallbackPixels = std::max(1, (int) std::lround(SMALL_COVER * k));
            std::string url = song != nullptr ? song->cover : std::string();
            if (url != bigCoverUrl) {
                if (!bigCoverUrl.empty() && Covers::texture(bigCoverUrl, bigCoverPixels) != 0) {
                    bigCoverPrevUrl = bigCoverUrl;
                    bigCoverPrevPixels = bigCoverPixels;
                    bigCoverMix = 0.0f;
                }
                bigCoverUrl = url;
            }
            bigCoverPixels = pixels;
            prefetchBigCovers(pixels);
            uint32_t tex = url.empty() ? 0 : Covers::texture(url, pixels);
            int texDim = pixels;
            if (tex == 0 && !url.empty()) {
                tex = Covers::texture(url, fallbackPixels);
                texDim = fallbackPixels;
            }
            uint32_t prev = bigCoverPrevUrl.empty() ? 0 : Covers::texture(bigCoverPrevUrl, bigCoverPrevPixels);
            if (tex != 0 && bigCoverMix < 1.0f) {
                bigCoverMix = std::min(1.0f, bigCoverMix + dt / COVER_FADE_SEC);
                UiState::keepAnimating();
            }
            if (tex == 0 && prev == 0) {
                CardPalette pal = cardPalette(song);
                UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, pal.top, pal.bottom);
                UiWidgets::icon(Ui::glyph(Icon::MUSIC), w * 0.5f, h * 0.5f, white(0.35f), 56.0f);
                return;
            }
            float t = bigCoverMix * bigCoverMix * (3.0f - 2.0f * bigCoverMix);
            float saved = UiRender::alphaMul;
            if (prev != 0 && bigCoverMix < 1.0f) {
                UiRender::roundTexture(prev, 0.0f, 0.0f, w, h, radius, 0.0f, 0u, (float) bigCoverPrevPixels,
                                       (float) bigCoverPrevPixels);
            }
            if (tex != 0) {
                UiRender::alphaMul = saved * (prev != 0 && bigCoverMix < 1.0f ? t : 1.0f);
                UiRender::roundTexture(tex, 0.0f, 0.0f, w, h, radius, 0.0f, 0u, (float) texDim, (float) texDim);
            }
            UiRender::alphaMul = saved;
            if (bigCoverMix >= 1.0f) {
                bigCoverPrevUrl.clear();
            }
        }

        void drawCoverMode(const MusicSearch::Song* song, float w, float h, float radius, bool blocked) {
            drawBigArtwork(song, w, h, radius);
            bool hold =
                    progressDragging || volumeOpen || volumeDragging || NewUi::popupOpen || !NewUi::menuOwner.empty();
            bool over = (!blocked && NewUi::hit(0.0f, 0.0f, w, h)) || hold || song == nullptr;
            float reveal = UiState::motion("mini#coverHover", over ? 1.0f : 0.0f, 15.0f);
            bool claimOverlay = over || reveal > 0.05f;

            if (reveal > 0.001f) {
                UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius,
                                             UiRender::color(0, 0, 0, Ui::round(130.0f * reveal)),
                                             UiRender::color(0, 0, 0, Ui::round(170.0f * reveal)));
            }

            float collapseCx = 20.0f;
            float collapseCy = 15.0f;
            if (claimOverlay) {
                claimRect(collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f);
            }
            if (reveal > 0.001f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * reveal;
                bool hov =
                        !blocked && reveal > 0.45f && NewUi::hit(collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f);
                float lit = UiState::motion("mini#coverShrink", hov ? 1.0f : 0.0f, 18.0f);
                if (lit > 0.01f) {
                    UiRender::roundRect(collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f, 5.0f, white(0.16f * lit));
                }
                SvgIcon::draw(SvgIcon::Shape::ChevronDown, collapseCx, collapseCy, 15.0f, white(0.65f + 0.33f * lit));
                if (hov) {
                    UiCursor::hand();
                    Page::tooltip("收起大封面", collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f);
                }
                if (!blocked && reveal > 0.45f && NewUi::click(collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f)) {
                    UiSound::request(UiSound::TICK);
                    setMode(Mode::Card);
                }

                float room = std::max(0.0f, w - 104.0f);
                auto [missing, locked] = MusicRows::copyrightHint(song);
                std::string title = song ? MusicRows::songTitle(song->name, missing) : "B Music";
                std::string artist = song != nullptr ? song->artists : std::string("双击封面查看歌词");
                syncMarquee(song, title, artist);
                drawMarqueeText(title, 52.0f, 38.0f, 22.0f, room, white(locked ? 0.55f : 0.98f), UiFont::BOLD, 15.0f);
                drawMarqueeText(artist, 52.0f, 60.0f, 18.0f, room, white(0.72f), UiFont::MEDIUM, 13.0f);
                drawLike(song, w - 28.0f, 58.0f, true, blocked || reveal <= 0.45f);
                UiRender::alphaMul = saved;
            }

            drawWindowButtons(w, true, claimOverlay, reveal, blocked || reveal < 0.45f);
            drawTransportFooter(song, w, h, reveal, claimOverlay, blocked);
            if (mode == Mode::Cover) {
                drawVolumePopover(h, blocked);
            }
            UiRender::outline(0.0f, 0.0f, w, h, radius, white(0.16f));

            if (!blocked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                doubleClick(NewUi::mouseX, NewUi::mouseY);
            }
        }

        void drawCardMode(const MusicSearch::Song* song, float w, float h, float radius, bool blocked) {
            CardPalette pal = cardPalette(song);
            UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, pal.top, pal.bottom);
            bool controlsBlocked = blocked || queueRows.holding();
            bool windowHovered = !blocked && NewUi::hit(0.0f, 0.0f, w, h);
            drawCardHeader(song, w, controlsBlocked || volumeOpen);
            if (bodyMode != Mode::Card) {
                bool bodyBlocked = blocked || volumeOpen || bodyMode != mode;
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * smooth(bodyMix);
                if (bodyMode == Mode::Lyrics) {
                    drawLyricsBody(song, w, h, bodyBlocked);
                } else {
                    drawQueueBody(w, h, bodyBlocked, UiRender::mix(pal.top, 0xFFFFFFFFu, 0.08f));
                }
                UiRender::alphaMul = saved;
            }
            drawTransportFooter(song, w, h, 1.0f, true, controlsBlocked);
            if (mode != Mode::Cover) {
                drawVolumePopover(h, controlsBlocked);
            }
            drawWindowButtons(w, windowHovered, true, 1.0f, controlsBlocked);
            UiRender::outline(0.0f, 0.0f, w, h, radius, white(0.14f));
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
        mode = Mode::Card;
        changed = true;
        progressDragging = false;
        volumeOpen = false;
        volumeDragging = false;
        resetScenes();
        marqueeKey.clear();
        subtitle = {};
        previousSubtitle = {};
        MiniBar::reset();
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
        volumeOpen = false;
        volumeDragging = false;
        resetScenes();
        MiniBar::reset();
        VolumePopup::close();
        NewUi::closeMenu();
    }

    float width() {
        return compact() ? MiniBar::WIDTH : WIDTH;
    }

    float restingHeight() {
        return compact() ? MiniBar::restingHeight() : CARD_H;
    }

    bool growsUp() {
        return !compact();
    }

    float height() {
        if (compact()) {
            return MiniBar::height();
        }
        switch (mode) {
            case Mode::Cover: return COVER_H;
            case Mode::Lyrics:
            case Mode::Queue: return TALL_H;
            default: return CARD_H;
        }
    }

    void beginMove() {
        if (!on || !ThemeStyle::animations()) {
            moveOn = false;
            return;
        }
        float from = shownHeight();
        moveFrom = from;
        moveAt = steadyNow();
        moveOn = true;
    }

    bool moving() {
        return moveOn && steadyNow() - moveAt < MOVE_SEC && std::fabs(moveFrom - height()) > 0.5f;
    }

    float shownHeight() {
        float target = height();
        if (!moving()) {
            return target;
        }
        float t = std::clamp((float) ((steadyNow() - moveAt) / MOVE_SEC), 0.0f, 1.0f);
        return target + (moveFrom - target) * std::pow(1.0f - t, 3.0f);
    }

    float windowHeight() {
        return moving() ? std::max(moveFrom, height()) : height();
    }

    void setWindowFollows(bool value) {
        windowFollows = value;
    }

    void setCanRise(bool value) {
        canRise = value;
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
        if (!on || moving() || NewUi::popupOpen || !UiOverlays::isEmpty() || UiOverlays::blocks(x, y)) {
            return false;
        }
        if (compact()) {
            return MiniBar::isDragArea(x, y);
        }
        if (queueRows.dragging() || progressDragging || volumeOpen || volumeDragging || x < 0.0f || x >= WIDTH ||
            y < 0.0f || y >= height()) {
            return false;
        }
        return !hitsControl(x, y);
    }

    bool doubleClick(float x, float y) {
        if (!on || compact() || mode != Mode::Cover || progressDragging || NewUi::popupOpen || !UiOverlays::isEmpty()) {
            return false;
        }
        if (x < 0.0f || x >= WIDTH || y < 28.0f || y >= COVER_H - FOOTER_H || hitsControl(x, y)) {
            return false;
        }
        double now = ImGui::GetTime();
        if (now - lastToggleAt < 0.25) {
            return false;
        }
        lastToggleAt = now;
        UiSound::request(UiSound::TICK);
        setMode(Mode::Lyrics);
        return true;
    }

    void draw(float w, float h, float radius) {
        controls.clear();
        const MusicSearch::Song* song = Player::current();
        bool blocked = !UiOverlays::isEmpty();
        bool shifting = moving();
        if (moveOn && !shifting) {
            moveOn = false;
            changed = true;
        }
        float cardH = h;
        float top = 0.0f;
        if (shifting) {
            UiState::keepLive();
            if (!windowFollows) {
                cardH = std::min(h, shownHeight());
                top = growsUp() && canRise ? h - cardH : 0.0f;
            }
        }
        float savedOffset = UiRender::offsetY;
        float savedMouse = NewUi::mouseY;
        UiRender::offsetY = savedOffset + top * UiRender::uiScale;
        NewUi::mouseY = savedMouse - top;

        if (compact()) {
            MiniBar::draw(w, cardH, radius);
        } else {
            advanceScenes();
            if (coverMix < 1.0f) {
                drawCardMode(song, w, cardH, radius, blocked || mode == Mode::Cover);
            }
            if (coverMix > 0.0f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * smooth(coverMix);
                drawCoverMode(song, w, cardH, radius, blocked || mode != Mode::Cover);
                UiRender::alphaMul = saved;
            }
        }
        UiRender::offsetY = savedOffset;
        NewUi::mouseY = savedMouse;

        if (UiInput::focused.empty() && UiOverlays::isEmpty() && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt &&
            ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
            MainWindow::togglePlayback();
        }
        if (UiOverlays::isEmpty() && NewUi::takeEscape()) {
            if (compact()) {
                MiniBar::collapse();
            } else if (volumeOpen) {
                volumeOpen = false;
            } else if (mode != Mode::Card) {
                UiSound::request(UiSound::TICK);
                setMode(Mode::Card);
            }
        }
    }

    bool compact() {
        if (compactState < 0) {
            compactState = Json::boolean(Config::data(), "miniPlayerCompact", false) ? 1 : 0;
        }
        return compactState == 1;
    }

    void setCompact(bool value) {
        if (on) {
            leave();
        }
        compactState = value ? 1 : 0;
        Config::data()["miniPlayerCompact"] = value;
        Config::save();
    }

    bool hideFromTaskbar() {
        if (hideTaskbarState < 0) {
            hideTaskbarState = Json::boolean(Config::data(), "miniPlayerHideTaskbar", false) ? 1 : 0;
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
