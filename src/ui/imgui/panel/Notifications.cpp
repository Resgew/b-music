#include "Notifications.h"
#include "ui/imgui/panel/Icon.h"
#include "NewUi.h"
#include "UiCommon.h"
#include "UiCursor.h"
#include "UiFont.h"
#include "UiRender.h"
#include "UiTheme.h"
#include "../gl/ShaderUtil.h"
#include "../overlay/UiOverlays.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>

namespace Notifications {

    const Style INFO = {Icon::INFO, UiTheme::TOAST_INFO};
    const Style DONE = {Icon::CHECK, UiTheme::TOAST_DONE};
    const Style FAILED = {Icon::WARNING, UiTheme::TOAST_FAILED};

    namespace {
        constexpr float SCALE = 1.5f;
        constexpr long long ENTER_MS = 380;
        constexpr long long EXIT_MS = 320;
        constexpr long long ROLL_MS = 260;
        constexpr size_t MAX_ITEMS = 20;
        constexpr float HEIGHT = 24.0f;
        constexpr float STEP = 30.0f;
        constexpr float BOTTOM = 16.0f;
        constexpr float MARGIN = 6.0f;
        constexpr float TEXT_SIZE = 10.5f;
        constexpr float LABEL_GAP = 10.0f;
        constexpr float LABEL_PAD = 6.0f;
        constexpr float LABEL_INSET = 4.0f;
        constexpr long long AFTER_MS = 1600;
        constexpr long long COMPACT_HOLD_MS = 2500;
        constexpr long long FOREVER = std::numeric_limits<long long>::max() / 4;
        const char32_t BRAILLE[] = {0x280B, 0x2819, 0x2839, 0x2838, 0x283C, 0x2834, 0x2826, 0x2827, 0x2807, 0x280F};

        struct Item {
            std::string text;
            std::string previous;
            bool rolling = false;
            long long changedAt = 0;
            Style style;
            long long born = 0;
            long long duration = 0;
            float width = 0.0f;
            float shownY = std::numeric_limits<float>::quiet_NaN();
            float shownW = std::numeric_limits<float>::quiet_NaN();
            std::string id;
            bool live = false;
            std::string label;
            std::string after;
            std::function<void()> run;
            float hover = 0.0f;
        };

        std::vector<Item> items;
        long long lastUpdate = 0;
        long long serial = 0;

        long long nowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                    .count();
        }

        std::string spinner(long long now) {
            return Ui::encode(BRAILLE[(now / 80) % (long long) (sizeof(BRAILLE) / sizeof(BRAILLE[0]))]);
        }

        float widthOf(const std::string& text, bool live) {
            float content = UiFont::width(text, UiFont::MONO, TEXT_SIZE);
            if (live) {
                content += UiFont::width(Ui::encode(BRAILLE[0]) + " ", UiFont::MONO, TEXT_SIZE);
            }
            return content + 28.0f + 12.0f;
        }

        float labelWidth(const std::string& label) {
            return UiFont::width(label, UiFont::MONO, TEXT_SIZE) + LABEL_PAD * 2.0f;
        }

        float widthOf(const Item& item) {
            float width = widthOf(item.text, item.live);
            return item.label.empty() ? width : width + LABEL_GAP + labelWidth(item.label) - LABEL_INSET;
        }

        float easeOutExpo(float t) {
            if (t >= 1.0f) {
                return 1.0f;
            }
            if (t <= 0.0f) {
                return 0.0f;
            }
            return 1.0f - (float) std::pow(2.0, -10.0 * t);
        }

        float easeOutCubic(float t) {
            if (t <= 0.0f) {
                return 0.0f;
            }
            if (t >= 1.0f) {
                return 1.0f;
            }
            float inv = 1.0f - t;
            return 1.0f - inv * inv * inv;
        }

        uint32_t withAlpha(uint32_t argb, float a) {
            if (a <= 0.0f) {
                return argb & 0x00FFFFFFu;
            }
            if (a >= 1.0f) {
                return argb;
            }
            uint32_t alpha = (uint32_t) Ui::round(((argb >> 24) & 0xFF) * a);
            return (alpha << 24) | (argb & 0x00FFFFFFu);
        }

        size_t commonPrefix(const std::u32string& a, const std::u32string& b) {
            size_t limit = std::min(a.size(), b.size());
            size_t i = 0;
            while (i < limit && a[i] == b[i]) {
                i++;
            }
            while (i > 0 && a[i - 1] == U'§') {
                i--;
            }
            return i;
        }

        int findById(const std::string& id) {
            for (size_t i = 0; i < items.size(); i++) {
                if (items[i].id == id) {
                    return (int) i;
                }
            }
            return -1;
        }

        void retarget(Item& item, const std::string& old, const std::string& text) {
            long long now = nowMs();
            std::string pending = item.rolling ? item.previous : std::string();
            long long elapsed = now - item.changedAt;
            item.previous = old;
            item.rolling = true;
            if (!(!pending.empty() && elapsed < ROLL_MS && pending == text)) {
                item.changedAt = now;
                return;
            }
            item.changedAt = now - std::max(0LL, ROLL_MS - elapsed);
        }

        Item& push(const Style& style, const std::string& text, long long duration, const std::string& id, bool live) {
            if (items.size() >= MAX_ITEMS) {
                items.erase(items.begin());
            }
            Item item;
            item.text = text;
            item.style = style;
            item.born = nowMs();
            item.duration = duration;
            item.width = widthOf(text, live);
            item.id = id;
            item.live = live;
            items.push_back(item);
            return items.back();
        }

        void drawText(const std::string& text, float x, float y, float alpha) {
            UiRender::textY(text, x, y, HEIGHT, withAlpha(UiTheme::toastText(), alpha), UiFont::MONO, TEXT_SIZE);
        }

        void renderItems(float screenW, float screenH, float inset, bool top, float topInset, float scale, bool compact) {
            long long now = nowMs();
            std::function<void()> chosen;
            long long elapsed = lastUpdate == 0 ? 16 : std::min(100LL, now - lastUpdate);
            lastUpdate = now;
            float yLerp = 1.0f - (float) std::exp(-elapsed * 0.018);
            float wLerp = 1.0f - (float) std::exp(-elapsed * 0.014);
            float maxW = std::max(80.0f, screenW - MARGIN * 2.0f);
            float baseCompactY = std::max(4.0f, (std::min(screenH, 64.0f) - HEIGHT) * 0.5f);
            size_t maxCompactVisible = 1;
            if (compact) {
                float availH = screenH - 4.0f - baseCompactY - HEIGHT;
                size_t fit = availH >= 0.0f ? (size_t) std::floor(availH / STEP) + 1 : 1;
                maxCompactVisible = std::clamp<size_t>(fit, 1, 3);
            }
            size_t visibleIndex = 0;

            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                long long hold = compact && !item.live ? std::min(item.duration, COMPACT_HOLD_MS) : item.duration;
                if (compact && visibleIndex >= maxCompactVisible) {
                    if (std::isnan(item.shownY)) {
                        item.born = now;
                    } else if (!item.live && now - item.born >= ENTER_MS + hold + EXIT_MS) {
                        items.erase(items.begin() + (long long) i);
                        i--;
                    }
                    continue;
                }
                long long age = now - item.born;
                if (!item.live && age >= ENTER_MS + hold + EXIT_MS) {
                    items.erase(items.begin() + (long long) i);
                    i--;
                    continue;
                }
                size_t slot = compact ? visibleIndex : i;
                visibleIndex++;

                float rawW = std::isnan(item.shownW) ? item.width : item.shownW + (item.width - item.shownW) * wLerp;
                item.shownW = rawW;
                float w = compact ? std::min(rawW, maxW) : rawW;
                float drawX;
                float opacity;
                if (item.live) {
                    float t = std::min(1.0f, age / (float) ENTER_MS);
                    drawX = screenW - easeOutExpo(t) * (w + MARGIN);
                    opacity = easeOutCubic(t);
                } else if (age <= ENTER_MS) {
                    float t = age / (float) ENTER_MS;
                    drawX = screenW - easeOutExpo(t) * (w + MARGIN);
                    opacity = easeOutCubic(t);
                } else if (age <= ENTER_MS + hold) {
                    drawX = screenW - w - MARGIN;
                    opacity = 1.0f;
                } else {
                    float t = (age - ENTER_MS - hold) / (float) EXIT_MS;
                    drawX = screenW - w - MARGIN;
                    opacity = 1.0f - easeOutCubic(t);
                }

                float targetY = compact
                        ? baseCompactY + (float) slot * STEP
                        : (top ? topInset + (float) slot * STEP : screenH - BOTTOM - inset - (float) (slot + 1) * STEP);
                float cy = std::isnan(item.shownY) ? targetY : item.shownY + (targetY - item.shownY) * yLerp;
                item.shownY = cy;
                if (opacity > 0.05f) {
                    UiOverlays::mark(drawX * scale, cy * scale, w * scale, HEIGHT * scale);
                }

                int blurAlpha = Ui::round(opacity * 255.0f);
                if (blurAlpha > 0) {
                    ShaderUtil::queueBlur(UiRender::transformX(drawX), UiRender::transformY(cy),
                                          UiRender::transformW(w), UiRender::transformW(HEIGHT),
                                          UiRender::transformW(5.0f), 10.0f, ((uint32_t) blurAlpha << 24) | 0xFFFFFFu,
                                          0xF, 6.0f);
                    ShaderUtil::flushBlur();
                }
                UiRender::roundRect(drawX, cy, w, HEIGHT, 5.0f, withAlpha(UiTheme::toastFill(), opacity));
                if (NewUi::overlayGlass) {
                    UiRender::outline(drawX, cy, w, HEIGHT, 5.0f, withAlpha(0x14FFFFFFu, opacity), 0xF, 0.5f);
                }
                UiRender::textY(Ui::encode((char32_t) item.style.icon), drawX + 10.0f, cy, HEIGHT,
                                withAlpha(UiTheme::token((UiTheme::Token) item.style.tone), opacity), UiFont::ICON,
                                10.0f);

                float textX = drawX + 28.0f;
                if (item.live) {
                    std::string frame = spinner(now);
                    drawText(frame, textX, cy, opacity);
                    textX += UiFont::width(frame + " ", UiFont::MONO, TEXT_SIZE);
                }

                float rightReserve = item.label.empty() ? 10.0f : labelWidth(item.label) + 14.0f;
                float textAvail = std::max(0.0f, drawX + w - rightReserve - textX);
                std::string shownText =
                        compact ? UiFont::fitEnd(item.text, UiFont::MONO, TEXT_SIZE, textAvail) : item.text;

                UiRender::scissor(drawX, cy, std::max(0.0f, w - 6.0f), HEIGHT);
                long long sinceChange = now - item.changedAt;
                if (item.rolling && sinceChange >= ROLL_MS) {
                    item.rolling = false;
                    item.previous.clear();
                }
                if (!item.rolling || compact) {
                    drawText(shownText, textX, cy, opacity);
                } else {
                    float t = easeOutCubic(sinceChange / (float) ROLL_MS);
                    std::u32string previous = Ui::decode(item.previous);
                    std::u32string current = Ui::decode(item.text);
                    size_t shared = commonPrefix(previous, current);
                    std::string stable = Ui::encode(current.substr(0, shared));
                    if (!stable.empty()) {
                        drawText(stable, textX, cy, opacity);
                    }
                    float tailX = textX + UiFont::width(stable, UiFont::MONO, TEXT_SIZE);
                    std::string oldTail = Ui::encode(previous.substr(std::min(shared, previous.size())));
                    std::string newTail = Ui::encode(current.substr(shared));
                    if (!oldTail.empty()) {
                        drawText(oldTail, tailX, cy - t * 6.5f, opacity * (1.0f - t));
                    }
                    if (!newTail.empty()) {
                        drawText(newTail, tailX, cy + (1.0f - t) * 6.5f, opacity * t);
                    }
                }
                if (!item.label.empty()) {
                    float pillW = labelWidth(item.label);
                    float pillX = drawX + w - 8.0f - pillW;
                    float pillY = cy + LABEL_INSET;
                    float pillH = HEIGHT - LABEL_INSET * 2.0f;
                    bool usable = opacity > 0.6f && age <= ENTER_MS + hold;
                    bool hovered = usable && NewUi::hit(pillX * scale, pillY * scale, pillW * scale, pillH * scale);
                    item.hover += ((hovered ? 1.0f : 0.0f) - item.hover) * wLerp;
                    UiRender::roundRect(pillX, pillY, pillW, pillH, 4.0f,
                                        withAlpha(UiTheme::toastText(), opacity * (0.16f + 0.14f * item.hover)));
                    drawText(item.label, pillX + LABEL_PAD, cy, opacity);
                    if (hovered) {
                        UiCursor::hand();
                    }
                    if (usable && NewUi::click(pillX * scale, pillY * scale, pillW * scale, pillH * scale)) {
                        chosen = std::move(item.run);
                        item.run = nullptr;
                        item.label.clear();
                        if (!item.after.empty()) {
                            retarget(item, item.text, item.after);
                            item.text = item.after;
                            item.style = DONE;
                        }
                        item.width = widthOf(item);
                        item.born = now - ENTER_MS;
                        item.duration = AFTER_MS;
                    }
                }
                UiRender::unscissor();
            }
            if (chosen) {
                chosen();
            }
        }
    }

    void add(const Style& style, const std::string& text, long long durationMs) {
        push(style, text, durationMs, std::string(), false);
    }

    void offer(const Style& style, const std::string& text, const std::string& label, const std::string& after,
               std::function<void()> run, long long durationMs) {
        Item& item = push(style, text, durationMs, std::string(), false);
        item.label = label;
        item.after = after;
        item.run = std::move(run);
        item.width = widthOf(item);
    }

    void keyed(const std::string& key, const Style& style, const std::string& text, long long durationMs) {
        int existing = findById(key);
        if (existing >= 0) {
            Item& item = items[existing];
            if (item.text != text) {
                retarget(item, item.text, text);
            }
            item.text = text;
            item.style = style;
            item.width = widthOf(text, false);
            item.born = nowMs() - ENTER_MS;
            item.duration = durationMs;
            return;
        }
        push(style, text, durationMs, key, false);
    }

    std::string live(const Style& style, const std::string& text) {
        std::string id = "live_" + std::to_string(++serial);
        push(style, text, FOREVER, id, true);
        return id;
    }

    void update(const std::string& id, const std::string& text) {
        int index = findById(id);
        if (index < 0) {
            return;
        }
        Item& item = items[index];
        if (item.text == text) {
            return;
        }
        retarget(item, item.text, text);
        item.text = text;
        item.width = widthOf(text, item.live);
    }

    void finish(const std::string& id, const std::string& text, long long durationMs) {
        int index = findById(id);
        if (index < 0) {
            return;
        }
        finish(id, items[index].style, text, durationMs);
    }

    void finish(const std::string& id, const Style& style, const std::string& text, long long durationMs) {
        int index = findById(id);
        if (index < 0) {
            return;
        }
        Item& item = items[index];
        if (item.text != text) {
            retarget(item, item.text, text);
        }
        item.text = text;
        item.style = style;
        item.width = widthOf(text, false);
        item.born = nowMs() - ENTER_MS;
        item.duration = durationMs;
        item.id.clear();
        item.live = false;
    }

    void render(float layoutW, float layoutH, float bottomInset, bool top, float topInset) {
        if (items.empty()) {
            lastUpdate = 0;
            return;
        }
        float savedUiScale = UiRender::uiScale;
        float savedScaleFactor = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        float savedOffsetX = UiRender::offsetX;
        float savedOffsetY = UiRender::offsetY;
        float savedAlphaMul = UiRender::alphaMul;
        UiRender::uiScale = savedUiScale * SCALE;
        UiRender::scaleFactor = 1.0f;
        UiRender::pivotX = 0.0f;
        UiRender::pivotY = 0.0f;
        UiRender::offsetX = 0.0f;
        UiRender::offsetY = 0.0f;
        UiRender::alphaMul = 1.0f;
        renderItems(layoutW / SCALE, layoutH / SCALE, bottomInset / SCALE, top, topInset / SCALE, SCALE, false);
        UiRender::uiScale = savedUiScale;
        UiRender::scaleFactor = savedScaleFactor;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
        UiRender::offsetX = savedOffsetX;
        UiRender::offsetY = savedOffsetY;
        UiRender::alphaMul = savedAlphaMul;
    }

    void renderCompact(float layoutW, float layoutH) {
        if (items.empty()) {
            lastUpdate = 0;
            return;
        }
        float savedUiScale = UiRender::uiScale;
        float savedScaleFactor = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        float savedOffsetX = UiRender::offsetX;
        float savedOffsetY = UiRender::offsetY;
        float savedAlphaMul = UiRender::alphaMul;
        UiRender::scaleFactor = 1.0f;
        UiRender::pivotX = 0.0f;
        UiRender::pivotY = 0.0f;
        UiRender::offsetX = 0.0f;
        UiRender::offsetY = 0.0f;
        UiRender::alphaMul = 1.0f;
        renderItems(layoutW, layoutH, 0.0f, false, 0.0f, 1.0f, true);
        UiRender::uiScale = savedUiScale;
        UiRender::scaleFactor = savedScaleFactor;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
        UiRender::offsetX = savedOffsetX;
        UiRender::offsetY = savedOffsetY;
        UiRender::alphaMul = savedAlphaMul;
    }

    float clearance() {
        return (BOTTOM + STEP) * SCALE;
    }

    float insetAbove(float layoutH, float top) {
        return std::max(0.0f, layoutH - (BOTTOM + STEP - HEIGHT) * SCALE - top + 8.0f);
    }

    bool active() {
        return !items.empty();
    }
}
