#include "ui/imgui/screens/player/MiniPlayer.h"

#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/player/Player.h"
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
        constexpr double DOUBLE_CLICK = 0.35;

        bool on = false;
        bool listed = false;
        bool changed = false;
        bool center = false;
        float offset = 0.0f;
        float smooth = 0.0f;
        size_t lastRow = (size_t) -1;
        double lastClick = 0.0;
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

        void side(float w) {
            float cx = w - SIDE * 0.5f - 2.0f;
            float closeY = BAR * 0.5f - 13.0f;
            float backY = BAR * 0.5f + 13.0f;
            claim(cx, closeY, 26.0f);
            claim(cx, backY, 26.0f);
            if (MusicRows::glyphButton("mini#close", Icon::CLOSE, "关闭", cx, closeY, SMALL, UiTheme::textMuted(),
                                       UiTheme::textPrimary(), true, false)) {
                MainWindow::closeRequested = true;
            }
            if (MusicRows::glyphButton("mini#restore", Icon::MAXIMIZE_2, "返回完整模式", cx, backY, SMALL,
                                       UiTheme::textMuted(), UiTheme::textPrimary(), true, false)) {
                leave();
            }
        }

        void cover(const MusicSearch::Song* song) {
            float y = (BAR - COVER) * 0.5f;
            MusicRows::CoverBox box = MusicRows::cover(song != nullptr ? song->cover : std::string(), PAD, y, COVER,
                                                       COVER_RADIUS, Icon::MUSIC);
            controls.push_back({PAD, y, COVER, COVER});
            bool hovered = NewUi::hit(PAD, y, COVER, COVER);
            float lit = UiState::motion("mini#cover", hovered ? 1.0f : 0.0f, 16.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(box.x, box.y, box.size, box.size, COVER_RADIUS,
                                    UiRender::color(0, 0, 0, Ui::round(110.0f * lit)));
                UiWidgets::icon(Ui::glyph(Icon::MAXIMIZE_2), box.x + box.size * 0.5f, box.y + box.size * 0.5f,
                                UiRender::color(255, 255, 255, Ui::round(255.0f * lit)), 14.0f);
            }
            if (hovered) {
                UiCursor::hand();
                Page::tooltip("返回完整模式", PAD, y, COVER, COVER);
            }
            if (NewUi::click(PAD, y, COVER, COVER)) {
                UiSound::request(UiSound::TICK);
                leave();
            }
        }

        void progress(float w) {
            double total = Player::duration();
            float done = total > 0.0 ? (float) std::clamp(Player::position() / total, 0.0, 1.0) : 0.0f;
            float y = BAR - LINE;
            UiRender::rect(0.0f, y, w, LINE, UiTheme::overlay(18));
            if (done > 0.0f) {
                UiRender::rect(0.0f, y, w * done, LINE, UiTheme::textSecondary());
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
            bool locked = Player::copyrightLocked(song);
            float cy = y + ROW_H * 0.5f;
            if (hovered) {
                if (MusicRows::glyphButton("mini#play#" + std::to_string(index), Icon::PLAY, locked ? "无版权" : "播放",
                                           26.0f, cy, 12.0f, locked ? UiTheme::textFaint() : UiTheme::textMuted(),
                                           UiTheme::textPrimary(), !locked, false)) {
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
            if (hovered && NewUi::rightClick) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(song, 0, NewUi::mouseX, NewUi::mouseY);
            }
            if (hovered && !locked && NewUi::click(6.0f, y, w - 12.0f, ROW_H)) {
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
            UiRender::hLine(12.0f, w - 12.0f, BAR, UiTheme::rowDivider(UiTheme::outlineSoft()));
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
        if (!on || NewUi::popupOpen || !UiOverlays::isEmpty() || y < 0.0f || y >= BAR) {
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
        cover(song);
        float textX = PAD + COVER + 12.0f;
        float right = w - SIDE - 4.0f;
        textBlock(song, textX, std::max(0.0f, right - textX), 1.0f - reveal);
        buttons(song, textX, right, reveal, blocked || reveal < 0.5f);
        side(w);
        progress(w);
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
}
