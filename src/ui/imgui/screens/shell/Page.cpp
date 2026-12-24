#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/gl/ShaderUtil.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "ui/imgui/screens/theme/ThemeEffects.h"
#include "ui/imgui/screens/theme/ThemePaint.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/widget/IconButtonWidget.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Page {

    namespace {
        constexpr float BADGE_PAD = 5.0f;
        constexpr float PLATE_PAD = 7.0f;
        constexpr float PLATE_GAP = 3.0f;
        constexpr float PLATE_H = 16.0f;
        constexpr float CROWN_PAD = 6.5f;
        constexpr float CROWN_SIZE = 12.8f;
        constexpr float CROWN_STROKE = 1.1f;
        constexpr float CROWN_INK = 22.0f / 24.0f;
        constexpr float CROWN_GAP = 3.5f;
        constexpr float CROWN_TEXT = 10.0f;
        float occluder[4] = {0.0f, 0.0f, 0.0f, 0.0f};

        float badgeSize(bool compact) {
            return compact ? UiWidgets::TEXT_CAPTION : UiWidgets::TEXT_SMALL;
        }

        float crownSize() {
            float k = UiRender::uiScale * UiRender::pixelScale();
            float plate = std::round(PLATE_H * k);
            return (plate - 2.0f * std::round((plate - CROWN_SIZE * k) * 0.5f)) / k;
        }

        float crownContent(const std::string& level) {
            float levelW = level.empty() ? 0.0f : CROWN_GAP + UiFont::width(level, UiFont::STRONG, CROWN_TEXT);
            return crownSize() * CROWN_INK + levelW;
        }
    }

    namespace {
        struct ScrollState {
            float target = 0.0f;
            float shown = 0.0f;
        };

        std::unordered_map<std::string, ScrollState> scrolls;
        std::unordered_set<std::string> touched;
        std::unordered_set<std::string> previous;
        std::string scrollPrefix;

        std::string scrollKey(const std::string& id) {
            return scrollPrefix + id;
        }

        bool clipping = false;
        float clipTop = 0.0f;
        float clipBottom = 0.0f;

        constexpr double REVEAL_HOLD = 0.6;
        constexpr double REVEAL_FADE = 1.0;
        std::string revealText;
        double revealAt = 0.0;
        bool revealScrolled = false;
        bool scrollActive = false;
        std::string activeId;
        float activeTop = 0.0f;
        float activeBottom = 0.0f;
        float activeOffset = 0.0f;
        float activeMax = 0.0f;
        float cardTop = 0.0f;
        float cardBottom = 0.0f;
        std::vector<std::string>* collected = nullptr;

        float currentLeft = -1.0f;
    }

    float top() {
        return MainWindow::contentTop() + 10.0f;
    }

    float left() {
        return MainWindow::sidebarWidth() + GUTTER;
    }

    float right() {
        return MainWindow::width() - RIGHT_MARGIN;
    }

    float width() {
        return right() - left();
    }

    float controlRight() {
        return right() - 12.0f;
    }

    Column::Column(float left) : saved(currentLeft) {
        currentLeft = left;
    }

    Column::~Column() {
        currentLeft = saved;
    }

    float columnLeft() {
        return currentLeft >= 0.0f ? currentLeft : left();
    }

    float columnWidth() {
        return right() - columnLeft();
    }

    bool shown(float y, float h) {
        return collected != nullptr || !clipping || (y + h >= clipTop && y <= clipBottom);
    }

    void centredText(const std::string& text, float cx, float y, float h, uint32_t color, float size) {
        float w = UiFont::width(text, UiFont::MEDIUM, size);
        UiRender::textY(text, cx - w * 0.5f, y, h, color, UiFont::MEDIUM, size);
    }

    int rowCorners(int index, int count) {
        return (index == 0 ? 1 | 2 : 0) | (index == count - 1 ? 4 | 8 : 0);
    }

    void title(const std::string& text, float x, float y) {
        UiRender::textY(text, x, y, 24.0f, UiTheme::textPrimary(), UiFont::MEDIUM, TITLE_SIZE);
    }

    void caption(const std::string& text, float y) {
        UiRender::textY(text, columnLeft() + 2.0f, y + 2.0f, 16.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                        UiWidgets::TEXT_SMALL);
    }

    void card(float x, float y, float w, float h) {
        cardTop = y;
        cardBottom = y + h;
        ThemePaint::fill(ThemePaintSpec::CARD, x, y, w, h, CARD_RADIUS, 0xF, UiTheme::surface());
        UiRender::outline(x, y, w, h, CARD_RADIUS, UiTheme::border(UiTheme::outlineSoft()));
    }

    void listCard(float x, float y, float w, float rowHeight, int rows) {
        card(x, y, w, rows * rowHeight);
        for (int i = 1; i < rows; i++) {
            UiRender::hLine(x + 14.0f, x + w - 14.0f, y + i * rowHeight, UiTheme::rowDivider(UiTheme::outlineSoft()));
        }
    }

    void card(float y, int rows) {
        listCard(columnLeft(), y, columnWidth(), ROW_H, rows);
    }

    void reveal(const std::string& text) {
        revealText = text;
        revealAt = ImGui::GetTime();
        revealScrolled = false;
    }

    void collect(std::vector<std::string>* sink) {
        collected = sink;
    }

    bool revealRow(const std::string& text, float y) {
        if (collected != nullptr) {
            collected->push_back(text);
            return true;
        }
        if (!revealText.empty() && text == revealText) {
            if (!revealScrolled && scrollActive) {
                revealScrolled = true;
                float view = activeBottom - activeTop;
                scrolls[activeId].target =
                        UiRender::clamp(activeOffset + y - activeTop - (view - ROW_H) * 0.4f, 0.0f, activeMax);
            }
            double elapsed = ImGui::GetTime() - revealAt;
            float amount = elapsed < REVEAL_HOLD ? 1.0f : 1.0f - (float) ((elapsed - REVEAL_HOLD) / REVEAL_FADE);
            if (amount <= 0.0f) {
                revealText.clear();
            } else {
                UiState::keepAnimating();
                uint32_t alpha = (uint32_t) Ui::round(56.0f * amount);
                int corners = (std::fabs(y - cardTop) < 0.5f ? 1 | 2 : 0) |
                        (std::fabs(y + ROW_H - cardBottom) < 0.5f ? 4 | 8 : 0);
                UiRender::roundRect(columnLeft(), y, columnWidth(), ROW_H, CARD_RADIUS,
                                    (UiTheme::accent() & 0x00FFFFFFu) | (alpha << 24), corners);
            }
        }
        return false;
    }

    float labelX() {
        return columnLeft() + 16.0f;
    }

    void label(const std::string& text, float y, float maxWidth, bool blocked) {
        if (revealRow(text, y)) {
            return;
        }
        float x = labelX();
        if (maxWidth >= 0.0f && UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) > maxWidth) {
            std::string shown = UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, maxWidth);
            UiRender::textY(shown, x, y, ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (!blocked && NewUi::hit(x, y, maxWidth, ROW_H)) {
                tooltip(text, x, y, maxWidth, ROW_H);
            }
            return;
        }
        UiRender::textY(text, x, y, ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
    }

    float MemberBadge::width(bool compact) const {
        if (text.empty()) {
            return 0.0f;
        }
        if (plated && compact) {
            return UiRender::snapLayout(CROWN_PAD * 2.0f + crownContent(level));
        }
        if (plated) {
            float size = badgeSize(compact);
            float levelW = level.empty() ? 0.0f : PLATE_GAP + UiFont::width(level, UiFont::STRONG, size);
            return UiRender::snapLayout(UiFont::width(text, UiFont::STRONG, size) + levelW + PLATE_PAD * 2.0f);
        }
        return UiFont::width(text, UiFont::BOLD, badgeSize(compact)) + BADGE_PAD * 2.0f;
    }

    void MemberBadge::draw(float x, float centerY, bool compact) const {
        if (text.empty()) {
            return;
        }
        float w = width(compact);
        if (plated) {
            float plateH = compact ? PLATE_H : 18.0f;
            float left = UiRender::snapLayout(x);
            float top = UiRender::snapLayout(centerY - plateH * 0.5f);
            uint32_t dark = UiRender::color(82, 50, 16);
            UiRender::roundRectGradient(left, top, w, plateH, plateH * 0.5f, UiRender::color(250, 228, 184),
                                        UiRender::color(218, 172, 106));
            if (compact) {
                float crown = crownSize();
                float cursor = left + (w - crownContent(level)) * 0.5f;
                SvgIcon::draw(SvgIcon::Shape::Crown, cursor + crown * CROWN_INK * 0.5f, top + plateH * 0.5f, crown, dark,
                              false, CROWN_STROKE);
                if (!level.empty()) {
                    UiRender::textLine(level, cursor + crown * CROWN_INK + CROWN_GAP, top, plateH, dark, UiFont::STRONG,
                                       CROWN_TEXT);
                }
                return;
            }
            float size = badgeSize(compact);
            UiRender::textLine(text, left + PLATE_PAD, top, plateH, dark, UiFont::STRONG, size);
            if (!level.empty()) {
                float levelX = left + PLATE_PAD + UiFont::width(text, UiFont::STRONG, size) + PLATE_GAP;
                UiRender::textLine(level, levelX, top, plateH, dark, UiFont::STRONG, size);
            }
            return;
        }
        float h = compact ? 15.0f : 18.0f;
        float y = centerY - h * 0.5f;
        uint32_t fill = active ? UiRender::color(240, 206, 150) : UiTheme::surfaceRaised();
        uint32_t ink = active ? UiRender::color(96, 62, 22) : UiTheme::textMuted();
        UiRender::roundRect(x, y, w, h, compact ? 5.0f : 6.0f, fill);
        UiRender::textY(text, x + BADGE_PAD, y, h, ink, UiFont::BOLD, badgeSize(compact));
    }

    float tag(const std::string& text, float x, float rowY, uint32_t fill, uint32_t ink, float padding) {
        constexpr float height = 18.0f;
        float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 2.0f * padding;
        float y = rowY + (ROW_H - height) * 0.5f;
        UiRender::roundRect(x, y, w, height, 6.0f, fill);
        UiRender::textY(text, x + padding, y, height, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        return w;
    }

    void progressRing(float cx, float cy, float fraction) {
        const float tau = 6.28318531f;
        float r = UiRender::transformW(7.0f);
        float stroke = UiRender::transformW(1.7f);
        float x = UiRender::transformX(cx);
        float y = UiRender::transformY(cy);
        ShaderUtil::arc(x, y, r, stroke, 0.0f, tau,
                        UiRender::applyAlpha((UiTheme::accent() & 0x00FFFFFFu) | 0x40000000u));
        if (fraction > 0.001f) {
            ShaderUtil::arc(x, y, r, stroke, -tau * 0.25f, -tau * 0.25f + tau * std::min(1.0f, fraction),
                            UiRender::applyAlpha(UiTheme::accent()));
        }
    }

    std::pair<float, float> tooltipPosition(const std::string& text, float x, float y, float w, float h) {
        float winW = MainWindow::width();
        float winH = MainWindow::height();
        bool compact = winH > 0.0f && winH < 120.0f;
        float margin = compact ? 4.0f : 6.0f;
        float gap = compact ? 4.0f : 6.0f;
        float tipW = 0.0f;
        float tipH = 0.0f;
        NewUi::tooltipSize(text, tipW, tipH);
        float centerX = UiRender::clamp(x + (w - tipW) * 0.5f, margin, std::max(margin, winW - tipW - margin));
        float belowY = y + h + gap;
        float aboveY = y - gap - tipH;
        float leftX = x - gap - tipW;
        float rightX = x + w + gap;
        float sideY = UiRender::clamp(y + (h - tipH) * 0.5f, margin, std::max(margin, winH - tipH - margin));
        bool fitsBelow = belowY + tipH <= winH - margin;
        bool fitsAbove = aboveY >= margin;
        bool fitsLeft = leftX >= margin;
        bool fitsRight = rightX + tipW <= winW - margin;
        auto trySide = [&](float& outX, float& outY) -> bool {
            if (!fitsLeft && !fitsRight) {
                return false;
            }
            if (fitsLeft && fitsRight) {
                outX = (x - margin >= (winW - margin) - (x + w)) ? leftX : rightX;
            } else {
                outX = fitsLeft ? leftX : rightX;
            }
            outY = sideY;
            return true;
        };
        float tipX = centerX;
        float tipY = belowY;
        if (compact) {
            if (trySide(tipX, tipY)) {
            } else if (fitsBelow) {
                tipX = centerX;
                tipY = belowY;
            } else if (fitsAbove) {
                tipX = centerX;
                tipY = aboveY;
            } else {
                tipX = centerX;
                tipY = sideY;
            }
        } else {
            if (fitsBelow) {
                tipX = centerX;
                tipY = belowY;
            } else if (fitsAbove) {
                tipX = centerX;
                tipY = aboveY;
            } else if (trySide(tipX, tipY)) {
            } else {
                tipX = centerX;
                tipY = UiRender::clamp(belowY, margin, std::max(margin, winH - tipH - margin));
            }
        }
        return {tipX, tipY};
    }

    void tooltip(const std::string& text, float x, float y, float w, float h) {
        auto [tipX, tipY] = tooltipPosition(text, x, y, w, h);
        NewUi::tooltipKey.clear();
        NewUi::tooltipText = text;
        NewUi::tooltipX = tipX;
        NewUi::tooltipY = tipY;
    }

    bool iconButton(const std::string& id, int glyph, const std::string& hint, float x, float y, bool blocked) {
        IconButtonWidget button(id, Ui::glyph(glyph), UiTheme::textSecondary(), UiTheme::textPrimary());
        button.bounds(x, y, 28, 28).block(blocked);
        button.paint();
        if (!blocked && button.hovered()) {
            tooltip(hint, x, y, 28, 28);
        }
        return button.pressed;
    }

    bool escape(bool blocked) {
        return NewUi::takeEscape() && !blocked;
    }

    bool back(const std::string& id, const std::string& hint, float x, float y, bool blocked) {
        bool pressed = iconButton(id, Icon::CHEVRON_LEFT, hint, x, y, blocked);
        return escape(blocked) || pressed;
    }

    void spinnerArc(float& from, float& to) {
        UiState::keepAnimating();
        const double minimum = 10.0;
        const double maximum = 280.0;
        const double phase = 0.75;
        const double degreesPerSecond = 2.0e9 / 7.5e6;
        double time = ImGui::GetTime();
        double index = std::floor(time / phase);
        double progress = (time - index * phase) / phase;
        double inverse = 1.0 - progress;
        double eased = 1.0 - inverse * inverse * inverse;
        bool growing = std::fmod(index, 2.0) < 0.5;
        double current = growing ? minimum + (maximum - minimum) * eased : maximum - (maximum - minimum) * eased;
        double offset = std::fmod(std::floor(index * 0.5) * (maximum - minimum), 360.0);
        double rotation = std::fmod(time * degreesPerSecond, 360.0) + offset;
        double start = growing ? rotation : rotation + maximum - current;
        double radians = 3.14159265358979 / 180.0;
        from = (float) (std::fmod(start, 360.0) * radians);
        to = from + (float) (current * radians);
    }

    void spinner(float cx, float cy, float radius, uint32_t color) {
        const float tau = 6.28318531f;
        float x = UiRender::transformX(cx);
        float y = UiRender::transformY(cy);
        float r = UiRender::transformW(radius);
        float stroke = UiRender::transformW(std::max(1.5f, radius * 0.24f));
        ShaderUtil::arc(x, y, r, stroke, 0.0f, tau, UiRender::applyAlpha((color & 0x00FFFFFFu) | 0x40000000u));
        float from = 0.0f;
        float to = 0.0f;
        spinnerArc(from, to);
        ShaderUtil::arc(x, y, r, stroke, from, to, UiRender::applyAlpha(color));
    }

    namespace {
        constexpr float BUTTON_ICON = 11.0f;
        constexpr float BUTTON_ICON_GAP = 6.0f;
    }

    float buttonWidth(const std::string& text, int glyph) {
        glyph = ThemeStyle::icons() ? glyph : 0;
        float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        return glyph != 0 ? 10.0f + BUTTON_ICON + BUTTON_ICON_GAP + textW + 12.0f : textW + 24.0f;
    }

    bool button(const std::string& id, const std::string& text, float x, float y, float w, bool primary, bool blocked,
                int glyph, float h, bool busy) {
        blocked = blocked || busy;
        bool hovered = !blocked && NewUi::hit(x, y, w, h);
        float hover = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
        uint32_t ink;
        if (primary) {
            ThemePaint::primaryFill(x, y, w, h, 7.0f, 0.10f * hover);
            ink = UiTheme::tokenOr(UiTheme::PRIMARY_TEXT, UiTheme::onAccent());
        } else {
            UiRender::roundRect(x, y, w, h, 7.0f, UiTheme::surfaceRaised());
            if (hover > 0.001f) {
                UiRender::roundRect(x, y, w, h, 7.0f, UiTheme::overlay(Ui::round(14 * hover)));
            }
            UiRender::outline(x, y, w, h, 7.0f,
                              UiTheme::border(UiTheme::tokenOr(UiTheme::BUTTON_OUTLINE, UiTheme::outlineSoft())));
            ink = UiTheme::textPrimary();
        }
        ThemeEffects::button(id, primary ? "primary" : "button", x, y, w, h, 7.0f, 0xF, ink, hovered);
        float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        if (busy) {
            spinner(x + w * 0.5f, y + h * 0.5f, std::max(4.0f, std::round(h * 0.2f)), ink);
        } else if (glyph != 0 && text.empty()) {
            UiWidgets::icon(Ui::glyph(glyph), x + w * 0.5f, y + h * 0.5f, ink, 10.0f);
        } else if (glyph != 0 && ThemeStyle::icons()) {
            float contentW = BUTTON_ICON + BUTTON_ICON_GAP + textW;
            float iconX = x + (w - contentW) * 0.5f;
            UiWidgets::iconBeside(Ui::glyph(glyph), iconX + BUTTON_ICON * 0.5f, text, UiFont::MEDIUM,
                                  UiWidgets::TEXT_CONTROL, y, h, ink, 10.0f);
            UiRender::textY(text, iconX + BUTTON_ICON + BUTTON_ICON_GAP, y, h, ink, UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        } else {
            UiRender::textY(text, x + (w - textW) * 0.5f, y, h, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }
        if (!blocked && NewUi::click(x, y, w, h)) {
            UiSound::request(UiSound::forLabel(text));
            return true;
        }
        return false;
    }

    void rowHover(const std::string& id, float y, bool hovered, int corners) {
        float amount = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        if (amount > 0.001f) {
            UiRender::roundRect(columnLeft(), y, columnWidth(), ROW_H, CARD_RADIUS,
                                UiTheme::overlay(Ui::round(14 * amount)), corners);
        }
    }

    bool navRow(const std::string& id, const std::string& text, const std::string& value, float y, bool blocked,
                int corners, int glyph) {
        bool hovered = !blocked && NewUi::hit(columnLeft(), y, columnWidth(), ROW_H);
        float amount = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        if (amount > 0.001f) {
            UiRender::roundRect(columnLeft(), y, columnWidth(), ROW_H, CARD_RADIUS,
                                UiTheme::overlay(Ui::round(14 * amount)), corners);
        }
        float textX = columnLeft() + 16.0f;
        if (glyph != 0) {
            UiWidgets::iconBeside(Ui::glyph(glyph), columnLeft() + 24.0f, text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                  y, ROW_H, UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), amount), 12.0f);
            textX = columnLeft() + 44.0f;
        }
        UiRender::textY(text, textX, y, ROW_H, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        float arrowX = controlRight() - 6.0f;
        UiWidgets::icon(Ui::glyph(Icon::CHEVRON_RIGHT), arrowX, y + ROW_H * 0.5f,
                        UiRender::mix(UiTheme::textMuted(), UiTheme::textPrimary(), amount), 9.0f);
        if (!value.empty()) {
            float labelRight = textX + UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 24.0f;
            std::string shown = UiFont::fitEnd(value, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                               std::max(0.0f, arrowX - 18.0f - labelRight));
            float w = UiFont::width(shown, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            UiRender::textY(shown, arrowX - 18.0f - w, y, ROW_H, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }
        if (!blocked && NewUi::click(columnLeft(), y, columnWidth(), ROW_H)) {
            UiSound::request(UiSound::PAGE);
            return true;
        }
        return false;
    }

    ScrollScope::ScrollScope(const std::string& name) : saved(scrollPrefix) {
        scrollPrefix += name + "#";
    }

    ScrollScope::~ScrollScope() {
        scrollPrefix = std::move(saved);
    }

    void occlude(float x, float y, float w, float h) {
        occluder[0] = x;
        occluder[1] = y;
        occluder[2] = w;
        occluder[3] = h;
        UiSelection::exclude(x, y, w, h);
    }

    bool occluded() {
        return occluder[2] > 0.0f && occluder[3] > 0.0f && NewUi::mouseX >= occluder[0] &&
                NewUi::mouseX <= occluder[0] + occluder[2] && NewUi::mouseY >= occluder[1] &&
                NewUi::mouseY <= occluder[1] + occluder[3];
    }

    Scroll::Scroll(const std::string& id, float top, float bottom, float contentHeight)
        : Scroll(id, top, bottom, contentHeight, columnLeft(), columnWidth()) {}

    Scroll::Scroll(const std::string& id, float top, float bottom, float contentHeight, float left, float width)
        : top(top),
          bottom(bottom),
          offset(0.0f),
          id(scrollKey(id)),
          left(left),
          width(width) {
        ScrollState& state = scrolls[this->id];
        touched.insert(this->id);
        if (SongSelection::active()) {
            contentHeight += SongSelection::SPACE;
        }
        maxScroll = std::max(0.0f, contentHeight - (bottom - top));
        if (NewUi::hit(left - 16.0f, top, width + 32.0f, bottom - top) && NewUi::wheel() != 0.0f && !occluded()) {
            state.target -= NewUi::wheel() * ROW_H * 1.5f;
        }
        state.target = UiRender::clamp(state.target, 0.0f, maxScroll);
        state.shown = UiRender::clamp(UiRender::approach(state.shown, state.target, 18.0f), 0.0f, maxScroll);
        offset = top - UiRender::snapLayout(top - state.shown);
    }

    float scrollOffset(const std::string& id) {
        auto found = scrolls.find(scrollKey(id));
        return found != scrolls.end() ? UiRender::snapLayout(found->second.shown) : 0.0f;
    }

    void scrollTo(const std::string& id, float target) {
        std::string key = scrollKey(id);
        scrolls[key].target = target;
        touched.insert(key);
    }

    void jumpTo(const std::string& id, float target) {
        std::string key = scrollKey(id);
        ScrollState& state = scrolls[key];
        state.target = target;
        state.shown = target;
        touched.insert(key);
    }

    ScrollMemory rememberScrolls() {
        ScrollMemory memory;
        std::unordered_set<std::string> keys = previous;
        keys.insert(touched.begin(), touched.end());
        for (const std::string& key : keys) {
            auto found = scrolls.find(key);
            if (found != scrolls.end()) {
                memory.emplace_back(key, found->second.target);
            }
        }
        return memory;
    }

    void restoreScrolls(const ScrollMemory& memory) {
        for (const auto& [key, target] : memory) {
            ScrollState& state = scrolls[key];
            state.target = target;
            state.shown = target;
            touched.insert(key);
        }
    }

    void forgetHidden() {
        if (touched.empty()) {
            return;
        }
        previous = touched;
        for (auto it = scrolls.begin(); it != scrolls.end();) {
            if (touched.count(it->first) == 0 && it->first.find("downloads#") == std::string::npos) {
                it = scrolls.erase(it);
            } else {
                ++it;
            }
        }
        touched.clear();
    }

    bool Scroll::begin() {
        UiRender::scissor(left - 4.0f, top, width + 8.0f, bottom - top);
        scrollActive = true;
        activeId = id;
        activeTop = top;
        activeBottom = bottom;
        activeOffset = offset;
        activeMax = maxScroll;
        clipping = true;
        clipTop = top;
        clipBottom = bottom;
        float safeBottom = std::min(bottom, MainWindow::contentBottom() - MainWindow::contentInset());
        bool overBar = SongSelection::active() && NewUi::mouseY > safeBottom - SongSelection::SPACE;
        return overBar || !NewUi::rawHit(left - 4.0f, top, width + 8.0f, bottom - top) || occluded();
    }

    void Scroll::end() {
        scrollActive = false;
        clipping = false;
        UiRender::unscissor();
        SongSelection::toolbar(SongSelection::Surface::Page, left,
                               std::min(bottom, MainWindow::contentBottom() - MainWindow::contentInset()), width,
                               occluded());
        if (maxScroll < 0.5f) {
            return;
        }
        ScrollState& state = scrolls[id];
        float dragged = NewUi::listScrollbar("scroll#" + id, left + width + 6.0f, top + 2.0f, bottom - top - 4.0f,
                                             bottom - top, maxScroll, state.shown, state.target);
        if (dragged != state.target) {
            state.target = dragged;
            state.shown = dragged;
        }
    }
}
