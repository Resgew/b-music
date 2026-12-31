#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Comments.h"
#include "app/music/Library.h"
#include "app/music/LocalIndex.h"
#include "app/music/Together.h"
#include "app/player/EqPresets.h"
#include "app/player/SoundEffects.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/player/PlayerTools.h"
#include "ui/imgui/screens/player/QueuePanel.h"
#include "ui/imgui/screens/player/TogetherPanel.h"
#include "ui/imgui/screens/settings/EqualizerDialog.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "ui/imgui/screens/player/VolumeControl.h"
#include "ui/imgui/screens/player/VolumePopup.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/menu/MenuItem.h"
#include "ui/imgui/menu/MenuItems.h"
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
#include "ui/imgui/theme/ThemeStyle.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace PlayerBar {

    namespace {
        constexpr float PAD = 14.0f;
        constexpr float COVER = 44.0f;
        constexpr float COVER_RADIUS = 8.0f;
        constexpr float PLAY_SIZE = 18.0f;
        constexpr float STEP = 36.0f;
        constexpr float CONTROLS_HALF = STEP * 2.0f + 12.0f;
        constexpr float ZONE_GAP = 16.0f;
        constexpr float ICON_SIZE = 15.0f;
        constexpr float HIT = 24.0f;
        constexpr float VOLUME_W = 80.0f;
        constexpr float BLUR = 28.0f;
        constexpr float TINT_MIX = 0.42f;
        constexpr float DOCK_MIX = 0.3f;
        constexpr float DOCK_PICTURE_ALPHA = 112.0f;
        constexpr float TOOL_STEP = HIT + 8.0f;
        constexpr float BADGE_SPACE = 6.0f;
        constexpr float OVERFLOW_PAD = 6.0f;
        constexpr float OVERFLOW_GAP = 4.0f;
        constexpr float OVERFLOW_CELL_W = 40.0f;
        constexpr float OVERFLOW_CELL_H = 38.0f;
        constexpr float OVERFLOW_CELL_RADIUS = 8.0f;
        constexpr float OVERFLOW_EDGE = 8.0f;
        constexpr double OVERFLOW_REOPEN_DELAY = 0.2;
        constexpr double DRAG_HOLD_TIME = 0.22;
        constexpr float DRAG_START_DIST = 6.0f;
        constexpr float DRAG_SLOP_BEFORE_HOLD = 10.0f;
        constexpr double FOLD_HOVER_OPEN_DELAY = 0.18;
        constexpr double LONG_PRESS = 0.5;
        constexpr int GLASS_ALPHA = 158;
        constexpr float BAND = 3.0f;
        constexpr float BAND_HOVER = 5.0f;
        constexpr float BAND_HIT = 10.0f;
        constexpr float LINE = 2.0f;
        constexpr float LINE_HOVER = 4.0f;
        constexpr float CENTER_Y = (HEIGHT - BAND) * 0.5f;
        const char* const QUALITY_MENU = "player#quality";
        const char* const SPEED_MENU = "player#speedMenu";
        constexpr double SPEEDS[] = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0};

        struct Drag {
            bool active = false;
            float value = 0.0f;
            float hover = 0.0f;
        };

        std::unordered_map<std::string, Drag> drags;

        uint32_t tinted(const MusicSearch::Song& song, uint32_t base, float amount, int alpha) {
            uint32_t cover = MusicRows::coverTint(song.cover, COVER);
            uint32_t target = cover != 0 && coverTint() ? UiRender::mix(base, cover, amount) : base;
            float red = UiState::motion("player#tint#r", (float) ((target >> 16) & 0xFF), 6.0f);
            float green = UiState::motion("player#tint#g", (float) ((target >> 8) & 0xFF), 6.0f);
            float blue = UiState::motion("player#tint#b", (float) (target & 0xFF), 6.0f);
            return UiRender::color(Ui::round(red), Ui::round(green), Ui::round(blue), alpha);
        }

        uint32_t glass(const MusicSearch::Song& song) {
            float mix = UiTheme::isLight() ? 0.22f : TINT_MIX;
            int alpha = UiTheme::isLight() ? 204 : GLASS_ALPHA;
            return tinted(song, UiTheme::panel(), mix, alpha);
        }

        SvgIcon::Shape modeShape(Player::Mode mode) {
            switch (mode) {
                case Player::Mode::Order: return SvgIcon::Shape::ListOrdered;
                case Player::Mode::Single: return SvgIcon::Shape::RepeatOne;
                case Player::Mode::Shuffle: return SvgIcon::Shape::Shuffle;
                case Player::Mode::Heart: return SvgIcon::Shape::HeartPulse;
                case Player::Mode::Roam: return SvgIcon::Shape::Orbit;
                default: return SvgIcon::Shape::Repeat;
            }
        }

        class ModePicker final : public Overlay {
            static constexpr float CELL = 32.0f;
            static constexpr float PAD = 4.0f;
            static constexpr float GAP = 6.0f;
            static constexpr float HEIGHT = 32.0f;
            static constexpr float DRAG_THRESHOLD = 6.0f;
            static constexpr float OFFSET = HIT * 0.5f + GAP;

            long long frame = -1;
            float cx = 0.0f;
            float cy = 0.0f;
            float panelX = 0.0f;
            float panelW = 0.0f;
            float scale = 1.0f;
            int count = 0;
            double hideAt = 0.0;
            bool below = false;
            bool hovered = false;
            bool dismissed = false;
            int pressed = -1;
            float pressX = 0.0f;
            bool dragging = false;
            float alpha = 0.0f;

            bool active() const {
                return pressed >= 0 || ImGui::GetTime() < hideAt;
            }

            bool overBridge(float y, float height) const {
                float radius = height * 0.5f;
                float nearest = std::clamp(cx, panelX + radius, panelX + panelW - radius);
                float left = std::min(cx - HIT * 0.5f, nearest);
                float right = std::max(cx + HIT * 0.5f, nearest);
                float top = below ? cy + HIT * 0.5f : y + radius;
                return NewUi::rawHit(left, top, right - left, GAP + radius);
            }

            bool overPanel(float y, float height) const {
                if (alpha == 0.0f || !NewUi::hit(panelX, y, panelW, height)) {
                    return false;
                }
                float radius = height * 0.5f;
                float nearest = std::clamp(NewUi::mouseX, panelX + radius, panelX + panelW - radius);
                return std::hypot(NewUi::mouseX - nearest, NewUi::mouseY - y - radius) <= radius;
            }

            void choices(float y, float height, bool over) {
                float cell = CELL * scale;
                float pad = PAD * scale;
                float pos = (NewUi::mouseX - panelX - pad) / cell - 0.5f;
                float last = (float) (count - 1);
                int slot = (int) std::round(std::clamp(pos, 0.0f, last));
                if (over && NewUi::press(panelX, y, panelW, height)) {
                    pressed = slot;
                    pressX = NewUi::mouseX;
                }
                if (over || pressed >= 0) {
                    UiCursor::hand();
                    NewUi::rightClick = false;
                }
                float slide = (float) Player::mode();
                if (pressed >= 0) {
                    float dx = NewUi::mouseX - pressX;
                    dragging = dragging || std::abs(dx) >= DRAG_THRESHOLD;
                    slide = dragging ? std::clamp(pressed + dx / cell, 0.0f, last) : (float) pressed;
                    if (!NewUi::mouseDown) {
                        auto target = (Player::Mode) std::round(slide);
                        if (NewUi::pendingRelease && over && target != Player::mode()) {
                            Player::setMode(target);
                            UiSound::request(UiSound::TICK);
                        }
                        pressed = -1;
                        dragging = false;
                        slide = (float) Player::mode();
                    }
                }
                if (dragging) {
                    UiState::put("lyrics#modeSlide", slide);
                } else {
                    slide = UiState::motion("lyrics#modeSlide", slide, 24.0f);
                }
                bool selected = pressed >= 0 || (int) Player::mode() < count;
                if (selected) {
                    float left = panelX + pad + std::min(slide, last) * cell;
                    float pill = height - pad * 2.0f;
                    float top = y + pad;
                    UiRender::roundRect(left, top, cell, pill, pill * 0.5f, UiRender::color(255, 255, 255, 42));
                    UiRender::outline(left, top, cell, pill, pill * 0.5f, UiRender::color(255, 255, 255, 52));
                }
                int active = selected ? (int) std::round(slide) : -1;
                for (int i = 0; i < count; i++) {
                    bool lit = i == active || (over && pressed < 0 && i == slot);
                    SvgIcon::draw(modeShape((Player::Mode) i), panelX + pad + (i + 0.5f) * cell, y + height * 0.5f,
                                  ICON_SIZE * scale, UiRender::color(255, 255, 255, lit ? 255 : 190));
                }
            }

        public:
            ModePicker() {
                UiOverlays::addLayerBefore(this, UiOverlays::sub);
            }

            void release() override {
                hideAt = 0.0;
                pressed = -1;
                dragging = false;
                alpha = 0.0f;
            }

            void anchor(float x, float y, float center, ModeArea area) {
                int modes = Account::signedIn() ? Player::MODE_COUNT : (int) Player::Mode::Heart;
                float width = CELL * modes + PAD * 2.0f;
                bool showBelow = area.belowWidth > 0.0f && y + OFFSET + HEIGHT + PAD <= MainWindow::height();
                float left = showBelow ? center - area.belowWidth * 0.5f : area.left + GAP;
                float room = showBelow ? area.belowWidth : area.right - GAP - left;
                float height = showBelow ? HEIGHT : std::min(HEIGHT, y - OFFSET - area.top - 0.5f);
                if (room < HEIGHT || height <= 0.0f) {
                    return;
                }
                if (frame != NewUi::frameCounter - 1 || modes != count || showBelow != below ||
                    std::abs(cx - x) > HIT || std::abs(cy - y) > HIT) {
                    release();
                    dismissed = false;
                }
                frame = NewUi::frameCounter;
                cx = x;
                cy = y;
                count = modes;
                below = showBelow;
                panelW = std::min(room, width * height / HEIGHT);
                scale = panelW / width;
                panelX = std::clamp(cx - panelW * 0.5f, left, left + (room - panelW));
                hovered = NewUi::hit(x - HIT * 0.5f, y - HIT * 0.5f, HIT, HIT);
                if (!hovered) {
                    dismissed = false;
                }
                if (active() && NewUi::takeEscape()) {
                    release();
                    dismissed = true;
                }
            }

            void draw() override {
                if (frame != NewUi::frameCounter || !LyricsPage::isOpen() || !UiOverlays::isEmpty() ||
                    ImGui::GetIO().AppFocusLost || !ImGui::IsMousePosValid()) {
                    release();
                    return;
                }
                if (alpha == 0.0f && (!hovered || dismissed || ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
                    return;
                }
                float height = HEIGHT * scale;
                float y = below ? cy + OFFSET : cy - OFFSET - height;
                bool over = overPanel(y, height);
                if (hovered || over || overBridge(y, height)) {
                    hideAt = ImGui::GetTime() + 0.2;
                }
                if (alpha == 0.0f) {
                    UiState::put("lyrics#modeOpen", 0.0f);
                    UiState::put("lyrics#modeSlide", (float) Player::mode());
                }
                alpha = UiState::motion("lyrics#modeOpen", active() ? 1.0f : 0.0f, 22.0f);
                if (alpha < 0.01f) {
                    release();
                    return;
                }
                NewUi::markOverlayUnion(panelX, y, panelW, height);
                float saved = UiRender::alphaMul;
                UiRender::alphaMul *= alpha;
                UiWidgets::glassPanel(panelX, y, panelW, height, height * 0.5f);
                choices(y, height, over);
                UiRender::alphaMul = saved;
            }
        };

        SvgIcon::Shape volumeShape(bool silent) {
            if (silent) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        float drawSlider(const std::string& id, float x, float y, float w, float shown, float marker, bool active) {
            float lit = UiState::motion(id + "#lit", active ? 1.0f : 0.0f, 18.0f);
            float thickness = 3.0f + 2.0f * lit;
            float top = y - thickness * 0.5f;
            UiRender::roundRect(x, top, w, thickness, thickness * 0.5f, UiTheme::overlay(28));
            if (marker > 0.0f) {
                UiRender::roundRect(x, top, w * std::clamp(marker, 0.0f, 1.0f), thickness, thickness * 0.5f,
                                    UiTheme::overlay(46));
            }
            if (shown > 0.0f) {
                UiRender::roundRect(x, top, std::max(thickness, w * shown), thickness, thickness * 0.5f,
                                    UiTheme::textPrimary());
            }
            if (lit > 0.01f) {
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * lit;
                UiRender::circle(x + w * shown, y, 6.0f, UiTheme::textPrimary());
                UiRender::alphaMul = saved;
            }
            if (active) {
                UiCursor::hand();
            }
            return lit;
        }

        void volumeControls(const std::string& id, float right, float cy, float sliderW, bool blocked) {
            float iconX = right - 12.0f;
            if (sliderW > 0.0f) {
                float sliderX = right - sliderW;
                bool hovered = !blocked && NewUi::hit(sliderX - 6.0f, cy - 9.0f, sliderW + 12.0f, 18.0f);
                bool& dragging = drags[id].active;
                if (hovered && !dragging) {
                    VolumeControl::nudge(NewUi::wheel());
                }
                if (!blocked && NewUi::press(sliderX - 6.0f, cy - 9.0f, sliderW + 12.0f, 18.0f)) {
                    dragging = true;
                }
                VolumeControl::drag(dragging, (NewUi::mouseX - sliderX) / sliderW, blocked);
                float lit = drawSlider(id, sliderX, cy, sliderW, VolumeControl::level(), 0.0f, hovered || dragging);
                if (!blocked && lit > 0.01f) {
                    VolumeControl::tip(sliderX, cy - 9.0f, sliderW, 18.0f, lit, dragging);
                }
                blocked = blocked || hovered || dragging;
                iconX = right - sliderW - 20.0f;
            }
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            int shape = (int) volumeShape(silent);
            if (MusicRows::shapeButton(id + "#mute", shape, Player::muted() ? "取消静音" : "静音", iconX, cy, ICON_SIZE,
                                       UiTheme::textMuted(), UiTheme::textPrimary(), blocked)) {
                Player::setMuted(!Player::muted());
            }
        }

        bool isLocalPlayback() {
            if (Player::hijacked()) {
                return true;
            }
            if (!Player::activeLocalPath().empty()) {
                return true;
            }
            const MusicSearch::Song* song = Player::current();
            return song != nullptr && !song->file.empty();
        }

        std::string localQualityLabel() {
            if (Player::hijacked()) {
                return Player::level().empty() ? std::string("本地文件") : Player::level();
            }
            const std::string& path = Player::activeLocalPath();
            if (!path.empty()) {
                LocalIndex::EntryPtr indexed = LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(path));
                if (indexed && indexed->file.qualityLevel >= 0) {
                    return LocalIndex::formatQualityLabel(indexed->file.qualityLevel);
                }
            }
            return Player::level().empty() ? std::string("本地文件") : Player::level();
        }

        std::string upperAscii(std::string text) {
            for (char& c : text) {
                if (c >= 'a' && c <= 'z') {
                    c = (char) (c - ('a' - 'A'));
                }
            }
            return text;
        }

        std::string formatSampleRate(int hz) {
            if (hz <= 0) {
                return std::string();
            }
            char text[32];
            if (hz % 1000 == 0) {
                std::snprintf(text, sizeof(text), "%d kHz", hz / 1000);
            } else {
                std::snprintf(text, sizeof(text), "%.1f kHz", (double) hz / 1000.0);
            }
            return text;
        }

        std::vector<std::string> localFormatLines() {
            const std::string& path = Player::activeLocalPath();
            if (path.empty()) {
                return {};
            }
            LocalIndex::EntryPtr indexed = LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(path));
            if (!indexed) {
                return {};
            }
            std::vector<std::string> lines;
            std::string codec;
            if (!indexed->file.format.empty()) {
                codec = upperAscii(indexed->file.format);
            } else if (indexed->file.ext.size() > 1) {
                codec = upperAscii(indexed->file.ext.substr(1));
            }
            if (indexed->file.isNcm && codec != "NCM") {
                codec = codec.empty() ? "NCM" : codec + " (NCM)";
            }
            if (!codec.empty()) {
                lines.push_back(std::move(codec));
            }
            std::string sr = formatSampleRate(indexed->file.sampleRate);
            if (!sr.empty()) {
                if (indexed->file.bitDepth > 0) {
                    sr = std::to_string(indexed->file.bitDepth) + "-bit / " + sr;
                }
                lines.push_back(std::move(sr));
            }
            if (indexed->file.bitrateKbps > 0) {
                lines.push_back(std::to_string(indexed->file.bitrateKbps) + " kbps");
            }
            return lines;
        }

        struct QualityItem final : MenuItem {
            Player::Quality value;

            explicit QualityItem(Player::Quality value) : MenuItem(Player::qualityName(value), 0), value(value) {}

            bool itemEnabled() override {
                return Player::canSetQuality(value);
            }

            int itemGlyph() override {
                return itemEnabled() && Player::quality() == value ? Icon::CHECK : 0;
            }

            bool itemIcon(float cx, float cy, uint32_t tint) override {
                if (itemEnabled()) {
                    return !ThemeStyle::icons();
                }
                SvgIcon::draw(SvgIcon::Shape::Lock, cx, cy, 14.0f, tint);
                return true;
            }

            void itemRun() override {
                if (itemEnabled()) {
                    NewUi::closeMenu();
                    Player::setQuality(value);
                }
            }
        };

        MenuItems qualityItems() {
            MenuItems items;
            if (isLocalPlayback()) {
                items.push_back(ActionMenuItem::make(localQualityLabel(), Icon::CHECK));
                items.push_back(std::make_shared<SeparatorMenuItem>());
                std::vector<std::string> details = localFormatLines();
                if (!details.empty()) {
                    for (const std::string& line : details) {
                        items.push_back(ActionMenuItem::make(line, 0));
                    }
                    items.push_back(std::make_shared<SeparatorMenuItem>());
                }
                items.push_back(
                        ActionMenuItem::make(Player::qualityName(Player::quality()), Icon::CHECK)->enabled(false));
            } else {
                for (int i = 0; i < Player::QUALITY_COUNT; i++) {
                    items.push_back(std::make_shared<QualityItem>((Player::Quality) i));
                }
            }
            return items;
        }

        void qualityMenu(const std::string& owner, float right, float bottom) {
            Account::refreshMembership();
            Account::refreshQualityRights();
            NewUi::openMenuAbove(owner, qualityItems, right, bottom, 150.0f);
        }

        std::string speedLabel(double speed) {
            char text[16];
            if (std::fabs(speed * 10.0 - std::round(speed * 10.0)) < 1e-6) {
                std::snprintf(text, sizeof(text), "%.1fx", speed);
            } else {
                std::snprintf(text, sizeof(text), "%.2fx", speed);
            }
            return text;
        }

        void speedMenu(float right, float bottom) {
            MenuItems items;
            double current = Player::speed();
            for (double value : SPEEDS) {
                bool on = std::fabs(current - value) < 1e-6;
                items.push_back(ActionMenuItem::make(speedLabel(value), on ? Icon::CHECK : 0,
                                                     [value] { Player::setSpeed(value); }));
            }
            NewUi::openMenuAbove(SPEED_MENU, items, right, bottom, 120.0f);
        }

        float stepFor(const std::string& count) {
            float reach = MusicRows::badgeReach(count, ICON_SIZE);
            if (reach <= 0.0f) {
                return TOOL_STEP;
            }
            return std::max(TOOL_STEP, std::ceil(reach + BADGE_SPACE + ICON_SIZE * 1.15f * 0.5f));
        }

        bool normalSpeed() {
            return std::fabs(Player::speed() - 1.0) < 1e-6;
        }

        void speedButton(float x, float cy, bool blocked) {
            bool open = NewUi::menuOwner == SPEED_MENU;
            std::string count = normalSpeed() ? std::string() : speedLabel(Player::speed());
            if (MusicRows::badgeButton("player#speed", (int) SvgIcon::Shape::Gauge, "倍速播放", count, x, cy, ICON_SIZE,
                                       open ? UiTheme::textPrimary() : UiTheme::textMuted(), UiTheme::textPrimary(),
                                       blocked)) {
                speedMenu(x + HIT * 0.5f, cy - HIT * 0.5f - 4.0f);
            }
        }

        void left(const MusicSearch::Song& song, float x, float cy, float limit, bool blocked) {
            MusicRows::CoverBox box =
                    MusicRows::cover(song.cover, x, cy - COVER * 0.5f, COVER, COVER_RADIUS, Icon::MUSIC);
            float textX = x + COVER + 12.0f;
            float room = std::max(0.0f, limit - textX);
            float trialW = 0.0f;
            if (Player::trial()) {
                trialW = UiFont::width("试听", UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 16.0f;
            }
            auto [missing, locked] = MusicRows::copyrightHint(&song);
            auto title = MusicRows::songTitle(song.name, missing, UiFont::MEDIUM, UiWidgets::TEXT_BODY,
                                              std::max(0.0f, room - trialW));
            float titleW = UiFont::width(title, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            UiRender::textLine(title, textX, cy - 20.0f, 20.0f, locked ? UiTheme::textFaint() : UiTheme::textPrimary(),
                               UiFont::MEDIUM, UiWidgets::TEXT_BODY);
            if (trialW > 0.0f) {
                Page::tag("试听", textX + titleW + 6.0f, cy - 10.0f - Page::ROW_H * 0.5f, UiTheme::overlay(24),
                          UiTheme::textSecondary(), 5.0f);
            }
            std::string artists = UiFont::fitEnd(song.artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room);
            float artistsW = UiFont::width(artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            bool linked = MusicRows::linked(song.artistIds);
            bool overArtists = linked && !blocked && NewUi::hit(textX, cy + 1.0f, artistsW, 18.0f);
            if (linked) {
                MusicRows::artistLinks("player#artists", song.artistNames, song.artistIds, textX, cy + 1.0f, 18.0f,
                                       room, UiWidgets::TEXT_SMALL, UiTheme::textMuted(), UiTheme::textPrimary(),
                                       blocked);
            } else {
                UiRender::textLine(artists, textX, cy + 1.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_SMALL);
            }
            float textW = std::max(titleW + trialW, UiFont::width(artists, UiFont::MEDIUM, UiWidgets::TEXT_SMALL));
            float hitX = x;
            float hitY = cy - COVER * 0.5f;
            float hitW = COVER + 12.0f + std::min(room, textW);
            bool hovered = !blocked && !overArtists && NewUi::hit(hitX, hitY, hitW, COVER);
            float lit = UiState::motion("player#expand", hovered ? 1.0f : 0.0f, 16.0f);
            if (lit > 0.01f) {
                UiRender::roundRect(box.x, box.y, box.size, box.size, COVER_RADIUS,
                                    UiRender::color(0, 0, 0, Ui::round(110.0f * lit)));
                SvgIcon::draw(SvgIcon::Shape::ChevronUp, box.x + box.size * 0.5f, box.y + box.size * 0.5f, 20.0f,
                              UiRender::color(255, 255, 255, Ui::round(255.0f * lit)));
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::rightClick && NewUi::hit(hitX, hitY, hitW, COVER)) {
                NewUi::rightClick = false;
                NewUi::closeMenu();
                MusicMenus::song(song, 0, NewUi::mouseX, NewUi::mouseY);
            }
            if (!blocked && !overArtists && NewUi::click(hitX, hitY, hitW, COVER)) {
                UiSound::request(UiSound::TICK);
                LyricsPage::open();
            }
        }

        void playButton(const std::string& scope, float cx, float cy, bool blocked, uint32_t rest, uint32_t hover) {
            bool playing = Player::state() == Player::State::Playing;
            if (Player::waiting()) {
                Page::spinner(cx, cy, 7.0f, rest);
                return;
            }
            if (MusicRows::morphButton(scope + "#play", playing, cx, cy, PLAY_SIZE, rest, hover, blocked,
                                       Player::toggleLocked())) {
                Player::toggle();
            }
        }

        void center(float cx, float cy, bool blocked) {
            controls("player", cx, cy, blocked, UiTheme::textSecondary(), UiTheme::textPrimary());
        }

        void drawVolumeButton(float x, float cy, bool blocked) {
            VolumePopup::setAnchor(x, cy - HIT * 0.5f - 4.0f);
            bool hovered = !blocked && NewUi::hit(x - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT);
            bool scrolled = hovered && VolumeControl::nudge(NewUi::wheel());
            bool silent = Player::muted() || Player::volume() <= 0.0f;
            int shape = (int) volumeShape(silent);
            bool volumeOpen = VolumePopup::isOpen();
            if (MusicRows::shapeButton("player#volume", shape, volumeOpen ? std::string() : VolumeControl::hint(), x,
                                       cy, ICON_SIZE, volumeOpen ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                       UiTheme::textPrimary(), blocked)) {
                VolumePopup::toggle();
            }
            if (hovered && !volumeOpen) {
                NewUi::tooltipKey = "player#volume";
                if (scrolled) {
                    NewUi::tooltipImmediate("player#volume");
                }
            }
        }

        bool soundShaped() {
            return EqPresets::library().current.enabled || SoundEffects::enabled();
        }

        std::string eqHint() {
            const auto& lib = EqPresets::library();
            std::string hint;
            if (SoundEffects::enabled()) {
                hint = "音效：" + SoundEffects::selectedName();
            }
            if (lib.current.enabled) {
                hint += (hint.empty() ? "" : "\n") + std::string("均衡器：") +
                        (lib.selected.empty() ? std::string("手动调节") : lib.selected);
            }
            return hint.empty() ? std::string("音效和均衡器") : hint;
        }

        void drawEqualizerButton(float x, float cy, bool blocked) {
            bool enabled = soundShaped() || EqualizerDialog::isOpen();
            if (MusicRows::shapeButton("player#eq", (int) SvgIcon::Shape::Equalizer, eqHint(), x, cy, ICON_SIZE,
                                       enabled ? UiTheme::textPrimary() : UiTheme::textMuted(), UiTheme::textPrimary(),
                                       blocked)) {
                EqualizerDialog::open(x + HIT * 0.5f, cy - HIT * 0.5f - 4.0f);
            }
        }

        void idle(float x, float w, float y, float cy) {
            MusicRows::cover(std::string(), x + PAD + 6.0f, cy - COVER * 0.5f, COVER, COVER_RADIUS, Icon::MUSIC);
            float cx = x + w * 0.5f;
            uint32_t ink = UiTheme::textFaint();
            SvgIcon::draw(modeShape(Player::mode()), cx - STEP * 2.0f, cy, ICON_SIZE * 1.15f, ink);
            SvgIcon::draw(SvgIcon::Shape::Previous, cx - STEP, cy, ICON_SIZE * 1.15f, ink);
            SvgIcon::morph(1.0f, cx, cy, PLAY_SIZE * 1.15f, ink);
            SvgIcon::draw(SvgIcon::Shape::Next, cx + STEP, cy, ICON_SIZE * 1.15f, ink);
            SvgIcon::draw(SvgIcon::Shape::ListMusic, cx + STEP * 2.0f, cy, ICON_SIZE * 1.15f, ink);
            float volumeX = x + w - PAD - 6.0f - HIT * 0.5f;
            drawVolumeButton(volumeX, cy, false);
            for (const auto& entry : PlayerTools::entries()) {
                if (entry.tool == PlayerTools::Tool::Equalizer && entry.place == PlayerTools::Place::Bar) {
                    drawEqualizerButton(volumeX - HIT - 6.0f, cy, false);
                }
            }
            UiRender::rect(x, y, w, LINE, UiTheme::overlay(22));
        }

        void right(const MusicSearch::Song& song, float start, float end, float cy, bool blocked);

        using Tool = PlayerTools::Tool;
        using Place = PlayerTools::Place;

        constexpr Tool PRIORITY[] = {Tool::Like,          Tool::Comment,   Tool::Volume,   Tool::Quality, Tool::Speed,
                                     Tool::DesktopLyrics, Tool::Equalizer, Tool::Together, Tool::Dislike};

        struct RectBox {
            float x = 0.0f;
            float y = 0.0f;
            float w = 0.0f;
            float h = 0.0f;

            bool contains(float px, float py) const {
                return w > 0.0f && h > 0.0f && px >= x && px <= x + w && py >= y && py <= y + h;
            }
        };

        bool overflowOpened = false;
        bool overflowRegistered = false;
        float overflowAnchorX = 0.0f;
        float overflowAnchorBottom = 0.0f;
        float overflowRectX = 0.0f;
        float overflowRectY = 0.0f;
        float overflowRectW = 0.0f;
        float overflowRectH = 0.0f;
        double overflowClosedAt = -10.0;
        long long overflowFrame = -1;
        MusicSearch::Song overflowSong{};
        std::vector<Tool> overflowItems;
        RectBox overflowVolumeCell{};
        bool overflowVolumeScrolled = false;

        struct LikeHold {
            double startedAt = -1.0;
            std::int64_t songId = 0;

            void reset() {
                startedAt = -1.0;
                songId = 0;
            }
        };

        LikeHold inlineLikeHold;
        LikeHold overflowLikeHold;

        enum class DragZone { None, Inline, Fold };

        struct ToolDrag {
            bool pending = false;
            bool active = false;
            long long pressSerial = 0;
            Tool tool = Tool::Like;
            DragZone source = DragZone::None;
            double pressTime = 0.0;
            float pressX = 0.0f;
            float pressY = 0.0f;
            float grabX = 0.0f;
            float grabY = 0.0f;
            DragZone targetZone = DragZone::None;
            int targetIndex = 0;
            bool autoOpenedOverflow = false;
            double hoverFoldSince = -1.0;
            long long frame = -1;
            MusicSearch::Song song{};

            void reset() {
                *this = {};
            }
        };

        ToolDrag toolDrag;
        bool dragGhostRegistered = false;
        float overflowCellWCache = OVERFLOW_CELL_W;

        std::string toolIdSuffix(Tool tool) {
            switch (tool) {
                case Tool::Dislike: return "dislike";
                case Tool::Like: return "like";
                case Tool::Comment: return "comment";
                case Tool::DesktopLyrics: return "desktopLyrics";
                case Tool::Together: return "together";
                case Tool::Speed: return "speed";
                case Tool::Quality: return "quality";
                case Tool::Volume: return "volume";
                case Tool::Equalizer: return "eq";
            }
            return "";
        }

        std::string toolOffsetKey(Tool tool) {
            return "player#toolOff#" + toolIdSuffix(tool);
        }

        std::string overflowOffsetKey(Tool tool, bool axisY) {
            return std::string(axisY ? "player#ovY#" : "player#ovX#") + toolIdSuffix(tool);
        }

        void clearCurrentState() {
            inlineLikeHold.reset();
            overflowLikeHold.reset();
            toolDrag.reset();
            overflowItems.clear();
            closeOverflow();
        }

        bool updateLikeHold(LikeHold& hold, std::int64_t songId, bool holding, float& squeeze) {
            squeeze = 0.0f;
            if (!holding || songId <= 0) {
                hold.reset();
                return false;
            }
            double now = ImGui::GetTime();
            if (hold.startedAt < 0.0 || hold.songId != songId) {
                hold.startedAt = now;
                hold.songId = songId;
            }
            UiState::keepAnimating();
            double elapsed = now - hold.startedAt;
            squeeze = (float) std::clamp(elapsed / LONG_PRESS, 0.0, 1.0);
            if (elapsed >= LONG_PRESS) {
                NewUi::cancelClick();
                hold.reset();
                return true;
            }
            return false;
        }

        void drawLikeButton(const MusicSearch::Song& song, float x, float cy, bool blocked) {
            float hitX = x - HIT * 0.5f;
            float hitY = cy - HIT * 0.5f;
            bool liked = Library::likes(song.id);
            std::string likes = Player::likes();
            bool hovered = !blocked && NewUi::hit(hitX, hitY, HIT, HIT);
            bool clicked = !blocked && NewUi::click(hitX, hitY, HIT, HIT);
            bool holding = hovered && NewUi::mouseDown && NewUi::pressedIn(hitX, hitY, HIT, HIT);
            float squeeze = 0.0f;
            bool collect = updateLikeHold(inlineLikeHold, song.id, holding, squeeze);
            float lit = UiState::motion("player#like#hover", hovered ? 1.0f : 0.0f, 20.0f);
            uint32_t ink = liked ? UiRender::mix(UiTheme::danger(), 0xFFFFFFFFu, 0.12f * lit)
                                 : UiRender::mix(UiTheme::textFaint(), UiTheme::textPrimary(), lit);
            uint32_t labelRest = UiTheme::isLight() ? UiTheme::textMuted() : UiTheme::textSecondary();
            uint32_t label = liked ? ink : UiRender::mix(labelRest, UiTheme::textPrimary(), lit);
            MusicRows::badgeIcon((int) SvgIcon::Shape::Heart, x, cy, ICON_SIZE * (1.0f - 0.12f * squeeze), ink, liked,
                                 likes, label);
            if (hovered) {
                UiCursor::hand();
                if (NewUi::menuOwner != "song#collect") {
                    Page::tooltip(liked ? "取消喜欢，长按收藏到歌单" : "喜欢，长按收藏到歌单", hitX, hitY, HIT, HIT);
                }
            }
            if (collect) {
                toolDrag.reset();
                UiSound::request(UiSound::TICK);
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    MusicMenus::collectAbove(song.id, x + HIT * 0.5f, cy - HIT * 0.5f - 4.0f);
                }
            } else if (clicked) {
                UiSound::request(UiSound::TICK);
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    Library::like(song.id, !liked, song.name);
                }
            }
        }

        std::string qualityLabel() {
            return Player::level().empty() ? Player::qualityName(Player::quality()) : Player::level();
        }

        std::string qualityTooltip() {
            if (isLocalPlayback()) {
                return localQualityLabel();
            }
            return "音质：" + qualityLabel();
        }

        std::string toolBadge(Tool tool, const MusicSearch::Song& song) {
            switch (tool) {
                case Tool::Like: return Player::likes();
                case Tool::Comment:
                    return song.id > 0 ? Comments::countLabel(Comments::Kind::Song, song.id) : std::string();
                case Tool::Speed: return normalSpeed() ? std::string() : speedLabel(Player::speed());
                default: return std::string();
            }
        }

        float rightExtent(const std::string& count) {
            return std::max(HIT * 0.5f, std::ceil(MusicRows::badgeReach(count, ICON_SIZE)));
        }

        float rowWidth(const std::vector<Tool>& items, const MusicSearch::Song& song, bool withToggle) {
            if (items.empty()) {
                return withToggle ? HIT : 0.0f;
            }
            float total = HIT * 0.5f + (withToggle ? TOOL_STEP : 0.0f);
            for (size_t i = 0; i + 1 < items.size(); i++) {
                total += stepFor(toolBadge(items[i], song));
            }
            total += rightExtent(toolBadge(items.back(), song));
            return total;
        }

        bool containsTool(const std::vector<Tool>& items, Tool target) {
            return std::find(items.begin(), items.end(), target) != items.end();
        }

        std::vector<Tool> inUserOrder(const std::vector<Tool>& items) {
            std::vector<Tool> sorted;
            sorted.reserve(items.size());
            for (const PlayerTools::Entry& entry : PlayerTools::entries()) {
                if (containsTool(items, entry.tool)) {
                    sorted.push_back(entry.tool);
                }
            }
            return sorted;
        }

        SvgIcon::Shape toolShape(Tool tool) {
            if (tool == Tool::Volume) {
                return volumeShape(Player::muted() || Player::volume() <= 0.0f);
            }
            return (SvgIcon::Shape) PlayerTools::shape(tool);
        }

        bool usable(Tool tool, const MusicSearch::Song& song) {
            switch (tool) {
                case Tool::DesktopLyrics: return DesktopLyrics::supported();
                case Tool::Like:
                case Tool::Comment: return song.id > 0;
                case Tool::Dislike: return song.id > 0 && Player::mode() == Player::Mode::Roam;
                default: return true;
            }
        }

        void customize(float start, float end, float cy, bool blocked) {
            if (blocked || !NewUi::rightClick || !NewUi::hit(start, cy - HIT * 0.5f, end - start, HIT)) {
                return;
            }
            NewUi::rightClick = false;
            NewUi::closeMenu();
            closeOverflow();
            MenuItems items;
            items.push_back(ActionMenuItem::make("自定义播放栏按钮", Icon::SETTINGS,
                                                 [] { SettingsScreen::showPlayerTools(); }));
            NewUi::openMenu("menu#playerTools", items, NewUi::mouseX, NewUi::mouseY);
        }

        void drawInlineTool(Tool tool, const MusicSearch::Song& song, float x, float cy, bool blocked) {
            switch (tool) {
                case Tool::Volume: drawVolumeButton(x, cy, blocked); break;
                case Tool::Equalizer: drawEqualizerButton(x, cy, blocked); break;
                case Tool::Quality: {
                    std::string hint = qualityTooltip();
                    bool menuOpen = NewUi::menuOwner == QUALITY_MENU;
                    if (MusicRows::shapeButton("player#quality", (int) SvgIcon::Shape::Quality, hint, x, cy, ICON_SIZE,
                                               menuOpen ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                               UiTheme::textPrimary(), blocked)) {
                        qualityMenu(QUALITY_MENU, x + HIT * 0.5f, cy - HIT * 0.5f - 4.0f);
                    }
                    break;
                }
                case Tool::Speed: speedButton(x, cy, blocked); break;
                case Tool::Together: {
                    TogetherPanel::setAnchor(x, cy - HIT * 0.5f - 4.0f);
                    bool together = Together::active();
                    bool togetherLit = together || TogetherPanel::isOpen();
                    if (MusicRows::shapeButton("player#together", (int) SvgIcon::Shape::Headphones,
                                               together ? "一起听中" : "一起听", x, cy, ICON_SIZE,
                                               togetherLit ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                               UiTheme::textPrimary(), blocked)) {
                        if (!Account::signedIn()) {
                            LoginDialog::open();
                        } else {
                            TogetherPanel::toggle();
                        }
                    }
                    if (Together::room().stage == Together::Stage::Live) {
                        UiRender::circle(x + ICON_SIZE * 0.55f, cy - ICON_SIZE * 0.55f, 3.0f, UiTheme::textPrimary());
                    }
                    break;
                }
                case Tool::DesktopLyrics: {
                    bool desktop = DesktopLyrics::enabled();
                    if (MusicRows::shapeButton("player#desktopLyrics", (int) SvgIcon::Shape::Captions,
                                               desktop ? "关闭桌面歌词" : "打开桌面歌词", x, cy, ICON_SIZE,
                                               desktop ? UiTheme::textPrimary() : UiTheme::textMuted(),
                                               UiTheme::textPrimary(), blocked)) {
                        DesktopLyrics::setEnabled(!desktop);
                    }
                    break;
                }
                case Tool::Comment: {
                    std::string comments = Comments::countLabel(Comments::Kind::Song, song.id);
                    if (MusicRows::commentButton("player#comment", x, cy, ICON_SIZE, blocked, comments)) {
                        MainWindow::showSong(song);
                    }
                    break;
                }
                case Tool::Like: drawLikeButton(song, x, cy, blocked); break;
                case Tool::Dislike: {
                    if (MusicRows::shapeButton("player#dislike", (int) SvgIcon::Shape::ThumbsDown, "不喜欢这首", x, cy,
                                               ICON_SIZE, UiTheme::textMuted(), UiTheme::textPrimary(), blocked)) {
                        Player::dislike();
                    }
                    break;
                }
            }
        }

        void paintOverflow();
        void paintDragGhost();

        class DragGhostLayer final : public Overlay {
        public:
            bool isOpen() override {
                return false;
            }

            void release() override {}

            void draw() override {
                paintDragGhost();
            }
        };

        DragGhostLayer dragGhostLayer;

        void ensureDragGhostRegistered() {
            if (!dragGhostRegistered) {
                dragGhostRegistered = true;
                UiOverlays::addLayer(&dragGhostLayer);
            }
        }

        void cancelDragWithOverflow() {
            if (toolDrag.autoOpenedOverflow) {
                closeOverflow();
            }
            toolDrag.reset();
        }

        void beginToolDragCandidate(Tool tool, DragZone source, float centerX, float centerY,
                                    const MusicSearch::Song& song, bool blocked) {
            if (PlayerTools::dragDisabled() || blocked || toolDrag.active || NewUi::touchDown() ||
                !NewUi::pendingClick || !NewUi::mouseDown || NewUi::clickConsumed) {
                return;
            }
            ensureDragGhostRegistered();
            toolDrag.reset();
            toolDrag.pending = true;
            toolDrag.pressSerial = NewUi::pressSerial;
            toolDrag.tool = tool;
            toolDrag.source = source;
            toolDrag.pressTime = ImGui::GetTime();
            toolDrag.pressX = NewUi::mouseX;
            toolDrag.pressY = NewUi::mouseY;
            toolDrag.grabX = NewUi::mouseX - centerX;
            toolDrag.grabY = NewUi::mouseY - centerY;
            toolDrag.song = song;
            toolDrag.frame = NewUi::frameCounter;
        }

        void updateToolDrag(bool blocked) {
            if (PlayerTools::dragDisabled()) {
                if (toolDrag.pending || toolDrag.active) {
                    cancelDragWithOverflow();
                }
                return;
            }
            if (toolDrag.pending && !toolDrag.active) {
                if (toolDrag.pressSerial != NewUi::pressSerial || blocked || ImGui::GetIO().AppFocusLost ||
                    !ImGui::IsMousePosValid() || !NewUi::mouseDown || NewUi::menuOwner == "song#collect") {
                    toolDrag.reset();
                    return;
                }
                double elapsed = ImGui::GetTime() - toolDrag.pressTime;
                float dist = std::hypot(NewUi::mouseX - toolDrag.pressX, NewUi::mouseY - toolDrag.pressY);
                if (elapsed < DRAG_HOLD_TIME) {
                    if (dist > DRAG_SLOP_BEFORE_HOLD) {
                        toolDrag.reset();
                    } else {
                        UiState::keepAnimating();
                    }
                    return;
                }
                UiState::keepAnimating();
                if (dist >= DRAG_START_DIST) {
                    toolDrag.active = true;
                    toolDrag.targetZone = toolDrag.source;
                    toolDrag.hoverFoldSince = -1.0;
                    toolDrag.frame = NewUi::frameCounter;
                    NewUi::cancelClick();
                    inlineLikeHold.reset();
                    overflowLikeHold.reset();
                    VolumePopup::close();
                    TogetherPanel::close();
                    if (EqualizerDialog::isOpen()) {
                        UiOverlays::closeAll();
                    }
                    NewUi::closeMenu();
                    UiSound::request(UiSound::PRESS);
                }
                return;
            }
            if (!toolDrag.active) {
                return;
            }
            if (NewUi::takeEscape() || ImGui::GetIO().AppFocusLost || !ImGui::IsMousePosValid() ||
                Player::current() == nullptr) {
                cancelDragWithOverflow();
                return;
            }
            toolDrag.frame = NewUi::frameCounter;
            NewUi::rightClick = false;
            UiState::keepLive();
            UiCursor::hand();
        }

        bool toolHoldReady(Tool tool, DragZone source) {
            return toolDrag.pending && !toolDrag.active && toolDrag.tool == tool && toolDrag.source == source &&
                    ImGui::GetTime() - toolDrag.pressTime >= DRAG_HOLD_TIME;
        }

        std::vector<Tool> withoutTool(const std::vector<Tool>& items, Tool target) {
            std::vector<Tool> out;
            out.reserve(items.size());
            for (Tool item : items) {
                if (item != target) {
                    out.push_back(item);
                }
            }
            return out;
        }

        void computeToolLayout(const MusicSearch::Song& song, float avail, std::vector<Tool>& visible,
                               std::vector<Tool>& folded) {
            visible.clear();
            folded.clear();
            std::vector<Tool> shown;
            for (const PlayerTools::Entry& entry : PlayerTools::entries()) {
                if (entry.place == Place::Hidden || !usable(entry.tool, song)) {
                    continue;
                }
                (entry.place == Place::Bar ? shown : folded).push_back(entry.tool);
            }
            visible = shown;
            if (rowWidth(shown, song, !folded.empty()) > avail) {
                visible.clear();
                for (Tool tool : PRIORITY) {
                    if (!containsTool(shown, tool)) {
                        continue;
                    }
                    std::vector<Tool> candidate = visible;
                    candidate.push_back(tool);
                    candidate = inUserOrder(candidate);
                    if (rowWidth(candidate, song, true) > avail) {
                        break;
                    }
                    visible = std::move(candidate);
                }
                for (Tool tool : shown) {
                    if (!containsTool(visible, tool)) {
                        folded.push_back(tool);
                    }
                }
                folded = inUserOrder(folded);
            }
        }

        void paintDragGhost() {
            if (!toolDrag.active || toolDrag.frame != NewUi::frameCounter || Player::current() == nullptr) {
                return;
            }
            float cx = NewUi::mouseX - toolDrag.grabX;
            float cy = NewUi::mouseY - toolDrag.grabY;
            std::string badge = toolBadge(toolDrag.tool, toolDrag.song);
            float reach = MusicRows::badgeReach(badge, ICON_SIZE);
            float shift = std::max(0.0f, reach - ICON_SIZE * 1.15f * 0.5f) * 0.5f;
            float w = std::max(34.0f, std::ceil(ICON_SIZE * 1.15f * 0.5f + std::max(ICON_SIZE * 1.15f * 0.5f, reach) + 14.0f));
            float h = 32.0f;
            float x = cx - w * 0.5f;
            float y = cy - h * 0.5f;
            UiRender::shadow(x, y, w, h, 8.0f, 12.0f, 4.0f, UiRender::color(0, 0, 0, 100));
            UiRender::roundRect(x, y, w, h, 8.0f, UiTheme::surfaceRaised());
            UiRender::outline(x, y, w, h, 8.0f, UiTheme::border(UiTheme::outlineSoft()));
            bool liked = toolDrag.tool == Tool::Like && Library::likes(toolDrag.song.id);
            uint32_t ink = liked ? UiTheme::danger() : UiTheme::textPrimary();
            MusicRows::badgeIcon((int) toolShape(toolDrag.tool), cx - shift, cy, ICON_SIZE, ink, liked, badge, ink);
            if (toolDrag.tool == Tool::Together && Together::room().stage == Together::Stage::Live) {
                UiRender::circle(cx - shift + ICON_SIZE * 0.55f, cy - ICON_SIZE * 0.55f, 3.0f, UiTheme::textPrimary());
            }
        }

        class OverflowLayer final : public Overlay {
        public:
            bool isOpen() override {
                return overflowOpened;
            }

            void release() override {
                overflowOpened = false;
                overflowVolumeScrolled = false;
                overflowLikeHold.reset();
                overflowClosedAt = ImGui::GetTime();
            }

            void draw() override {
                paintOverflow();
            }

            bool scroll(double amount) override {
                if (overflowVolumeCell.contains(NewUi::mouseX, NewUi::mouseY) &&
                    containsTool(overflowItems, Tool::Volume)) {
                    VolumeControl::nudge((float) amount);
                    overflowVolumeScrolled = true;
                    return true;
                }
                return contains(NewUi::mouseX, NewUi::mouseY);
            }

            bool bounded() override {
                return true;
            }

            bool contains(float x, float y) override {
                return x >= overflowRectX && x <= overflowRectX + overflowRectW && y >= overflowRectY &&
                        y <= overflowRectY + overflowRectH;
            }
        };

        OverflowLayer overflowLayer;

        void openOverflow() {
            if (overflowOpened) {
                return;
            }
            if (!overflowRegistered) {
                overflowRegistered = true;
                UiOverlays::addLayerBefore(&overflowLayer, UiOverlays::sub);
            }
            UiOverlays::openOn(nullptr, &overflowLayer);
            overflowOpened = true;
        }

        void toggleOverflow() {
            if (overflowOpened) {
                closeOverflow();
                return;
            }
            if (ImGui::GetTime() - overflowClosedAt < OVERFLOW_REOPEN_DELAY) {
                return;
            }
            openOverflow();
        }

        bool overflowSubmenuOpen(const std::vector<Tool>& folded) {
            return (containsTool(folded, Tool::Volume) && VolumePopup::isOpen()) ||
                    (containsTool(folded, Tool::Together) && TogetherPanel::isOpen()) ||
                    (containsTool(folded, Tool::Equalizer) && EqualizerDialog::isOpen()) ||
                    (containsTool(folded, Tool::Quality) && NewUi::menuOwner == QUALITY_MENU) ||
                    (containsTool(folded, Tool::Speed) && NewUi::menuOwner == SPEED_MENU);
        }

        std::string toolHint(Tool tool, const MusicSearch::Song& song) {
            switch (tool) {
                case Tool::Volume: return VolumeControl::hint();
                case Tool::Equalizer: return eqHint();
                case Tool::Quality: return qualityTooltip();
                case Tool::Speed: return "倍速播放";
                case Tool::Together: return Together::active() ? "一起听中" : "一起听";
                case Tool::DesktopLyrics: return DesktopLyrics::enabled() ? "关闭桌面歌词" : "打开桌面歌词";
                case Tool::Comment: return "评论";
                case Tool::Like:
                    return Library::likes(song.id) ? "取消喜欢，长按收藏到歌单" : "喜欢，长按收藏到歌单";
                case Tool::Dislike: return "不喜欢这首";
            }
            return std::string();
        }

        bool toolActive(Tool tool) {
            switch (tool) {
                case Tool::Volume: return VolumePopup::isOpen();
                case Tool::Equalizer: return soundShaped();
                case Tool::Quality: return NewUi::menuOwner == QUALITY_MENU;
                case Tool::Speed: return NewUi::menuOwner == SPEED_MENU;
                case Tool::Together: return Together::active() || TogetherPanel::isOpen();
                case Tool::DesktopLyrics: return DesktopLyrics::enabled();
                default: return false;
            }
        }

        void drawOverflowCell(Tool tool, float cellX, float cellY, float cellW, float cellH, bool blocked) {
            std::string id = "player#overflow#" + toolIdSuffix(tool);
            bool hovered = !blocked && NewUi::hit(cellX, cellY, cellW, cellH);
            if (!blocked) {
                beginToolDragCandidate(tool, DragZone::Fold, cellX + cellW * 0.5f, cellY + cellH * 0.5f, overflowSong,
                                       false);
            }
            bool clicked = !blocked && NewUi::click(cellX, cellY, cellW, cellH);
            float squeeze = 0.0f;
            bool collect = false;
            if (tool == Tool::Like) {
                bool holding = hovered && NewUi::mouseDown && NewUi::pressedIn(cellX, cellY, cellW, cellH);
                collect = updateLikeHold(overflowLikeHold, overflowSong.id, holding, squeeze);
            }
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            bool active = toolActive(tool);
            bool ready = toolHoldReady(tool, DragZone::Fold);
            if (active || ready) {
                UiRender::roundRect(cellX, cellY, cellW, cellH, OVERFLOW_CELL_RADIUS,
                                    UiTheme::overlay(ready ? 30 : 18));
            }
            if (lit > 0.01f) {
                UiRender::roundRect(cellX, cellY, cellW, cellH, OVERFLOW_CELL_RADIUS,
                                    UiTheme::overlay(Ui::round(28.0f * lit)));
            }
            std::string badge = toolBadge(tool, overflowSong);
            float reach = MusicRows::badgeReach(badge, ICON_SIZE);
            float shift = std::max(0.0f, reach - ICON_SIZE * 1.15f * 0.5f) * 0.5f;
            float cx = cellX + cellW * 0.5f - shift;
            float cy = cellY + cellH * 0.5f;
            bool liked = tool == Tool::Like && Library::likes(overflowSong.id);
            uint32_t rest = active ? UiTheme::textPrimary() : UiTheme::textMuted();
            uint32_t ink = liked ? UiRender::mix(UiTheme::danger(), 0xFFFFFFFFu, 0.12f * lit)
                                 : UiRender::mix(rest, UiTheme::textPrimary(), lit);
            uint32_t label = liked ? ink : UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit);
            MusicRows::badgeIcon((int) toolShape(tool), cx, cy, ICON_SIZE * (1.0f - 0.12f * squeeze), ink, liked, badge,
                                 label);
            if (tool == Tool::Together && Together::room().stage == Together::Stage::Live) {
                UiRender::circle(cx + ICON_SIZE * 0.55f, cy - ICON_SIZE * 0.55f, 3.0f, UiTheme::textPrimary());
            }
            if (tool == Tool::Volume) {
                overflowVolumeCell = {cellX, cellY, cellW, cellH};
            }
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(toolHint(tool, overflowSong), cellX, cellY, cellW, cellH);
                if (tool == Tool::Volume) {
                    NewUi::tooltipKey = id;
                    if (overflowVolumeScrolled) {
                        overflowVolumeScrolled = false;
                        NewUi::tooltipImmediate(id);
                    }
                }
            }
            if (collect) {
                toolDrag.reset();
                UiSound::request(UiSound::TICK);
                std::int64_t songId = overflowSong.id;
                closeOverflow();
                if (!Account::signedIn()) {
                    LoginDialog::open();
                } else {
                    MusicMenus::collectAbove(songId, overflowAnchorX + HIT * 0.5f, overflowAnchorBottom + 2.0f);
                }
                return;
            }
            if (blocked || !clicked) {
                return;
            }
            UiSound::request(UiSound::TICK);
            switch (tool) {
                case Tool::DesktopLyrics: DesktopLyrics::setEnabled(!DesktopLyrics::enabled()); break;
                case Tool::Equalizer:
                    closeOverflow();
                    EqualizerDialog::open(overflowAnchorX + HIT * 0.5f, overflowAnchorBottom + 2.0f);
                    break;
                case Tool::Like:
                    if (!Account::signedIn()) {
                        closeOverflow();
                        LoginDialog::open();
                    } else {
                        Library::like(overflowSong.id, !liked, overflowSong.name);
                    }
                    break;
                case Tool::Comment:
                    closeOverflow();
                    MainWindow::showSong(overflowSong);
                    break;
                case Tool::Dislike:
                    closeOverflow();
                    Player::dislike();
                    break;
                case Tool::Quality:
                    closeOverflow();
                    qualityMenu(QUALITY_MENU, overflowAnchorX + HIT * 0.5f, overflowAnchorBottom + 2.0f);
                    break;
                case Tool::Speed:
                    closeOverflow();
                    speedMenu(overflowAnchorX + HIT * 0.5f, overflowAnchorBottom + 2.0f);
                    break;
                case Tool::Together:
                    closeOverflow();
                    if (!Account::signedIn()) {
                        LoginDialog::open();
                    } else {
                        TogetherPanel::setAnchor(overflowAnchorX, overflowAnchorBottom + 2.0f);
                        TogetherPanel::toggle();
                    }
                    break;
                case Tool::Volume:
                    closeOverflow();
                    VolumePopup::setAnchor(overflowAnchorX, overflowAnchorBottom + 2.0f);
                    VolumePopup::toggle();
                    break;
            }
        }

        int overflowDropIndex(int itemCount) {
            int slots = itemCount + 1;
            int cols = slots <= 4 ? slots : std::min(4, (slots + 1) / 2);
            int rows = (slots + cols - 1) / cols;
            float stepX = overflowCellWCache + OVERFLOW_GAP;
            float stepY = OVERFLOW_CELL_H + OVERFLOW_GAP;
            int col = std::clamp((int) std::floor((NewUi::mouseX - (overflowRectX + OVERFLOW_PAD)) / stepX + 0.5f), 0,
                                 cols - 1);
            int row = std::clamp((int) std::floor((NewUi::mouseY - (overflowRectY + OVERFLOW_PAD)) / stepY), 0,
                                 rows - 1);
            return std::clamp(row * cols + col, 0, itemCount);
        }

        void paintOverflow() {
            bool draggingHere = toolDrag.active && overflowOpened;
            if (overflowOpened &&
                ((!draggingHere && overflowItems.empty()) || overflowFrame != NewUi::frameCounter ||
                 Player::current() == nullptr)) {
                closeOverflow();
                return;
            }
            std::vector<Tool> displayItems = overflowItems;
            if (draggingHere) {
                displayItems = withoutTool(displayItems, toolDrag.tool);
                if (toolDrag.targetZone == DragZone::Fold) {
                    int idx = std::clamp(toolDrag.targetIndex, 0, (int) displayItems.size());
                    displayItems.insert(displayItems.begin() + idx, toolDrag.tool);
                }
            }
            float open = UiState::motionFrom("player#overflow#open", overflowOpened ? 1.0f : 0.0f, 16.0f, 0.0f);
            if (open < 0.002f || (displayItems.empty() && !draggingHere)) {
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            float slideOffset = (1.0f - eased) * 8.0f;
            int n = (int) displayItems.size();
            int slots = std::max(1, n);
            int cols = slots <= 4 ? slots : std::min(4, (slots + 1) / 2);
            int rows = (slots + cols - 1) / cols;
            float cellW = OVERFLOW_CELL_W;
            for (Tool tool : displayItems) {
                float reach = MusicRows::badgeReach(toolBadge(tool, overflowSong), ICON_SIZE);
                float neededW = std::ceil(ICON_SIZE * 1.15f * 0.5f + std::max(ICON_SIZE * 1.15f * 0.5f, reach) + 14.0f);
                cellW = std::max(cellW, neededW);
            }
            overflowCellWCache = cellW;
            overflowRectW = OVERFLOW_PAD * 2.0f + cols * cellW + (cols - 1) * OVERFLOW_GAP;
            overflowRectH = OVERFLOW_PAD * 2.0f + rows * OVERFLOW_CELL_H + (rows - 1) * OVERFLOW_GAP;
            MainWindow::Rect panel = MainWindow::panel();
            float minX = docked() ? OVERFLOW_EDGE : panel.x + OVERFLOW_EDGE;
            float maxX = docked() ? MainWindow::width() - overflowRectW - OVERFLOW_EDGE
                                  : panel.x + panel.w - overflowRectW - OVERFLOW_EDGE;
            overflowRectX = std::clamp(overflowAnchorX - overflowRectW * 0.5f, minX, std::max(minX, maxX));
            overflowRectY = overflowAnchorBottom - overflowRectH + slideOffset;
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiRender::shadow(overflowRectX, overflowRectY, overflowRectW, overflowRectH, Page::CARD_RADIUS, 16.0f, 4.0f,
                             UiRender::color(0, 0, 0, 80));
            Page::card(overflowRectX, overflowRectY, overflowRectW, overflowRectH);
            if (overflowOpened) {
                NewUi::markOverlayUnion(overflowRectX, overflowRectY, overflowRectW, overflowRectH);
            }
            overflowVolumeCell = {};
            bool blocked = !overflowOpened || toolDrag.active;
            if (n == 0 && draggingHere) {
                float cellX = overflowRectX + OVERFLOW_PAD;
                float cellY = overflowRectY + OVERFLOW_PAD;
                UiRender::roundRect(cellX, cellY, cellW, OVERFLOW_CELL_H, OVERFLOW_CELL_RADIUS, UiTheme::overlay(14));
                UiRender::outline(cellX, cellY, cellW, OVERFLOW_CELL_H, OVERFLOW_CELL_RADIUS,
                                  UiTheme::border(UiTheme::outlineSoft()));
            }
            for (int i = 0; i < n; i++) {
                Tool tool = displayItems[(size_t) i];
                int r = i / cols;
                int c = i % cols;
                float targetX = OVERFLOW_PAD + c * (cellW + OVERFLOW_GAP);
                float targetY = OVERFLOW_PAD + r * (OVERFLOW_CELL_H + OVERFLOW_GAP);
                float cellX = overflowRectX + UiState::motionFrom(overflowOffsetKey(tool, false), targetX, 22.0f, targetX);
                float cellY = overflowRectY + UiState::motionFrom(overflowOffsetKey(tool, true), targetY, 22.0f, targetY);
                if (draggingHere && tool == toolDrag.tool) {
                    UiRender::roundRect(cellX, cellY, cellW, OVERFLOW_CELL_H, OVERFLOW_CELL_RADIUS,
                                        UiTheme::overlay(24));
                    UiRender::outline(cellX, cellY, cellW, OVERFLOW_CELL_H, OVERFLOW_CELL_RADIUS,
                                      UiTheme::border(UiTheme::outlineSoft()));
                    continue;
                }
                drawOverflowCell(tool, cellX, cellY, cellW, OVERFLOW_CELL_H, blocked);
            }
            overflowVolumeScrolled = false;
            UiRender::alphaMul = saved;
        }

        void right(const MusicSearch::Song& song, float start, float end, float cy, bool blocked) {
            customize(start, end, cy, blocked || toolDrag.active);
            float avail = std::max(0.0f, end - start);
            std::vector<Tool> visible;
            std::vector<Tool> folded;
            computeToolLayout(song, avail, visible, folded);

            auto layoutInlineCenters = [&](const std::vector<Tool>& items, const MusicSearch::Song& currentSong) {
                std::vector<float> centers(items.size(), end);
                if (items.empty()) {
                    return centers;
                }
                float x = end - rightExtent(toolBadge(items.back(), currentSong));
                for (int i = (int) items.size() - 1; i >= 0; i--) {
                    centers[(size_t) i] = x;
                    if (i > 0) {
                        x -= stepFor(toolBadge(items[(size_t) (i - 1)], currentSong));
                    }
                }
                return centers;
            };

            bool committed = false;
            std::vector<Tool> visibleRem = visible;
            std::vector<Tool> foldedRem = folded;
            if (toolDrag.active) {
                visibleRem = withoutTool(visible, toolDrag.tool);
                foldedRem = withoutTool(folded, toolDrag.tool);
                std::vector<float> remCenters = layoutInlineCenters(visibleRem, song);
                float baseToggleX = visibleRem.empty() ? end - HIT * 0.5f : remCenters.front() - TOOL_STEP;
                bool overOverflow = overflowOpened && NewUi::mouseX >= overflowRectX - 10.0f &&
                        NewUi::mouseX <= overflowRectX + overflowRectW + 10.0f &&
                        NewUi::mouseY >= overflowRectY - 10.0f &&
                        NewUi::mouseY <= overflowRectY + overflowRectH + 10.0f;
                if (overOverflow) {
                    toolDrag.targetZone = DragZone::Fold;
                    toolDrag.targetIndex = overflowDropIndex((int) foldedRem.size());
                    toolDrag.hoverFoldSince = -1.0;
                } else {
                    bool inBarBand = NewUi::mouseY >= cy - HIT - 14.0f;
                    bool foldZone = false;
                    if (visibleRem.empty()) {
                        if (toolDrag.source == DragZone::Fold) {
                            bool inInlineZone =
                                    inBarBand && NewUi::mouseX >= start - 20.0f && NewUi::mouseX <= end + 20.0f;
                            foldZone = !inInlineZone;
                        } else {
                            foldZone = NewUi::mouseX <= baseToggleX + HIT * 0.5f + 6.0f;
                        }
                    } else {
                        float foldSplitX = (baseToggleX + remCenters.front()) * 0.5f;
                        foldZone = NewUi::mouseX <= foldSplitX;
                    }
                    if (foldZone) {
                        toolDrag.targetZone = DragZone::Fold;
                        toolDrag.targetIndex = (int) foldedRem.size();
                        if (!overflowOpened && !foldedRem.empty()) {
                            double now = ImGui::GetTime();
                            if (toolDrag.hoverFoldSince < 0.0) {
                                toolDrag.hoverFoldSince = now;
                            } else if (now - toolDrag.hoverFoldSince >= FOLD_HOVER_OPEN_DELAY) {
                                openOverflow();
                                toolDrag.autoOpenedOverflow = true;
                            }
                        }
                    } else {
                        toolDrag.targetZone = DragZone::Inline;
                        toolDrag.hoverFoldSince = -1.0;
                        int idx = 0;
                        for (float centerX : remCenters) {
                            if (centerX < NewUi::mouseX) {
                                idx++;
                            }
                        }
                        toolDrag.targetIndex = idx;
                    }
                }
                if (!NewUi::mouseDown) {
                    Tool dragged = toolDrag.tool;
                    float dropX = NewUi::mouseX - toolDrag.grabX;
                    if (toolDrag.targetZone == DragZone::Inline) {
                        if (visibleRem.empty()) {
                            PlayerTools::place(dragged, Place::Bar);
                        } else if (toolDrag.targetIndex >= (int) visibleRem.size()) {
                            PlayerTools::reorder(dragged, Place::Bar, visibleRem.back(), true);
                        } else {
                            PlayerTools::reorder(dragged, Place::Bar, visibleRem[(size_t) toolDrag.targetIndex], false);
                        }
                        UiState::put(toolOffsetKey(dragged), end - dropX);
                    } else if (toolDrag.targetZone == DragZone::Fold) {
                        if (foldedRem.empty()) {
                            PlayerTools::place(dragged, Place::Fold);
                        } else if (toolDrag.targetIndex >= (int) foldedRem.size()) {
                            PlayerTools::reorder(dragged, Place::Fold, foldedRem.back(), true);
                        } else {
                            PlayerTools::reorder(dragged, Place::Fold, foldedRem[(size_t) toolDrag.targetIndex], false);
                        }
                    }
                    bool closeAfter = toolDrag.autoOpenedOverflow;
                    toolDrag.reset();
                    if (closeAfter) {
                        closeOverflow();
                    }
                    UiSound::request(UiSound::RELEASE);
                    computeToolLayout(song, avail, visible, folded);
                    committed = true;
                }
            }

            bool dragging = toolDrag.active && !committed;
            std::vector<Tool> previewInline = visible;
            if (dragging) {
                previewInline = visibleRem;
                if (toolDrag.targetZone == DragZone::Inline) {
                    int idx = std::clamp(toolDrag.targetIndex, 0, (int) previewInline.size());
                    previewInline.insert(previewInline.begin() + idx, toolDrag.tool);
                }
            }

            std::vector<float> inlineTargets = layoutInlineCenters(previewInline, song);
            const MusicSearch::Song* currentSong = &song;
            float firstVisibleTargetX = end;
            if (!previewInline.empty()) {
                firstVisibleTargetX = inlineTargets.front();
                for (int i = (int) previewInline.size() - 1; i >= 0; i--) {
                    Tool tool = previewInline[(size_t) i];
                    float targetOffset = end - inlineTargets[(size_t) i];
                    float x = end - UiState::motionFrom(toolOffsetKey(tool), targetOffset, 22.0f, targetOffset);
                    if (dragging && tool == toolDrag.tool) {
                        UiRender::roundRect(x - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT, 6.0f, UiTheme::overlay(22));
                        UiRender::outline(x - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT, 6.0f,
                                          UiTheme::border(UiTheme::outlineSoft()));
                        continue;
                    }
                    bool ready = toolHoldReady(tool, DragZone::Inline);
                    if (ready) {
                        UiRender::roundRect(x - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT, 6.0f, UiTheme::overlay(26));
                    }
                    if (!dragging) {
                        beginToolDragCandidate(tool, DragZone::Inline, x, cy, *currentSong, blocked);
                    }
                    drawInlineTool(tool, *currentSong, x, cy, blocked || dragging);
                    currentSong = Player::current();
                    if (currentSong == nullptr) {
                        clearCurrentState();
                        return;
                    }
                }
            }

            bool showToggle = dragging || !folded.empty();
            if (!showToggle) {
                overflowItems.clear();
                closeOverflow();
                return;
            }
            float toggleTargetX = previewInline.empty() ? end - HIT * 0.5f : firstVisibleTargetX - TOOL_STEP;
            float toggleTargetOff = end - toggleTargetX;
            float toggleX = end - UiState::motionFrom("player#overflow#off", toggleTargetOff, 22.0f, toggleTargetOff);
            const std::vector<Tool>& toggleItems = dragging ? foldedRem : folded;
            if (containsTool(toggleItems, Tool::Volume)) {
                VolumePopup::setAnchor(toggleX, cy - HIT * 0.5f - 4.0f);
            }
            if (containsTool(toggleItems, Tool::Together)) {
                TogetherPanel::setAnchor(toggleX, cy - HIT * 0.5f - 4.0f);
            }
            overflowAnchorX = toggleX;
            overflowAnchorBottom = cy - HIT * 0.5f - 6.0f;
            overflowSong = *currentSong;
            overflowItems = dragging ? folded : toggleItems;
            overflowFrame = NewUi::frameCounter;
            float hitX = toggleX - HIT * 0.5f;
            float hitY = cy - HIT * 0.5f;
            bool foldDropTarget = dragging && toolDrag.targetZone == DragZone::Fold &&
                    !(overflowOpened && NewUi::mouseX >= overflowRectX - 10.0f &&
                      NewUi::mouseX <= overflowRectX + overflowRectW + 10.0f &&
                      NewUi::mouseY >= overflowRectY - 10.0f &&
                      NewUi::mouseY <= overflowRectY + overflowRectH + 10.0f);
            if (dragging) {
                UiRender::roundRect(hitX, hitY, HIT, HIT, 6.0f, UiTheme::overlay(foldDropTarget ? 34 : 14));
                UiRender::outline(hitX, hitY, HIT, HIT, 6.0f,
                                  foldDropTarget ? UiTheme::textSecondary() : UiTheme::border(UiTheme::outlineSoft()));
            }
            bool hovered = !blocked && !dragging && NewUi::hit(hitX, hitY, HIT, HIT);
            float lit = UiState::motion("player#overflow#hover", hovered || foldDropTarget ? 1.0f : 0.0f, 20.0f);
            float flip = UiState::motion("player#overflow#flip", overflowOpened ? 1.0f : 0.0f, 16.0f);
            bool active = overflowOpened || overflowSubmenuOpen(toggleItems) || foldDropTarget;
            uint32_t rest = active ? UiTheme::textPrimary() : UiTheme::textMuted();
            SvgIcon::chevronFlip(flip, toggleX, cy, ICON_SIZE * 1.15f,
                                 UiRender::mix(rest, UiTheme::textPrimary(), lit));
            if (containsTool(toggleItems, Tool::Together) && Together::room().stage == Together::Stage::Live) {
                UiRender::circle(toggleX + ICON_SIZE * 0.55f, cy - ICON_SIZE * 0.55f, 3.0f, UiTheme::textPrimary());
            }
            if (foldDropTarget) {
                Page::tooltip("松手折叠", hitX, hitY, HIT, HIT);
            } else if (hovered) {
                UiCursor::hand();
                Page::tooltip(overflowOpened ? "收起" : "更多功能", hitX, hitY, HIT, HIT);
            }
            if (!blocked && !dragging && NewUi::click(hitX, hitY, HIT, HIT)) {
                UiSound::request(UiSound::TICK);
                toggleOverflow();
            }
        }

        int dockState = -1;
        int tintState = -1;

        void progressBubble(float x, float w, float anchorTop, float fraction, double duration, float lit) {
            if (duration <= 0.0 || lit <= 0.01f) {
                return;
            }
            float pointer = std::clamp(fraction, 0.0f, 1.0f);
            std::string label = clock((double) pointer * duration) + " / " + clock(duration);
            float labelW = UiFont::width(label, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
            float bubbleW = labelW + 14.0f;
            float bubbleH = 20.0f;
            constexpr float EDGE = 6.0f;
            constexpr float GAP = 6.0f;
            constexpr float RADIUS = 6.0f;
            float minX = x + EDGE;
            float maxX = std::max(minX, x + w - bubbleW - EDGE);
            float bubbleX = std::clamp(x + pointer * w - bubbleW * 0.5f, minX, maxX);
            float bubbleY = anchorTop - bubbleH - GAP;
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * lit;
            UiRender::shadow(bubbleX, bubbleY, bubbleW, bubbleH, RADIUS, 8.0f, 2.0f, UiTheme::shadow());
            UiRender::roundRect(bubbleX, bubbleY, bubbleW, bubbleH, RADIUS, UiTheme::surfaceRaised());
            UiRender::outline(bubbleX, bubbleY, bubbleW, bubbleH, RADIUS, UiTheme::border(UiTheme::outlineSoft()));
            UiRender::textLine(label, bubbleX + 7.0f, bubbleY, bubbleH, UiTheme::textPrimary(), UiFont::MEDIUM,
                               UiWidgets::TEXT_CAPTION);
            UiRender::alphaMul = saved;
        }

        void line(float x, float y, float w, bool blocked) {
            const std::string id = "player#line";
            Drag& drag = drags[id];
            double duration = Player::duration();
            bool usable = duration > 0.0 && !blocked;
            bool hovered = usable && NewUi::hit(x, y - 3.0f, w, BAND_HIT);
            if (usable && NewUi::press(x, y - 3.0f, w, BAND_HIT)) {
                drag.active = true;
            }
            bool released = false;
            if (drag.active) {
                if (duration <= 0.0) {
                    drag.active = false;
                } else {
                    drag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
                    if (!NewUi::mouseDown) {
                        drag.active = false;
                        released = true;
                    }
                }
            }
            if (drag.active || released) {
                drag.hover = drag.value;
            } else if (hovered) {
                drag.hover = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
            }
            float played = drag.active || released
                    ? drag.value
                    : (duration > 0.0 ? std::clamp((float) (Player::position() / duration), 0.0f, 1.0f) : 0.0f);
            float lit = UiState::motion(id + "#lit", hovered || drag.active ? 1.0f : 0.0f, 18.0f);
            float thickness = LINE + (LINE_HOVER - LINE) * lit;
            UiRender::rect(x, y, w, thickness, UiTheme::overlay(UiTheme::isLight() ? 18 : 22));
            float buffered = std::clamp(Player::buffered(), 0.0f, 1.0f);
            if (buffered > 0.0f) {
                UiRender::rect(x, y, w * buffered, thickness, UiTheme::overlay(UiTheme::isLight() ? 32 : 40));
            }
            if (played > 0.0f) {
                UiRender::rect(x, y, w * played, thickness,
                               UiTheme::isLight() ? UiTheme::accent() : UiTheme::textPrimary());
            }
            if (hovered || drag.active) {
                UiCursor::hand();
            }
            if (released && duration > 0.0) {
                Player::seek(drag.value * duration);
            }
            progressBubble(x, w, y, drag.hover, duration, lit);
        }

        void band(float x, float y, float w, bool blocked) {
            const std::string id = "player#band";
            Drag& drag = drags[id];
            float bottom = y + HEIGHT;
            double duration = Player::duration();
            bool usable = duration > 0.0 && !blocked;
            bool hovered = usable && NewUi::hit(x, bottom - BAND_HIT, w, BAND_HIT);
            if (usable && NewUi::press(x, bottom - BAND_HIT, w, BAND_HIT)) {
                drag.active = true;
            }
            bool released = false;
            if (drag.active) {
                if (duration <= 0.0) {
                    drag.active = false;
                } else {
                    drag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
                    if (!NewUi::mouseDown) {
                        drag.active = false;
                        released = true;
                    }
                }
            }
            if (drag.active || released) {
                drag.hover = drag.value;
            } else if (hovered) {
                drag.hover = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
            }
            float played = drag.active || released
                    ? drag.value
                    : (duration > 0.0 ? std::clamp((float) (Player::position() / duration), 0.0f, 1.0f) : 0.0f);
            float lit = UiState::motion(id + "#lit", hovered || drag.active ? 1.0f : 0.0f, 18.0f);
            float thickness = BAND + (BAND_HOVER - BAND) * lit;
            float bandTop = bottom - thickness;
            auto fill = [&](float to, uint32_t color) {
                if (to <= 0.0f) {
                    return;
                }
                UiRender::scissor(x, bandTop, w * std::min(to, 1.0f), thickness);
                UiRender::roundRect(x, y, w, HEIGHT, Page::CARD_RADIUS, color);
                UiRender::unscissor();
            };
            fill(1.0f, UiTheme::overlay(UiTheme::isLight() ? 18 : 26));
            fill(Player::buffered(), UiTheme::overlay(UiTheme::isLight() ? 32 : 44));
            fill(played, UiTheme::isLight() ? UiTheme::accent() : UiTheme::textPrimary());
            if (hovered || drag.active) {
                UiCursor::hand();
            }
            if (released && duration > 0.0) {
                Player::seek(drag.value * duration);
            }
            progressBubble(x, w, bandTop, drag.hover, duration, lit);
        }
    }

    std::string clock(double seconds) {
        if (!(seconds > 0.0)) {
            return "00:00";
        }
        long long total = (long long) std::floor(seconds);
        char out[16];
        std::snprintf(out, sizeof(out), "%02lld:%02lld", total / 60, total % 60);
        return out;
    }

    bool track(const std::string& id, float x, float y, float w, double position, double duration, float buffered,
               double& target, bool blocked) {
        Drag& drag = drags[id];
        bool usable = !blocked && duration > 0.0;
        bool hovered = usable && NewUi::hit(x - 6.0f, y - 9.0f, w + 12.0f, 18.0f);
        if (usable && NewUi::press(x - 6.0f, y - 9.0f, w + 12.0f, 18.0f)) {
            drag.active = true;
        }
        bool released = false;
        if (drag.active) {
            drag.value = std::clamp((NewUi::mouseX - x) / std::max(w, 1.0f), 0.0f, 1.0f);
            if (!NewUi::mouseDown) {
                drag.active = false;
                released = true;
            }
        }
        float fraction = duration > 0.0 ? (float) (position / duration) : 0.0f;
        float shown = drag.active || released ? drag.value : std::clamp(fraction, 0.0f, 1.0f);
        drawSlider(id, x, y, w, shown, buffered, hovered || drag.active);
        double now = drag.active || released ? shown * duration : position;
        std::string elapsed = clock(now);
        std::string total = clock(duration);
        float elapsedW = UiFont::width(elapsed, UiFont::MEDIUM, UiWidgets::TEXT_CAPTION);
        UiRender::textLine(elapsed, x - 12.0f - elapsedW, y - 9.0f, 18.0f, UiTheme::textFaint(), UiFont::MEDIUM,
                           UiWidgets::TEXT_CAPTION);
        UiRender::textLine(total, x + w + 12.0f, y - 9.0f, 18.0f, UiTheme::textFaint(), UiFont::MEDIUM,
                           UiWidgets::TEXT_CAPTION);
        if (released) {
            target = (double) shown * duration;
            return true;
        }
        return false;
    }

    void volume(const std::string& id, float right, float centerY, bool blocked) {
        volumeControls(id, right, centerY, VOLUME_W, blocked);
    }

    void controls(const std::string& scope, float cx, float cy, bool blocked, uint32_t rest, uint32_t hover,
                  ModeArea modeArea) {
        Player::Mode mode = Player::mode();
        float modeX = cx - STEP * 2.0f;
        bool lyrics = scope == "lyrics" && ImGui::GetIO().MouseSource != ImGuiMouseSource_TouchScreen;
        bool temporary = Player::temporary();
        if (lyrics && !blocked && !temporary) {
            static ModePicker picker;
            picker.anchor(modeX, cy, cx, modeArea);
        }
        if (temporary) {
            SvgIcon::draw(modeShape(mode), modeX, cy, ICON_SIZE * 1.15f, UiTheme::textFaint());
            if (!blocked && NewUi::hit(modeX - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT)) {
                Page::tooltip("临时播放期间按顺序播放", modeX - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT);
            }
        } else if (MusicRows::shapeButton(scope + "#mode", (int) modeShape(mode),
                                          lyrics ? std::string() : Player::modeName(mode), modeX, cy, ICON_SIZE, rest,
                                          hover, blocked)) {
            Player::setMode(Player::nextMode());
        } else if (!blocked && NewUi::rightClick && NewUi::hit(modeX - HIT * 0.5f, cy - HIT * 0.5f, HIT, HIT)) {
            NewUi::rightClick = false;
            UiSound::request(UiSound::TICK);
            Player::setMode(Player::previousMode());
        }
        if (MusicRows::shapeButton(scope + "#previous", (int) SvgIcon::Shape::Previous, "上一首", cx - STEP, cy,
                                   ICON_SIZE, rest, hover, blocked)) {
            Player::previous();
        }
        playButton(scope, cx, cy, blocked, rest, hover);
        if (MusicRows::shapeButton(scope + "#next", (int) SvgIcon::Shape::Next, "下一首", cx + STEP, cy, ICON_SIZE,
                                   rest, hover, blocked)) {
            Player::next();
        }
        bool queueOpen = QueuePanel::isOpen();
        if (MusicRows::shapeButton(scope + "#queue", (int) SvgIcon::Shape::ListMusic, "播放列表", cx + STEP * 2.0f, cy,
                                   ICON_SIZE, queueOpen ? hover : rest, hover, blocked)) {
            QueuePanel::toggle();
        }
    }

    std::string equalizerHint() {
        return eqHint();
    }

    std::string qualityHint() {
        return qualityTooltip();
    }

    bool qualityMenuOpen(const std::string& owner) {
        return !owner.empty() && NewUi::menuOwner == owner;
    }

    void openQualityMenu(const std::string& owner, float right, float bottom) {
        qualityMenu(owner, right, bottom);
    }

    bool visible() {
        return Player::current() != nullptr;
    }

    bool docked() {
        if (dockState < 0) {
            dockState = Config::data().value("playerBarMode", std::string("docked")) == "floating" ? 0 : 1;
        }
        return dockState == 1;
    }

    void setDocked(bool value) {
        dockState = value ? 1 : 0;
        Config::data()["playerBarMode"] = value ? "docked" : "floating";
        Config::save();
    }

    bool coverTint() {
        if (tintState < 0) {
            tintState = Config::data().value("playerBarTint", true) ? 1 : 0;
        }
        return tintState == 1;
    }

    void setCoverTint(bool value) {
        tintState = value ? 1 : 0;
        Config::data()["playerBarTint"] = value;
        Config::save();
    }

    float reserved() {
        return docked() ? 0.0f : HEIGHT + MARGIN * 2.0f;
    }

    float top() {
        return docked() ? MainWindow::height() - DOCK_HEIGHT : MainWindow::height() - MARGIN - HEIGHT;
    }

    void closeOverflow() {
        if (!overflowOpened) {
            return;
        }
        UiOverlays::close(&overflowLayer);
        overflowOpened = false;
        overflowClosedAt = ImGui::GetTime();
    }

    void shield(bool active) {
        if (!active || !visible()) {
            closeOverflow();
        }
        if (!active || !visible() || docked()) {
            Page::occlude(0.0f, 0.0f, 0.0f, 0.0f);
            return;
        }
        MainWindow::Rect panel = MainWindow::panel();
        Page::occlude(panel.x + MARGIN, top(), panel.w - MARGIN * 2.0f, HEIGHT);
    }

    void draw() {
        const MusicSearch::Song* song = Player::current();
        if (song == nullptr) {
            clearCurrentState();
        }
        bool blocked = false;
        updateToolDrag(blocked);
        bool otherBlocked = blocked || toolDrag.active;
        if (docked()) {
            float x = 0.0f;
            float w = MainWindow::width();
            float y = top();
            float cy = y + DOCK_HEIGHT * 0.5f + 1.0f;
            if (song == nullptr) {
                idle(x, w, y, cy);
                return;
            }
            float picture = coverTint() ? DOCK_PICTURE_ALPHA : 0.0f;
            int dockAlpha = Ui::round(UiRender::lerp(255.0f, picture, MainWindow::backdrop()));
            UiRender::roundRect(x, y, w, DOCK_HEIGHT, MainWindow::cornerRadius + 1.0f,
                                tinted(*song, UiTheme::sidebar(), DOCK_MIX, dockAlpha), 0xC);
            float cx = x + w * 0.5f;
            left(*song, x + PAD + 6.0f, cy, cx - CONTROLS_HALF - ZONE_GAP, otherBlocked);
            center(cx, cy, otherBlocked);
            song = Player::current();
            if (song != nullptr) {
                right(*song, cx + CONTROLS_HALF + ZONE_GAP, x + w - PAD - 6.0f, cy, blocked);
            } else {
                clearCurrentState();
            }
            line(x, y, w, otherBlocked);
            return;
        }
        if (song == nullptr) {
            return;
        }
        MainWindow::Rect panel = MainWindow::panel();
        float x = panel.x + MARGIN;
        float w = panel.w - MARGIN * 2.0f;
        float y = top();
        UiRender::bloom(x, y, w, HEIGHT, Page::CARD_RADIUS, 18.0f, 1.0f,
                        UiRender::color(0, 0, 0, UiTheme::isLight() ? 36 : 55));
        UiRender::blur(x, y, w, HEIGHT, Page::CARD_RADIUS, BLUR, true);
        UiRender::roundRect(x, y, w, HEIGHT, Page::CARD_RADIUS, glass(*song));
        if (UiTheme::isLight()) {
            UiRender::outline(x, y, w, HEIGHT, Page::CARD_RADIUS, UiTheme::border(UiTheme::outlineSoft()));
        }
        float cx = x + w * 0.5f;
        float cy = y + CENTER_Y;
        left(*song, x + PAD, cy, cx - CONTROLS_HALF - ZONE_GAP, otherBlocked);
        center(cx, cy, otherBlocked);
        song = Player::current();
        if (song != nullptr) {
            right(*song, cx + CONTROLS_HALF + ZONE_GAP, x + w - PAD, cy, blocked);
        } else {
            clearCurrentState();
        }
        band(x, y, w, otherBlocked);
    }

}
