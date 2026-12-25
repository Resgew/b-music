#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/screens/player/QueueRows.h"
#include "ui/imgui/panel/Icon.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace QueuePanel {

    namespace {
        constexpr float WIDTH = 360.0f;
        constexpr float MARGIN = 12.0f;
        constexpr float GAP = 8.0f;
        constexpr float HEADER_H = 56.0f;
        constexpr float ROW_H = 52.0f;
        constexpr float REOPEN_DELAY = 0.5;

        bool opened = false;
        bool registered = false;
        bool center = false;
        float offset = 0.0f;
        float smooth = 0.0f;
        float maxOffset = 0.0f;
        float rectX = 0.0f;
        float rectY = 0.0f;
        float rectW = 0.0f;
        float rectH = 0.0f;
        double closedAt = -10.0;
        QueueRows rows;

        void releasePanel() {
            rows = {};
            opened = false;
            closedAt = ImGui::GetTime();
        }

        void paint();

        class Layer final : public Overlay {
        public:
            bool isOpen() override {
                return opened;
            }

            void release() override {
                releasePanel();
            }

            void draw() override {
                paint();
            }

            bool scroll(double amount) override {
                if (!contains(NewUi::mouseX, NewUi::mouseY)) {
                    return false;
                }
                if (UiOverlays::top() == this) {
                    offset = std::clamp(offset - (float) amount * ROW_H, 0.0f, maxOffset);
                }
                return true;
            }

            bool bounded() override {
                return true;
            }

            bool contains(float x, float y) override {
                return opened && rectW > 0.0f && rectH > 0.0f && x >= rectX && x <= rectX + rectW && y >= rectY &&
                        y <= rectY + rectH;
            }
        };

        Layer layer;

        void header(float x, float y, float w, bool blocked) {
            const std::vector<MusicSearch::Song>& songs = Player::queue();
            bool temporary = Player::temporary();
            const char* title = temporary ? "临时播放" : "播放列表";
            UiRender::textLine(title, x + 18.0f, y + 14.0f, 28.0f, UiTheme::textPrimary(), UiFont::BOLD, 16.0f);
            float titleW = UiFont::width(title, UiFont::BOLD, 16.0f);
            UiRender::textLine(std::to_string(songs.size()) + " 首", x + 18.0f + titleW + 10.0f, y + 14.0f, 28.0f,
                               UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL, 16.0f);
            const std::string clear = temporary ? "返回原队列" : "清空";
            float clearW = UiFont::width(clear, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float clearX = x + w - 18.0f - clearW;
            if (!songs.empty()) {
                SongSelection::queueEntry(clearX - 18, y + 14, 28, blocked);
            }
            bool hovered = !blocked && NewUi::hit(clearX - 6.0f, y + 14.0f, clearW + 12.0f, 28.0f);
            UiRender::textLine(clear, clearX, y + 14.0f, 28.0f, hovered ? UiTheme::textPrimary() : UiTheme::textMuted(),
                               UiFont::MEDIUM, UiWidgets::TEXT_SMALL, 16.0f);
            if (hovered) {
                UiCursor::hand();
            }
            if (hovered && !songs.empty() && NewUi::click(clearX - 6.0f, y + 14.0f, clearW + 12.0f, 28.0f)) {
                UiSound::request(UiSound::TICK);
                Player::clear();
            }
            UiRender::hLine(x + 14.0f, x + w - 14.0f, y + HEADER_H, UiTheme::rowDivider(UiTheme::outlineSoft()));
        }

        bool row(size_t place, size_t index, const MusicSearch::Song& song, float x, float y, float w, float top,
                 float bottom, bool blocked) {
            bool inside = !blocked &&
                    NewUi::hit(x + 8.0f, std::max(y, top), w - 16.0f, std::min(y + ROW_H, bottom) - std::max(y, top));
            bool hovered = inside && y + ROW_H > top && y < bottom;
            float lit = UiState::motion("queue#row#" + std::to_string(song.id) + "#" + std::to_string(index),
                                        hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x + 8.0f, y + 2.0f, w - 16.0f, ROW_H - 4.0f, 10.0f,
                                    UiTheme::overlay(Ui::round(14 * lit)));
            }
            bool current = index == Player::index();
            if (current) {
                float flash = MusicRows::playingFlash();
                if (flash > 0.001f) {
                    UiRender::roundRect(x + 8.0f, y + 2.0f, w - 16.0f, ROW_H - 4.0f, 10.0f,
                                        UiTheme::accentSoft(Ui::round(44 * flash)));
                }
            }
            float cy = y + ROW_H * 0.5f;
            auto [missing, locked] = MusicRows::copyrightHint(&song);
            if (hovered) {
                if (MusicRows::glyphButton("queue#play#" + std::to_string(index), Icon::PLAY,
                                           locked ? "无版权" : "播放", x + 30.0f, cy, 12.0f,
                                           locked ? UiTheme::textFaint() : UiTheme::textMuted(), UiTheme::textPrimary(),
                                           !locked, blocked)) {
                    Player::jump(index);
                    return true;
                }
            } else if (current) {
                UiWidgets::icon(Ui::glyph(Icon::VOLUME), x + 30.0f, cy, UiTheme::accentText(), 10.0f);
            } else {
                std::string number = std::to_string(place + 1);
                float numberW = UiFont::width(number, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
                UiRender::textLine(number, x + 30.0f - numberW * 0.5f, y, ROW_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
            }
            float textX = x + 52.0f;
            float rightX = x + w - 18.0f;
            float room = std::max(0.0f, rightX - textX - 52.0f);
            auto ink = locked ? UiTheme::textFaint() : current ? UiTheme::accentText() : UiTheme::textPrimary();
            MusicRows::queueTitle(song, missing, textX, y + 7.0f, 20.0f, room, UiFont::MEDIUM, ink, !hovered);
            UiRender::textLine(UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                               y + 27.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            if (hovered) {
                if (MusicRows::glyphButton("queue#remove#" + std::to_string(index), Icon::CLOSE, "从列表中删除",
                                           rightX - 8.0f, cy, 12.0f, UiTheme::textMuted(), UiTheme::textPrimary(), true,
                                           blocked)) {
                    Player::remove(index);
                    return true;
                }
            } else {
                std::string length = MusicRows::clock(song.durationMs);
                float lengthW = UiFont::width(length, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
                UiRender::textLine(length, rightX - lengthW, y, ROW_H, UiTheme::textFaint(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CAPTION);
            }
            if (hovered && !blocked && NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(song, 0, NewUi::mouseX, NewUi::mouseY);
            }
            if (hovered && !NewUi::rawHit(x + 18.0f, cy - 12.0f, MusicRows::GLYPH_HIT, MusicRows::GLYPH_HIT)) {
                rows.press(place, y);
            }
            if (hovered && !locked && NewUi::click(x + 8.0f, y, w - 52.0f, ROW_H)) {
                UiSound::request(UiSound::TICK);
                if (rows.doubleClick(index)) {
                    Player::jump(index);
                    return true;
                }
            }
            return false;
        }

        void paint() {
            float open = UiState::motionFrom("queue#open", opened ? 1.0f : 0.0f, 14.0f, 0.0f);
            if (open < 0.002f) {
                rectW = 0.0f;
                rectH = 0.0f;
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            MainWindow::Rect panel = MainWindow::panel();
            rectW = WIDTH;
            rectX = panel.x + panel.w - MARGIN - WIDTH + (1.0f - eased) * 24.0f;
            rectY = MainWindow::contentTop() + GAP;
            rectH = std::max(120.0f, PlayerBar::top() - GAP - rectY);
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiWidgets::GlassScope glass(NewUi::overlayGlass);
            if (NewUi::overlayGlass) {
                UiWidgets::glassPanel(rectX, rectY, rectW, rectH, Page::CARD_RADIUS);
            } else {
                UiRender::shadow(rectX, rectY, rectW, rectH, Page::CARD_RADIUS, 20.0f, 6.0f,
                                 UiRender::color(0, 0, 0, 80));
                Page::card(rectX, rectY, rectW, rectH);
            }
            NewUi::markOverlayUnion(rectX, rectY, rectW, rectH);
            bool covered = !opened || UiOverlays::top() != &layer;
            bool controlsBlocked = covered || rows.holding();
            header(rectX, rectY, rectW, controlsBlocked);
            const std::vector<MusicSearch::Song>& songs = Player::queue();
            float top = rectY + HEADER_H + 4.0f;
            float bottom = rectY + rectH - 8.0f;
            float view = std::max(0.0f, bottom - top);
            maxOffset = std::max(0.0f, (float) songs.size() * ROW_H - view +
                    (SongSelection::active(SongSelection::Surface::Queue) ? SongSelection::SPACE : 0));
            if (center) {
                center = false;
                offset = std::clamp((float) Player::place() * ROW_H - view * 0.5f + ROW_H * 0.5f, 0.0f, maxOffset);
                smooth = offset;
            }
            offset = std::clamp(offset, 0.0f, maxOffset);
            smooth = UiRender::snapLayout(UiRender::approach(smooth, offset, 18.0f));
            if (songs.empty()) {
                float w = UiFont::width("播放列表是空的", UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine("播放列表是空的", rectX + (rectW - w) * 0.5f, top, 60.0f, UiTheme::textMuted(),
                                   UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            bool canLocate = !songs.empty() && Player::current() != nullptr && maxOffset > 1.0f;
            MusicRows::Locate locate = MusicRows::prepareLocate("queue#locate", rectX + rectW, rectY + rectH, canLocate,
                                                                false, controlsBlocked);
            UiRender::scissor(rectX, top, rectW, view);
            rows.draw({rectX + 8.0f, top, rectW - 16.0f, bottom, ROW_H}, smooth, offset, maxOffset,
                      covered || locate.hovered, [&](size_t place, size_t index, float y, bool blocked) {
                          return row(place, index, songs[index], rectX, y, rectW, top, bottom, blocked);
                      });
            UiRender::unscissor();
            if (MusicRows::drawLocate(locate, controlsBlocked)) {
                offset = std::clamp((float) Player::place() * ROW_H - view * 0.5f + ROW_H * 0.5f, 0.0f, maxOffset);
                MusicRows::flashPlaying();
            }
            if (!controlsBlocked && NewUi::rightClick && NewUi::hit(rectX, rectY, rectW, rectH)) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
            }
            UiRender::alphaMul = saved;
        }
    }

    void toggle() {
        if (opened) {
            close();
            return;
        }
        if (ImGui::GetTime() - closedAt < REOPEN_DELAY) {
            return;
        }
        if (!registered) {
            registered = true;
            UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        }
        UiOverlays::openOn(nullptr, &layer);
        rectW = 0.0f;
        rectH = 0.0f;
        opened = true;
        center = true;
    }

    void close() {
        if (!opened) {
            return;
        }
        UiOverlays::close(&layer);
        releasePanel();
    }

    bool isOpen() {
        return opened;
    }

    bool isTop() {
        return opened && UiOverlays::top() == &layer;
    }
}
