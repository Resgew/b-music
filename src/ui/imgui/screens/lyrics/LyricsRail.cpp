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
        constexpr double DRAG_HOLD_TIME = 0.22;
        constexpr float DRAG_START_DIST = 6.0f;
        constexpr float DRAG_SLOP_BEFORE_HOLD = 10.0f;
        constexpr double FOLD_HOVER_OPEN_DELAY = 0.18;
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

        enum class DragZone { None, Inline, Fold };

        struct ToolDrag {
            bool pending = false;
            bool active = false;
            bool vertical = false;
            long long pressSerial = 0;
            Tool tool = Tool::Volume;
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

            void reset() {
                *this = {};
            }
        };

        ToolDrag toolDrag;
        bool dragGhostRegistered = false;

        std::string vOffsetKey(Tool tool) {
            return "lyrics#railVOff#" + std::to_string((int) tool);
        }

        std::string hOffsetKey(Tool tool) {
            return "lyrics#railHOff#" + std::to_string((int) tool);
        }

        std::string ovOffsetKey(Tool tool, bool axisY) {
            return std::string(axisY ? "lyrics#ovY#" : "lyrics#ovX#") + std::to_string((int) tool);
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

        bool overOverflowBox() {
            return overflowOpened && NewUi::mouseX >= overflowRectX - 10.0f &&
                    NewUi::mouseX <= overflowRectX + overflowRectW + 10.0f &&
                    NewUi::mouseY >= overflowRectY - 10.0f &&
                    NewUi::mouseY <= overflowRectY + overflowRectH + 10.0f;
        }

        int overflowDropIndex(int itemCount) {
            int slots = itemCount + 1;
            int cols = overflowVertical ? (slots <= 4 ? 1 : 2) : (slots <= 4 ? slots : std::min(4, (slots + 1) / 2));
            int rows = (slots + cols - 1) / cols;
            float step = OVERFLOW_CELL + OVERFLOW_GAP;
            int col = std::clamp((int) std::floor((NewUi::mouseX - (overflowRectX + OVERFLOW_PAD)) / step +
                                                  (overflowVertical ? 0.0f : 0.5f)),
                                 0, cols - 1);
            int row = std::clamp((int) std::floor((NewUi::mouseY - (overflowRectY + OVERFLOW_PAD)) / step +
                                                  (overflowVertical ? 0.5f : 0.0f)),
                                 0, rows - 1);
            return std::clamp(row * cols + col, 0, itemCount);
        }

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

        void beginDragCandidate(Tool tool, DragZone source, bool vertical, float cx, float cy, bool blocked) {
            if (LyricsTools::dragDisabled() || blocked || toolDrag.active || NewUi::touchDown() ||
                !NewUi::pendingClick || !NewUi::mouseDown || NewUi::clickConsumed) {
                return;
            }
            ensureDragGhostRegistered();
            toolDrag.reset();
            toolDrag.pending = true;
            toolDrag.vertical = vertical;
            toolDrag.pressSerial = NewUi::pressSerial;
            toolDrag.tool = tool;
            toolDrag.source = source;
            toolDrag.pressTime = ImGui::GetTime();
            toolDrag.pressX = NewUi::mouseX;
            toolDrag.pressY = NewUi::mouseY;
            toolDrag.grabX = NewUi::mouseX - cx;
            toolDrag.grabY = NewUi::mouseY - cy;
            toolDrag.frame = NewUi::frameCounter;
        }

        void updateToolDrag(bool vertical, bool blocked) {
            if (LyricsTools::dragDisabled()) {
                if (toolDrag.pending || toolDrag.active) {
                    cancelDragWithOverflow();
                }
                return;
            }
            if ((toolDrag.pending || toolDrag.active) && toolDrag.vertical != vertical) {
                cancelDragWithOverflow();
                return;
            }
            if (toolDrag.pending && !toolDrag.active) {
                if (toolDrag.pressSerial != NewUi::pressSerial || blocked || ImGui::GetIO().AppFocusLost ||
                    !ImGui::IsMousePosValid() || !NewUi::mouseDown || !LyricsPage::isOpen() ||
                    Player::current() == nullptr) {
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
                    volume.close();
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
                !LyricsPage::isOpen() || Player::current() == nullptr) {
                cancelDragWithOverflow();
                return;
            }
            toolDrag.frame = NewUi::frameCounter;
            NewUi::rightClick = false;
            UiState::keepLive();
            UiCursor::hand();
        }

        bool toolHoldReady(Tool tool, DragZone source, bool vertical) {
            return toolDrag.pending && !toolDrag.active && toolDrag.tool == tool && toolDrag.source == source &&
                    toolDrag.vertical == vertical && ImGui::GetTime() - toolDrag.pressTime >= DRAG_HOLD_TIME;
        }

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

        void paintDragGhost() {
            if (!toolDrag.active || toolDrag.frame != NewUi::frameCounter || !LyricsPage::isOpen() ||
                Player::current() == nullptr) {
                return;
            }
            constexpr float SIZE = 36.0f;
            float cx = NewUi::mouseX - toolDrag.grabX;
            float cy = NewUi::mouseY - toolDrag.grabY;
            float x = cx - SIZE * 0.5f;
            float y = cy - SIZE * 0.5f;
            UiRender::shadow(x, y, SIZE, SIZE, 9.0f, 12.0f, 4.0f, UiRender::color(0, 0, 0, 100));
            UiWidgets::glassPanel(x, y, SIZE, SIZE, 9.0f);
            UiRender::outline(x, y, SIZE, SIZE, 9.0f, white(0.32f));
            SvgIcon::draw(toolShape(toolDrag.tool), cx, cy, 17.0f, white(0.96f));
        }

        void openOverflow() {
            if (overflowOpened) {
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

        void drawOverflowCell(Tool tool, float cellX, float cellY, bool blocked) {
            std::string id = "lyrics#overflow#" + std::to_string((int) tool);
            bool hovered = !blocked && NewUi::hit(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL);
            if (!blocked) {
                beginDragCandidate(tool, DragZone::Fold, overflowVertical, cellX + OVERFLOW_CELL * 0.5f,
                                   cellY + OVERFLOW_CELL * 0.5f, false);
            }
            bool clicked = !blocked && NewUi::click(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL);
            float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            bool active = toolActive(tool);
            bool ready = toolHoldReady(tool, DragZone::Fold, overflowVertical);
            if (active || ready) {
                UiRender::roundRect(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS,
                                    white(ready ? 0.22f : 0.14f));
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
            bool draggingHere = toolDrag.active && overflowOpened;
            if (overflowOpened && ((!draggingHere && overflowItems.empty()) || overflowFrame != NewUi::frameCounter ||
                                   !LyricsPage::isOpen() || Player::current() == nullptr)) {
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
            float open = UiState::motionFrom("lyrics#overflow#open", overflowOpened ? 1.0f : 0.0f, 16.0f, 0.0f);
            if (open < 0.002f || (displayItems.empty() && !draggingHere)) {
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            float slideOffset = (1.0f - eased) * 8.0f;
            int n = (int) displayItems.size();
            int slots = std::max(1, n);
            int cols = overflowVertical ? (slots <= 4 ? 1 : 2) : (slots <= 4 ? slots : std::min(4, (slots + 1) / 2));
            int rows = (slots + cols - 1) / cols;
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
                if (!toolDrag.active && NewUi::rightClick &&
                    NewUi::rawHit(overflowRectX, overflowRectY, overflowRectW, overflowRectH)) {
                    openCustomizeMenu();
                    UiRender::alphaMul = saved;
                    return;
                }
            }
            overflowVolumeCell = {};
            bool blocked = !overflowOpened || toolDrag.active;
            if (n == 0 && draggingHere) {
                float cellX = overflowRectX + OVERFLOW_PAD;
                float cellY = overflowRectY + OVERFLOW_PAD;
                UiRender::roundRect(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS, white(0.12f));
                UiRender::outline(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS, white(0.28f));
            }
            for (int i = 0; i < n; i++) {
                Tool tool = displayItems[(size_t) i];
                int r = i / cols;
                int c = i % cols;
                float targetX = OVERFLOW_PAD + c * (OVERFLOW_CELL + OVERFLOW_GAP);
                float targetY = OVERFLOW_PAD + r * (OVERFLOW_CELL + OVERFLOW_GAP);
                float cellX = overflowRectX + UiState::motionFrom(ovOffsetKey(tool, false), targetX, 22.0f, targetX);
                float cellY = overflowRectY + UiState::motionFrom(ovOffsetKey(tool, true), targetY, 22.0f, targetY);
                if (draggingHere && tool == toolDrag.tool) {
                    UiRender::roundRect(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS, white(0.16f));
                    UiRender::outline(cellX, cellY, OVERFLOW_CELL, OVERFLOW_CELL, OVERFLOW_CELL_RADIUS, white(0.32f));
                    continue;
                }
                drawOverflowCell(tool, cellX, cellY, blocked);
            }
            overflowVolumeScrolled = false;
            UiRender::alphaMul = saved;
        }

        void drawToggleButton(float x, float y, bool vertical, const std::vector<Tool>& folded, bool blocked,
                              bool dragging, bool foldDropTarget) {
            if (dragging) {
                UiRender::roundRect(x, y, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(foldDropTarget ? 0.22f : 0.08f));
                UiRender::outline(x, y, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(foldDropTarget ? 0.5f : 0.18f));
            }
            bool hovered = !blocked && !dragging && NewUi::hit(x, y, BUTTON_SIZE, BUTTON_SIZE);
            float lit = UiState::motion("lyrics#overflow#hover", hovered || foldDropTarget ? 1.0f : 0.0f, 18.0f);
            bool active = overflowOpened || overflowSubmenuOpen(folded) || foldDropTarget;
            float base = active ? 0.92f : 0.52f;
            uint32_t color = white(base + (1.0f - base) * 0.65f * lit);
            if (vertical) {
                SvgIcon::draw(SvgIcon::Shape::Ellipsis, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f, color);
            } else {
                float flip = UiState::motion("lyrics#overflow#flip", overflowOpened ? 1.0f : 0.0f, 16.0f);
                SvgIcon::chevronFlip(flip, x + BUTTON_SIZE * 0.5f, y + BUTTON_SIZE * 0.5f, 17.0f, color);
            }
            if (foldDropTarget) {
                Page::tooltip("松手折叠", x, y, BUTTON_SIZE, BUTTON_SIZE);
            } else if (hovered) {
                UiCursor::hand();
                Page::tooltip(overflowOpened ? "收起" : "更多功能", x, y, BUTTON_SIZE, BUTTON_SIZE);
            }
            if (!blocked && !dragging && NewUi::click(x, y, BUTTON_SIZE, BUTTON_SIZE)) {
                UiSound::request(UiSound::TICK);
                toggleOverflow();
            }
        }

        void commitDrop(Tool dragged, DragZone targetZone, int targetIndex, const std::vector<Tool>& inlineRem,
                        const std::vector<Tool>& foldedRem) {
            if (targetZone == DragZone::Inline) {
                if (inlineRem.empty()) {
                    LyricsTools::place(dragged, Place::Rail);
                } else if (targetIndex >= (int) inlineRem.size()) {
                    LyricsTools::reorder(dragged, Place::Rail, inlineRem.back(), true);
                } else {
                    LyricsTools::reorder(dragged, Place::Rail, inlineRem[(size_t) targetIndex], false);
                }
            } else if (targetZone == DragZone::Fold) {
                if (foldedRem.empty()) {
                    LyricsTools::place(dragged, Place::Fold);
                } else if (targetIndex >= (int) foldedRem.size()) {
                    LyricsTools::reorder(dragged, Place::Fold, foldedRem.back(), true);
                } else {
                    LyricsTools::reorder(dragged, Place::Fold, foldedRem[(size_t) targetIndex], false);
                }
            }
            bool closeAfter = toolDrag.autoOpenedOverflow;
            toolDrag.reset();
            if (closeAfter) {
                closeOverflow();
            }
            UiSound::request(UiSound::RELEASE);
        }
    }

    VerticalLayout layoutVertical(float x, float top, float bottom) {
        VerticalLayout layout;
        layout.x = x;
        layout.top = top;
        layout.bottom = bottom;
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
        bool forceToggle = toolDrag.active && toolDrag.vertical;
        if (!layout.folded.empty() || forceToggle) {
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
        if (toolDrag.active && toolDrag.vertical) {
            return true;
        }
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
        if (blocked || (toolDrag.active && toolDrag.vertical) || !NewUi::rightClick) {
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
            updateToolDrag(true, blocked || volume.dragging);
        }
        float avail = std::max(0.0f, layout.bottom - layout.top);
        std::vector<Tool> visible;
        std::vector<Tool> folded;
        partition(avail, visible, folded);
        auto inlineYs = [&](const std::vector<Tool>& items) {
            std::vector<float> ys(items.size(), layout.bottom - BUTTON_SIZE);
            float cursorY = layout.bottom - BUTTON_SIZE;
            for (int i = (int) items.size() - 1; i >= 0; i--) {
                ys[(size_t) i] = cursorY;
                cursorY -= BUTTON_SIZE + TOGGLE_GAP;
            }
            return ys;
        };

        bool committed = false;
        std::vector<Tool> visibleRem = visible;
        std::vector<Tool> foldedRem = folded;
        if (allowPopups && toolDrag.active && toolDrag.vertical) {
            visibleRem = withoutTool(visible, toolDrag.tool);
            foldedRem = withoutTool(folded, toolDrag.tool);
            std::vector<float> remYs = inlineYs(visibleRem);
            float baseToggleY =
                    visibleRem.empty() ? layout.bottom - BUTTON_SIZE : remYs.front() - (BUTTON_SIZE + TOGGLE_GAP);
            if (overOverflowBox()) {
                toolDrag.targetZone = DragZone::Fold;
                toolDrag.targetIndex = overflowDropIndex((int) foldedRem.size());
                toolDrag.hoverFoldSince = -1.0;
            } else {
                bool foldZone = false;
                if (visibleRem.empty()) {
                    if (toolDrag.source == DragZone::Fold) {
                        bool inInlineZone = NewUi::mouseX >= layout.x - 28.0f &&
                                NewUi::mouseY >= layout.top - 10.0f && NewUi::mouseY <= layout.bottom + 10.0f;
                        foldZone = !inInlineZone;
                    } else {
                        foldZone = NewUi::mouseY <= baseToggleY + BUTTON_SIZE * 0.5f + 8.0f;
                    }
                } else {
                    float foldSplitY = (baseToggleY + BUTTON_SIZE + remYs.front()) * 0.5f;
                    foldZone = NewUi::mouseY <= foldSplitY;
                }
                if (foldZone) {
                    toolDrag.targetZone = DragZone::Fold;
                    toolDrag.targetIndex = (int) foldedRem.size();
                    if (!overflowOpened && !foldedRem.empty()) {
                        double now = ImGui::GetTime();
                        if (toolDrag.hoverFoldSince < 0.0) {
                            toolDrag.hoverFoldSince = now;
                        } else if (now - toolDrag.hoverFoldSince >= FOLD_HOVER_OPEN_DELAY) {
                            overflowVertical = true;
                            overflowAnchorX = layout.x - VOLUME_GAP;
                            overflowAnchorY = baseToggleY;
                            overflowItems = folded;
                            overflowFrame = NewUi::frameCounter;
                            openOverflow();
                            toolDrag.autoOpenedOverflow = true;
                        }
                    }
                } else {
                    toolDrag.targetZone = DragZone::Inline;
                    toolDrag.hoverFoldSince = -1.0;
                    int idx = 0;
                    for (float slotY : remYs) {
                        if (slotY + BUTTON_SIZE * 0.5f < NewUi::mouseY) {
                            idx++;
                        }
                    }
                    toolDrag.targetIndex = idx;
                }
            }
            if (!NewUi::mouseDown) {
                Tool dragged = toolDrag.tool;
                DragZone zone = toolDrag.targetZone;
                float dropY = NewUi::mouseY - toolDrag.grabY - BUTTON_SIZE * 0.5f;
                commitDrop(dragged, zone, toolDrag.targetIndex, visibleRem, foldedRem);
                if (zone == DragZone::Inline) {
                    UiState::put(vOffsetKey(dragged), layout.bottom - dropY);
                }
                partition(avail, visible, folded);
                committed = true;
            }
        }

        bool dragging = allowPopups && toolDrag.active && toolDrag.vertical && !committed;
        std::vector<Tool> previewInline = visible;
        if (dragging) {
            previewInline = visibleRem;
            if (toolDrag.targetZone == DragZone::Inline) {
                int idx = std::clamp(toolDrag.targetIndex, 0, (int) previewInline.size());
                previewInline.insert(previewInline.begin() + idx, toolDrag.tool);
            }
        }
        std::vector<float> targetYs = inlineYs(previewInline);
        bool hasToggle = dragging || !folded.empty();
        float toggleTargetY = previewInline.empty() ? layout.bottom - BUTTON_SIZE
                                                    : targetYs.front() - (BUTTON_SIZE + TOGGLE_GAP);
        float toggleTargetOff = layout.bottom - toggleTargetY;
        float toggleY = layout.bottom - UiState::motionFrom("lyrics#railVOff#toggle", toggleTargetOff, 22.0f, toggleTargetOff);
        const std::vector<Tool>& toggleItems = dragging ? foldedRem : folded;

        if (allowPopups) {
            if (overflowOpened && !overflowVertical) {
                closeOverflow();
            }
            bool hasVol = false;
            bool volInline = false;
            float volY = 0.0f;
            for (size_t i = 0; i < previewInline.size(); i++) {
                if (previewInline[i] == Tool::Volume && !(dragging && toolDrag.tool == Tool::Volume)) {
                    hasVol = true;
                    volInline = true;
                    volY = layout.bottom - UiState::motionFrom(vOffsetKey(Tool::Volume),
                                                               layout.bottom - targetYs[i], 22.0f,
                                                               layout.bottom - targetYs[i]);
                    break;
                }
            }
            if (!hasVol && hasToggle && containsTool(toggleItems, Tool::Volume)) {
                hasVol = true;
                volInline = false;
                volY = toggleY;
            }
            if (hasVol && !dragging) {
                bool overVol = volInline && NewUi::rawHit(layout.x, volY, BUTTON_SIZE, BUTTON_SIZE);
                volumePanel(layout.x - VOLUME_GAP - VOLUME_W, volY, overVol, blocked);
            } else {
                volume.close();
            }
            if (hasToggle) {
                overflowVertical = true;
                overflowAnchorX = layout.x - VOLUME_GAP;
                overflowAnchorY = toggleY;
                overflowSubMenuRight = layout.x - VOLUME_GAP;
                overflowSubMenuBottom = toggleY + BUTTON_SIZE;
                overflowItems = dragging ? folded : toggleItems;
                overflowFrame = NewUi::frameCounter;
            } else {
                overflowItems.clear();
                closeOverflow();
            }
        }
        bool innerBlocked = blocked || volume.dragging || dragging;
        for (int i = (int) previewInline.size() - 1; i >= 0; i--) {
            Tool tool = previewInline[(size_t) i];
            float targetOff = layout.bottom - targetYs[(size_t) i];
            float slotY = layout.bottom - UiState::motionFrom(vOffsetKey(tool), targetOff, 22.0f, targetOff);
            if (dragging && tool == toolDrag.tool) {
                UiRender::roundRect(layout.x, slotY, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(0.14f));
                UiRender::outline(layout.x, slotY, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(0.32f));
                continue;
            }
            if (toolHoldReady(tool, DragZone::Inline, true)) {
                UiRender::roundRect(layout.x, slotY, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(0.14f));
            }
            if (allowPopups && !dragging) {
                beginDragCandidate(tool, DragZone::Inline, true, layout.x + BUTTON_SIZE * 0.5f,
                                   slotY + BUTTON_SIZE * 0.5f, blocked || volume.dragging);
            }
            drawInlineTool(tool, layout.x, slotY, layout.x - VOLUME_GAP, slotY + BUTTON_SIZE, innerBlocked);
        }
        if (hasToggle) {
            bool foldDropTarget = dragging && toolDrag.targetZone == DragZone::Fold && !overOverflowBox();
            drawToggleButton(layout.x, toggleY, true, toggleItems, blocked || volume.dragging, dragging,
                             foldDropTarget);
        }
    }

    float drawHorizontal(float minLeft, float right, float cy, float timeX, bool blocked, bool allowPopups) {
        if (allowPopups) {
            updateToolDrag(false, blocked || volume.dragging);
        }
        float y = cy - BUTTON_SIZE * 0.5f;
        float avail = std::max(0.0f, right - minLeft);
        std::vector<Tool> visible;
        std::vector<Tool> folded;
        partition(avail, visible, folded);
        auto inlineXs = [&](const std::vector<Tool>& items) {
            std::vector<float> xs(items.size(), right - BUTTON_SIZE);
            float cursorX = right - BUTTON_SIZE;
            for (int i = (int) items.size() - 1; i >= 0; i--) {
                xs[(size_t) i] = cursorX;
                cursorX -= BUTTON_SIZE + TOGGLE_GAP;
            }
            return xs;
        };

        bool committed = false;
        std::vector<Tool> visibleRem = visible;
        std::vector<Tool> foldedRem = folded;
        if (allowPopups && toolDrag.active && !toolDrag.vertical) {
            visibleRem = withoutTool(visible, toolDrag.tool);
            foldedRem = withoutTool(folded, toolDrag.tool);
            std::vector<float> remXs = inlineXs(visibleRem);
            float baseToggleX =
                    visibleRem.empty() ? right - BUTTON_SIZE : remXs.front() - (BUTTON_SIZE + TOGGLE_GAP);
            if (overOverflowBox()) {
                toolDrag.targetZone = DragZone::Fold;
                toolDrag.targetIndex = overflowDropIndex((int) foldedRem.size());
                toolDrag.hoverFoldSince = -1.0;
            } else {
                bool foldZone = false;
                if (visibleRem.empty()) {
                    if (toolDrag.source == DragZone::Fold) {
                        bool inInlineZone = NewUi::mouseY >= y - 16.0f && NewUi::mouseX >= minLeft - 20.0f &&
                                NewUi::mouseX <= right + 20.0f;
                        foldZone = !inInlineZone;
                    } else {
                        foldZone = NewUi::mouseX <= baseToggleX + BUTTON_SIZE * 0.5f + 8.0f;
                    }
                } else {
                    float foldSplitX = (baseToggleX + BUTTON_SIZE + remXs.front()) * 0.5f;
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
                            overflowVertical = false;
                            overflowAnchorX = baseToggleX + BUTTON_SIZE * 0.5f;
                            overflowAnchorY = y - 6.0f;
                            overflowItems = folded;
                            overflowFrame = NewUi::frameCounter;
                            openOverflow();
                            toolDrag.autoOpenedOverflow = true;
                        }
                    }
                } else {
                    toolDrag.targetZone = DragZone::Inline;
                    toolDrag.hoverFoldSince = -1.0;
                    int idx = 0;
                    for (float slotX : remXs) {
                        if (slotX + BUTTON_SIZE * 0.5f < NewUi::mouseX) {
                            idx++;
                        }
                    }
                    toolDrag.targetIndex = idx;
                }
            }
            if (!NewUi::mouseDown) {
                Tool dragged = toolDrag.tool;
                DragZone zone = toolDrag.targetZone;
                float dropX = NewUi::mouseX - toolDrag.grabX - BUTTON_SIZE * 0.5f;
                commitDrop(dragged, zone, toolDrag.targetIndex, visibleRem, foldedRem);
                if (zone == DragZone::Inline) {
                    UiState::put(hOffsetKey(dragged), right - dropX);
                }
                partition(avail, visible, folded);
                committed = true;
            }
        }

        bool dragging = allowPopups && toolDrag.active && !toolDrag.vertical && !committed;
        std::vector<Tool> previewInline = visible;
        if (dragging) {
            previewInline = visibleRem;
            if (toolDrag.targetZone == DragZone::Inline) {
                int idx = std::clamp(toolDrag.targetIndex, 0, (int) previewInline.size());
                previewInline.insert(previewInline.begin() + idx, toolDrag.tool);
            }
        }
        std::vector<float> targetXs = inlineXs(previewInline);
        bool hasToggle = dragging || !folded.empty();
        float toggleTargetX = previewInline.empty() ? right - BUTTON_SIZE
                                                    : targetXs.front() - (BUTTON_SIZE + TOGGLE_GAP);
        float toggleTargetOff = right - toggleTargetX;
        float toggleX = right - UiState::motionFrom("lyrics#railHOff#toggle", toggleTargetOff, 22.0f, toggleTargetOff);
        const std::vector<Tool>& toggleItems = dragging ? foldedRem : folded;

        if (!blocked && !dragging && NewUi::rightClick) {
            for (size_t i = 0; i < previewInline.size(); i++) {
                float slotX = right - UiState::motionFrom(hOffsetKey(previewInline[i]), right - targetXs[i], 22.0f,
                                                          right - targetXs[i]);
                if (NewUi::hit(slotX, y, BUTTON_SIZE, BUTTON_SIZE)) {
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
            bool hasVolumePanel = false;
            bool volumeInline = false;
            float volX = 0.0f;
            for (size_t i = 0; i < previewInline.size(); i++) {
                if (previewInline[i] == Tool::Volume && !(dragging && toolDrag.tool == Tool::Volume)) {
                    hasVolumePanel = true;
                    volumeInline = true;
                    volX = right - UiState::motionFrom(hOffsetKey(Tool::Volume), right - targetXs[i], 22.0f,
                                                       right - targetXs[i]);
                    break;
                }
            }
            if (!hasVolumePanel && hasToggle && containsTool(toggleItems, Tool::Volume)) {
                hasVolumePanel = true;
                volumeInline = false;
                volX = toggleX;
            }
            if (hasVolumePanel && !dragging) {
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
                overflowItems = dragging ? folded : toggleItems;
                overflowFrame = NewUi::frameCounter;
            } else {
                overflowItems.clear();
                closeOverflow();
            }
        }
        bool innerBlocked = blocked || volume.dragging || dragging;
        float leftmost = right;
        for (int i = (int) previewInline.size() - 1; i >= 0; i--) {
            Tool tool = previewInline[(size_t) i];
            float targetOff = right - targetXs[(size_t) i];
            float slotX = right - UiState::motionFrom(hOffsetKey(tool), targetOff, 22.0f, targetOff);
            leftmost = std::min(leftmost, slotX);
            if (dragging && tool == toolDrag.tool) {
                UiRender::roundRect(slotX, y, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(0.14f));
                UiRender::outline(slotX, y, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(0.32f));
                continue;
            }
            if (toolHoldReady(tool, DragZone::Inline, false)) {
                UiRender::roundRect(slotX, y, BUTTON_SIZE, BUTTON_SIZE, 8.0f, white(0.14f));
            }
            if (allowPopups && !dragging) {
                beginDragCandidate(tool, DragZone::Inline, false, slotX + BUTTON_SIZE * 0.5f,
                                   y + BUTTON_SIZE * 0.5f, blocked || volume.dragging);
            }
            drawInlineTool(tool, slotX, y, slotX + BUTTON_SIZE, y - 6.0f, innerBlocked);
        }
        if (hasToggle) {
            bool foldDropTarget = dragging && toolDrag.targetZone == DragZone::Fold && !overOverflowBox();
            drawToggleButton(toggleX, y, false, toggleItems, blocked || volume.dragging, dragging, foldDropTarget);
            return toggleX;
        }
        return leftmost;
    }

    bool dragging() {
        return toolDrag.active;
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
        toolDrag.reset();
        closeVolume();
        closeOverflow();
        overflowItems.clear();
    }
}
