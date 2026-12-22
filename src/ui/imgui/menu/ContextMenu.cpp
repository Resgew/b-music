#include "ContextMenu.h"
#include "../panel/UiSound.h"
#include "../panel/NewUi.h"
#include "../panel/UiCommon.h"
#include "../panel/UiFont.h"
#include "../panel/UiRender.h"
#include "../panel/UiState.h"
#include "../panel/UiTheme.h"
#include "../theme/ThemeStyle.h"
#include "../panel/UiWidgets.h"

#include <algorithm>

namespace {
    constexpr float ROW_H = 32.0f;
    constexpr float SEPARATOR_H = 9.0f;
    constexpr float PAD_Y = 4.0f;
    constexpr float EDGE_MARGIN = 6.0f;
    constexpr float SCROLLBAR_RESERVE = 12.0f;
    constexpr float MAX_WIDTH = 280.0f;

    float heightOf(MenuItem& item) {
        return item.itemSeparator() ? SEPARATOR_H : ROW_H;
    }

    float maxMenuHeight(float raw) {
        float limitY = NewUi::limitY();
        if (limitY <= 0.0f) {
            return raw;
        }
        return std::max(ROW_H + PAD_Y * 2.0f, limitY - EDGE_MARGIN * 2.0f);
    }
}

ContextMenu::ContextMenu(const std::string& id)
    : Widget(id),
      openChild(-1),
      minWidth(120.0f),
      drawn(false),
      scrollTarget(0.0f),
      scrollShown(0.0f) {}

ContextMenu& ContextMenu::fill(const MenuItems& next) {
    if (next.size() != items.size()) {
        closeChild();
    }
    items = next;
    return *this;
}

void ContextMenu::closeChild() {
    if (openChild >= 0) {
        UiState::remove(id + "#child" + std::to_string(openChild));
    }
    openChild = -1;
    if (child != nullptr) {
        child->drawn = false;
        child->resetScroll();
        child->closeChild();
    }
}

void ContextMenu::resetScroll() {
    scrollTarget = 0.0f;
    scrollShown = 0.0f;
    if (child != nullptr) {
        child->resetScroll();
    }
}

float ContextMenu::contentHeight() {
    float total = 0.0f;
    for (const auto& item : items) {
        total += heightOf(*item);
    }
    return total;
}

float ContextMenu::menuWidth() {
    float widest = minWidth;
    for (size_t i = 0; i < items.size(); i++) {
        MenuItem& item = *items[i];
        widest = std::max(widest,
                          UiFont::width(item.itemText(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 60 +
                                  item.itemTrailWidth());
    }
    if (maxScroll() > 0.5f) {
        widest += SCROLLBAR_RESERVE;
    }
    float limitX = NewUi::limitX();
    if (limitX > 0.0f) {
        float cap = std::max(minWidth, std::min(MAX_WIDTH, limitX - EDGE_MARGIN * 2.0f));
        widest = std::min(widest, cap);
    }
    return widest;
}

float ContextMenu::menuHeight() {
    float raw = contentHeight() + PAD_Y * 2.0f;
    return std::min(raw, maxMenuHeight(raw));
}

float ContextMenu::maxScroll() {
    float viewH = std::max(0.0f, menuHeight() - PAD_Y * 2.0f);
    return std::max(0.0f, contentHeight() - viewH);
}

bool ContextMenu::scroll(float mx, float my, double amount) {
    if (openChild >= 0 && child != nullptr && child->scroll(mx, my, amount)) {
        return true;
    }
    if (drawn && mx >= x && mx <= x + w && my >= y && my <= y + h) {
        float limit = maxScroll();
        if (limit > 0.5f) {
            scrollTarget = std::clamp(scrollTarget - (float) amount * ROW_H * 1.5f, 0.0f, limit);
            UiState::keepAnimating();
        }
        return true;
    }
    return false;
}

bool ContextMenu::covers(float mx, float my) {
    if (drawn && mx >= x && mx <= x + w && my >= y && my <= y + h) {
        return true;
    }
    return openChild >= 0 && child != nullptr && child->covers(mx, my);
}

void ContextMenu::paint() {
    UiWidgets::GlassScope glass(NewUi::overlayGlass);
    w = menuWidth();
    h = menuHeight();
    drawn = true;
    if (NewUi::overlayGlass) {
        UiWidgets::glassPanel(x, y, w, h, 14.0f);
    } else {
        UiWidgets::menuPanel(x, y, w, h);
    }
    NewUi::markOverlayUnion(x, y, w, h);
    NewUi::markAbove(x, y, w, h);
    paintRows(x, y + 4.0f, w);
}

void ContextMenu::paintRows(float rowsX, float rowsY, float rowsW) {
    bool overChild = openChild >= 0 && child != nullptr && child->covers(NewUi::mouseX, NewUi::mouseY);
    float viewTop = rowsY;
    float viewH = std::max(0.0f, h - PAD_Y * 2.0f);
    float viewBottom = viewTop + viewH;
    float contentH = contentHeight();
    float limit = std::max(0.0f, contentH - viewH);
    bool scrollable = limit > 0.5f;
    scrollTarget = std::clamp(scrollTarget, 0.0f, limit);
    scrollShown = std::clamp(UiRender::approach(scrollShown, scrollTarget, 18.0f), 0.0f, limit);
    float scrollOffset = UiRender::snapLayout(scrollShown);
    float listW = scrollable ? rowsW - SCROLLBAR_RESERVE : rowsW;
    bool inView = !scrollable || (NewUi::mouseY >= viewTop && NewUi::mouseY <= viewBottom);
    if (scrollable) {
        UiRender::scissor(rowsX, viewTop, rowsW, viewH);
    }
    MenuItems snapshot = items;
    float ry = viewTop - ROW_H;
    float nextY = viewTop - scrollOffset;
    for (size_t index = 0; index < snapshot.size(); index++) {
        int i = (int) index;
        MenuItem& item = *snapshot[index];
        float itemH = heightOf(item);
        ry = nextY;
        nextY += itemH;
        if (ry + itemH <= viewTop || ry >= viewBottom) {
            item.itemIdle();
            continue;
        }
        if (item.itemSeparator()) {
            UiRender::hLine(rowsX + 10.0f, rowsX + listW - 10.0f, ry + SEPARATOR_H * 0.5f, UiTheme::divider());
            item.place(rowsX, ry, listW, SEPARATOR_H);
            continue;
        }
        item.place(rowsX, ry, listW, 32.0f);
        bool enabled = item.itemEnabled();
        bool rowHover = !blocked && !overChild && enabled && inView && NewUi::hit(rowsX, ry, listW, 32.0f);
        bool hasChildren = !item.itemChildren().empty();
        if (!rowHover) {
            item.itemIdle();
        } else if (openChild != i) {
            closeChild();
            if (hasChildren) {
                openChild = i;
            }
        }
        UiWidgets::menuRowHover(id + "#row" + std::to_string(i), rowsX, ry, listW, 32.0f, rowHover || openChild == i);
        bool danger = item.itemDanger();
        uint32_t tint = !enabled ? UiTheme::textFaint() : danger ? UiTheme::danger() : UiTheme::textPrimary();
        uint32_t iconTint = !enabled ? UiTheme::textFaint() : danger ? UiTheme::dangerSoft() : UiTheme::textMuted();
        float textX = rowsX + 38;
        if (!item.itemIcon(rowsX + 22, ry + 16.0f, enabled ? UiTheme::textPrimary() : UiTheme::textFaint())) {
            if (ThemeStyle::icons()) {
                UiWidgets::iconBeside(Ui::glyph(item.itemGlyph()), rowsX + 22, item.itemText(), UiFont::MEDIUM,
                                      UiWidgets::TEXT_CONTROL, ry, 32.0f, iconTint, 11.0f);
            } else {
                textX = rowsX + 14;
            }
        }
        float textRoom = std::max(0.0f, rowsX + listW - textX - 14.0f - item.itemTrailWidth());
        UiRender::textY(UiFont::fitEnd(item.itemText(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, textRoom), textX, ry,
                        32.0f, tint, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        item.itemTrail(rowHover);
        if (!blocked && !overChild && enabled && inView && NewUi::click(rowsX, ry, listW, 32.0f)) {
            if (hasChildren) {
                UiSound::request(UiSound::TICK);
                openChild = i;
            } else {
                UiSound::request(danger ? UiSound::RELEASE : UiSound::forLabel(item.itemText()));
                item.itemRun();
            }
        }
    }
    if (scrollable) {
        UiRender::unscissor();
        float dragged = NewUi::listScrollbar(id + "#scroll", rowsX + rowsW - 8.0f, viewTop + 2.0f,
                                             std::max(1.0f, viewH - 4.0f), viewH, limit, scrollShown, scrollTarget);
        if (dragged != scrollTarget) {
            scrollTarget = dragged;
            scrollShown = dragged;
        }
    }
    paintChild(rowsX, viewTop - scrollOffset, rowsW);
}

void ContextMenu::paintChild(float rowsX, float rowsY, float rowsW) {
    if (openChild < 0 || openChild >= (int) items.size()) {
        return;
    }
    MenuItems nested = items[openChild]->itemChildren();
    if (nested.empty()) {
        openChild = -1;
        return;
    }
    if (child == nullptr) {
        child = std::make_unique<ContextMenu>(id + "#child");
    }
    child->fill(nested);
    float childW = child->menuWidth();
    float childH = child->menuHeight();
    float limitX = NewUi::limitX();
    float limitY = NewUi::limitY();
    float childX = rowsX + rowsW + 4.0f;
    if (childX + childW > limitX - 6.0f) {
        childX = rowsX - childW - 4.0f;
    }
    childX = UiRender::clamp(childX, EDGE_MARGIN, std::max(EDGE_MARGIN, limitX - childW - EDGE_MARGIN));
    float offset = 0.0f;
    for (int i = 0; i < openChild && i < (int) items.size(); i++) {
        offset += heightOf(*items[(size_t) i]);
    }
    float childY = UiRender::clamp(rowsY + offset - 4.0f, 6.0f, std::max(6.0f, limitY - childH - 6.0f));
    float open = UiState::motionFrom(id + "#child" + std::to_string(openChild), 1.0f, 14.0f, 0.0f);
    float savedAlpha = UiRender::alphaMul;
    UiRender::alphaMul = savedAlpha * open;
    child->blocked = blocked;
    child->bounds(childX, childY, childW, childH).paint();
    UiRender::alphaMul = savedAlpha;
}
