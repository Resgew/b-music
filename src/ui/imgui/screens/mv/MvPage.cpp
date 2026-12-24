#include "ui/imgui/screens/mv/MvPage.h"
#include "ui/imgui/panel/Icon.h"
#include "app/player/MvPlayer.h"
#include "imgui.h"
#include "ui/imgui/menu/MenuItems.h"
#include "app/player/Player.h"
#include "app/music/Account.h"
#include "app/music/Artists.h"
#include "app/music/Comments.h"
#include "app/system/Notices.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/comments/CommentSection.h"
#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/VolumeControl.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace MvPage {

    namespace {
        constexpr float TITLE_H = 32.0f;
        constexpr float TITLE_SIZE = 20.0f;
        constexpr float OVERLAY_H = 110.0f;
        constexpr float CONTROLS_ZONE = 64.0f;
        constexpr float SEEK_PAD = 14.0f;
        constexpr float SEEK_FROM_BOTTOM = 46.0f;
        constexpr float SEEK_HIT = 16.0f;
        constexpr float SEEK_H = 3.0f;
        constexpr float SEEK_HOVER_H = 5.0f;
        constexpr float KNOB = 6.5f;
        constexpr float ROW_FROM_BOTTOM = 22.0f;
        constexpr float ICON_HIT = 30.0f;
        constexpr float VOLUME_W = 64.0f;
        constexpr float VOLUME_X = SEEK_PAD + ICON_HIT * 1.5f + 6.0f;
        constexpr double IDLE_HIDE = 2.5;
        const std::string QUALITY_MENU = "mv#quality";

        bool dragging = false;
        float dragValue = 0.0f;
        bool volumeOpen = false;
        bool volumeDrag = false;
        bool volumeTipAtIcon = false;
        float lastMouseX = 0.0f;
        float lastMouseY = 0.0f;
        double lastMove = 0.0;
        constexpr float RADIUS = 12.0f;
        constexpr float BIG_ICON = 26.0f;

        GLuint texture = 0;
        int textureW = 0;
        int textureH = 0;
        MediaSession::Frame frame;

        void upload(const MediaSession::Frame& source) {
            if (source.rgba.empty() || (!UiGL::loaded() && !UiGL::load())) {
                return;
            }
            if (texture == 0) {
                UiGL::GenTextures(1, &texture);
                UiGL::BindTexture(UGL_TEXTURE_2D, texture);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_LINEAR);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MAG_FILTER, UGL_LINEAR);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_S, UGL_CLAMP_TO_EDGE);
                UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_WRAP_T, UGL_CLAMP_TO_EDGE);
            }
            UiGL::BindTexture(UGL_TEXTURE_2D, texture);
            UiGL::PixelStorei(UGL_UNPACK_ROW_LENGTH, 0);
            UiGL::PixelStorei(UGL_UNPACK_ALIGNMENT, 4);
            if (source.width != textureW || source.height != textureH) {
                UiGL::TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA8, source.width, source.height, 0, UGL_RGBA,
                                 UGL_UNSIGNED_BYTE, source.rgba.data());
                textureW = source.width;
                textureH = source.height;
            } else {
                UiGL::TexSubImage2D(UGL_TEXTURE_2D, 0, 0, 0, source.width, source.height, UGL_RGBA, UGL_UNSIGNED_BYTE,
                                    source.rgba.data());
            }
        }

        void bigIcon(int glyph, float cx, float cy) {
            UiRender::circle(cx, cy, BIG_ICON + 8.0f, UiRender::color(0, 0, 0, 120));
            if (glyph == Icon::PLAY) {
                SvgIcon::draw(SvgIcon::Shape::Play, cx + 2.0f, cy, BIG_ICON, 0xFFFFFFFFu, true);
                return;
            }
            UiWidgets::icon(Ui::glyph(glyph), cx, cy, 0xFFFFFFFFu, BIG_ICON * 0.8f);
        }

        uint32_t white(float alpha) {
            return UiRender::color(255, 255, 255, (int) std::lround(255.0f * std::clamp(alpha, 0.0f, 1.0f)));
        }

        std::string stamp(double seconds) {
            int total = (int) std::max(0.0, seconds);
            int hours = total / 3600;
            int minutes = total / 60 % 60;
            int rest = total % 60;
            char text[32];
            if (hours > 0) {
                std::snprintf(text, sizeof(text), "%d:%02d:%02d", hours, minutes, rest);
            } else {
                std::snprintf(text, sizeof(text), "%d:%02d", minutes, rest);
            }
            return text;
        }

        bool seekBar(float x, float y, float w, float shown, bool blocked) {
            double duration = MvPlayer::duration();
            bool usable = duration > 0.0 && !blocked;
            bool hovered = usable && NewUi::hit(x, y - SEEK_HIT * 0.5f, w, SEEK_HIT);
            if (usable && NewUi::press(x, y - SEEK_HIT * 0.5f, w, SEEK_HIT)) {
                dragging = true;
            }
            float pointer = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
            bool released = false;
            if (dragging) {
                dragValue = pointer;
                if (!NewUi::mouseDown) {
                    dragging = false;
                    released = true;
                }
            }
            float played = dragging || released ? dragValue
                    : duration > 0.0            ? std::clamp((float) (MvPlayer::position() / duration), 0.0f, 1.0f)
                                                : 0.0f;
            float lit = UiState::motion("mv#seek#lit", hovered || dragging ? 1.0f : 0.0f, 18.0f);
            float thickness = SEEK_H + (SEEK_HOVER_H - SEEK_H) * lit;
            float top = y - thickness * 0.5f;
            UiRender::roundRect(x, top, w, thickness, thickness * 0.5f, white(0.22f));
            float buffered = std::clamp(MvPlayer::buffered(), 0.0f, 1.0f);
            if (buffered > played) {
                UiRender::roundRect(x, top, w * buffered, thickness, thickness * 0.5f, white(0.38f));
            }
            if (played > 0.0f) {
                UiRender::roundRect(x, top, std::max(thickness, w * played), thickness, thickness * 0.5f,
                                    UiTheme::accent());
            }
            float knob = KNOB * (0.55f + 0.45f * std::max(lit, shown));
            UiRender::circle(x + w * played, y, knob, UiTheme::accent());
            if (hovered || dragging) {
                UiCursor::hand();
                float at = dragging ? dragValue : pointer;
                std::string time = stamp(at * duration);
                float tipW = UiFont::width(time, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 14.0f;
                float tipX = std::clamp(x + w * at - tipW * 0.5f, x, x + w - tipW);
                UiRender::roundRect(tipX, y - 34.0f, tipW, 22.0f, 6.0f, 0xCC000000u);
                UiRender::textLine(time, tipX + 7.0f, y - 34.0f, 22.0f, 0xFFFFFFFFu, UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            if (released) {
                MvPlayer::seek(dragValue * duration);
            }
            return hovered || dragging;
        }

        SvgIcon::Shape volumeShape() {
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            if (silent) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        bool overVolumeIcon(float iconX, float cy) {
            return NewUi::hit(iconX - ICON_HIT * 0.5f, cy - ICON_HIT * 0.5f, ICON_HIT, ICON_HIT);
        }

        bool overVolumeSlider(float iconX, float cy, float width) {
            return width > 0.05f * VOLUME_W && NewUi::hit(iconX + ICON_HIT * 0.5f, cy - 10.0f, width + 12.0f, 20.0f);
        }

        void volumeWheel(float videoX, float videoH, float top, float bottom) {
            float steps = NewUi::wheel();
            if (steps == 0.0f || dragging || ::Page::occluded() || NewUi::mouseY < top || NewUi::mouseY > bottom ||
                MvPlayer::state() == MvPlayer::State::Failed || UiState::getOrDefault("mv#chrome", 0.0f) < 0.5f) {
                return;
            }
            float iconX = videoX + VOLUME_X;
            float cy = top - ::Page::scrollOffset("mv") + videoH - ROW_FROM_BOTTOM;
            float width = VOLUME_W * UiState::getOrDefault("mv#volume#open", 0.0f);
            if (!volumeDrag && !overVolumeIcon(iconX, cy) && !overVolumeSlider(iconX, cy, width)) {
                return;
            }
            NewUi::wheelTaken = true;
            if (!volumeDrag) {
                VolumeControl::nudge(steps);
                lastMove = ImGui::GetTime();
            }
        }

        float volumeControl(float iconX, float cy, bool blocked) {
            bool overIcon = !blocked && overVolumeIcon(iconX, cy);
            float sliderX = iconX + ICON_HIT * 0.5f + 6.0f;
            float open = UiState::motion("mv#volume#open", volumeOpen || overIcon ? 1.0f : 0.0f, 16.0f);
            float sliderW = VOLUME_W * open;
            bool overSlider = !blocked && !overIcon && overVolumeSlider(iconX, cy, sliderW);
            if (overSlider && NewUi::press(sliderX - 6.0f, cy - 10.0f, sliderW + 12.0f, 20.0f)) {
                volumeDrag = true;
            }
            VolumeControl::drag(volumeDrag, (NewUi::mouseX - sliderX) / VOLUME_W, blocked);
            volumeOpen = overIcon || overSlider || volumeDrag;
            float lit = UiState::motion("mv#volume#lit", overIcon ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(volumeShape(), iconX, cy, 20.0f, white(0.85f + 0.15f * lit));
            if (overIcon) {
                UiCursor::hand();
                if (NewUi::click(iconX - ICON_HIT * 0.5f, cy - ICON_HIT * 0.5f, ICON_HIT, ICON_HIT)) {
                    Player::setMuted(!Player::muted());
                }
            }
            if (open > 0.01f) {
                float level = VolumeControl::level();
                if (overSlider || volumeDrag) {
                    UiCursor::hand();
                }
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * open;
                UiRender::roundRect(sliderX, cy - 1.5f, sliderW, 3.0f, 1.5f, white(0.3f));
                UiRender::roundRect(sliderX, cy - 1.5f, sliderW * level, 3.0f, 1.5f, white(1.0f));
                UiRender::circle(sliderX + sliderW * level, cy, 6.0f, white(1.0f));
                UiRender::alphaMul = savedAlpha;
            }
            if (volumeOpen) {
                volumeTipAtIcon = overIcon && !volumeDrag;
            }
            if (!blocked && open > 0.01f) {
                if (volumeTipAtIcon) {
                    VolumeControl::tip(iconX - ICON_HIT * 0.5f, cy - ICON_HIT * 0.5f, ICON_HIT, ICON_HIT, open,
                                       volumeDrag);
                } else {
                    VolumeControl::tip(sliderX, cy - 13.0f, sliderW, 26.0f, open, volumeDrag);
                }
            }
            return sliderX + sliderW + (open > 0.01f ? 10.0f : 0.0f);
        }

        void qualityMenu(float right, float bottom) {
            MenuItems items;
            for (int value : MvPlayer::resolutions()) {
                items.push_back(ActionMenuItem::make(std::to_string(value) + "P", 0, [value] {
                                    MvPlayer::setResolution(value);
                                })->checkedIf([value] { return MvPlayer::resolution() == value; }));
            }
            NewUi::openMenuAbove(QUALITY_MENU, items, right, bottom, 120.0f);
        }

        void chrome(float x, float y, float w, float h, float shown, bool blocked) {
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * shown;
            float fadeH = std::min(OVERLAY_H, h);
            UiRender::roundRectGradientV(x, y + h - fadeH, w, fadeH, RADIUS, 0x00000000u, 0xB4000000u);
            bool inactive = blocked || shown < 0.5f;
            seekBar(x + SEEK_PAD, y + h - SEEK_FROM_BOTTOM, w - SEEK_PAD * 2.0f, shown, inactive || volumeDrag);
            float cy = y + h - ROW_FROM_BOTTOM;
            MvPlayer::State state = MvPlayer::state();
            bool playing = state == MvPlayer::State::Playing;
            float toggleX = x + SEEK_PAD + ICON_HIT * 0.5f;
            bool toggled = state == MvPlayer::State::Ended
                    ? MusicRows::glyphButton("mv#toggle", Icon::REPLAY, "重播", toggleX, cy, 15.0f, white(0.9f),
                                             white(1.0f), true, inactive)
                    : MusicRows::morphButton("mv#toggle", playing, toggleX, cy, 17.0f, white(0.9f), white(1.0f),
                                             inactive);
            if (toggled) {
                MvPlayer::toggle();
            }
            float timeX = volumeControl(x + VOLUME_X, cy, inactive || dragging) + 6.0f;
            std::string time = stamp(MvPlayer::position()) + " / " + stamp(MvPlayer::duration());
            UiRender::textLine(time, timeX, cy - 11.0f, 22.0f, white(0.95f), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            std::string label = MvPlayer::resolution() > 0 ? std::to_string(MvPlayer::resolution()) + "P" : "画质";
            float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 16.0f;
            float labelX = x + w - SEEK_PAD - labelW;
            bool menuOpen = NewUi::menuOwner == QUALITY_MENU;
            bool overLabel = !inactive && !volumeDrag && NewUi::hit(labelX, cy - 13.0f, labelW, 26.0f);
            float labelLit = UiState::motion("mv#quality#lit", overLabel || menuOpen ? 1.0f : 0.0f, 18.0f);
            if (labelLit > 0.01f) {
                UiRender::roundRect(labelX, cy - 13.0f, labelW, 26.0f, 7.0f, white(0.16f * labelLit));
            }
            UiRender::textLine(label, labelX + 8.0f, cy - 11.0f, 22.0f, white(0.9f + 0.1f * labelLit), UiFont::MEDIUM,
                               UiWidgets::TEXT_CONTROL);
            if (overLabel) {
                UiCursor::hand();
                ::Page::tooltip("画质", labelX, cy - 13.0f, labelW, 26.0f);
                if (NewUi::click(labelX, cy - 13.0f, labelW, 26.0f)) {
                    UiSound::request(UiSound::TICK);
                    qualityMenu(labelX + labelW, cy - 18.0f);
                }
            }
            UiRender::alphaMul = savedAlpha;
        }

        void video(float x, float y, float w, float h, bool blocked) {
            UiRender::roundRect(x, y, w, h, RADIUS, 0xFF000000u);
            if (texture != 0 && textureW > 0 && textureH > 0) {
                float scale = std::min(w / (float) textureW, h / (float) textureH);
                float shownW = (float) textureW * scale;
                float shownH = (float) textureH * scale;
                float shownX = x + (w - shownW) * 0.5f;
                float shownY = y + (h - shownH) * 0.5f;
                bool fills = shownW >= w - 1.0f && shownH >= h - 1.0f;
                UiRender::roundTexture(texture, shownX, shownY, shownW, shownH, fills ? RADIUS : 0.0f, 0.0f, 0u, shownW,
                                       shownH);
            }
            float cx = x + w * 0.5f;
            float cy = y + h * 0.5f;
            MvPlayer::State state = MvPlayer::state();
            bool hovered = !blocked && NewUi::hit(x, y, w, h);
            double clock = ImGui::GetTime();
            if (hovered && (NewUi::mouseX != lastMouseX || NewUi::mouseY != lastMouseY)) {
                lastMove = clock;
            }
            lastMouseX = NewUi::mouseX;
            lastMouseY = NewUi::mouseY;
            bool menuOpen = NewUi::menuOwner == QUALITY_MENU;
            bool visible = state != MvPlayer::State::Playing || dragging || volumeOpen || menuOpen ||
                    (hovered && clock - lastMove < IDLE_HIDE);
            float shown = UiState::motion("mv#chrome", visible ? 1.0f : 0.0f, 10.0f);
            if (state == MvPlayer::State::Playing && hovered && clock - lastMove < IDLE_HIDE + 0.5) {
                UiState::keepAnimating();
            }
            if (state == MvPlayer::State::Failed) {
                const std::string text = "视频加载失败";
                float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textLine(text, cx - textW * 0.5f, cy - 34.0f, 24.0f, 0xFFFFFFFFu, UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                float buttonW = ::Page::buttonWidth("重试", Icon::REFRESH);
                if (::Page::button("mv#retry", "重试", cx - buttonW * 0.5f, cy, buttonW, false, blocked, Icon::REFRESH,
                                   28.0f)) {
                    MvPlayer::toggle();
                }
                return;
            }
            if (MvPlayer::waiting()) {
                ::Page::spinner(cx, cy, 11.0f, 0xFFFFFFFFu);
            } else if (state == MvPlayer::State::Ended) {
                bigIcon(Icon::REPLAY, cx, cy);
            } else if (state == MvPlayer::State::Paused) {
                bigIcon(Icon::PLAY, cx, cy);
            }
            float controlsTop = y + h - CONTROLS_ZONE;
            bool overControls = shown > 0.05f && NewUi::hit(x, controlsTop, w, CONTROLS_ZONE);
            if (shown > 0.01f) {
                chrome(x, y, w, h, shown, blocked);
            }
            if (hovered && !overControls) {
                UiCursor::hand();
            }
            if (!blocked && !overControls && !dragging && NewUi::click(x, y, w, h)) {
                MvPlayer::toggle();
                lastMove = clock;
            }
        }

        constexpr float WIDE_MIN = 900.0f;
        constexpr float SIDE_MIN = 280.0f;
        constexpr float SIDE_MAX = 380.0f;
        constexpr float SIDE_GAP = 24.0f;
        constexpr float TITLE_GAP = 16.0f;
        constexpr float CHANNEL_GAP = 8.0f;
        constexpr float CHANNEL_H = 48.0f;
        constexpr float AVATAR = 40.0f;
        constexpr float BLOCK_GAP = 18.0f;
        constexpr float BOX_PAD = 14.0f;
        constexpr float BOX_RADIUS = 12.0f;
        constexpr float STATS_H = 22.0f;
        constexpr float DESC_LINE = 22.0f;
        constexpr size_t DESC_FOLDED = 3;
        constexpr float SECTION_H = 28.0f;
        constexpr float SECTION_SIZE = 16.0f;
        constexpr float SECTION_GAP_SMALL = 8.0f;
        constexpr float THUMB_W = 160.0f;
        constexpr float THUMB_H = 90.0f;
        constexpr float RELATED_H = 90.0f;
        constexpr float RELATED_STEP = 102.0f;
        constexpr float ACTION_H = 32.0f;
        constexpr float LOAD_AHEAD = 600.0f;
        constexpr size_t RELATED_LIMIT = 20;

        std::int64_t shownId = 0;
        bool unfolded = false;

        struct Wrapped {
            std::string text;
            float width = 0.0f;
            unsigned fonts = 0;
            std::vector<std::string> lines;
        };

        Wrapped wrappedDesc;

        const std::vector<std::string>& descriptionLines(const std::string& text, float width) {
            if (wrappedDesc.text != text || wrappedDesc.width != width || wrappedDesc.fonts != UiFont::generation()) {
                wrappedDesc.text = text;
                wrappedDesc.width = width;
                wrappedDesc.fonts = UiFont::generation();
                wrappedDesc.lines.clear();
                std::string clean;
                for (char c : text) {
                    if (c != '\r') {
                        clean += c;
                    }
                }
                if (!clean.empty()) {
                    wrappedDesc.lines = UiFont::wrap(clean, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, width);
                }
            }
            return wrappedDesc.lines;
        }

        bool foldable(const std::vector<std::string>& lines) {
            return lines.size() > DESC_FOLDED;
        }

        float descriptionHeight(const std::vector<std::string>& lines) {
            size_t shown = foldable(lines) && !unfolded ? DESC_FOLDED : lines.size();
            float h = BOX_PAD * 2.0f + STATS_H;
            if (shown > 0) {
                h += 6.0f + (float) shown * DESC_LINE;
            }
            if (foldable(lines)) {
                h += DESC_LINE;
            }
            return h;
        }

        std::string plays(std::int64_t count) {
            std::string amount = MusicRows::amount(count);
            return amount.empty() ? std::string() : amount + "次播放";
        }

        void section(const std::string& title, const std::string& count, float x, float y) {
            UiSelection::textLine(title, x, y, SECTION_H, UiTheme::textPrimary(), UiFont::BOLD, SECTION_SIZE);
            if (!count.empty()) {
                float countX = x + UiFont::width(title, UiFont::BOLD, SECTION_SIZE) + 8.0f;
                UiSelection::textLine(count, countX, y, SECTION_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
            }
        }

        void channel(const MvPlayer::Info& info, float left, float right, float y, bool blocked) {
            const Artists::Detail* artist = info.artistId > 0 ? &Artists::get(info.artistId) : nullptr;
            float avatarY = y + (CHANNEL_H - AVATAR) * 0.5f;
            MusicRows::cover(artist != nullptr ? artist->avatar : std::string(), left, avatarY, AVATAR, AVATAR * 0.5f,
                             Icon::SINGER);
            bool overAvatar = artist != nullptr && !blocked && NewUi::hit(left, avatarY, AVATAR, AVATAR);
            if (overAvatar) {
                UiCursor::hand();
                if (NewUi::click(left, avatarY, AVATAR, AVATAR)) {
                    MainWindow::showArtist(info.artistId);
                }
            }
            float textX = left + AVATAR + 12.0f;
            float actionsW = 0.0f;
            const std::string share = "分享";
            float shareW = ::Page::buttonWidth(share, Icon::SHARE);
            std::string saveLabel = info.subscribed ? "已收藏" : "收藏";
            if (info.subscribers > 0) {
                saveLabel += " " + MusicRows::amount(info.subscribers);
            }
            int saveGlyph = info.subscribed ? Icon::CHECK : Icon::FOLDER_PLUS;
            float saveW = ::Page::buttonWidth(saveLabel, saveGlyph);
            actionsW = shareW + 10.0f + saveW;
            float buttonY = y + (CHANNEL_H - ACTION_H) * 0.5f;
            float shareX = right - shareW;
            if (::Page::button("mv#share", share, shareX, buttonY, shareW, false, blocked, Icon::SHARE, ACTION_H)) {
                UiInput::setClipboard("https://music.163.com/#/mv?id=" + std::to_string(MvPlayer::id()));
                Notices::add(Notices::Kind::Done, "链接已复制", 2000);
            }
            if (::Page::button("mv#save", saveLabel, shareX - 10.0f - saveW, buttonY, saveW, false,
                               blocked || !info.loaded, saveGlyph, ACTION_H)) {
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    MvPlayer::subscribe(!info.subscribed);
                }
            }
            float followW = 0.0f;
            float nameRoom = std::max(0.0f, right - actionsW - 24.0f - textX);
            if (artist != nullptr) {
                bool on = artist->followed;
                std::string follow = on ? "已关注" : "关注";
                followW = ::Page::buttonWidth("已关注", Icon::CHECK);
                nameRoom = std::max(0.0f, nameRoom - followW - 16.0f);
                std::string nameText = UiFont::fitEnd(MvPlayer::artist(), UiFont::BOLD, 15.0f, nameRoom);
                float nameW = UiFont::width(nameText, UiFont::BOLD, 15.0f);
                float followX = textX +
                        std::max(nameW, UiFont::width("共 999 个 MV", UiFont::MEDIUM, UiWidgets::TEXT_SMALL)) + 16.0f;
                if (::Page::button("mv#follow", follow, followX, buttonY, followW, !on, blocked,
                                   on ? Icon::CHECK : Icon::PLUS, ACTION_H)) {
                    if (!Account::signedIn()) {
                        LoginDialog::open();
                    } else {
                        Artists::follow(info.artistId, !on);
                    }
                }
            }
            std::string nameText = UiFont::fitEnd(MvPlayer::artist(), UiFont::BOLD, 15.0f, nameRoom);
            if (artist != nullptr) {
                if (MusicRows::textLink("mv#artist", nameText, textX, y + 4.0f, 22.0f, nameRoom, 15.0f,
                                        UiTheme::textPrimary(), UiTheme::accentText(), blocked, UiFont::BOLD)) {
                    MainWindow::showArtist(info.artistId);
                }
                if (artist->mvCount > 0) {
                    UiSelection::textLine("共 " + std::to_string(artist->mvCount) + " 个 MV", textX, y + 26.0f, 18.0f,
                                       UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
            } else {
                UiSelection::textLine(nameText, textX, y, CHANNEL_H, UiTheme::textPrimary(), UiFont::BOLD, 15.0f);
            }
        }

        void description(const MvPlayer::Info& info, const std::vector<std::string>& lines, float x, float y, float w,
                         float h, bool blocked) {
            UiRender::roundRect(x, y, w, h, BOX_RADIUS, UiTheme::surfaceRaised());
            float textX = x + BOX_PAD;
            float lineY = y + BOX_PAD;
            float statsX = textX;
            std::string count = plays(info.plays);
            if (!count.empty()) {
                UiRender::textLine(count, statsX, lineY, STATS_H, UiTheme::textPrimary(), UiFont::BOLD,
                                   UiWidgets::TEXT_CONTROL);
                statsX += UiFont::width(count, UiFont::BOLD, UiWidgets::TEXT_CONTROL) + 12.0f;
            }
            if (!info.published.empty()) {
                UiSelection::textLine(info.published, statsX, lineY, STATS_H, UiTheme::textSecondary(), UiFont::BOLD,
                                   UiWidgets::TEXT_CONTROL);
            }
            lineY += STATS_H;
            size_t shown = foldable(lines) && !unfolded ? DESC_FOLDED : lines.size();
            if (shown > 0) {
                lineY += 6.0f;
            }
            UiSelection::paragraph(std::span(lines).first(shown), textX, lineY, DESC_LINE, UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL, info.desc);
            for (size_t i = 0; i < shown; i++) {
                UiRender::textLine(lines[i], textX, lineY, DESC_LINE, UiTheme::textSecondary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                lineY += DESC_LINE;
            }
            if (foldable(lines)) {
                if (MusicRows::textLink("mv#fold", unfolded ? "收起" : "展开", textX, lineY, DESC_LINE, w,
                                        UiWidgets::TEXT_CONTROL, UiTheme::textPrimary(), UiTheme::accentText(), blocked,
                                        UiFont::BOLD)) {
                    unfolded = !unfolded;
                }
            }
        }

        std::vector<MusicSearch::Mv> related(std::int64_t id, std::int64_t artist) {
            std::vector<MusicSearch::Mv> out;
            auto add = [&out, id](const MusicSearch::Mv& mv) {
                if (mv.id <= 0 || mv.id == id || out.size() >= RELATED_LIMIT) {
                    return;
                }
                for (const MusicSearch::Mv& existing : out) {
                    if (existing.id == mv.id) {
                        return;
                    }
                }
                out.push_back(mv);
            };
            if (artist > 0) {
                for (const MusicSearch::Mv& mv : Artists::mvs(artist).items) {
                    add(mv);
                }
            }
            for (const MusicSearch::Mv& mv : MvPlayer::related()) {
                add(mv);
            }
            return out;
        }

        std::vector<MusicGrid::Card> cardsOf(const std::vector<MusicSearch::Mv>& list) {
            std::vector<MusicGrid::Card> cards;
            for (const MusicSearch::Mv& mv : list) {
                MusicGrid::Card card;
                card.key = std::to_string(mv.id);
                card.cover = mv.cover;
                card.glyph = Icon::VIDEO;
                card.title = mv.name;
                card.detail = mv.artist;
                card.badge = MusicRows::amount(mv.plays);
                cards.push_back(std::move(card));
            }
            return cards;
        }

        void thumb(const std::string& url, float x, float y, float w, float h) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pw = std::max(1, (int) std::lround(w * k));
            int ph = std::max(1, (int) std::lround(h * k));
            uint32_t image = url.empty() ? 0 : Covers::texture(url, pw, ph);
            if (image == 0) {
                UiRender::roundRect(x, y, w, h, 8.0f, UiTheme::surfaceRaised());
                UiWidgets::icon(Ui::glyph(Icon::VIDEO), x + w * 0.5f, y + h * 0.5f, UiTheme::textFaint(), 16.0f);
                return;
            }
            UiRender::textureRound(image, x, y, w, h, 8.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu, 0xF);
        }

        void relatedRow(const MusicSearch::Mv& mv, float x, float y, float w, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, RELATED_H);
            float lit = UiState::motion("mv#related#" + std::to_string(mv.id), hovered ? 1.0f : 0.0f, 18.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x - 6.0f, y - 6.0f, w + 12.0f, RELATED_H + 12.0f, 10.0f,
                                    UiTheme::overlay(Ui::round(12 * lit)));
            }
            thumb(mv.cover, x, y, THUMB_W, THUMB_H);
            if (mv.durationMs > 0) {
                std::string length = MusicRows::clock(mv.durationMs);
                float lengthW = UiFont::width(length, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 10.0f;
                UiRender::roundRect(x + THUMB_W - 6.0f - lengthW, y + THUMB_H - 6.0f - 18.0f, lengthW, 18.0f, 5.0f,
                                    0xB0000000u);
                UiRender::textLine(length, x + THUMB_W - 6.0f - lengthW + 5.0f, y + THUMB_H - 24.0f, 18.0f, 0xFFFFFFFFu,
                                   UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            float textX = x + THUMB_W + 10.0f;
            float room = std::max(20.0f, x + w - textX);
            std::vector<std::string> titleLines = UiFont::wrap(mv.name, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
            float lineY = y;
            for (size_t i = 0; i < titleLines.size() && i < 2; i++) {
                std::string line = titleLines[i];
                if (i == 1 && titleLines.size() > 2) {
                    line = UiFont::fitEnd(line + titleLines[2], UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, room);
                }
                UiRender::textLine(line, textX, lineY, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_CONTROL);
                lineY += 20.0f;
            }
            lineY += 4.0f;
            UiRender::textLine(UiFont::fitEnd(mv.artist, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX, lineY,
                               18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            std::string count = plays(mv.plays);
            if (!count.empty()) {
                UiRender::textLine(UiFont::fitEnd(count, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                                   lineY + 18.0f, 18.0f, UiTheme::textFaint(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, RELATED_H)) {
                UiSound::request(UiSound::TICK);
                MainWindow::showMv(mv.id);
            }
        }
    }

    void release() {
        volumeOpen = false;
        VolumeControl::finishDrag(volumeDrag);
        if (texture != 0 && UiGL::loaded()) {
            UiGL::DeleteTextures(1, &texture);
        }
        texture = 0;
        textureW = 0;
        textureH = 0;
        frame = MediaSession::Frame();
    }

    void draw() {
        if (MvPlayer::takeFrame(frame)) {
            upload(frame);
        }
        if (MvPlayer::state() == MvPlayer::State::Playing) {
            UiState::keepLive();
        } else if (MvPlayer::waiting()) {
            UiState::keepAnimating();
        }
        std::int64_t id = MvPlayer::id();
        if (id != shownId) {
            shownId = id;
            unfolded = false;
            ::Page::scrollTo("mv", 0.0f);
        }
        const MvPlayer::Info& info = MvPlayer::info();
        float left = ::Page::left();
        float right = ::Page::right();
        float top = ::Page::top();
        float bottom = MainWindow::contentBottom();
        float width = right - left;
        bool wide = width >= WIDE_MIN;
        float sideW = wide ? std::clamp(width * 0.3f, SIDE_MIN, SIDE_MAX) : 0.0f;
        float mainW = wide ? width - sideW - SIDE_GAP : width;
        float videoW = mainW;
        float videoH = mainW * 9.0f / 16.0f;
        std::vector<MusicSearch::Mv> relatedList = related(id, info.artistId);
        const std::vector<std::string>& descLines = descriptionLines(info.desc, mainW - BOX_PAD * 2.0f);
        float boxH = descriptionHeight(descLines);
        float relatedH = wide || relatedList.empty()
                ? 0.0f
                : SECTION_H + SECTION_GAP_SMALL + MusicGrid::height(relatedList.size(), mainW, true) + BLOCK_GAP;
        float commentsOffset =
                videoH + TITLE_GAP + TITLE_H + CHANNEL_GAP + CHANNEL_H + BLOCK_GAP + boxH + BLOCK_GAP + relatedH;
        float commentsBodyOffset = commentsOffset + SECTION_H + SECTION_GAP_SMALL;
        float commentsH = id > 0 ? CommentSection::height(Comments::Kind::Mv, id, mainW) : 0.0f;
        float sideH = wide ? SECTION_H + SECTION_GAP_SMALL + (float) relatedList.size() * RELATED_STEP : 0.0f;
        float contentH = std::max(commentsBodyOffset + commentsH, sideH) + MusicGrid::END_GAP;
        float videoX = left + (mainW - videoW) * 0.5f;
        volumeWheel(videoX, videoH, top, bottom);
        ::Page::Scroll scroll("mv", top, bottom, contentH, left, width);
        bool blocked = scroll.begin();
        float y = top - scroll.offset;
        if (y + videoH > top) {
            video(videoX, y, videoW, videoH, blocked);
        }
        float cursor = y + videoH + TITLE_GAP;
        if (cursor + TITLE_H > top && cursor < bottom) {
            UiSelection::textLine(UiFont::fitEnd(MvPlayer::title(), UiFont::BOLD, TITLE_SIZE, mainW), left, cursor,
                               TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        }
        cursor += TITLE_H + CHANNEL_GAP;
        if (cursor + CHANNEL_H > top && cursor < bottom) {
            channel(info, left, left + mainW, cursor, blocked);
        }
        cursor += CHANNEL_H + BLOCK_GAP;
        if (cursor + boxH > top && cursor < bottom) {
            description(info, descLines, left, cursor, mainW, boxH, blocked);
        }
        cursor += boxH + BLOCK_GAP;
        if (!wide && !relatedList.empty()) {
            if (cursor + SECTION_H > top && cursor < bottom) {
                section("相关推荐", std::string(), left, cursor);
            }
            float gridY = cursor + SECTION_H + SECTION_GAP_SMALL;
            int clicked =
                    MusicGrid::draw("mv#related", cardsOf(relatedList), left, gridY, mainW, top, bottom, true, blocked);
            if (clicked >= 0) {
                MainWindow::showMv(relatedList[(size_t) clicked].id);
            }
            cursor = gridY + MusicGrid::height(relatedList.size(), mainW, true) + BLOCK_GAP;
        }
        if (id > 0) {
            if (cursor + SECTION_H > top && cursor < bottom) {
                int total = std::max(info.comments, Comments::thread(Comments::Kind::Mv, id).total);
                section("评论", total > 0 ? MusicRows::amount(total) : std::string(), left, cursor);
            }
            CommentSection::draw(Comments::Kind::Mv, id, left, left + mainW, cursor + SECTION_H + SECTION_GAP_SMALL,
                                 top, bottom, blocked);
        }
        if (wide) {
            float sideX = left + mainW + SIDE_GAP;
            if (!relatedList.empty()) {
                if (y + SECTION_H > top) {
                    section("相关推荐", std::string(), sideX, y);
                }
                float rowY = y + SECTION_H + SECTION_GAP_SMALL;
                for (const MusicSearch::Mv& mv : relatedList) {
                    if (rowY + RELATED_H > top && rowY < bottom) {
                        relatedRow(mv, sideX, rowY, sideW, blocked);
                    }
                    rowY += RELATED_STEP;
                }
            }
        }
        scroll.end();
        if (id > 0 && scroll.offset + (bottom - top) > contentH - LOAD_AHEAD) {
            CommentSection::loadMore(Comments::Kind::Mv, id);
        }
    }
}
