#include "ui/imgui/screens/lyrics/LyricsRail.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "ui/imgui/menu/MenuItem.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/overlay/Overlay.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "ui/imgui/screens/lyrics/LyricsScroll.h"
#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/player/PlayerBar.h"
#include "ui/imgui/screens/player/VolumeControl.h"
#include "ui/imgui/screens/settings/EqualizerDialog.h"
#include "ui/imgui/screens/settings/SettingsScreen.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace LyricsRail {

    namespace {
        using Tool = LyricsTools::Tool;
        using Place = LyricsTools::Place;

        constexpr float TOGGLE_GAP = 6.0f;
        constexpr float VOLUME_W = VolumeControl::Panel::WIDTH;
        constexpr float VOLUME_GAP = 8.0f;
        constexpr float OVERFLOW_PAD = 6.0f;
        constexpr float OVERFLOW_GAP = 4.0f;
        constexpr float OVERFLOW_CELL = 36.0f;
        constexpr float OVERFLOW_CELL_RADIUS = 8.0f;
        constexpr float OVERFLOW_EDGE = 8.0f;
        constexpr double OVERFLOW_REOPEN_DELAY = 0.2;
        const char* const QUALITY_MENU = "lyrics#quality";
        const char* const CUSTOMIZE_MENU = "menu#lyricsTools";

        constexpr Tool PRIORITY[] = {Tool::Volume,  Tool::Translation, Tool::Romanization,  Tool::Ruby,  Tool::Motion,
                                     Tool::Quality, Tool::Equalizer,   Tool::DesktopLyrics, Tool::Export};

        VolumeControl::Panel volume{"lyrics#volumeOpen", VolumeControl::Panel::Style::Tinted};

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
        bool overflowVertical = false;
        float overflowAnchorX = 0.0f;
        float overflowAnchorY = 0.0f;
        float overflowSubMenuRight = 0.0f;
        float overflowSubMenuBottom = 0.0f;
        float overflowRectX = 0.0f;
        float overflowRectY = 0.0f;
        float overflowRectW = 0.0f;
        float overflowRectH = 0.0f;
        double overflowClosedAt = -10.0;
        long long overflowFrame = -1;
        std::vector<Tool> overflowItems;
        RectBox overflowVolumeCell{};
        bool overflowVolumeScrolled = false;

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        bool containsTool(const std::vector<Tool>& items, Tool target) {
            return std::find(items.begin(), items.end(), target) != items.end();
        }

        std::vector<Tool> inUserOrder(const std::vector<Tool>& items) {
            std::vector<Tool> sorted;
            sorted.reserve(items.size());
            for (const LyricsTools::Entry& entry : LyricsTools::entries()) {
                if (containsTool(items, entry.tool)) {
                    sorted.push_back(entry.tool);
                }
            }
            return sorted;
        }

        bool usable(Tool tool) {
            Lyrics::State state = Lyrics::state();
            bool hasLyrics = state == Lyrics::State::Ready && !Lyrics::lines().empty();
            switch (tool) {
                case Tool::Export:
                    return LyricsExport::supported() && ((hasLyrics && LyricsExport::available()) || LyricsExport::running());
                case Tool::Motion: return hasLyrics || (state == Lyrics::State::Loading && LyricsView::motion());
                case Tool::DesktopLyrics: return DesktopLyrics::supported();
                case Tool::Quality:
                case Tool::Equalizer:
                case Tool::Volume: return true;
                case Tool::Ruby: return hasLyrics && Lyrics::hasRuby();
                case Tool::Romanization: return hasLyrics && Lyrics::romanized();
                case Tool::Translation: return hasLyrics && Lyrics::translated();
            }
            return false;
        }

        int slotCapacity(float avail) {
            if (avail < BUTTON_SIZE) {
                return 0;
            }
            return 1 + (int) std::floor((avail - BUTTON_SIZE) / (BUTTON_SIZE + TOGGLE_GAP));
        }

        void partition(float avail, std::vector<Tool>& visible, std::vector<Tool>& folded) {
            visible.clear();
            folded.clear();
            std::vector<Tool> shown;
            for (const LyricsTools::Entry& entry : LyricsTools::entries()) {
                if (entry.place == Place::Hidden || !usable(entry.tool)) {
                    continue;
                }
                (entry.place == Place::Rail ? shown : folded).push_back(entry.tool);
            }
            int maxSlots = slotCapacity(avail);
            int needed = (int) shown.size() + (folded.empty() ? 0 : 1);
            if (needed <= maxSlots) {
                visible = std::move(shown);
                return;
            }
            int keep = std::max(0, maxSlots - 1);
            for (Tool tool : PRIORITY) {
                if ((int) visible.size() >= keep) {
                    break;
                }
                if (containsTool(shown, tool)) {
                    visible.push_back(tool);
                }
            }
            visible = inUserOrder(visible);
            for (Tool tool : shown) {
                if (!containsTool(visible, tool)) {
                    folded.push_back(tool);
                }
            }
            folded = inUserOrder(folded);
        }

        void openCustomizeMenu() {
            NewUi::rightClick = false;
            volume.close();
            closeOverflow();
            NewUi::closeMenu();
            MenuItems items;
            items.push_back(ActionMenuItem::make("自定义正在播放页按钮", Icon::SETTINGS,
                                                 [] { SettingsScreen::showLyricsTools(); }));
            NewUi::openMenu(CUSTOMIZE_MENU, items, NewUi::mouseX, NewUi::mouseY);
        }

        SvgIcon::Shape volumeShape() {
            if (Player::muted() || Player::volume() <= 0.0f) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        SvgIcon::Shape toolShape(Tool tool) {
            if (tool == Tool::Volume) {
                return volumeShape();
            }
            return (SvgIcon::Shape) LyricsTools::shape(tool);
        }

        bool toolActive(Tool tool) {
            switch (tool) {
                case Tool::Export: return LyricsExport::running();
                case Tool::Motion: return LyricsView::motion();
                case Tool::DesktopLyrics: return DesktopLyrics::enabled();
                case Tool::Quality: return PlayerBar::qualityMenuOpen(QUALITY_MENU);
                case Tool::Equalizer: return EqualizerDialog::isOpen();
                case Tool::Volume: return volume.open;
                case Tool::Ruby: return LyricsScroll::rubyOn();
                case Tool::Romanization: return LyricsScroll::romanizationOn();
                case Tool::Translation: return LyricsScroll::translationOn();
            }
            return false;
        }

        std::string toolHint(Tool tool) {
            switch (tool) {
                case Tool::Export: return LyricsExport::running() ? "查看导出进度" : "导出歌词视频";
                case Tool::Motion: return LyricsView::motion() ? "切换到滚动歌词" : "切换到动态歌词";
                case Tool::DesktopLyrics: return DesktopLyrics::enabled() ? "关闭桌面歌词" : "打开桌面歌词";
                case Tool::Quality: return PlayerBar::qualityHint();
                case Tool::Equalizer: return PlayerBar::equalizerHint();
                case Tool::Volume: return VolumeControl::hint();
                case Tool::Ruby: return LyricsScroll::rubyOn() ? "隐藏振假名" : "显示振假名";
                case Tool::Romanization: return LyricsScroll::romanizationOn() ? "隐藏罗马音" : "显示罗马音";
                case Tool::Translation: return LyricsScroll::translationOn() ? "隐藏翻译" : "显示翻译";
            }
            return {};
        }

        void volumeButton(float x, float y, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            bool scrolled = hovered && !volume.open && VolumeControl::nudge(NewUi::wheel());
            float lit = UiState::motion("lyrics#volume", hovered || volume.open ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(volumeShape(), x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f,
                          white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                if (!volume.open && volume.alpha < 0.01f) {
                    Page::tooltip(VolumeControl::hint(), x, y, BUTTON_SIZE, BUTTON_SIZE);
                    NewUi::tooltipKey = "lyrics#volume";
                    if (scrolled) {
                        NewUi::tooltipImmediate("lyrics#volume");
                    }
                }
            }
            if (!blocked && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                closeOverflow();
                volume.open = !volume.open;
            }
        }

        void audioButton(SvgIcon::Shape icon, float x, float y, float menuRight, float menuBottom, bool blocked) {
            bool eq = icon == SvgIcon::Shape::Equalizer;
            bool menuOpen = eq ? EqualizerDialog::isOpen() : PlayerBar::qualityMenuOpen(QUALITY_MENU);
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            float lit = UiState::motion(eq ? "lyrics#eq" : QUALITY_MENU, hovered || menuOpen ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(icon, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f, white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                if (!menuOpen) {
                    Page::tooltip(eq ? PlayerBar::equalizerHint() : PlayerBar::qualityHint(), x, y, BUTTON_SIZE,
                                  BUTTON_SIZE);
                }
            }
            if (!blocked && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                volume.close();
                closeOverflow();
                if (eq) {
                    EqualizerDialog::open(menuRight, menuBottom);
                } else {
                    PlayerBar::openQualityMenu(QUALITY_MENU, menuRight, menuBottom);
                }
            }
        }

        void desktopButton(float x, float y, bool blocked) {
            bool on = DesktopLyrics::enabled();
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            float glow = UiState::motion("lyrics#desktop", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#desktopOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Captions, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "关闭桌面歌词" : "打开桌面歌词", x, y, BUTTON_SIZE, BUTTON_SIZE);
            }
            if (!blocked && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                DesktopLyrics::setEnabled(!on);
            }
        }

        void modeButton(float x, float y, bool blocked) {
            bool on = LyricsView::motion();
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            float glow = UiState::motion("lyrics#mode", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#modeOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Clapperboard, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "切换到滚动歌词" : "切换到动态歌词", x, y, BUTTON_SIZE, BUTTON_SIZE);
            }
            if (!blocked && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                LyricsView::setMotion(!on);
            }
        }

        void exportButton(float x, float y, bool blocked) {
            bool busy = LyricsExport::running();
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            float glow = UiState::motion("lyrics#export", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#exportOn", busy ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Video, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(busy ? "查看导出进度" : "导出歌词视频", x, y, BUTTON_SIZE, BUTTON_SIZE);
            }
            if (!blocked && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                LyricsExport::open();
            }
        }

        void drawInlineTool(Tool tool, float x, float y, float menuRight, float menuBottom, bool blocked) {
            switch (tool) {
                case Tool::Translation: LyricsView::translationButton(x, y, blocked); break;
                case Tool::Romanization: LyricsView::romanizationButton(x, y, blocked); break;
                case Tool::Ruby: LyricsView::rubyButton(x, y, blocked); break;
                case Tool::Volume: volumeButton(x, y, blocked); break;
                case Tool::Equalizer:
                    audioButton(SvgIcon::Shape::Equalizer, x, y, menuRight, menuBottom, blocked);
                    break;
                case Tool::Quality:
                    audioButton(SvgIcon::Shape::Quality, x, y, menuRight, menuBottom, blocked);
                    break;
                case Tool::DesktopLyrics: desktopButton(x, y, blocked); break;
                case Tool::Motion: modeButton(x, y, blocked); break;
                case Tool::Export: exportButton(x, y, blocked); break;
            }
        }

        void volumePanel(float x, float y, bool overButton, bool blocked) {
            bool outside = !overButton && !NewUi::rawHit(x, y, VOLUME_W, BUTTON_SIZE);
            bool overlay = !UiOverlays::isEmpty();
            if (overlay || (!volume.dragging && NewUi::rightClick && outside)) {
                volume.close();
            }
            if (!blocked && NewUi::rightClick && (volume.open || volume.dragging) &&
                NewUi::rawHit(x, y, VOLUME_W, BUTTON_SIZE)) {
                NewUi::rightClick = false;
            }
            volume.draw(x, y, overButton, blocked || overlay);
        }

        bool overflowSubmenuOpen(const std::vector<Tool>& folded) {
            return (containsTool(folded, Tool::Volume) && volume.open) ||
                    (containsTool(folded, Tool::Equalizer) && EqualizerDialog::isOpen()) ||
                    (containsTool(folded, Tool::Quality) && PlayerBar::qualityMenuOpen(QUALITY_MENU));
        }

        void paintOverflow();

        class OverflowLayer final : public Overlay {
        public:
            bool isOpen() override {
                return overflowOpened;
            }

            void release() override {
                overflowOpened = false;
                overflowVolumeScrolled = false;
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

        void toggleOverflow() {
            if (overflowOpened) {
                closeOverflow();
                return;
            }
            if (ImGui::GetTime() - overflowClosedAt < OVERFLOW_REOPEN_DELAY) {
                return;
            }
            volume.close();
            if (!overflowRegistered) {
                overflowRegistered = true;
                UiOverlays::addLayerBefore(&overflowLayer, UiOverlays::sub);
            }
            UiOverlays::openOn(nullptr, &overflowLayer);
            overflowOpened = true;
        }

        void drawOverflowCell(Tool tool, float cellX, float cellY, bool blocked) {
            std::string id = "lyrics#overflow#" + std::to_string((int) tool);
            bool hovered = !blocked && NewUi::hit(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL);
            bool clicked = !blocked && NewUi::click(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            bool active = toolActive(tool);
            if (active) {
                UiRender::roundRect(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS, white(0.14f));
            }
            if (lit > 0.01f) {
                UiRender::roundRect(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS,
                                    white(0.12f * lit));
            }
            float base = active ? 0.92f : 0.58f;
            SvgIcon::draw(toolShape(tool), cellX + OVERFLOW_CELL * 0.5f, cellY + OVERFLOW_CELL * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.65f * lit));
            if (tool == Tool::Volume) {
                overflowVolumeCell = {cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL};
            }
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(toolHint(tool), cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL);
                if (tool == Tool::Volume) {
                    NewUi::tooltipKey = id;
                    if (overflowVolumeScrolled) {
                        overflowVolumeScrolled = false;
                        NewUi::tooltipImmediate(id);
                    }
                }
            }
            if (blocked || !clicked) {
                return;
            }
            UiSound::request(UiSound::TICK);
            switch (tool) {
                case Tool::Translation: LyricsScroll::setTranslation(!LyricsScroll::translationOn()); break;
                case Tool::Romanization: LyricsScroll::setRomanization(!LyricsScroll::romanizationOn()); break;
                case Tool::Ruby: LyricsScroll::setRuby(!LyricsScroll::rubyOn()); break;
                case Tool::DesktopLyrics: DesktopLyrics::setEnabled(!DesktopLyrics::enabled()); break;
                case Tool::Motion:
                    closeOverflow();
                    LyricsView::setMotion(!LyricsView::motion());
                    break;
                case Tool::Export:
                    closeOverflow();
                    volume.close();
                    LyricsExport::open();
                    break;
                case Tool::Equalizer:
                    closeOverflow();
                    volume.close();
                    EqualizerDialog::open(overflowSubMenuRight, overflowSubMenuBottom);
                    break;
                case Tool::Quality:
                    closeOverflow();
                    volume.close();
                    PlayerBar::openQualityMenu(QUALITY_MENU, overflowSubMenuRight, overflowSubMenuBottom);
                    break;
                case Tool::Volume:
                    closeOverflow();
                    volume.open = true;
                    break;
            }
        }

        void paintOverflow() {
            if (overflowOpened && (overflowItems.empty() || overflowFrame != NewUi::frameCounter ||
                                   !LyricsPage::isOpen() || Player::current() == nullptr)) {
                closeOverflow();
                return;
            }
            float open = UiState::motionFrom("lyrics#overflow#open", overflowOpened ? 1.0f : 0.0f, 16.0f, 0.0f);
            if (open < 0.002f || overflowItems.empty()) {
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            float slideOffset = (1.0f - eased) * 8.0f;
            int n = (int) overflowItems.size();
            int cols = overflowVertical ? (n <= 4 ? 1 : 2) : (n <= 4 ? n : std::min(4, (n + 1) / 2));
            int rows = (n + cols - 1) / cols;
            overflowRectW = OVERFLOW_PAD * 2.0f + cols * OVERFLOW_CELL + (cols - 1) * OVERFLOW_GAP;
            overflowRectH = OVERFLOW_PAD * 2.0f + rows * OVERFLOW_CELL + (rows - 1) * OVERFLOW_GAP;
            float winW = MainWindow::width();
            float winH = MainWindow::height();
            if (overflowVertical) {
                float minX = OVERFLOW_EDGE;
                float minY = MainWindow::TITLE_HEIGHT + OVERFLOW_EDGE;
                float maxY = std::max(minY, winH - overflowRectH - OVERFLOW_EDGE);
                overflowRectX = std::max(minX, overflowAnchorX - overflowRectW) + slideOffset;
                overflowRectY = std::clamp(overflowAnchorY, minY, maxY);
            } else {
                float minX = OVERFLOW_EDGE;
                float maxX = std::max(minX, winW - overflowRectW - OVERFLOW_EDGE);
                overflowRectX = std::clamp(overflowAnchorX - overflowRectW * 0.5f, minX, maxX);
                overflowRectY = overflowAnchorY - overflowRectH + slideOffset;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiWidgets::glassPanel(overflowRectX, overflowRectY, overflowRectW, overflowRectH, Page::CARD_RADIUS);
            if (overflowOpened) {
                NewUi::markOverlayUnion(overflowRectX, overflowRectY, overflowRectW, overflowRectH);
                if (NewUi::rightClick && NewUi::rawHit(overflowRectX, overflowRectY, overflowRectW, overflowRectH)) {
                    openCustomizeMenu();
                    UiRender::alphaMul = saved;
                    return;
                }
            }
            overflowVolumeCell = {};
            bool blocked = !overflowOpened;
            for (int i = 0; i < n; i++) {
                int r = i / cols;
                int c = i % cols;
                float cellX = overflowRectX + OVERFLOW_PAD + c * (OVERFLOW_CELL + OVERFLOW_GAP);
                float cellY = overflowRectY + OVERFLOW_PAD + r * (OVERFLOW_CELL + OVERFLOW_GAP);
                drawOverflowCell(overflowItems[(size_t) i], cellX, cellY, blocked);
            }
            overflowVolumeScrolled = false;
            UiRender::alphaMul = saved;
        }

        void drawToggleButton(float x, float y, bool vertical, const std::vector<Tool>& folded, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            float lit = UiState::motion("lyrics#overflow#hover", hovered ? 1.0f : 0.0f, 18.0f);
            bool active = overflowOpened || overflowSubmenuOpen(folded);
            float base = active ? 0.92f : 0.52f;
            uint32_t color = white(base + (1.0f - base) * 0.65f * lit);
            if (vertical) {
                SvgIcon::draw(SvgIcon::Shape::Ellipsis, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f, color);
            } else {
                float flip = UiState::motion("lyrics#overflow#flip", overflowOpened ? 1.0f : 0.0f, 16.0f);
                SvgIcon::chevronFlip(flip, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f, color);
            }
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(overflowOpened ? "收起" : "更多功能", x, y, BUTTON_SIZE, BUTTON_SIZE);
            }
            if (!blocked && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                toggleOverflow();
            }
        }
    }

    VerticalLayout layoutVertical(float x, float top, float bottom) {
        VerticalLayout layout;
        layout.x = x;
        float avail = std::max(0.0f, bottom - top);
        std::vector<Tool> visible;
        partition(avail, visible, layout.folded);
        float cursorY = bottom - BUTTON_SIZE;
        layout.visible.reserve(visible.size());
        for (int i = (int) visible.size() - 1; i >= 0; i--) {
            Tool tool = visible[(size_t) i];
            layout.visible.push_back({tool, cursorY});
            if (tool == Tool::Volume) {
                layout.hasVolumePanel = true;
                layout.volumeInline = true;
                layout.volumeButtonX = x;
                layout.volumeButtonY = cursorY;
                layout.volumePanelX = x - VOLUME_GAP - VOLUME_W;
                layout.volumePanelY = cursorY;
            }
            cursorY -= BUTTON_SIZE + TOGGLE_GAP;
        }
        if (!layout.folded.empty()) {
            layout.hasToggle = true;
            layout.toggleY = cursorY;
            if (!layout.hasVolumePanel && containsTool(layout.folded, Tool::Volume)) {
                layout.hasVolumePanel = true;
                layout.volumeInline = false;
                layout.volumeButtonX = x;
                layout.volumeButtonY = cursorY;
                layout.volumePanelX = x - VOLUME_GAP - VOLUME_W;
                layout.volumePanelY = cursorY;
            }
        }
        return layout;
    }

    bool coversVertical(const VerticalLayout& layout) {
        for (const VerticalSlot& slot : layout.visible) {
            if (NewUi::rawHit(layout.x, slot.y, BUTTON_SIZE, BUTTON_SIZE)) {
                return true;
            }
        }
        if (layout.hasToggle && NewUi::rawHit(layout.x, layout.toggleY, BUTTON_SIZE, BUTTON_SIZE)) {
            return true;
        }
        return layout.hasVolumePanel && (volume.open || volume.dragging) &&
                NewUi::rawHit(layout.volumePanelX, layout.volumePanelY, VOLUME_W, BUTTON_SIZE);
    }

    void handleVerticalRightClick(const VerticalLayout& layout, bool blocked) {
        if (blocked || !NewUi::rightClick) {
            return;
        }
        for (const VerticalSlot& slot : layout.visible) {
            if (NewUi::hit(layout.x, slot.y, BUTTON_SIZE, BUTTON_SIZE)) {
                openCustomizeMenu();
                return;
            }
        }
        if (layout.hasToggle && NewUi::hit(layout.x, layout.toggleY, BUTTON_SIZE, BUTTON_SIZE)) {
            openCustomizeMenu();
        }
    }

    void drawVertical(const VerticalLayout& layout, bool blocked, bool allowPopups) {
        if (allowPopups) {
            if (overflowOpened && !overflowVertical) {
                closeOverflow();
            }
            if (layout.hasVolumePanel) {
                bool overVol =
                        layout.volumeInline && NewUi::rawHit(layout.volumeButtonX, layout.volumeButtonY, BUTTON_SIZE, BUTTON_SIZE);
                volumePanel(layout.volumePanelX, layout.volumePanelY, overVol, blocked);
            } else {
                volume.close();
            }
            if (layout.hasToggle) {
                overflowVertical = true;
                overflowAnchorX = layout.x - VOLUME_GAP;
                overflowAnchorY = layout.toggleY;
                overflowSubMenuRight = layout.x - VOLUME_GAP;
                overflowSubMenuBottom = layout.toggleY + BUTTON_SIZE;
                overflowItems = layout.folded;
                overflowFrame = NewUi::frameCounter;
            } else if (!overflowVertical || !layout.hasToggle) {
                overflowItems.clear();
                closeOverflow();
            }
        }
        blocked = blocked || volume.dragging;
        for (const VerticalSlot& slot : layout.visible) {
            drawInlineTool(slot.tool, layout.x, slot.y, layout.x - VOLUME_GAP, slot.y + BUTTON_SIZE, blocked);
        }
        if (layout.hasToggle) {
            drawToggleButton(layout.x, layout.toggleY, true, layout.folded, blocked);
        }
    }

    float drawHorizontal(float minLeft, float right, float cy, float timeX, bool blocked, bool allowPopups) {
        float y = cy - BUTTON_SIZE * 0.5f;
        float avail = std::max(0.0f, right - minLeft);
        std::vector<Tool> visible;
        std::vector<Tool> folded;
        partition(avail, visible, folded);
        struct HorizontalSlot {
            Tool tool;
            float x;
        };
        std::vector<HorizontalSlot> slots;
        slots.reserve(visible.size());
        float cursorX = right - BUTTON_SIZE;
        bool hasVolumePanel = false;
        bool volumeInline = false;
        float volX = 0.0f;
        for (int i = (int) visible.size() - 1; i >= 0; i--) {
            Tool tool = visible[(size_t) i];
            slots.push_back({tool, cursorX});
            if (tool == Tool::Volume) {
                hasVolumePanel = true;
                volumeInline = true;
                volX = cursorX;
            }
            cursorX -= BUTTON_SIZE + TOGGLE_GAP;
        }
        bool hasToggle = !folded.empty();
        float toggleX = cursorX;
        if (hasToggle && !hasVolumePanel && containsTool(folded, Tool::Volume)) {
            hasVolumePanel = true;
            volumeInline = false;
            volX = toggleX;
        }
        if (!blocked && NewUi::rightClick) {
            for (const HorizontalSlot& slot : slots) {
                if (NewUi::hit(slot.x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                    openCustomizeMenu();
                    break;
                }
            }
            if (NewUi::rightClick && hasToggle && NewUi::hit(toggleX, y, BUTTON_SIZE, BUTTON_SIZE)) {
                openCustomizeMenu();
            }
        }
        if (allowPopups) {
            if (overflowOpened && overflowVertical) {
                closeOverflow();
            }
            if (hasVolumePanel) {
                float panelX = std::min(volX + BUTTON_SIZE, timeX - VOLUME_GAP) - VOLUME_W;
                float panelY = y - BUTTON_SIZE - 4.0f;
                bool overVol = volumeInline && NewUi::rawHit(volX, y, BUTTON_SIZE, BUTTON_SIZE);
                volumePanel(panelX, panelY, overVol, blocked);
            } else {
                volume.close();
            }
            if (hasToggle) {
                overflowVertical = false;
                overflowAnchorX = toggleX + BUTTON_SIZE * 0.5f;
                overflowAnchorY = y - 6.0f;
                overflowSubMenuRight = toggleX + BUTTON_SIZE;
                overflowSubMenuBottom = y - 6.0f;
                overflowItems = folded;
                overflowFrame = NewUi::frameCounter;
            } else {
                overflowItems.clear();
                closeOverflow();
            }
        }
        blocked = blocked || volume.dragging;
        for (const HorizontalSlot& slot : slots) {
            drawInlineTool(slot.tool, slot.x, y, slot.x + BUTTON_SIZE, y - 6.0f, blocked);
        }
        if (hasToggle) {
            drawToggleButton(toggleX, y, false, folded, blocked);
        }
        if (hasToggle) {
            return toggleX;
        }
        if (!slots.empty()) {
            return slots.back().x;
        }
        return right;
    }

    void closeVolume() {
        volume.close();
    }

    void closeOverflow() {
        if (overflowOpened) {
            UiOverlays::close(&overflowLayer);
        }
        overflowOpened = false;
        overflowVolumeScrolled = false;
    }

    void reset() {
        closeVolume();
        closeOverflow();
        overflowItems.clear();
    }
}
