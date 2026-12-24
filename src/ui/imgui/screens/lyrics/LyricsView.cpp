#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsMotion.h"
#include "ui/imgui/screens/lyrics/LyricsScroll.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace LyricsView {

    namespace {
        constexpr float TOGGLE = 30.0f;
        constexpr float TOGGLE_GAP = 6.0f;
        constexpr float RAIL_GAP = 4.0f;
        constexpr float VOLUME_W = 168.0f;
        constexpr float VOLUME_GAP = 8.0f;
        constexpr float VOLUME_PAD = 16.0f;
        constexpr float VOLUME_TRACK = 4.0f;

        LyricsScroll::View page;
        LyricsScroll::View offlinePage;
        bool volumeOpen = false;
        bool volumeDrag = false;
        float clock = 0.0f;

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }
    }

    void translationButton(float x, float y, bool blocked) {
        bool on = LyricsScroll::translationOn();
        bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
        float lit = UiState::motion("lyrics#translation", hovered ? 1.0f : 0.0f, 18.0f);
        float active = UiState::motion("lyrics#translationOn", on ? 1.0f : 0.0f, 14.0f);
        float base = 0.4f + 0.52f * active;
        SvgIcon::draw(SvgIcon::Shape::Languages, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                      white(base + (1.0f - base) * 0.45f * lit));
        if (hovered) {
            UiCursor::hand();
            Page::tooltip(on ? "隐藏翻译" : "显示翻译", x, y, TOGGLE, TOGGLE);
        }
        if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
            UiSound::request(UiSound::TICK);
            LyricsScroll::setTranslation(!on);
        }
    }

    void romanizationButton(float x, float y, bool blocked) {
        bool on = LyricsScroll::romanizationOn();
        bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
        float lit = UiState::motion("lyrics#romanization", hovered ? 1.0f : 0.0f, 18.0f);
        float active = UiState::motion("lyrics#romanizationOn", on ? 1.0f : 0.0f, 14.0f);
        float base = 0.4f + 0.52f * active;
        SvgIcon::draw(SvgIcon::Shape::Romanization, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                      white(base + (1.0f - base) * 0.45f * lit));
        if (hovered) {
            UiCursor::hand();
            Page::tooltip(on ? "隐藏罗马音" : "显示罗马音", x, y, TOGGLE, TOGGLE);
        }
        if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
            UiSound::request(UiSound::TICK);
            LyricsScroll::setRomanization(!on);
        }
    }

    namespace {
        SvgIcon::Shape volumeShape() {
            if (Player::muted() || Player::volume() <= 0.0f) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        std::string volumeHint() {
            float level = Player::muted() ? 0.0f : std::clamp(Player::volume(), 0.0f, 1.0f);
            return std::to_string((int) std::lround(level * 100.0f)) + "%";
        }

        bool nudgeVolume() {
            if (NewUi::wheel() == 0.0f) {
                return false;
            }
            float base = Player::muted() ? 0.0f : Player::volume();
            Player::setVolume(std::clamp(base + NewUi::wheel() * 0.05f, 0.0f, 1.0f));
            Player::setMuted(false);
            Player::remember();
            return true;
        }

        void volumeButton(float x, float y, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            bool scrolled = hovered && nudgeVolume();
            float lit = UiState::motion("lyrics#volume", hovered || volumeOpen ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(volumeShape(), x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f, white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                if (!volumeOpen) {
                    Page::tooltip(volumeHint(), x, y, TOGGLE, TOGGLE);
                    NewUi::tooltipKey = "lyrics#volume";
                    if (scrolled) {
                        NewUi::tooltipImmediate("lyrics#volume");
                    }
                }
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                volumeOpen = !volumeOpen;
            }
        }

        void desktopButton(float x, float y, bool blocked) {
            bool on = DesktopLyrics::enabled();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float glow = UiState::motion("lyrics#desktop", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#desktopOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Captions, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "关闭桌面歌词" : "打开桌面歌词", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                DesktopLyrics::setEnabled(!on);
            }
        }

        void volumePanel(float x, float y, float buttonX, float buttonY, bool blocked) {
            if (volumeOpen && !volumeDrag &&
                (!UiOverlays::isEmpty() ||
                 ((NewUi::pendingClick || NewUi::rightClick) && !NewUi::rawHit(x, y, VOLUME_W, TOGGLE) &&
                  !NewUi::rawHit(buttonX, buttonY, TOGGLE, TOGGLE)))) {
                volumeOpen = false;
            }
            float open = UiState::motion("lyrics#volumeOpen", volumeOpen ? 1.0f : 0.0f, 16.0f);
            if (open < 0.01f) {
                return;
            }
            float shownX = x + (1.0f - open) * 8.0f;
            float trackX = shownX + VOLUME_PAD;
            float trackW = VOLUME_W - VOLUME_PAD * 2.0f;
            float cy = y + TOGGLE * 0.5f;
            bool live = !blocked && volumeOpen;
            if (live && NewUi::press(x, y, VOLUME_W, TOGGLE)) {
                volumeDrag = true;
            }
            float level = Player::muted() ? 0.0f : std::clamp(Player::volume(), 0.0f, 1.0f);
            if (volumeDrag) {
                if (!NewUi::mouseDown) {
                    volumeDrag = false;
                    Player::remember();
                } else {
                    level = std::clamp((NewUi::mouseX - trackX) / trackW, 0.0f, 1.0f);
                    Player::setVolume(level);
                    Player::setMuted(false);
                }
            }
            if (live && NewUi::hit(x, y, VOLUME_W, TOGGLE)) {
                UiCursor::hand();
                nudgeVolume();
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiRender::roundRect(shownX, y, VOLUME_W, TOGGLE, TOGGLE * 0.5f, white(0.14f));
            UiRender::roundRect(trackX, cy - VOLUME_TRACK * 0.5f, trackW, VOLUME_TRACK, VOLUME_TRACK * 0.5f,
                                white(0.22f));
            if (level > 0.0f) {
                UiRender::roundRect(trackX, cy - VOLUME_TRACK * 0.5f, std::max(VOLUME_TRACK, trackW * level),
                                    VOLUME_TRACK, VOLUME_TRACK * 0.5f, white(0.92f));
            }
            UiRender::alphaMul = saved;
        }

        int motionState = -1;

        struct Rail {
            float x = 0.0f;
            float translationY = 0.0f;
            float romanizationY = 0.0f;
            float volumeY = 0.0f;
            float panelX = 0.0f;
            float desktopY = 0.0f;
            float modeY = 0.0f;
            float exportY = 0.0f;
            bool translation = false;
            bool romanization = false;
            bool desktop = false;
            bool exporting = false;
        };

        Rail railFor(float x, float y, float w, float h) {
            Rail rail;
            rail.x = x + w - TOGGLE;
            float cursorY = y + h - TOGGLE - 4.0f;
            rail.translation = Lyrics::translated();
            rail.translationY = cursorY;
            if (rail.translation) {
                cursorY -= TOGGLE + TOGGLE_GAP;
            }
            rail.romanization = Lyrics::romanized();
            rail.romanizationY = cursorY;
            if (rail.romanization) {
                cursorY -= TOGGLE + TOGGLE_GAP;
            }
            rail.volumeY = cursorY;
            rail.panelX = rail.x - VOLUME_GAP - VOLUME_W;
            rail.desktop = DesktopLyrics::supported();
            rail.desktopY = rail.volumeY - TOGGLE - TOGGLE_GAP;
            rail.modeY = (rail.desktop ? rail.desktopY : rail.volumeY) - TOGGLE - TOGGLE_GAP;
            rail.exporting = LyricsExport::available() || LyricsExport::running();
            rail.exportY = rail.modeY - TOGGLE - TOGGLE_GAP;
            return rail;
        }

        bool overRail(const Rail& rail) {
            return (rail.translation && NewUi::rawHit(rail.x, rail.translationY, TOGGLE, TOGGLE)) ||
                    (rail.romanization && NewUi::rawHit(rail.x, rail.romanizationY, TOGGLE, TOGGLE)) ||
                    (rail.desktop && NewUi::rawHit(rail.x, rail.desktopY, TOGGLE, TOGGLE)) ||
                    NewUi::rawHit(rail.x, rail.volumeY, TOGGLE, TOGGLE) ||
                    NewUi::rawHit(rail.x, rail.modeY, TOGGLE, TOGGLE) ||
                    (rail.exporting && NewUi::rawHit(rail.x, rail.exportY, TOGGLE, TOGGLE)) ||
                    ((volumeOpen || volumeDrag) && NewUi::rawHit(rail.panelX, rail.volumeY, VOLUME_W, TOGGLE));
        }

        void modeButton(float x, float y, bool blocked) {
            bool on = motion();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float glow = UiState::motion("lyrics#mode", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#modeOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Clapperboard, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "切换到滚动歌词" : "切换到动态歌词", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                setMotion(!on);
            }
        }

        void exportButton(float x, float y, bool blocked) {
            bool busy = LyricsExport::running();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float glow = UiState::motion("lyrics#export", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#exportOn", busy ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Video, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(busy ? "查看导出进度" : "导出歌词视频", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                LyricsExport::open();
            }
        }

        void drawRail(const Rail& rail, bool blocked) {
            if (rail.translation) {
                translationButton(rail.x, rail.translationY, blocked);
            }
            if (rail.romanization) {
                romanizationButton(rail.x, rail.romanizationY, blocked);
            }
            volumePanel(rail.panelX, rail.volumeY, rail.x, rail.volumeY, blocked);
            volumeButton(rail.x, rail.volumeY, blocked);
            if (rail.desktop) {
                desktopButton(rail.x, rail.desktopY, blocked);
            }
            modeButton(rail.x, rail.modeY, blocked);
            if (rail.exporting) {
                exportButton(rail.x, rail.exportY, blocked);
            }
        }
    }

    bool motion() {
        if (motionState < 0) {
            motionState = Config::data().value("lyricMode", std::string("scroll")) == "motion" ? 1 : 0;
        }
        return motionState == 1;
    }

    bool staged() {
        Lyrics::State state = Lyrics::state();
        return motion() && (state == Lyrics::State::Loading || (state == Lyrics::State::Ready && Lyrics::synced()));
    }

    float railRow(float right, float cy, bool blocked) {
        float y = cy - TOGGLE * 0.5f;
        float x = right - TOGGLE;
        if (Lyrics::translated()) {
            translationButton(x, y, blocked);
            x -= TOGGLE + TOGGLE_GAP;
        }
        if (Lyrics::romanized()) {
            romanizationButton(x, y, blocked);
            x -= TOGGLE + TOGGLE_GAP;
        }
        float volumeX = x;
        volumePanel(volumeX + TOGGLE - VOLUME_W, y - TOGGLE - VOLUME_GAP, volumeX, y, blocked);
        volumeButton(volumeX, y, blocked);
        x -= TOGGLE + TOGGLE_GAP;
        if (DesktopLyrics::supported()) {
            desktopButton(x, y, blocked);
            x -= TOGGLE + TOGGLE_GAP;
        }
        modeButton(x, y, blocked);
        if (LyricsExport::available() || LyricsExport::running()) {
            x -= TOGGLE + TOGGLE_GAP;
            exportButton(x, y, blocked);
        }
        if (!blocked && NewUi::rightClick &&
            (NewUi::hit(x, y, right - x, TOGGLE) ||
             ((volumeOpen || volumeDrag) &&
              NewUi::hit(volumeX + TOGGLE - VOLUME_W, y - TOGGLE - VOLUME_GAP, VOLUME_W, TOGGLE)))) {
            NewUi::rightClick = false;
        }
        return x;
    }

    void setMotion(bool on) {
        if (on) {
            page.release();
        }
        motionState = on ? 1 : 0;
        Config::data()["lyricMode"] = on ? "motion" : "scroll";
        Config::save();
        LyricsMotion::reset();
    }

    void reset() {
        page.release();
        page.clear();
        LyricsMotion::reset();
        volumeOpen = false;
        volumeDrag = false;
    }

    void drawOffline(float x, float y, float w, float h, bool motionMode, bool fresh) {
        LyricsMotion::swapScene();
        if (fresh) {
            offlinePage.clear();
            LyricsMotion::reset();
        }
        if (motionMode) {
            LyricsMotion::draw(x, y, w, h, 1.0f);
        } else if (w >= 60.0f && h >= 60.0f) {
            LyricsScroll::Frame frame;
            frame.x = x;
            frame.y = y;
            frame.w = w;
            frame.h = h;
            frame.delta = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
            frame.blocked = true;
            offlinePage.draw(frame, LyricsScroll::metricsFor(w));
        }
        LyricsMotion::swapScene();
    }

    void draw(float x, float y, float w, float h, float alpha, bool blocked) {
        float dt = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
        clock += dt;
        bool motionStage = staged();
        float scrollW = motionStage ? w : w - TOGGLE - RAIL_GAP;
        if (scrollW < 60.0f || h < 60.0f) {
            page.release();
            return;
        }
        LyricsScroll::Metrics m = LyricsScroll::metricsFor(scrollW);
        if (Lyrics::state() == Lyrics::State::Loading) {
            page.release();
            LyricsScroll::waiting(motionStage ? x + w * 0.5f - m.size * 0.5f : x + LyricsScroll::PAD_X,
                                  y + h * (motionStage ? 0.48f : LyricsScroll::anchorShare()), alpha, clock, m);
            return;
        }
        if (Lyrics::state() != Lyrics::State::Ready) {
            page.release();
            return;
        }
        if (motionStage) {
            page.release();
            LyricsMotion::draw(x, y, w, h, alpha);
            return;
        }
        Rail rail = railFor(x, y, w, h);
        LyricsScroll::Frame frame;
        frame.x = x;
        frame.y = y;
        frame.w = scrollW;
        frame.h = h;
        frame.alpha = alpha;
        frame.delta = dt;
        frame.blocked = blocked;
        frame.covered = overRail(rail);
        LyricsScroll::Result result = page.draw(frame, m);
        if (result.menu) {
            volumeOpen = false;
        }
        if (result.drawn) {
            drawRail(rail, blocked);
        }
    }
}
