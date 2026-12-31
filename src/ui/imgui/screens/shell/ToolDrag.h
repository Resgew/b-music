#pragma once

#include "ui/imgui/overlay/Overlay.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ToolDrag {

    enum class Zone { None, Inline, Fold };

    constexpr double HOLD_TIME = 0.22;
    constexpr float START_DIST = 6.0f;
    constexpr float SLOP_BEFORE_HOLD = 10.0f;
    constexpr double FOLD_HOVER_OPEN_DELAY = 0.18;
    constexpr float OVERFLOW_HOVER_MARGIN = 10.0f;

    template <typename Tool>
    struct State {
        bool pending = false;
        bool active = false;
        bool vertical = false;
        long long pressSerial = 0;
        Tool tool{};
        Zone source = Zone::None;
        double pressTime = 0.0;
        float pressX = 0.0f;
        float pressY = 0.0f;
        float grabX = 0.0f;
        float grabY = 0.0f;
        Zone targetZone = Zone::None;
        int targetIndex = 0;
        bool autoOpenedOverflow = false;
        double hoverFoldSince = -1.0;
        long long frame = -1;

        void reset() {
            *this = {};
        }

        bool holdReady(Tool target, Zone src, bool vert = false) const {
            return pending && !active && tool == target && source == src && vertical == vert &&
                    ImGui::GetTime() - pressTime >= HOLD_TIME;
        }
    };

    class GhostHost {
    public:
        explicit GhostHost(void (*paint)()) : layer(paint) {}

        void ensureRegistered() {
            if (!registered) {
                registered = true;
                UiOverlays::addLayer(&layer);
            }
        }

    private:
        class Layer final : public Overlay {
        public:
            explicit Layer(void (*paint)()) : paint(paint) {}

            bool isOpen() override {
                return false;
            }

            void release() override {}

            void draw() override {
                if (paint != nullptr) {
                    paint();
                }
            }

        private:
            void (*paint)();
        };

        Layer layer;
        bool registered = false;
    };

    template <typename Tool>
    bool beginCandidate(State<Tool>& state, bool disabled, bool blocked, bool hit, Tool tool, Zone source,
                        bool vertical, float centerX, float centerY) {
        if (disabled || blocked || !hit || state.active || NewUi::touchDown() || !NewUi::pendingClick ||
            !NewUi::mouseDown || NewUi::clickConsumed) {
            return false;
        }
        state.reset();
        state.pending = true;
        state.vertical = vertical;
        state.pressSerial = NewUi::pressSerial;
        state.tool = tool;
        state.source = source;
        state.pressTime = ImGui::GetTime();
        state.pressX = NewUi::mouseX;
        state.pressY = NewUi::mouseY;
        state.grabX = NewUi::mouseX - centerX;
        state.grabY = NewUi::mouseY - centerY;
        state.frame = NewUi::frameCounter;
        return true;
    }

    template <typename Tool, typename OnCancel, typename OnActivate>
    void update(State<Tool>& state, bool disabled, bool blocked, bool pendingValid, bool activeValid, bool vertical,
                float startDist, float slopBeforeHold, OnCancel&& onCancel, OnActivate&& onActivate) {
        if (disabled) {
            if (state.pending || state.active) {
                onCancel();
            }
            return;
        }
        if ((state.pending || state.active) && state.vertical != vertical) {
            onCancel();
            return;
        }
        if (state.pending && !state.active) {
            if (state.pressSerial != NewUi::pressSerial || blocked || !pendingValid || ImGui::GetIO().AppFocusLost ||
                !ImGui::IsMousePosValid() || !NewUi::mouseDown) {
                state.reset();
                return;
            }
            double elapsed = ImGui::GetTime() - state.pressTime;
            float dist = std::hypot(NewUi::mouseX - state.pressX, NewUi::mouseY - state.pressY);
            if (elapsed < HOLD_TIME) {
                if (dist > slopBeforeHold) {
                    state.reset();
                } else {
                    UiState::keepAnimating();
                }
                return;
            }
            UiState::keepAnimating();
            if (dist >= startDist) {
                state.active = true;
                state.targetZone = state.source;
                state.hoverFoldSince = -1.0;
                state.frame = NewUi::frameCounter;
                NewUi::cancelClick();
                onActivate();
                UiSound::request(UiSound::PRESS);
            }
            return;
        }
        if (!state.active) {
            return;
        }
        if (NewUi::takeEscape() || !activeValid || ImGui::GetIO().AppFocusLost || !ImGui::IsMousePosValid()) {
            onCancel();
            return;
        }
        state.frame = NewUi::frameCounter;
        NewUi::rightClick = false;
        UiState::keepLive();
        UiCursor::hand();
    }

    template <typename Tool>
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

    inline bool overBox(bool opened, float rectX, float rectY, float rectW, float rectH) {
        return opened && NewUi::mouseX >= rectX - OVERFLOW_HOVER_MARGIN &&
                NewUi::mouseX <= rectX + rectW + OVERFLOW_HOVER_MARGIN &&
                NewUi::mouseY >= rectY - OVERFLOW_HOVER_MARGIN &&
                NewUi::mouseY <= rectY + rectH + OVERFLOW_HOVER_MARGIN;
    }

    inline int overflowDropIndex(int itemCount, bool vertical, float rectX, float rectY, float pad, float cellW,
                                 float cellH, float gap) {
        int slots = itemCount + 1;
        int cols = vertical ? (slots <= 4 ? 1 : 2) : (slots <= 4 ? slots : std::min(4, (slots + 1) / 2));
        int rows = (slots + cols - 1) / cols;
        float stepX = cellW + gap;
        float stepY = cellH + gap;
        int col = std::clamp(
                (int) std::floor((NewUi::mouseX - (rectX + pad)) / stepX + (vertical ? 0.0f : 0.5f)), 0, cols - 1);
        int row = std::clamp(
                (int) std::floor((NewUi::mouseY - (rectY + pad)) / stepY + (vertical ? 0.5f : 0.0f)), 0, rows - 1);
        return std::clamp(row * cols + col, 0, itemCount);
    }
}
