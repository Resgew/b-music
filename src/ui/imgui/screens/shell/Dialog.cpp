#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Dialog {

    namespace {
        constexpr float RADIUS = 12.0f;
        constexpr float TITLE_SIZE = 15.0f;
        constexpr float TITLE_Y = 15.0f;
        constexpr float TITLE_H = 24.0f;
        constexpr float CLOSE_BOX = 28.0f;
        constexpr float CLOSE_INSET = 14.0f;
        constexpr float GROW_SPEED = 20.0f;
        constexpr float DIM = 0.45f;
        constexpr float OPEN_SPEED = 14.0f;
        constexpr float CLOSE_SPEED = 20.0f;
        constexpr float GONE = 0.02f;
        constexpr float SMALLEST = 0.95f;
        const char* const MOTION = "dialog#open";

        void paint();

        class DialogOverlay final : public Overlay {
        public:
            std::string owner;
            float width = 0.0f;
            float height = 0.0f;
            float top = 0.0f;
            float wanted = 0.0f;
            bool painting = false;
            Body body;
            std::function<void()> closed;
            Body fading;
            float fadeWidth = 0.0f;
            float fadeHeight = 0.0f;
            std::function<void()> faded;

            bool isOpen() override {
                return !owner.empty();
            }

            void release() override {
                if (owner.empty()) {
                    return;
                }
                fading = std::move(body);
                fadeWidth = width;
                fadeHeight = height;
                faded = std::move(closed);
                body = nullptr;
                closed = nullptr;
                owner.clear();
            }

            void settle() {
                std::function<void()> done = std::move(faded);
                faded = nullptr;
                fading = nullptr;
                if (done) {
                    done();
                }
            }

            void draw() override {
                paint();
            }

            bool bounded() override {
                return true;
            }
        };

        DialogOverlay layer;

        void paint() {
            bool closing = layer.owner.empty();
            if (closing ? !layer.fading : !layer.body) {
                return;
            }
            bool covered = !closing && UiOverlays::top() != &layer;
            if (covered && NewUi::pendingClick && !NewUi::clickConsumed &&
                !UiOverlays::blocks(NewUi::mouseX, NewUi::mouseY)) {
                UiOverlays::closeAbove(&layer);
                NewUi::clickConsumed = true;
            }
            float open = closing ? UiState::motion(MOTION, 0.0f, CLOSE_SPEED)
                                 : UiState::motionFrom(MOTION, 1.0f, OPEN_SPEED, 0.0f);
            if (closing && open < GONE) {
                UiState::remove(MOTION);
                layer.settle();
                return;
            }
            float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
            float windowW = MainWindow::width();
            float windowH = MainWindow::height();
            if (!closing && layer.wanted > 0.0f && std::fabs(layer.wanted - layer.height) > 0.25f) {
                layer.height = open < 0.6f ? layer.wanted : UiRender::approach(layer.height, layer.wanted, GROW_SPEED);
                if (std::fabs(layer.wanted - layer.height) <= 0.25f) {
                    layer.height = layer.wanted;
                }
                UiState::keepAnimating();
            }
            float w = closing ? layer.fadeWidth : layer.width;
            float h = closing ? layer.fadeHeight : layer.height;
            float x = std::round((windowW - w) * 0.5f);
            float y = std::round((windowH - h) * 0.5f);

            float savedAlpha = UiRender::alphaMul;
            float savedScale = UiRender::scaleFactor;
            float savedPivotX = UiRender::pivotX;
            float savedPivotY = UiRender::pivotY;
            UiRender::alphaMul = savedAlpha * open;
            UiRender::roundRect(0.0f, 0.0f, windowW, windowH, MainWindow::cornerRadius, UiTheme::scrim());
            NewUi::markOverlayUnion(0.0f, 0.0f, windowW, windowH);
            NewUi::markAbove(0.0f, 0.0f, windowW, windowH);
            UiRender::scaleFactor = savedScale * UiRender::lerp(SMALLEST, 1.0f, eased);
            UiRender::pivotX = (x + w * 0.5f) * UiRender::uiScale;
            UiRender::pivotY = (y + h * 0.5f) * UiRender::uiScale;
            UiRender::alphaMul = savedAlpha * UiRender::panelFade(open);
            UiRender::shadow(x, y, w, h, RADIUS, 14.0f, 6.0f, UiTheme::shadow());
            UiWidgets::overlayPanel(x, y, w, h, RADIUS, UiTheme::surface(), 0xF, ThemePaintSpec::DIALOG);
            UiRender::alphaMul = savedAlpha * UiRender::contentFade(open);
            if (closing) {
                Body body = layer.fading;
                bool clicked = NewUi::pendingClick;
                bool released = NewUi::pendingRelease;
                NewUi::pendingClick = false;
                NewUi::pendingRelease = false;
                body(x, y, w, h);
                NewUi::pendingClick = clicked;
                NewUi::pendingRelease = released;
            } else {
                Body body = layer.body;
                layer.top = y;
                layer.painting = true;
                body(x, y, w, h);
                layer.painting = false;
            }
            UiRender::alphaMul = savedAlpha;
            UiRender::scaleFactor = savedScale;
            UiRender::pivotX = savedPivotX;
            UiRender::pivotY = savedPivotY;

            if (layer.owner.empty()) {
                return;
            }
            bool inside = NewUi::rawHit(x, y, w, h) || NewUi::pressedIn(x, y, w, h);
            if (NewUi::click(0.0f, 0.0f, windowW, windowH) && !inside) {
                close();
            } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                if (SongSelection::active(SongSelection::Surface::Recognition) && SongSelection::escape()) {
                    return;
                }
                if (covered) {
                    UiOverlays::closeAbove(&layer);
                } else {
                    close();
                }
            }
        }
    }

    void open(const std::string& id, float width, float height, Body body, std::function<void()> closed) {
        if (MiniPlayer::active()) {
            MiniPlayer::leave();
        }
        UiOverlays::addLayerBefore(&layer, UiOverlays::sub);
        NewUi::closeAllOverlays();
        layer.settle();
        UiOverlays::openOn(nullptr, &layer);
        layer.owner = id;
        layer.width = width;
        layer.height = height;
        layer.wanted = 0.0f;
        layer.body = std::move(body);
        layer.closed = std::move(closed);
        UiState::remove(MOTION);
    }

    bool header(const std::string& id, const std::string& title, float x, float y, float w) {
        float closeX = x + w - CLOSE_INSET - CLOSE_BOX;
        std::string shown = UiFont::fitEnd(title, UiFont::BOLD, TITLE_SIZE, std::max(0.0f, closeX - x - PAD - 8.0f));
        UiRender::textLine(shown, x + PAD, y + TITLE_Y, TITLE_H, UiTheme::textPrimary(), UiFont::BOLD, TITLE_SIZE);
        if (Page::iconButton(id + "#close", Icon::CLOSE, "关闭", closeX, y + TITLE_Y + (TITLE_H - CLOSE_BOX) * 0.5f)) {
            close();
            return true;
        }
        return false;
    }

    float buttonWidth(const std::string& text, int glyph) {
        return std::max(64.0f, Page::buttonWidth(text, glyph) + 8.0f);
    }

    bool button(const std::string& id, const std::string& text, float x, float y, float w, bool primary, bool blocked,
                bool busy, int glyph) {
        float savedAlpha = UiRender::alphaMul;
        if (blocked && !busy) {
            UiRender::alphaMul = savedAlpha * DIM;
        }
        bool pressed = Page::button(id, text, x, y, w, primary, blocked, glyph, BUTTON_H, busy);
        UiRender::alphaMul = savedAlpha;
        return pressed;
    }

    float footerTop(float y, float h) {
        return y + h - PAD - BUTTON_H;
    }

    int footer(float x, float y, float w, float h, std::initializer_list<Action> actions) {
        float right = x + w - PAD;
        float top = footerTop(y, h);
        float total = 0.0f;
        for (const Action& action : actions) {
            total += buttonWidth(action.text) + (total > 0.0f ? BUTTON_GAP : 0.0f);
        }
        float cursor = right - total;
        int index = 0;
        int pressed = -1;
        for (const Action& action : actions) {
            float bw = buttonWidth(action.text);
            if (button(action.id, action.text, cursor, top, bw, action.primary, action.blocked, action.busy)) {
                pressed = index;
            }
            cursor += bw + BUTTON_GAP;
            index++;
        }
        return pressed;
    }

    void note(const std::string& text, float x, float y, float w, bool problem) {
        if (text.empty()) {
            return;
        }
        std::string line = UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, w);
        UiRender::textY(line, x, y, NOTE_H, problem ? UiTheme::danger() : UiTheme::textMuted(), UiFont::MEDIUM,
                        UiWidgets::TEXT_SMALL);
    }

    void label(const std::string& text, float x, float y) {
        UiRender::textY(text, x, y, LABEL_H, UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
    }

    void fit(float bottom, bool footer) {
        if (layer.owner.empty() || !layer.painting) {
            return;
        }
        layer.wanted = std::round(bottom - layer.top + (footer ? GAP + FOOTER : PAD));
    }

    void close() {
        UiOverlays::close(&layer);
        layer.release();
    }

    void resize(const std::string& id, float width, float height) {
        if (!layer.owner.empty() && layer.owner == id) {
            layer.width = width;
            layer.height = height;
            layer.wanted = 0.0f;
        }
    }

    bool isOpen(const std::string& id) {
        return !layer.owner.empty() && layer.owner == id;
    }

    bool active() {
        return !layer.owner.empty();
    }

    void closeAbove() {
        UiOverlays::closeAbove(&layer);
    }
}
