#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/lyrics/AnthologyView.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsMotion.h"
#include "ui/imgui/screens/lyrics/LyricsScroll.h"
#include "app/music/Anthology.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/VolumeControl.h"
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
        constexpr float VOLUME_W = VolumeControl::Panel::WIDTH;
        constexpr float VOLUME_GAP = 8.0f;
        const char* const QUALITY_MENU = "lyrics#quality";

        LyricsScroll::View page;
        LyricsScroll::View offlinePage;
        VolumeControl::Panel volume{"lyrics#volumeOpen", VolumeControl::Panel::Style::Tinted};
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

    void rubyButton(float x, float y, bool blocked) {
        bool on = LyricsScroll::rubyOn();
        bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
        float lit = UiState::motion("lyrics#ruby", hovered ? 1.0f : 0.0f, 18.0f);
        float active = UiState::motion("lyrics#rubyOn", on ? 1.0f : 0.0f, 14.0f);
        float base = 0.4f + 0.52f * active;
        SvgIcon::draw(SvgIcon::Shape::Ruby, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                      white(base + (1.0f - base) * 0.45f * lit));
        if (hovered) {
            UiCursor::hand();
            Page::tooltip(on ? "隐藏振假名" : "显示振假名", x, y, TOGGLE, TOGGLE);
        }
        if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
            UiSound::request(UiSound::TICK);
            LyricsScroll::setRuby(!on);
        }
    }

    namespace {
        SvgIcon::Shape volumeShape() {
            if (Player::muted() || Player::volume() <= 0.0f) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        void volumeButton(float x, float y, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            bool scrolled = hovered && !volume.open && VolumeControl::nudge(NewUi::wheel());
            float lit = UiState::motion("lyrics#volume", hovered || volume.open ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(volumeShape(), x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f, white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                if (!volume.open && volume.alpha < 0.01f) {
                    Page::tooltip(VolumeControl::hint(), x, y, TOGGLE, TOGGLE);
                    NewUi::tooltipKey = "lyrics#volume";
                    if (scrolled) {
                        NewUi::tooltipImmediate("lyrics#volume");
                    }
                }
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                volume.open = !volume.open;
            }
        }

        void qualityButton(float x, float y, float menuRight, float menuBottom, bool blocked) {
            bool menuOpen = PlayerBar::qualityMenuOpen(QUALITY_MENU);
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float lit = UiState::motion("lyrics#quality", hovered || menuOpen ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(SvgIcon::Shape::Quality, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                if (!menuOpen) {
                    Page::tooltip(PlayerBar::qualityHint(), x, y, TOGGLE, TOGGLE);
                }
                if (NewUi::rightClick) {
                    NewUi::rightClick = false;
                }
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                volume.close();
                PlayerBar::openQualityMenu(QUALITY_MENU, menuRight, menuBottom);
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
            bool overButton = NewUi::rawHit(buttonX, buttonY, TOGGLE, TOGGLE);
            bool outside = !overButton && !NewUi::rawHit(x, y, VOLUME_W, TOGGLE);
            bool overlay = !UiOverlays::isEmpty();
            if (overlay || (!volume.dragging && NewUi::rightClick && outside)) {
                volume.close();
            }
            volume.draw(x, y, overButton, blocked || overlay);
        }

        int motionState = -1;

        struct Rail {
            float x = 0.0f;
            float translationY = 0.0f;
            float romanizationY = 0.0f;
            float rubyY = 0.0f;
            float volumeY = 0.0f;
            float panelX = 0.0f;
            float qualityY = 0.0f;
            float desktopY = 0.0f;
            float modeY = 0.0f;
            float exportY = 0.0f;
            float anthologyY = 0.0f;
            bool translation = false;
            bool romanization = false;
            bool ruby = false;
            bool desktop = false;
            bool mode = true;
            bool exporting = false;
            bool anthology = false;
        };

        Rail railFor(float x, float y, float w, float h, bool anthology = false) {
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
            rail.ruby = Lyrics::hasRuby();
            rail.rubyY = cursorY;
            if (rail.ruby) {
                cursorY -= TOGGLE + TOGGLE_GAP;
            }
            rail.volumeY = cursorY;
            rail.panelX = rail.x - VOLUME_GAP - VOLUME_W;
            rail.qualityY = rail.volumeY - TOGGLE - TOGGLE_GAP;
            rail.desktop = DesktopLyrics::supported();
            rail.desktopY = rail.qualityY - TOGGLE - TOGGLE_GAP;
            float topY = rail.desktop ? rail.desktopY : rail.qualityY;
            rail.mode = !anthology;
            if (rail.mode) {
                topY -= TOGGLE + TOGGLE_GAP;
                rail.modeY = topY;
            }
            rail.exporting = LyricsExport::available() || LyricsExport::running();
            if (rail.exporting) {
                topY -= TOGGLE + TOGGLE_GAP;
                rail.exportY = topY;
            }
            rail.anthology = anthology && Anthology::count() > 1;
            if (rail.anthology) {
                topY -= TOGGLE + TOGGLE_GAP;
                rail.anthologyY = topY;
            }
            return rail;
        }

        bool overRail(const Rail& rail) {
            return (rail.translation && NewUi::rawHit(rail.x, rail.translationY, TOGGLE, TOGGLE)) ||
                    (rail.romanization && NewUi::rawHit(rail.x, rail.romanizationY, TOGGLE, TOGGLE)) ||
                    (rail.ruby && NewUi::rawHit(rail.x, rail.rubyY, TOGGLE, TOGGLE)) ||
                    (rail.desktop && NewUi::rawHit(rail.x, rail.desktopY, TOGGLE, TOGGLE)) ||
                    NewUi::rawHit(rail.x, rail.qualityY, TOGGLE, TOGGLE) ||
                    NewUi::rawHit(rail.x, rail.volumeY, TOGGLE, TOGGLE) ||
                    (rail.mode && NewUi::rawHit(rail.x, rail.modeY, TOGGLE, TOGGLE)) ||
                    (rail.exporting && NewUi::rawHit(rail.x, rail.exportY, TOGGLE, TOGGLE)) ||
                    (rail.anthology && NewUi::rawHit(rail.x, rail.anthologyY, TOGGLE, TOGGLE)) ||
                    ((volume.open || volume.dragging) && NewUi::rawHit(rail.panelX, rail.volumeY, VOLUME_W, TOGGLE));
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

        void refreshAnthologyButton(float x, float y, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float lit = UiState::motion("lyrics#anthologyRefresh", hovered ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(SvgIcon::Shape::Refresh, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip("换一篇文选", x, y, TOGGLE, TOGGLE);
                if (NewUi::rightClick) {
                    NewUi::rightClick = false;
                }
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                AnthologyView::refresh();
            }
        }

        void drawRail(const Rail& rail, bool blocked) {
            if (rail.translation) {
                translationButton(rail.x, rail.translationY, blocked);
            }
            if (rail.romanization) {
                romanizationButton(rail.x, rail.romanizationY, blocked);
            }
            if (rail.ruby) {
                rubyButton(rail.x, rail.rubyY, blocked);
            }
            volumePanel(rail.panelX, rail.volumeY, rail.x, rail.volumeY, blocked);
            blocked = blocked || volume.dragging;
            volumeButton(rail.x, rail.volumeY, blocked);
            qualityButton(rail.x, rail.qualityY, rail.x - VOLUME_GAP, rail.qualityY + TOGGLE, blocked);
            if (rail.desktop) {
                desktopButton(rail.x, rail.desktopY, blocked);
            }
            if (rail.mode) {
                modeButton(rail.x, rail.modeY, blocked);
            }
            if (rail.exporting) {
                exportButton(rail.x, rail.exportY, blocked);
            }
            if (rail.anthology) {
                refreshAnthologyButton(rail.x, rail.anthologyY, blocked);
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

    float railRow(float right, float cy, float timeX, bool blocked) {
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
        if (Lyrics::hasRuby()) {
            rubyButton(x, y, blocked);
            x -= TOGGLE + TOGGLE_GAP;
        }
        float volumeX = x;
        float panelX = std::min(volumeX + TOGGLE, timeX - VOLUME_GAP) - VOLUME_W;
        float panelY = y - TOGGLE - 4.0f;
        volumePanel(panelX, panelY, volumeX, y, blocked);
        blocked = blocked || volume.dragging;
        volumeButton(volumeX, y, blocked);
        x -= TOGGLE + TOGGLE_GAP;
        qualityButton(x, y, x + TOGGLE, y - 6.0f, blocked);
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
             ((volume.open || volume.dragging) && NewUi::hit(panelX, panelY, VOLUME_W, TOGGLE)))) {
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

    bool hasSelection() {
        return page.hasSelection();
    }

    void clearSelection() {
        page.clearSelection();
    }

    void reset() {
        page.release();
        page.clear();
        AnthologyView::reset();
        LyricsMotion::reset();
        volume.close();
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

    void draw(float x, float y, float w, float h, float alpha, bool blocked, bool suppressShortcuts) {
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
            bool noLyrics = Lyrics::state() == Lyrics::State::Missing ||
                    Lyrics::state() == Lyrics::State::Instrumental;
            if (!noLyrics || !LyricsAppearance::options().noLyricsAnthology) {
                return;
            }
            Rail rail = railFor(x, y, w, h, true);
            AnthologyView::draw(x, y, scrollW, h, alpha, blocked || volume.dragging || overRail(rail));
            drawRail(rail, blocked);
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
        frame.covered = volume.dragging || overRail(rail);
        frame.suppressShortcuts = suppressShortcuts;
        LyricsScroll::Result result = page.draw(frame, m);
        if (result.menu) {
            volume.close();
        }
        if (result.drawn) {
            drawRail(rail, blocked);
        }
    }
}
