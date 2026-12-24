#include "ui/imgui/screens/player/VolumeControl.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/screens/shell/Page.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace VolumeControl {

    namespace {
        constexpr float GAP = 8.0f;
        constexpr float MARGIN = 6.0f;

        void setLevel(float value) {
            Player::setVolume(value);
            if (Player::muted()) {
                Player::setMuted(false);
            }
        }

        std::pair<float, float> panelTipPosition(float x, float y, float width) {
            if (x - GAP - width >= MARGIN) {
                return {x - GAP - width, y};
            }
            if (x + Panel::WIDTH + GAP + width <= NewUi::limitX() - MARGIN) {
                return {x + Panel::WIDTH + GAP, y};
            }
            return {x + (Panel::WIDTH - width) * 0.5f, y - GAP - Panel::HEIGHT};
        }
    }

    float level() {
        return Player::muted() ? 0.0f : Player::volume();
    }

    std::string hint() {
        return std::to_string((int) std::lround(level() * 100.0f)) + "%";
    }

    bool nudge(float steps) {
        if (steps == 0.0f) {
            return false;
        }
        setLevel(level() + steps * 0.05f);
        Player::remember();
        return true;
    }

    void finishDrag(bool& dragging) {
        if (dragging) {
            dragging = false;
            Player::remember();
        }
    }

    void drag(bool& dragging, float value, bool blocked) {
        if (!dragging) {
            return;
        }
        if (!blocked && (NewUi::mouseDown || NewUi::pendingRelease) && ImGui::IsMousePosValid()) {
            setLevel(value);
        }
        if (blocked || !NewUi::mouseDown) {
            finishDrag(dragging);
        }
    }

    void tip(float x, float y, float w, float h, float alpha, bool dragging) {
        std::string text = hint();
        auto [tx, ty] = Page::tooltipPosition(text, x, y, w, h);
        NewUi::showValueTip({std::move(text), tx, ty, UiRender::alphaMul * alpha, dragging});
    }

    void Panel::close() {
        open = false;
        finishDrag(dragging);
    }

    bool Panel::covers(float x, float y) const {
        if (!open) {
            return false;
        }
        float w, h;
        NewUi::tooltipSize(hint(), w, h);
        auto [tx, ty] = panelTipPosition(x, y, w);
        float left = std::min(x, tx);
        return NewUi::rawHit(left, ty, std::max(x + WIDTH, tx + w) - left, y + HEIGHT - ty);
    }

    void Panel::draw(float x, float y, bool overButton, bool blocked) {
        constexpr float PAD = 16.0f;
        constexpr float TRACK = 4.0f;
        constexpr float TRACK_W = WIDTH - PAD * 2.0f;
        if (!dragging && NewUi::pendingClick && !overButton && !NewUi::rawHit(x, y, WIDTH, HEIGHT)) {
            open = false;
        }
        alpha = UiState::motion(id, open ? 1.0f : 0.0f, 16.0f);
        if (alpha < 0.01f) {
            finishDrag(dragging);
            return;
        }
        bool glass = style == Style::Glass;
        bool live = !blocked && open;
        bool hovered = live && NewUi::hit(x, y, WIDTH, HEIGHT);
        if (live && (hovered || overButton) && !dragging) {
            nudge(NewUi::wheel());
        }
        float offset = glass ? 0.0f : (1.0f - alpha) * 8.0f;
        if (live && NewUi::press(x, y, WIDTH, HEIGHT)) {
            dragOffset = offset;
            dragging = true;
        }
        x += dragging ? dragOffset : offset;
        y += glass ? (1.0f - alpha) * 6.0f : 0.0f;
        drag(dragging, (NewUi::mouseX - x - PAD) / TRACK_W, !live);
        bool active = hovered || dragging || (live && overButton);
        if (active) {
            UiCursor::hand();
        }
        float saved = UiRender::alphaMul;
        float opacity = saved * alpha;
        auto white = [](int a) { return UiRender::color(255, 255, 255, a); };
        NewUi::TooltipColors colors{white(36), white(235)};
        if (!blocked) {
            std::string key = id + "#tip";
            float fade = UiState::motion(key, active ? 1.0f : 0.0f, 16.0f);
            if (fade > opacity) {
                fade = opacity;
                UiState::put(key, fade);
            }
            if (fade >= 0.01f) {
                std::string text = hint();
                float w, h;
                NewUi::tooltipSize(text, w, h);
                auto [tx, ty] = panelTipPosition(x, y, w);
                NewUi::ValueTip value{std::move(text), tx, ty, fade, dragging, HEIGHT};
                if (!glass) {
                    value.colors = colors;
                }
                NewUi::showValueTip(std::move(value));
            }
        }
        UiRender::alphaMul = opacity;
        if (glass) {
            UiRender::blur(x, y, WIDTH, HEIGHT, HEIGHT * 0.5f, 16.0f, true);
            UiRender::roundRect(x, y, WIDTH, HEIGHT, HEIGHT * 0.5f, UiRender::color(0, 0, 0, 77));
            UiRender::outline(x, y, WIDTH, HEIGHT, HEIGHT * 0.5f, white(20), 0xF, 0.5f);
        } else {
            UiRender::roundRect(x, y, WIDTH, HEIGHT, HEIGHT * 0.5f, colors.fill);
        }
        float top = y + (HEIGHT - TRACK) * 0.5f;
        UiRender::roundRect(x + PAD, top, TRACK_W, TRACK, TRACK * 0.5f, white(56));
        float value = level();
        if (value > 0.0f) {
            UiRender::roundRect(x + PAD, top, std::max(TRACK, TRACK_W * value), TRACK, TRACK * 0.5f, colors.ink);
        }
        UiRender::alphaMul = saved;
    }
}
