#include "ui/imgui/screens/shell/TextArea.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiIme.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace TextArea {

    namespace {
        constexpr float PAD_X = 12.0f;
        constexpr float PAD_Y = 9.0f;
        constexpr float LINE = 22.0f;
        constexpr float CARET_H = 15.0f;
        constexpr float COUNTER_H = 20.0f;
        constexpr float RADIUS = 9.0f;
        constexpr long long MULTI_CLICK_MS = 450;

        struct Layout {
            std::string text;
            float width = -1.0f;
            std::vector<int> starts;
            std::vector<int> ends;
            std::vector<float> widths;
            std::vector<float> xs;
            std::vector<int> lines;
            std::vector<int> bytes;
        };

        std::unordered_map<std::string, Layout> layouts;
        std::unordered_map<std::string, float> scrolls;
        std::unordered_map<std::string, int> lastCaret;
        std::unordered_set<std::string> areas;
        std::string dragging;
        std::string clickId;
        long long clickAt = 0;
        float clickX = 0.0f;
        float clickY = 0.0f;
        int clicks = 0;

        int family() {
            return UiFont::MEDIUM;
        }

        float size() {
            return UiWidgets::TEXT_CONTROL;
        }

        int byteLength(unsigned char lead) {
            if (lead < 0x80) {
                return 1;
            }
            if ((lead >> 5) == 0x6) {
                return 2;
            }
            if ((lead >> 4) == 0xE) {
                return 3;
            }
            if ((lead >> 3) == 0x1E) {
                return 4;
            }
            return 1;
        }

        void build(Layout& layout, const std::string& text, float width) {
            layout.text = text;
            layout.width = width;
            layout.starts.clear();
            layout.ends.clear();
            layout.widths.clear();
            layout.bytes.clear();
            std::vector<std::string> glyphs;
            for (size_t i = 0; i < text.size();) {
                int length = std::min<int>(byteLength((unsigned char) text[i]), (int) (text.size() - i));
                glyphs.push_back(text.substr(i, (size_t) length));
                layout.bytes.push_back((int) i);
                i += (size_t) length;
            }
            int count = (int) glyphs.size();
            layout.xs.assign((size_t) count + 1, 0.0f);
            layout.lines.assign((size_t) count + 1, 0);
            std::vector<float> advance((size_t) count, 0.0f);
            for (int i = 0; i < count; i++) {
                advance[(size_t) i] =
                        glyphs[(size_t) i] == "\n" ? 0.0f : UiFont::width(glyphs[(size_t) i], family(), size());
            }
            int line = 0;
            int start = 0;
            float cursor = 0.0f;
            int breakAfter = -1;
            int i = 0;
            while (i < count) {
                const std::string& glyph = glyphs[(size_t) i];
                if (glyph == "\n") {
                    layout.xs[(size_t) i] = cursor;
                    layout.lines[(size_t) i] = line;
                    layout.starts.push_back(start);
                    layout.ends.push_back(i);
                    layout.widths.push_back(cursor);
                    line++;
                    start = i + 1;
                    cursor = 0.0f;
                    breakAfter = -1;
                    i++;
                    continue;
                }
                float w = advance[(size_t) i];
                if (cursor + w > width && i > start) {
                    int cut = breakAfter > start && glyph != " " ? breakAfter : i;
                    layout.starts.push_back(start);
                    layout.ends.push_back(cut);
                    layout.widths.push_back(cut == i ? cursor : layout.xs[(size_t) cut]);
                    line++;
                    start = cut;
                    cursor = 0.0f;
                    breakAfter = -1;
                    i = cut;
                    continue;
                }
                layout.xs[(size_t) i] = cursor;
                layout.lines[(size_t) i] = line;
                cursor += w;
                if (glyph == " ") {
                    breakAfter = i + 1;
                }
                i++;
            }
            layout.xs[(size_t) count] = cursor;
            layout.lines[(size_t) count] = line;
            layout.starts.push_back(start);
            layout.ends.push_back(count);
            layout.widths.push_back(cursor);
        }

        const Layout& layoutOf(const std::string& id, const std::string& text, float width) {
            Layout& layout = layouts[id];
            if (layout.width != width || layout.text != text) {
                build(layout, text, width);
            }
            return layout;
        }

        float caretX(const Layout& layout, int index) {
            index = std::clamp(index, 0, (int) layout.xs.size() - 1);
            return layout.xs[(size_t) index];
        }

        int caretLine(const Layout& layout, int index) {
            index = std::clamp(index, 0, (int) layout.lines.size() - 1);
            return layout.lines[(size_t) index];
        }

        int indexAt(const Layout& layout, float x, float y, bool onGlyph = false) {
            int count = (int) layout.starts.size();
            int line = std::clamp((int) std::floor(y / LINE), 0, count - 1);
            int from = layout.starts[(size_t) line];
            int to = layout.ends[(size_t) line];
            int best = from;
            float bestDistance = 1e9f;
            for (int j = from; j <= to; j++) {
                float at = j == to ? layout.widths[(size_t) line] : layout.xs[(size_t) j];
                if (onGlyph && (x < at || j == to)) {
                    return std::max(from, j - 1);
                }
                float distance = std::fabs(at - x);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = j;
                }
            }
            return best;
        }

        void install() {
            static bool installed = false;
            if (installed) {
                return;
            }
            installed = true;
            auto previous = NewUi::hooks.commitInput;
            NewUi::hooks.commitInput = [previous](const std::string& target) {
                if (areas.count(target) > 0) {
                    if (UiInput::hasSelection(target) ||
                        UiInput::utf8Length(UiInput::get(target)) < UiInput::limit(target)) {
                        UiInput::snapshot(target, false);
                        UiInput::replaceSelection(target, "\n");
                    }
                    return;
                }
                if (previous) {
                    previous(target);
                    return;
                }
                UiInput::blur();
            };
        }
    }

    void draw(const std::string& id, float x, float y, float w, float h, const std::string& hint, int limit,
              bool blocked, bool framed) {
        install();
        areas.insert(id);
        bool focused = UiInput::isFocused(id);
        bool inside = !blocked && NewUi::hit(x, y, w, h);
        if (framed) {
            UiRender::roundRect(x, y, w, h, RADIUS, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, h, RADIUS, UiTheme::accent());
            } else if (inside) {
                UiRender::outline(x, y, w, h, RADIUS, UiTheme::border(UiTheme::outlineSoft()));
            }
        }
        std::string value = UiInput::get(id);
        bool composing = focused && UiIme::active();
        int caret = UiInput::caret(id);
        int imeFrom = 0;
        int imeTo = 0;
        std::string shown = value;
        if (composing) {
            const std::string& ime = UiIme::text();
            imeFrom = UiInput::selectionStart(id);
            imeTo = imeFrom + Ui::length(ime);
            shown = Ui::substring(value, 0, imeFrom) + ime +
                    Ui::substring(value, UiInput::selectionEnd(id), Ui::length(value));
            caret = imeFrom + std::max(0, std::min(UiIme::caret(), imeTo - imeFrom));
        }
        float textX = x + PAD_X;
        float textY = y + PAD_Y;
        float textW = std::max(20.0f, w - PAD_X * 2.0f);
        float viewH = std::max(LINE, h - PAD_Y * 2.0f - (framed ? COUNTER_H : 0.0f));
        const Layout& layout = layoutOf(id, shown, textW);
        float contentH = (float) layout.starts.size() * LINE;
        float maxScroll = std::max(0.0f, contentH - viewH);
        float& scroll = scrolls[id];
        if (inside && NewUi::wheel() != 0.0f && maxScroll > 0.0f) {
            scroll -= NewUi::wheel() * LINE * 2.0f;
        }
        int line = caretLine(layout, caret);
        auto previousCaret = lastCaret.find(id);
        if (focused && (previousCaret == lastCaret.end() || previousCaret->second != caret)) {
            float caretTop = (float) line * LINE;
            if (caretTop < scroll) {
                scroll = caretTop;
            } else if (caretTop + LINE > scroll + viewH) {
                scroll = caretTop + LINE - viewH;
            }
        }
        lastCaret[id] = caret;
        scroll = std::clamp(scroll, 0.0f, maxScroll);
        if (inside) {
            UiCursor::text();
        }
        if (focused) {
            NewUi::holdFocus(x, y, w, h);
        }
        if (!blocked && NewUi::press(x, y, w, h)) {
            if (!focused) {
                UiInput::focus(id, limit);
            }
            const Layout& current = layoutOf(id, value, textW);
            long long now = Ui::millis();
            bool same = clickId == id && now - clickAt < MULTI_CLICK_MS && std::fabs(NewUi::mouseX - clickX) < 5.0f &&
                    std::fabs(NewUi::mouseY - clickY) < 5.0f;
            clicks = same ? clicks + 1 : 1;
            clickId = id;
            clickAt = now;
            clickX = NewUi::mouseX;
            clickY = NewUi::mouseY;
            int index = indexAt(current, NewUi::mouseX - textX, NewUi::mouseY - textY + scroll, clicks >= 2);
            if (clicks >= 3) {
                auto text = Ui::decode(value);
                int from = index, to = index;
                while (from > 0 && text[from - 1] != '\n' && text[from - 1] != '\r') {
                    --from;
                }
                while (to < (int) text.size() && text[to] != '\n' && text[to] != '\r') {
                    ++to;
                }
                UiInput::selectRange(id, from, to);
            } else if (clicks == 2) {
                if (index < (int) current.bytes.size() && value[current.bytes[index]] != '\n') {
                    UiInput::selectWordAt(id, index);
                } else {
                    UiInput::moveCaret(id, index, false);
                }
            } else {
                UiInput::moveCaret(id, index, UiInput::shiftDown());
            }
            dragging = id;
            focused = true;
        }
        if (dragging == id) {
            if (!NewUi::mouseDown) {
                dragging.clear();
            } else if (clicks == 1) {
                const Layout& current = layoutOf(id, value, textW);
                UiInput::moveCaret(id, indexAt(current, NewUi::mouseX - textX, NewUi::mouseY - textY + scroll), true);
            }
        }
        UiRender::scissor(x + 2.0f, textY, w - 4.0f, viewH);
        if (shown.empty() && !focused) {
            UiRender::textLine(hint, textX, textY, LINE, UiTheme::textFaint(), family(), size());
        }
        int from = composing ? 0 : UiInput::selectionStart(id);
        int to = composing ? 0 : UiInput::selectionEnd(id);
        for (size_t k = 0; k < layout.starts.size(); k++) {
            float lineY = textY + (float) k * LINE - scroll;
            if (lineY + LINE < textY || lineY > textY + viewH) {
                continue;
            }
            int start = layout.starts[k];
            int end = layout.ends[k];
            if (focused && from < to && from <= end && to > start) {
                int a = std::max(from, start);
                int b = std::min(to, end);
                float left = caretX(layout, a);
                float right = b >= end ? layout.widths[k] + (to > end ? 4.0f : 0.0f) : caretX(layout, b);
                if (right > left) {
                    UiRender::rect(textX + left, lineY + (LINE - CARET_H) * 0.5f - 1.0f, right - left, CARET_H + 2.0f,
                                   UiTheme::selection());
                }
            }
            if (end > start) {
                UiRender::textLine(Ui::substring(shown, start, end), textX, lineY, LINE, UiTheme::textPrimary(),
                                   family(), size());
            }
            if (composing && imeTo > imeFrom) {
                int a = std::max(imeFrom, start);
                int b = std::min(imeTo, end);
                if (a < b) {
                    float left = caretX(layout, a);
                    float right = b >= end ? layout.widths[k] : caretX(layout, b);
                    UiRender::rect(textX + left, lineY + (LINE + CARET_H) * 0.5f, right - left, 1.0f,
                                   UiTheme::textPrimary());
                }
            }
        }
        if (focused) {
            float caretTop = textY + (float) line * LINE - scroll + (LINE - CARET_H) * 0.5f;
            NewUi::drawCaretAt(textX + caretX(layout, caret), caretTop, CARET_H, composing);
        }
        UiRender::unscissor();
        if (framed) {
            int remaining = std::max(0, limit - UiInput::utf8Length(value));
            UiRender::textLine(std::to_string(remaining), textX, y + h - PAD_Y - COUNTER_H, COUNTER_H,
                               remaining == 0 ? UiTheme::danger() : UiTheme::textFaint(), UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
        }
    }
}
