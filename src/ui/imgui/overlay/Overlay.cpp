#include "Overlay.h"
#include "../menu/ContextMenu.h"
#include "../menu/MenuItems.h"
#include "../panel/NewUi.h"
#include "../value/Values.h"

#include <algorithm>

Overlay::Overlay() : host(nullptr) {}

bool Overlay::isOpen() {
    return false;
}

void Overlay::release() {}

void Overlay::draw() {}

bool Overlay::scroll(double amount) {
    (void) amount;
    return false;
}

bool Overlay::stepBack() {
    return false;
}

bool Overlay::bounded() {
    return !markRects.empty();
}

bool Overlay::contains(float x, float y) {
    for (const MarkRect& r : markRects) {
        if (r.contains(x, y)) {
            return true;
        }
    }
    return false;
}

void Overlay::mark(float x, float y, float w, float h) {
    markRects.push_back({x, y, w, h});
}

void Overlay::clearMark() {
    shownRects.swap(markRects);
    markRects.clear();
}

bool Overlay::shownAt(float x, float y) const {
    for (const MarkRect& r : shownRects) {
        if (r.contains(x, y)) {
            return true;
        }
    }
    return false;
}

bool SubOverlay::isOpen() {
    return !NewUi::subOwner.empty();
}

void SubOverlay::release() {
    NewUi::draggingPicker.clear();
    NewUi::subInlinePicker.clear();
    NewUi::subOwner.clear();
    NewUi::subParent.clear();
}

void SubOverlay::draw() {
    NewUi::subLayer();
}

bool SubOverlay::stepBack() {
    if (NewUi::subOwner.empty() || NewUi::subParent.empty()) {
        return false;
    }
    NewUi::subInlinePicker.erase(NewUi::subOwner);
    NewUi::subOwner = NewUi::subParent;
    NewUi::subAnchorX = NewUi::subParentX;
    NewUi::subAnchorY = NewUi::subParentY;
    NewUi::subParent.clear();
    return true;
}

bool SubOverlay::scroll(double amount) {
    if (NewUi::hoveredSlider != nullptr) {
        NewUi::hoveredSlider->nudge(amount);
    }
    return true;
}

bool MenuOverlay::isOpen() {
    return !NewUi::menuOwner.empty();
}

void MenuOverlay::release() {
    ActionMenuItem::resetConfirmation();
    NewUi::menuOwner.clear();
}

void MenuOverlay::draw() {
    NewUi::menuLayer();
}

bool MenuOverlay::scroll(double amount) {
    NewUi::contextMenu.scroll(NewUi::mouseX, NewUi::mouseY, amount);
    return true;
}

bool PopupOverlay::isOpen() {
    return NewUi::popupOpen;
}

void PopupOverlay::release() {
    NewUi::popupOpen = false;
    NewUi::popupDragFrom = -1;
    NewUi::endPopupSearch();
}

void PopupOverlay::draw() {
    NewUi::popupLayer();
}

bool PopupOverlay::scroll(double amount) {
    NewUi::popupScroll = NewUi::popupScroll - (float) amount * 32.0f;
    return true;
}

bool PickerOverlay::isOpen() {
    return !NewUi::pickerOwner.empty();
}

void PickerOverlay::release() {
    NewUi::draggingPicker.clear();
    if (!NewUi::pickerOwner.empty() && NewUi::pickerOwner == NewUi::pickerModeOwner) {
        NewUi::pickerModeOwner.clear();
    }
    NewUi::pickerOwner.clear();
    NewUi::pickerColor = nullptr;
}

void PickerOverlay::draw() {
    NewUi::colorPickerLayer();
}

bool PickerOverlay::scroll(double amount) {
    (void) amount;
    return true;
}

bool SwatchOverlay::isOpen() {
    return !NewUi::swatchMenuOwner.empty();
}

void SwatchOverlay::release() {
    NewUi::swatchMenuOwner.clear();
}

void SwatchOverlay::draw() {
    NewUi::swatchMenuLayer();
}

bool FieldMenuOverlay::isOpen() {
    return !NewUi::fieldMenuTarget.empty();
}

void FieldMenuOverlay::release() {
    NewUi::fieldMenuTarget.clear();
}

void FieldMenuOverlay::draw() {
    NewUi::fieldMenuLayer();
}
