#include "ui/imgui/screens/shell/Segments.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <algorithm>
#include <cmath>

namespace Segments {

    namespace {
        constexpr float ICON_ONLY_W = 40.0f;
        constexpr float PAD_X = 12.0f;
        constexpr float TIGHT_PAD_X = 8.0f;

        std::string extraOf(const Item& item) {
            if (!item.detail.empty()) {
                return item.detail;
            }
            return item.count > 0 ? std::to_string(item.count) : std::string();
        }

        float itemWidth(const Item& item, bool iconOnly = false, float padX = PAD_X, bool showExtra = true) {
            if (iconOnly && item.glyph != 0) {
                return ICON_ONLY_W;
            }
            float w = padX * 2.0f + UiFont::width(item.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (item.glyph != 0) {
                w += 20.0f;
            }
            if (showExtra) {
                std::string extra = extraOf(item);
                if (!extra.empty()) {
                    w += 5.0f + UiFont::width(extra, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
            }
            return w;
        }

        void icon(const Item& item, float cx, float cy, uint32_t rest, float focus) {
            UiWidgets::icon(Ui::glyph(item.glyph), cx, cy, UiRender::mix(rest, UiTheme::accentText(), focus), 11.0f);
        }

        std::string slideId(const std::string& owner) {
            return "segments#" + owner + "#slide";
        }
    }

    float width(const std::vector<Item>& items) {
        float total = 4.0f;
        for (const Item& item : items) {
            total += itemWidth(item);
        }
        return total;
    }

    void reset(const std::string& owner) {
        UiState::remove(slideId(owner));
    }

    int draw(const std::string& owner, int current, const std::vector<Item>& items, float x, float y, bool covered,
             float maxWidth, float* drawnWidth, float trailingWidth) {
        if (items.empty()) {
            if (drawnWidth != nullptr) {
                *drawnWidth = 0.0f;
            }
            return current;
        }
        if (trailingWidth > 0.0f && maxWidth > 0.0f) {
            maxWidth = std::max(4.0f, maxWidth - trailingWidth);
        }
        bool compact = maxWidth > 0.0f && width(items) > maxWidth;
        float padX = PAD_X;
        bool showInactiveExtra = true;
        bool showActiveExtra = true;
        std::vector<float> widths(items.size(), 0.0f);
        auto measure = [&]() {
            float total = 4.0f;
            for (size_t i = 0; i < items.size(); i++) {
                bool isCurrent = items[i].id == current;
                bool showExtra = isCurrent ? showActiveExtra : showInactiveExtra;
                widths[i] = itemWidth(items[i], compact && !isCurrent, padX, showExtra);
                total += widths[i];
            }
            return total;
        };
        float total = measure();
        if (maxWidth > 0.0f && total > maxWidth) {
            padX = TIGHT_PAD_X;
            total = measure();
        }
        if (maxWidth > 0.0f && total > maxWidth) {
            showInactiveExtra = false;
            total = measure();
        }
        if (maxWidth > 0.0f && total > maxWidth) {
            showActiveExtra = false;
            total = measure();
        }
        bool scaled = false;
        if (maxWidth > 0.0f && total > maxWidth) {
            scaled = true;
            float budget = std::max(0.0f, maxWidth - 4.0f);
            float sum = total - 4.0f;
            float scale = sum > 0.0f ? budget / sum : 1.0f;
            for (float& w : widths) {
                w = std::floor(w * scale);
            }
        }
        std::vector<float> starts;
        starts.reserve(items.size());
        float cursor = x + 2.0f;
        int index = 0;
        for (size_t i = 0; i < items.size(); i++) {
            starts.push_back(cursor);
            cursor += widths[i];
            if (items[i].id == current) {
                index = (int) i;
            }
        }
        int count = (int) items.size();
        float totalW = cursor + 2.0f - x + trailingWidth;
        if (drawnWidth != nullptr) {
            *drawnWidth = totalW;
        }
        UiRender::roundRect(x, y, totalW, HEIGHT, 8.0f, UiTheme::surfaceRaised());
        float slide = std::clamp(UiState::motion(slideId(owner), (float) index, 16.0f), 0.0f, (float) (count - 1));
        int lower = std::min((int) slide, count - 1);
        int upper = std::min(lower + 1, count - 1);
        float blend = slide - (float) lower;
        float pillX = UiRender::lerp(starts[(size_t) lower], starts[(size_t) upper], blend);
        float pillW = UiRender::lerp(widths[(size_t) lower], widths[(size_t) upper], blend);
        UiRender::roundRect(pillX, y + 2.0f, pillW, HEIGHT - 4.0f, 6.0f, UiTheme::surface());
        UiRender::outline(pillX, y + 2.0f, pillW, HEIGHT - 4.0f, 6.0f, UiTheme::border(UiTheme::outlineSoft()));
        int next = current;
        for (size_t i = 0; i < items.size(); i++) {
            const Item& item = items[i];
            float sx = starts[i];
            float w = widths[i];
            bool hovered = !covered && NewUi::hit(sx, y, w, HEIGHT);
            float focus = 1.0f - std::clamp(std::fabs(slide - (float) i), 0.0f, 1.0f);
            uint32_t rest = hovered ? UiTheme::textSecondary() : UiTheme::textMuted();
            std::string extra = extraOf(item);
            bool iconOnly = compact && item.id != current && item.glyph != 0;
            if (iconOnly) {
                icon(item, sx + w * 0.5f, y + HEIGHT * 0.5f, rest, focus);
                if (hovered) {
                    Page::tooltip(extra.empty() ? item.label : item.label + " (" + extra + ")", sx, y, w, HEIGHT);
                }
            } else {
                bool showExtra = !extra.empty() && (item.id == current ? showActiveExtra : showInactiveExtra);
                float extraW = showExtra ? 5.0f + UiFont::width(extra, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) : 0.0f;
                float tx = sx + padX;
                if (item.glyph != 0) {
                    icon(item, tx + 7.0f, y + HEIGHT * 0.5f, rest, focus);
                    tx += 20.0f;
                }
                float availLabel = std::max(0.0f, sx + w - padX - extraW - tx);
                std::string shown = scaled
                        ? UiFont::fitEnd(item.label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, availLabel)
                        : item.label;
                UiRender::textLine(shown, tx, y, HEIGHT, UiRender::mix(rest, UiTheme::textPrimary(), focus),
                                   UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                if (showExtra) {
                    float cx = tx + UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 5.0f;
                    UiRender::textLine(extra, cx, y, HEIGHT, UiTheme::textFaint(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL, UiWidgets::TEXT_CONTROL);
                }
                if (hovered && (shown != item.label || (!extra.empty() && !showExtra))) {
                    Page::tooltip(extra.empty() ? item.label : item.label + " (" + extra + ")", sx, y, w, HEIGHT);
                }
            }
            if (!covered && item.id != current && NewUi::click(sx, y, w, HEIGHT)) {
                UiSound::request(UiSound::TICK);
                next = item.id;
            }
        }
        return next;
    }
}
