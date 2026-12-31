#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "app/music/Lyrics.h"
#include "app/system/Config.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsMotion.h"
#include "ui/imgui/screens/lyrics/LyricsRail.h"
#include "ui/imgui/screens/lyrics/LyricsScroll.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace LyricsView {

    namespace {
        constexpr float TOGGLE = 30.0f;

        LyricsScroll::View page;
        LyricsScroll::View offlinePage;
        float clock = 0.0f;
        int motionState = -1;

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

    void setMotion(bool on) {
        if (on) {
            page.release();
        }
        motionState = on ? 1 : 0;
        Config::data()["lyricMode"] = on ? "motion" : "scroll";
        Config::save();
        LyricsMotion::reset();
        LyricsRail::closeVolume();
        LyricsRail::closeOverflow();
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
        LyricsMotion::reset();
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

    bool draw(float x, float y, float w, float h, float alpha, bool blocked, bool suppressShortcuts, float rightReserve,
              bool covered) {
        float dt = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
        clock += dt;
        bool motionStage = staged();
        float scrollW = motionStage ? w : w - rightReserve;
        if (scrollW < 60.0f || h < 60.0f) {
            page.release();
            return false;
        }
        LyricsScroll::Metrics m = LyricsScroll::metricsFor(scrollW);
        if (Lyrics::state() == Lyrics::State::Loading) {
            page.release();
            LyricsScroll::waiting(motionStage ? x + w * 0.5f - m.size * 0.5f : x + LyricsScroll::PAD_X,
                                  y + h * (motionStage ? 0.48f : LyricsScroll::anchorShare()), alpha, clock, m);
            return false;
        }
        if (Lyrics::state() != Lyrics::State::Ready) {
            page.release();
            return false;
        }
        if (motionStage) {
            page.release();
            LyricsMotion::draw(x, y, w, h, alpha);
            return false;
        }
        LyricsScroll::Frame frame;
        frame.x = x;
        frame.y = y;
        frame.w = scrollW;
        frame.h = h;
        frame.alpha = alpha;
        frame.delta = dt;
        frame.blocked = blocked;
        frame.covered = covered;
        frame.suppressShortcuts = suppressShortcuts;
        LyricsScroll::Result result = page.draw(frame, m);
        return result.menu;
    }
}
