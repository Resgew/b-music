#pragma once

#include "../value/Setting.h"
#include "../value/Values.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

class ContextMenu;
class MenuItem;

namespace NewUi {

    extern const std::string INPUT_COLOR;
    extern const std::string INPUT_TEXT;
    extern const std::string INPUT_POPUP;
    void endPopupSearch();
    void tooltipNow(const std::string& text, float x, float y);
    void tooltipImmediate(const std::string& key = std::string());
    struct TooltipColors {
        uint32_t fill;
        uint32_t ink;
    };
    struct ValueTip {
        std::string text;
        float x = 0.0f;
        float y = 0.0f;
        float alpha = 1.0f;
        bool dragging = false;
        std::optional<float> pillHeight;
        std::optional<TooltipColors> colors;
    };
    void showValueTip(ValueTip tip);
    extern const std::string INPUT_SLIDER;

    extern float mouseX;
    extern float mouseY;
    extern bool clickConsumed;
    extern bool pendingClick;
    extern bool pendingRelease;
    extern bool mouseDown;
    extern long long pressSerial;
    extern long long pickerOpenedPress;
    extern long long popupOpenedPress;
    extern bool rightClick;
    extern bool middleClick;
    extern std::string draggingSlider;
    extern std::string draggingPicker;
    extern std::string sliderEditing;
    extern bool focusFieldLive;
    extern float focusFieldX;
    extern float focusFieldY;
    extern float focusFieldW;
    extern float focusFieldH;
    extern std::set<std::string> subInlinePicker;
    extern long long subOpenedFrame;
    extern bool drawingOverlay;
    extern bool drawingDialog;
    extern bool wheelTaken;
    extern bool escapePending;
    struct OverlayRect {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
    };

    extern std::vector<OverlayRect> overlayRects;
    extern std::vector<OverlayRect> nextOverlayRects;
    extern std::string tooltipText;
    extern std::string tooltipKey;
    extern bool tooltipGlass;
    extern bool overlayGlass;
    extern float tooltipX;
    extern float tooltipY;
    extern std::string tooltipWaiting;
    extern float tooltipWaited;

    extern bool popupOpen;
    extern bool popupMulti;
    extern std::string popupOwner;
    extern std::string popupSource;
    extern std::shared_ptr<Choice> popupChoice;
    extern std::shared_ptr<NumberValue> sliderEditValue;
    extern std::vector<int> windowOrder;
    extern int drawingWindow;
    extern float popupAnchorX;
    extern float popupAnchorY;
    extern float popupWidth;
    extern float popupScroll;
    extern float popupScrollSmooth;
    extern int popupDragFrom;
    extern float popupDragGrab;
    extern std::string subOwner;
    extern std::string subParent;
    extern std::unordered_map<std::string, SettingsPagePtr> subPages;
    extern float subParentX;
    extern float subParentY;
    extern std::shared_ptr<NumberValue> hoveredSlider;
    extern std::shared_ptr<ColorValue> hoveredColor;
    extern std::string hoveredColorChannel;
    extern std::shared_ptr<KeyValue> bindingKey;
    extern std::shared_ptr<ShortcutValue> recordingShortcut;
    extern long long recordingSeen;
    extern long long recordedFrame;
    extern std::string textEditing;
    extern std::shared_ptr<TextValue> textEditValue;
    extern std::string scrollDragOwner;
    extern float scrollDragOffset;
    extern std::string colorEditing;
    extern std::shared_ptr<ColorValue> colorEditValue;
    extern int colorEditingCell;
    extern std::string colorCopiedOwner;
    extern long long colorCopiedAt;
    extern uint32_t colorClipboard;
    extern bool colorClipboardSet;
    extern std::string swatchMenuOwner;
    extern std::shared_ptr<ColorValue> swatchMenuColor;
    extern float swatchMenuX;
    extern float swatchMenuY;
    extern float pickerRectX;
    extern float pickerRectY;
    extern float pickerRectW;
    extern float pickerRectH;
    extern float swatchRectX;
    extern float swatchRectY;
    extern float swatchRectW;
    extern float swatchRectH;
    extern float popupRectX;
    extern float popupRectY;
    extern float popupRectW;
    extern float popupRectH;
    extern float subPanelRight;
    extern float subPanelTop;
    extern float subPanelX;
    extern float subPanelY;
    extern float subPanelW;
    extern float subPanelH;
    extern bool subPanelDismiss;
    extern std::vector<OverlayRect> aboveRects;
    extern std::vector<OverlayRect> nextAboveRects;
    extern float subAnchorX;
    extern float subAnchorY;
    extern std::string subChildOwner;
    extern bool subPanelDrawing;
    extern std::string pickerOwner;
    extern std::shared_ptr<ColorValue> pickerColor;
    extern float pickerX;
    extern float pickerY;
    extern int pickerMode;
    extern std::string pickerModeOwner;
    extern ContextMenu& swatchContextMenu;
    extern ContextMenu& pickerModeMenu;
    extern std::string menuOwner;
    extern float menuX;
    extern float menuY;
    extern float menuMinWidth;
    extern std::function<std::vector<std::shared_ptr<MenuItem>>()> menuItems;
    extern ContextMenu& contextMenu;
    extern long long popupOpenedFrame;
    extern long long pickerOpenedFrame;
    extern long long frameCounter;
    extern float caretTimer;
    extern float caretScreenX;
    extern float caretScreenY;
    extern float caretScreenH;
    extern long long caretFrame;
    extern std::unordered_map<std::string, float> fieldOffset;
    extern std::string fieldMenuTarget;
    extern float fieldMenuX;
    extern float fieldMenuY;
    extern std::string fieldDragId;
    extern std::string fieldClickId;
    extern long long fieldClickAt;
    extern int fieldClicks;
    extern std::string docHoverTarget;
    extern std::string docHoverText;
    extern std::string docHoverNext;
    extern std::string docHoverNextText;
    extern float docHoverX;
    extern float docHoverY;
    extern float docHoverTime;

    struct Window {
        int id;
        std::function<bool()> open;
        std::function<bool(float x, float y)> contains;
        std::function<void()> draw;
    };

    struct Hooks {
        std::function<void(const std::string& id)> commitInput;
        std::function<bool(const std::string& id)> releaseInput;
        std::function<bool(int key)> keyPress;
        std::function<bool(char32_t typed)> charTyped;
        std::function<void()> onCloseAllOverlays;
        std::function<bool(const std::string& owner, std::function<std::vector<std::shared_ptr<MenuItem>>()> items,
                           float x, float y)>
                openMenu;
        std::function<void()> closeMenu;
    };

    extern Hooks hooks;
    extern std::vector<Window> windows;

    extern bool overlaysEnabled;

    struct FrameState {
        std::vector<OverlayRect> overlayRects;
        std::vector<OverlayRect> nextOverlayRects;
        std::vector<OverlayRect> aboveRects;
        std::vector<OverlayRect> nextAboveRects;
        bool focusFieldLive = false;
        float focusFieldX = 0, focusFieldY = 0, focusFieldW = 0, focusFieldH = 0;
        bool mouseDown = false;
        bool clickArmed = false;
        float armX = 0, armY = 0, armW = 0, armH = 0;
        std::string draggingSlider;
        std::string draggingPicker;
        std::string scrollDragOwner;
        std::string tooltipText;
        std::string tooltipKey;
        bool tooltipGlass = false;
        ValueTip valueTip;
        bool overlayGlass = false;
        float tooltipX = 0, tooltipY = 0;
        std::string tooltipWaiting;
        float tooltipWaited = 0;
    };
    FrameState saveFrameState();
    void restoreFrameState(const FrameState& state);

    void beginFrame();
    void endFrame();
    void render(const std::function<void()>& content);

    std::vector<int>& windowList();
    bool windowOpen(int id);
    bool windowContains(int id, float x, float y);
    int windowAt(float x, float y);
    void bringWindowToFront(int id);
    void sendWindowBack(int id);
    bool hit(float x, float y, float w, float h);
    bool compactSliderInput(const std::string& id, const std::shared_ptr<NumberValue>& value, float x, float y, float w,
                            bool blocked);
    bool windowBlocks();
    bool rawHit(float x, float y, float w, float h);
    bool overlayCoversMouse();
    void markAbove(float x, float y, float w, float h);
    bool overlayBlocks(float x, float y);
    void markOverlayUnion(float x, float y, float w, float h);
    void markOverlay(float x, float y, float w, float h);
    enum class ClickPhase { None, Down, Up };
    // Down: the press landed here and is taken. Up: the press that began here was released here.
    ClickPhase clickPhase(float x, float y, float w, float h);
    void cancelClick();
    bool click(float x, float y, float w, float h);
    bool press(float x, float y, float w, float h);
    bool pressedIn(float x, float y, float w, float h);
    void closeAllOverlays();

    float fieldScroll(const std::string& id, float room, int family, float size, bool focused);
    float fieldScroll(const std::string& id, float room, int family, float size, bool focused, const std::string& value,
                      int caret);
    std::string fitControl(const std::string& label, float available);
    std::string fit(const std::string& label, float available);
    void commitSliderEdit(const std::string& id);
    std::string formatNumber(double value);
    std::string formatStep(double value, double step);
    std::string formatValue(NumberValue& value);
    std::string formatRaw(NumberValue& value);
    std::string formatCompact(double value);

    void openChoice(const std::shared_ptr<Choice>& choice, float anchorX, float anchorY, float width,
                    const std::string& source = "");
    float centerScrollFor(const std::shared_ptr<Choice>& choice);
    float listScrollbar(const std::string& owner, float trackX, float trackY, float trackH, float viewH,
                        float maxScroll, float shown, float scroll);
    void tooltipLayer();
    void tooltipSize(const std::string& text, float& w, float& h);
    void popupLayer();
    void popupRow(const std::string& option, float rx, float ry, float rowW, float textIndent, float checkColumn,
                  float hover, bool grip);

    void openSettings(const SettingsPagePtr& page, float anchorX, float anchorY);
    void openSettingsPicker(const SettingsPagePtr& page, float anchorX, float anchorY);
    SettingsPagePtr settingsPage(const std::string& id);
    SettingPtr firstColorChild(const std::string& owner);
    SettingList subChildren(const std::string& owner);
    std::string subTitle(const std::string& owner);
    void toggleSubPanel(const std::string& owner, float anchorX, float anchorY);
    void subLayer();
    void subLayerPanels();
    void subPanelBody(float open);
    void subRow(const SettingPtr& setting, float x, float y, float w, float h);
    void subRowBody(const SettingPtr& setting, float x, float y, float w, float h);

    void beginColorEdit(const std::shared_ptr<ColorValue>& color, int cell, const std::string& value);
    void cancelColorEdit();
    void commitColorEdit();
    bool scrollColor(double amount);
    void beginSliderEdit(const std::string& id, const std::string& value);
    void beginTextEdit(const std::shared_ptr<TextValue>& value);
    void beginTextEditAt(const std::shared_ptr<TextValue>& value, float textX, int family, float size);
    void tabStop(const std::shared_ptr<TextValue>& value);
    void cancelTextEdit();
    void commitTextEdit();
    void openPicker(const std::shared_ptr<ColorValue>& color, float x, float y);
    void openSwatchMenu(const std::shared_ptr<ColorValue>& color, float x, float y);
    void swatchMenuLayer();
    void colorPickerLayer();
    bool insideRect(bool active, float x, float y, float w, float h);
    std::string pickerModeName();
    void pickerCursor(float cx, float cy, uint32_t argb);
    void pickerHandle(float cx, float cy, uint32_t argb);
    std::vector<std::shared_ptr<MenuItem>> pickerModes();
    void pickerModeLayer(const std::string& owner, float x, float baseYPos);

    void openMenu(const std::string& owner, std::function<std::vector<std::shared_ptr<MenuItem>>()> items, float x,
                  float y, float minWidth = 160.0f);
    void openMenu(const std::string& owner, const std::vector<std::shared_ptr<MenuItem>>& items, float x, float y,
                  float minWidth = 160.0f);
    void openMenuAbove(const std::string& owner, std::function<std::vector<std::shared_ptr<MenuItem>>()> items,
                       float right, float bottom, float minWidth = 160.0f);
    void openMenuAbove(const std::string& owner, const std::vector<std::shared_ptr<MenuItem>>& items, float right,
                       float bottom, float minWidth = 160.0f);
    void closeMenu();
    void menuLayer();
    void paintMenu(float open, float pivotX, float pivotY, const std::function<void()>& paint);

    void openLink(const std::string& url);
    void markDoc(const std::string& target, const std::string& text, float anchorX, float rowY);
    void advanceDocHover();
    void docLayer();
    bool ctrlDown();
    bool onKeyPress(int key, int action);
    bool onKeyRepeat(int key);
    bool onCharTyped(char32_t typed);
    void commitInput(const std::string& target);
    void releaseInput(const std::string& target);
    void drawSelection(const std::string& id, float x, float y, float h, int family, float size);
    void drawCaret(const std::string& id, float x, float y, float h, int family, float size);
    void drawCaretAt(float x, float y, float h, bool steady);
    void holdFocus(float x, float y, float w, float h);
    int caretIndexAt(const std::string& id, float textX, float pointerX, int family, float size, bool onGlyph = false);
    void fieldMouse(const std::string& id, float x, float y, float w, float h, float textX, int family, float size,
                    int maxLength);
    void fieldMenuLayer();
    void fieldAction(const std::string& id, int index);
    bool onMouseClick(int button, int action);
    bool touchScrolling();
    bool touchDown();
    bool onMouseScroll(double amount);
    float wheel();
    bool takeEscape();
    void pollInput();
    bool capturingShortcut();
    float limitX();
    float limitY();
}
