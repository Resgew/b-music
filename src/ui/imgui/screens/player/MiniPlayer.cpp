#include "ui/imgui/screens/player/MiniPlayer.h"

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
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace MiniPlayer {

    namespace {
        enum class Mode { Compact, Cover, Lyrics, Queue };

        constexpr float SMALL_COVER = 56.0f;
        constexpr float SMALL_COVER_X = 18.0f;
        constexpr float SMALL_COVER_Y = 20.0f;
        constexpr float SMALL_COVER_RADIUS = 6.0f;
        constexpr float FOOTER_H = 84.0f;
        constexpr float HEADER_BOTTOM = 86.0f;
        constexpr float QUEUE_ROW_H = 44.0f;
        constexpr float COVER_FADE_SEC = 0.35f;
        constexpr double DOUBLE_CLICK = 0.35;

        struct MiniLyricBlock {
            int startMs = 0;
            bool credit = false;
            std::vector<std::string> primaryRows;
            std::vector<std::string> transRows;
            float y = 0.0f;
            float height = 0.0f;
        };

        bool on = false;
        Mode mode = Mode::Compact;
        bool changed = false;
        bool queueCenter = false;
        bool progressDragging = false;
        float progressValue = 0.0f;
        bool volumeOpen = false;
        bool volumeDragging = false;
        int hideTaskbarState = -1;
        bool hideTaskbarSupported = true;
        float queueOffset = 0.0f;
        float queueSmooth = 0.0f;
        size_t lastQueueRow = (size_t) -1;
        double lastQueueClick = 0.0;
        double lastToggleAt = -10.0;
        std::string marqueeKey;
        double marqueeStartAt = 0.0;

        std::string bigCoverUrl;
        std::string bigCoverPrevUrl;
        int bigCoverPixels = 0;
        int bigCoverPrevPixels = 0;
        float bigCoverMix = 1.0f;

        std::vector<MiniLyricBlock> lyricBlocks;
        std::int64_t builtLyricSong = -1;
        unsigned builtLyricRev = ~0u;
        bool builtLyricTrans = true;
        unsigned builtLyricFontGen = ~0u;
        float builtLyricWrapW = -1.0f;
        float lyricScrollSmooth = 0.0f;
        float lyricBrowseTarget = 0.0f;
        float lyricBrowseIdle = 0.0f;
        bool lyricBrowsing = false;
        bool lyricPlaced = false;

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

        void setMode(Mode next) {
            if (mode == next) {
                return;
            }
            mode = next;
            changed = true;
            progressDragging = false;
            volumeOpen = false;
            volumeDragging = false;
            VolumePopup::close();
            NewUi::closeMenu();
            if (mode == Mode::Queue) {
                queueCenter = true;
            } else if (mode == Mode::Lyrics) {
                lyricBrowsing = false;
                lyricPlaced = false;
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
            uint32_t mid = 0;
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
            return {tone(1.05f), tone(1.0f), tone(0.92f)};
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

        void syncMarqueeKey(const MusicSearch::Song* song, const std::string& title, const std::string& subtitle) {
            std::string key = std::to_string(song != nullptr ? song->id : 0) + "\n" + title + "\n" + subtitle;
            if (key != marqueeKey) {
                marqueeKey = std::move(key);
                marqueeStartAt = ImGui::GetTime();
            }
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
            double elapsed = std::max(0.0, ImGui::GetTime() - marqueeStartAt);
            double phase = std::fmod(elapsed, period);
            float shift = phase <= HOLD_SEC ? 0.0f : (float) ((phase - HOLD_SEC) * SPEED_PX);
            UiState::keepLive();

            UiRender::scissor(x, y, room, h);
            UiFont::Fade fade;
            fade.left = shift > 1.0f ? x : -10000.0f;
            fade.top = -10000.0f;
            fade.right = x + room;
            fade.bottom = 10000.0f;
            fade.band = std::min(14.0f, room * 0.2f);
            fade.strength = 1.0f;
            UiFont::setFade(fade);

            UiRender::textLine(text, x - shift, y, h, color, font, size);
            if (x - shift + tw + GAP < x + room) {
                UiRender::textLine(text, x - shift + tw + GAP, y, h, color, font, size);
            }

            UiFont::clearFade();
            UiRender::unscissor();
        }

        void drawCardHeader(const MusicSearch::Song* song, float w, bool blocked) {
            UiRender::shadow(SMALL_COVER_X, SMALL_COVER_Y + 1.0f, SMALL_COVER, SMALL_COVER, SMALL_COVER_RADIUS, 10.0f,
                             2.0f, UiRender::color(0, 0, 0, 52));
            MusicRows::cover(song != nullptr ? song->cover : std::string(), SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER,
                             SMALL_COVER_RADIUS, Icon::MUSIC);
            claimRect(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER);
            bool coverHov = !blocked && NewUi::hit(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER);
            float coverLit = UiState::motion("mini#smallCover", coverHov ? 1.0f : 0.0f, 18.0f);
            if (coverLit > 0.01f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * coverLit;
                UiRender::roundRect(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER, SMALL_COVER_RADIUS,
                                    UiRender::color(0, 0, 0, 110));
                SvgIcon::draw(SvgIcon::Shape::ChevronUp, SMALL_COVER_X + SMALL_COVER * 0.5f,
                              SMALL_COVER_Y + SMALL_COVER * 0.5f, 18.0f, 0xF5FFFFFFu);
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
            if (song != nullptr && !blocked && NewUi::hit(SMALL_COVER_X, SMALL_COVER_Y, SMALL_COVER, SMALL_COVER) &&
                NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(*song, 0, NewUi::mouseX, NewUi::mouseY);
            }

            float textX = SMALL_COVER_X + SMALL_COVER + 14.0f;
            float textRoom = std::max(0.0f, w - textX - 18.0f);
            bool locked = song != nullptr && Player::copyrightLocked(*song);
            std::string title = song != nullptr ? song->name : std::string("B Music");
            if (locked) {
                title += " (无版权)";
            }
            std::string subtitle;
            if (song == nullptr) {
                subtitle = "没有正在播放的歌曲";
            } else if (!song->album.empty() && !song->artists.empty()) {
                subtitle = song->artists + " — " + song->album;
            } else if (!song->artists.empty()) {
                subtitle = song->artists;
            } else {
                subtitle = song->album;
            }

            syncMarqueeKey(song, title, subtitle);
            drawMarqueeText(title, textX, 29.0f, 21.0f, textRoom, locked ? white(0.52f) : white(0.98f), UiFont::BOLD,
                            14.5f);
            drawMarqueeText(subtitle, textX, 50.0f, 19.0f, textRoom, white(0.70f), UiFont::MEDIUM, 13.5f);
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
            float trackH = 3.5f + 1.5f * seekLit;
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
            if (total > 0.0) {
                float thumbR = (mode == Mode::Lyrics ? 3.5f : 2.2f * seekLit) + 1.5f * seekLit;
                if (thumbR > 0.5f) {
                    UiRender::circle(trackX + trackW * done, seekCy, thumbR, 0xFFFFFFFFu);
                }
            }
            if (seekHov || progressDragging) {
                UiCursor::hand();
            }

            auto iconBtn = [&](const char* id, SvgIcon::Shape shape, const std::string& hint, float cx, float size,
                               bool filled, bool activePill, bool disabled, float restA) {
                float boxW = activePill ? 38.0f : 32.0f;
                float boxH = 28.0f;
                float bx = cx - boxW * 0.5f;
                float by = btnCy - boxH * 0.5f;
                bool hov = !buttonsBlocked && !disabled && NewUi::hit(bx, by, boxW, boxH);
                float lit = UiState::motion(id, hov ? 1.0f : 0.0f, 18.0f);
                float pillA = activePill ? (0.22f + 0.08f * lit) : (0.12f * lit);
                if (pillA > 0.005f) {
                    UiRender::roundRect(cx - 19.0f, by, 38.0f, boxH, 6.0f, white(pillA));
                }
                float inkA = disabled ? 0.32f : (activePill ? 0.98f : (restA + (1.0f - restA) * lit));
                SvgIcon::draw(shape, cx, btnCy, size, white(inkA), filled, 1.75f);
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

            bool silent = Player::muted() || Player::volume() <= 0.0f;
            SvgIcon::Shape volShape = silent
                    ? SvgIcon::Shape::VolumeMute
                    : (Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh);
            int volPercent = silent ? 0 : (int) std::lround(Player::volume() * 100.0f);
            std::string volHint =
                    VolumePopup::isOpen() ? "" : (silent ? "音量 (静音)" : "音量 " + std::to_string(volPercent) + "%");
            if (!buttonsBlocked && NewUi::hit(volCx - 16.0f, btnCy - 14.0f, 32.0f, 28.0f) && NewUi::wheel() != 0.0f) {
                float base = Player::muted() ? 0.0f : Player::volume();
                Player::setVolume(std::clamp(base + NewUi::wheel() * 0.05f, 0.0f, 1.0f));
                if (Player::muted()) {
                    Player::setMuted(false);
                }
                Player::remember();
            }
            if (iconBtn("mini#btnVol", volShape, volumeOpen ? "" : volHint, volCx, 17.5f, false, false, false,
                        volumeOpen ? 1.0f : 0.78f)) {
                volumeOpen = !volumeOpen;
            }

            bool idle = song == nullptr;
            if (iconBtn("mini#btnMore", SvgIcon::Shape::Ellipsis, "更多", moreCx, 16.5f, false, false, idle, 0.78f) &&
                song != nullptr) {
                NewUi::closeMenu();
                MusicMenus::song(*song, 0, moreCx, btnCy - 14.0f);
            }

            if (iconBtn("mini#btnPrev", SvgIcon::Shape::Previous, "上一首", prevCx, 16.5f, false, false, idle, 0.90f)) {
                MainWindow::skip(false);
            }

            bool playLocked = Player::toggleLocked() || idle;
            if (Player::waiting()) {
                Page::spinner(playCx, btnCy, 7.5f, white(0.95f));
            } else {
                bool playing = Player::state() == Player::State::Playing;
                float morphT = UiState::motion("mini#playMorph", playing ? 0.0f : 1.0f, 14.0f);
                float playBox = 32.0f;
                float pbx = playCx - playBox * 0.5f;
                float pby = btnCy - 14.0f;
                bool playHov = !buttonsBlocked && !playLocked && NewUi::hit(pbx, pby, playBox, 28.0f);
                float playLit = UiState::motion("mini#btnPlay", playHov ? 1.0f : 0.0f, 18.0f);
                if (playLit > 0.01f) {
                    UiRender::roundRect(playCx - 19.0f, pby, 38.0f, 28.0f, 6.0f, white(0.12f * playLit));
                }
                SvgIcon::morph(morphT, playCx, btnCy, 19.5f, white(playLocked ? 0.32f : (0.94f + 0.06f * playLit)));
                if (playHov) {
                    UiCursor::hand();
                    Page::tooltip(playing ? "暂停" : "播放", pbx, pby, playBox, 28.0f);
                }
                if (!buttonsBlocked && !playLocked && NewUi::click(pbx, pby, playBox, 28.0f)) {
                    UiSound::request(UiSound::TICK);
                    MainWindow::togglePlayback();
                }
            }

            if (iconBtn("mini#btnNext", SvgIcon::Shape::Next, "下一首", nextCx, 16.5f, false, false, idle, 0.90f)) {
                MainWindow::skip(true);
            }

            bool lyricsActive = mode == Mode::Lyrics;
            if (iconBtn("mini#btnLyrics", SvgIcon::Shape::Captions, lyricsActive ? "收起歌词" : "显示歌词", lyricCx,
                        17.0f, false, lyricsActive, false, 0.78f)) {
                setMode(lyricsActive ? Mode::Compact : Mode::Lyrics);
            }

            bool queueActive = mode == Mode::Queue;
            if (iconBtn("mini#btnQueue", SvgIcon::Shape::ListMusic, queueActive ? "收起播放列表" : "播放列表", queueCx,
                        17.0f, false, queueActive, false, 0.78f)) {
                setMode(queueActive ? Mode::Compact : Mode::Queue);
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
            if (mode == Mode::Cover) {
                UiRender::blur(popX, drawY, POP_W, POP_H, POP_H * 0.5f, 16.0f, true);
            }
            UiRender::roundRect(popX, drawY, POP_W, POP_H, POP_H * 0.5f, white(0.14f));
            UiRender::roundRect(trackX, drawCy - TRACK_H * 0.5f, trackW, TRACK_H, TRACK_H * 0.5f, white(0.22f));
            if (val > 0.0f) {
                UiRender::roundRect(trackX, drawCy - TRACK_H * 0.5f, std::max(TRACK_H, trackW * val), TRACK_H,
                                    TRACK_H * 0.5f, white(0.92f));
            }
            UiRender::alphaMul = saved;
        }

        void rebuildMiniLyrics(std::int64_t songId, unsigned rev, bool showTrans, unsigned fontGen, float wrapW) {
            lyricBlocks.clear();
            float cursor = 0.0f;
            for (const Lyrics::Line& line : Lyrics::lines()) {
                if (line.interlude || line.text.empty()) {
                    continue;
                }
                MiniLyricBlock block;
                block.startMs = line.start;
                block.credit = line.credit;
                float pSize = line.credit ? 13.5f : 21.5f;
                float pRowH = line.credit ? 20.0f : 30.0f;
                int pFont = line.credit ? UiFont::MEDIUM : UiFont::BOLD;
                block.primaryRows = UiFont::wrap(line.text, pFont, pSize, wrapW);
                if (block.primaryRows.empty()) {
                    block.primaryRows.push_back(line.text);
                }
                float bh = (float) block.primaryRows.size() * pRowH;
                if (!line.credit && showTrans && !line.translation.empty()) {
                    block.transRows = UiFont::wrap(line.translation, UiFont::MEDIUM, 14.5f, wrapW);
                    if (!block.transRows.empty()) {
                        bh += 4.0f + (float) block.transRows.size() * 21.0f;
                    }
                }
                block.y = cursor;
                block.height = bh;
                cursor += bh + (line.credit ? 8.0f : 22.0f);
                lyricBlocks.push_back(std::move(block));
            }
            builtLyricSong = songId;
            builtLyricRev = rev;
            builtLyricTrans = showTrans;
            builtLyricFontGen = fontGen;
            builtLyricWrapW = wrapW;
            lyricPlaced = false;
            lyricBrowsing = false;
        }

        void drawLyricsBody(const MusicSearch::Song* song, float w, float h, bool blocked) {
            float viewTop = HEADER_BOTTOM + 4.0f;
            float viewBottom = h - FOOTER_H - 4.0f;
            float viewH = std::max(1.0f, viewBottom - viewTop);
            float padX = 26.0f;
            float wrapW = std::max(120.0f, w - padX * 2.0f);
            float midY = viewTop + viewH * 0.45f;

            auto noteLine = [&](const char* note) {
                UiRender::textLine(note, padX, midY - 12.0f, 24.0f, white(0.62f), UiFont::BOLD, 17.0f);
            };

            if (song == nullptr) {
                noteLine("没有正在播放的歌曲");
                return;
            }
            Lyrics::State state = Lyrics::state();
            if (state == Lyrics::State::Loading || (Lyrics::song() != song->id && state != Lyrics::State::Failed)) {
                Page::spinner(w * 0.5f, midY, 10.0f, white(0.75f));
                return;
            }
            if (state == Lyrics::State::Failed) {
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

            bool showTrans = Json::boolean(Config::data(), "lyricTranslation", true);
            unsigned rev = Lyrics::revision();
            unsigned fontGen = UiFont::generation();
            if (builtLyricSong != song->id || builtLyricRev != rev || builtLyricTrans != showTrans ||
                builtLyricFontGen != fontGen || std::fabs(builtLyricWrapW - wrapW) > 0.5f) {
                rebuildMiniLyrics(song->id, rev, showTrans, fontGen, wrapW);
            }
            if (lyricBlocks.empty()) {
                noteLine("纯音乐，请欣赏");
                return;
            }

            bool hasTransBtn = Lyrics::translated();
            float transW = 44.0f;
            float transH = 30.0f;
            float transX = w - 18.0f - transW;
            float transY = viewBottom - transH - 2.0f;
            if (hasTransBtn) {
                claimRect(transX, transY, transW, transH);
            }
            bool overTransBtn = hasTransBtn && NewUi::rawHit(transX, transY, transW, transH);

            bool synced = Lyrics::synced();
            int nowMs = (int) std::floor(Player::position() * 1000.0);
            int activeIdx = -1;
            int leadIdx = -1;
            if (synced) {
                for (int i = 0; i < (int) lyricBlocks.size(); i++) {
                    if (lyricBlocks[(size_t) i].credit) {
                        continue;
                    }
                    if (lyricBlocks[(size_t) i].startMs <= nowMs) {
                        activeIdx = i;
                    }
                    if (lyricBlocks[(size_t) i].startMs <= nowMs + 160) {
                        leadIdx = i;
                    } else {
                        break;
                    }
                }
            }

            float anchorY = viewTop + 56.0f;
            float minScroll = lyricBlocks.front().y - anchorY;
            float maxScroll =
                    std::max(minScroll, lyricBlocks.back().y + lyricBlocks.back().height - (viewBottom - 36.0f));
            float autoGoal = minScroll;
            if (synced && leadIdx >= 0) {
                autoGoal = std::clamp(lyricBlocks[(size_t) leadIdx].y - anchorY, minScroll, maxScroll);
            }

            if (!blocked && NewUi::hit(0.0f, viewTop, w, viewH) && NewUi::wheel() != 0.0f) {
                if (!lyricBrowsing) {
                    lyricBrowsing = true;
                    lyricBrowseTarget = lyricPlaced ? lyricScrollSmooth : autoGoal;
                }
                lyricBrowseTarget = std::clamp(lyricBrowseTarget - NewUi::wheel() * 44.0f, minScroll, maxScroll);
                lyricBrowseIdle = 0.0f;
            }

            float goal = (!synced || lyricBrowsing) ? (lyricBrowsing ? lyricBrowseTarget : minScroll) : autoGoal;
            if (!lyricPlaced) {
                lyricScrollSmooth = goal;
                lyricPlaced = true;
            } else {
                lyricScrollSmooth = UiRender::approach(lyricScrollSmooth, goal, 11.0f);
                if (std::fabs(lyricScrollSmooth - goal) > 0.2f) {
                    UiState::keepLive();
                }
            }

            UiRender::scissor(0.0f, viewTop, w, viewH);
            int clickedIdx = -1;
            bool anyHovered = false;
            float topFade = 28.0f;
            float botFade = 52.0f;
            for (int i = 0; i < (int) lyricBlocks.size(); i++) {
                const MiniLyricBlock& block = lyricBlocks[(size_t) i];
                float top = block.y - lyricScrollSmooth;
                float bottom = top + block.height;
                if (bottom < viewTop - 6.0f || top > viewBottom + 6.0f) {
                    continue;
                }
                float mid = (top + bottom) * 0.5f;
                float tTop = std::clamp((mid - viewTop) / topFade, 0.0f, 1.0f);
                float tBot = std::clamp((viewBottom - mid) / botFade, 0.0f, 1.0f);
                float edgeT = std::min(tTop, tBot);
                float edgeAlpha = edgeT * edgeT * (3.0f - 2.0f * edgeT);
                if (edgeAlpha <= 0.01f) {
                    continue;
                }

                float hitTop = std::max(viewTop, top - 6.0f);
                float hitBot = std::min(viewBottom, bottom + 6.0f);
                bool rowHov = !blocked && synced && !block.credit && !overTransBtn && hitBot > hitTop &&
                        NewUi::hit(padX - 10.0f, hitTop, wrapW + 20.0f, hitBot - hitTop);
                if (rowHov) {
                    anyHovered = true;
                    claimRect(padX - 10.0f, hitTop, wrapW + 20.0f, hitBot - hitTop);
                    UiRender::roundRect(padX - 10.0f, top - 6.0f, wrapW + 20.0f, block.height + 12.0f, 9.0f,
                                        white(0.09f * edgeAlpha));
                    UiCursor::hand();
                    if (NewUi::click(padX - 10.0f, hitTop, wrapW + 20.0f, hitBot - hitTop)) {
                        clickedIdx = i;
                    }
                }

                bool active = synced && i == activeIdx && !block.credit;
                int pFont = block.credit ? UiFont::MEDIUM : UiFont::BOLD;
                float pSize = block.credit ? 13.5f : 21.5f;
                float pRowH = block.credit ? 20.0f : 30.0f;
                float pOpacity = block.credit ? 0.42f : (active ? 0.97f : (rowHov ? 0.78f : 0.46f));
                uint32_t pInk = white(pOpacity * edgeAlpha);
                float cursorY = top;
                for (const std::string& rowText : block.primaryRows) {
                    UiRender::textLine(rowText, padX, cursorY, pRowH, pInk, pFont, pSize);
                    cursorY += pRowH;
                }
                if (!block.transRows.empty()) {
                    cursorY += 4.0f;
                    float tOpacity = active ? 0.78f : (rowHov ? 0.62f : 0.38f);
                    uint32_t tInk = white(tOpacity * edgeAlpha);
                    for (const std::string& tText : block.transRows) {
                        UiRender::textLine(tText, padX, cursorY, 21.0f, tInk, UiFont::MEDIUM, 14.5f);
                        cursorY += 21.0f;
                    }
                }
            }
            UiRender::unscissor();

            if (lyricBrowsing && synced) {
                if (anyHovered) {
                    lyricBrowseIdle = 0.0f;
                } else {
                    lyricBrowseIdle += std::clamp(UiRender::deltaTime(), 0.0f, 0.05f);
                    if (lyricBrowseIdle >= 3.0f) {
                        lyricBrowsing = false;
                    } else {
                        UiState::keepLive();
                    }
                }
            }

            if (clickedIdx >= 0) {
                UiSound::request(UiSound::TICK);
                Player::seek((double) lyricBlocks[(size_t) clickedIdx].startMs / 1000.0);
                if (Player::state() == Player::State::Paused) {
                    Player::resume();
                }
                lyricBrowsing = false;
            }

            if (hasTransBtn) {
                bool hov = !blocked && NewUi::hit(transX, transY, transW, transH);
                float lit = UiState::motion("mini#transPill", hov ? 1.0f : 0.0f, 18.0f);
                float pillA = showTrans ? (0.20f + 0.08f * lit) : (0.10f + 0.08f * lit);
                UiRender::roundRect(transX, transY, transW, transH, 7.0f, white(pillA));
                SvgIcon::draw(SvgIcon::Shape::Languages, transX + transW * 0.5f, transY + transH * 0.5f, 16.5f,
                              white(showTrans ? 0.96f : (0.62f + 0.25f * lit)));
                if (hov) {
                    UiCursor::hand();
                    Page::tooltip(showTrans ? "隐藏翻译" : "显示翻译", transX, transY, transW, transH);
                }
                if (!blocked && NewUi::click(transX, transY, transW, transH)) {
                    UiSound::request(UiSound::TICK);
                    Config::data()["lyricTranslation"] = !showTrans;
                    Config::save();
                }
            }
        }

        bool drawQueueRow(size_t index, const MusicSearch::Song& song, float y, float w, float top, float bottom,
                          bool blocked) {
            float hitTop = std::max(y, top);
            float hitBot = std::min(y + QUEUE_ROW_H, bottom);
            bool hovered = !blocked && hitBot > hitTop && NewUi::hit(10.0f, hitTop, w - 20.0f, hitBot - hitTop);
            if (hovered) {
                claimRect(10.0f, hitTop, w - 20.0f, hitBot - hitTop);
            }
            float lit = UiState::motion("mini#qrow#" + std::to_string(song.id) + "#" + std::to_string(index),
                                        hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(10.0f, y + 2.0f, w - 20.0f, QUEUE_ROW_H - 4.0f, 8.0f, white(0.11f * lit));
            }
            bool current = index == Player::index();
            bool locked = Player::copyrightLocked(song);
            float cy = y + QUEUE_ROW_H * 0.5f;
            float thumbSize = 30.0f;
            float thumbX = 18.0f;
            float thumbY = cy - thumbSize * 0.5f;
            MusicRows::cover(song.cover, thumbX, thumbY, thumbSize, 5.0f, Icon::MUSIC);
            if (hovered && !locked) {
                UiRender::roundRect(thumbX, thumbY, thumbSize, thumbSize, 5.0f, UiRender::color(0, 0, 0, 115));
                SvgIcon::draw(SvgIcon::Shape::Play, thumbX + thumbSize * 0.5f + 0.6f, cy, 11.0f, 0xFFFFFFFFu, true);
                if (NewUi::click(thumbX, thumbY, thumbSize, thumbSize)) {
                    UiSound::request(UiSound::TICK);
                    Player::jump(index);
                    return true;
                }
            } else if (current) {
                UiRender::roundRect(thumbX, thumbY, thumbSize, thumbSize, 5.0f, UiRender::color(0, 0, 0, 105));
                UiWidgets::icon(Ui::glyph(Icon::VOLUME), thumbX + thumbSize * 0.5f, cy, 0xFFFFFFFFu, 11.0f);
            }

            float textX = thumbX + thumbSize + 10.0f;
            std::string length = MusicRows::clock(song.durationMs);
            float lengthW = UiFont::width(length, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
            float room = std::max(0.0f, w - 20.0f - lengthW - 10.0f - textX);
            int font = current ? UiFont::BOLD : UiFont::MEDIUM;
            std::string title = MusicRows::songTitle(song.name, locked, font, UiWidgets::TEXT_CONTROL, room);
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
            if (hovered && !locked && NewUi::click(10.0f, hitTop, w - 20.0f, hitBot - hitTop)) {
                double now = ImGui::GetTime();
                bool twice = lastQueueRow == index && now - lastQueueClick < DOUBLE_CLICK;
                lastQueueRow = twice ? (size_t) -1 : index;
                lastQueueClick = now;
                if (twice) {
                    UiSound::request(UiSound::TICK);
                    Player::jump(index);
                    return true;
                }
            }
            return false;
        }

        void drawQueueBody(float w, float h, bool blocked) {
            float top = HEADER_BOTTOM + 4.0f;
            float bottom = h - FOOTER_H - 4.0f;
            if (bottom <= top) {
                return;
            }
            UiRender::hLine(18.0f, w - 18.0f, top - 2.0f, white(0.12f));
            const std::vector<MusicSearch::Song>& songs = Player::queue();
            float view = bottom - top;
            float maxOffset = std::max(0.0f, (float) songs.size() * QUEUE_ROW_H - view);
            if (queueCenter) {
                queueCenter = false;
                queueOffset = std::clamp((float) Player::place() * QUEUE_ROW_H - view * 0.5f + QUEUE_ROW_H * 0.5f, 0.0f,
                                         maxOffset);
                queueSmooth = queueOffset;
            }
            if (!blocked && NewUi::hit(0.0f, top, w, view) && NewUi::wheel() != 0.0f) {
                queueOffset -= NewUi::wheel() * QUEUE_ROW_H * 2.0f;
            }
            queueOffset = std::clamp(queueOffset, 0.0f, maxOffset);
            queueSmooth = UiRender::snapLayout(UiRender::approach(queueSmooth, queueOffset, 18.0f));
            if (songs.empty()) {
                const char* empty = "播放列表是空的";
                float textW = UiFont::width(empty, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(empty, (w - textW) * 0.5f, top, view, white(0.62f), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                return;
            }
            UiRender::scissor(0.0f, top, w, view);
            size_t first = (size_t) std::max(0.0f, std::floor(queueSmooth / QUEUE_ROW_H));
            for (size_t i = first; i < songs.size(); i++) {
                float y = top - queueSmooth + (float) i * QUEUE_ROW_H;
                if (y > bottom) {
                    break;
                }
                size_t index = Player::slot(i);
                if (index >= songs.size() || drawQueueRow(index, songs[index], y, w, top, bottom, blocked)) {
                    break;
                }
            }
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
                    Page::tooltip("收起为紧凑卡片", collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f);
                }
                if (!blocked && reveal > 0.45f && NewUi::click(collapseCx - 13.0f, collapseCy - 11.0f, 26.0f, 22.0f)) {
                    UiSound::request(UiSound::TICK);
                    setMode(Mode::Compact);
                }

                float room = std::max(0.0f, w - 48.0f);
                bool locked = song != nullptr && Player::copyrightLocked(*song);
                std::string title = song != nullptr ? song->name : std::string("B Music");
                if (locked) {
                    title += " (无版权)";
                }
                std::string artist = song != nullptr ? song->artists : std::string("双击封面查看歌词");
                syncMarqueeKey(song, title, artist);
                drawMarqueeText(title, 24.0f, 38.0f, 22.0f, room, white(locked ? 0.55f : 0.98f), UiFont::BOLD, 15.0f);
                drawMarqueeText(artist, 24.0f, 60.0f, 18.0f, room, white(0.72f), UiFont::MEDIUM, 13.0f);
                UiRender::alphaMul = saved;
            }

            drawWindowButtons(w, true, claimOverlay, reveal, blocked || reveal < 0.45f);
            drawTransportFooter(song, w, h, reveal, claimOverlay, blocked);
            drawVolumePopover(h, blocked);
            UiRender::outline(0.0f, 0.0f, w, h, radius, white(0.16f));

            if (!blocked && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                doubleClick(NewUi::mouseX, NewUi::mouseY);
            }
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
        mode = Mode::Compact;
        changed = true;
        progressDragging = false;
        volumeOpen = false;
        volumeDragging = false;
        lyricBrowsing = false;
        lyricPlaced = false;
        marqueeStartAt = ImGui::GetTime();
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
        VolumePopup::close();
        NewUi::closeMenu();
    }

    float headHeight() {
        return height();
    }

    float height() {
        switch (mode) {
            case Mode::Cover: return COVER_H;
            case Mode::Lyrics:
            case Mode::Queue: return TALL_H;
            default: return COMPACT_H;
        }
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
        if (!on || progressDragging || volumeOpen || volumeDragging || NewUi::popupOpen || !UiOverlays::isEmpty() ||
            UiOverlays::blocks(x, y) || x < 0.0f || x >= WIDTH || y < 0.0f || y >= height()) {
            return false;
        }
        return !hitsControl(x, y);
    }

    bool doubleClick(float x, float y) {
        if (!on || mode != Mode::Cover || progressDragging || NewUi::popupOpen || !UiOverlays::isEmpty()) {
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

        if (mode == Mode::Cover) {
            drawCoverMode(song, w, h, radius, blocked);
        } else {
            CardPalette pal = cardPalette(song);
            UiRender::roundRectGradientV(0.0f, 0.0f, w, h, radius, pal.top, pal.bottom);
            bool windowHovered = !blocked && NewUi::hit(0.0f, 0.0f, w, h);
            drawCardHeader(song, w, blocked || volumeOpen);
            if (mode == Mode::Lyrics) {
                drawLyricsBody(song, w, h, blocked || volumeOpen);
            } else if (mode == Mode::Queue) {
                drawQueueBody(w, h, blocked || volumeOpen);
            }
            drawTransportFooter(song, w, h, 1.0f, true, blocked);
            drawVolumePopover(h, blocked);
            drawWindowButtons(w, windowHovered, true, 1.0f, blocked);
            UiRender::outline(0.0f, 0.0f, w, h, radius, white(0.14f));
        }

        if (UiInput::focused.empty() && UiOverlays::isEmpty() && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyAlt &&
            ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
            MainWindow::togglePlayback();
        }
        if (UiOverlays::isEmpty() && NewUi::takeEscape()) {
            if (volumeOpen) {
                volumeOpen = false;
            } else if (mode != Mode::Compact) {
                UiSound::request(UiSound::TICK);
                setMode(Mode::Compact);
            }
        }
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
