#include "UiSelection.h"
#include "Icon.h"
#include "NewUi.h"
#include "UiCommon.h"
#include "UiCursor.h"
#include "UiFont.h"
#include "UiInput.h"
#include "UiRender.h"
#include "UiTheme.h"
#include "../menu/MenuItems.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace UiSelection {

    namespace {
        using Position = std::pair<size_t, size_t>;

        struct Row {
            const std::string& text;
            float x, y, h;
            int family;
            float size;
        };

        struct Selection {
            std::string anchorText;
            float x = 0, y = 0;
            float pressX = 0, pressY = 0;
            Position anchor, caret;
            bool dragging = false;
            bool multiClick = false;
            std::string value;
            std::vector<ImVec4> bounds;
        };

        Selection selection;
        bool seen = false;
        float excluded[4] = {};

        float width(const Row& row, size_t bytes) {
            return UiFont::width(row.text.substr(0, bytes), row.family, row.size);
        }

        size_t offset(const Row& row, float x, bool onGlyph = false) {
            size_t lo = 0, hi = row.text.size();
            while (lo < hi) {
                size_t mid = (lo + hi) / 2;
                while (mid > lo && (row.text[mid] & 0xc0) == 0x80) {
                    --mid;
                }
                size_t next = mid + 1;
                while (next < hi && (row.text[next] & 0xc0) == 0x80) {
                    ++next;
                }
                float edge = width(row, next);
                if (x < row.x + (onGlyph ? edge : (width(row, mid) + edge) * 0.5f)) {
                    hi = mid;
                } else {
                    lo = next;
                }
            }
            return lo;
        }

        bool insideClip() {
            ImDrawList* list = UiRender::drawList();
            ImVec2 p = ImGui::GetIO().MousePos;
            ImVec2 a = list->GetClipRectMin(), b = list->GetClipRectMax();
            return p.x >= a.x && p.x < b.x && p.y >= a.y && p.y < b.y;
        }

        std::string selected(std::span<const Row> rows, Position first, Position last, std::string_view source) {
            std::string result;
            size_t previous = 0;
            for (size_t i = source.empty() ? first.first : 0; i <= last.first; ++i) {
                const auto& text = rows[i].text;
                size_t at = source.empty() ? source.npos : source.find(text, previous);
                if (i < first.first) {
                    if (at != source.npos) {
                        previous = at + text.size();
                    }
                    continue;
                }
                size_t start = i == first.first ? first.second : 0;
                size_t end = i == last.first ? last.second : text.size();
                if (i != first.first) {
                    auto gap = source.substr(previous, at - previous);
                    if (at == source.npos || gap.find_first_not_of(" \r\n\t") != gap.npos) {
                        result += '\n';
                    } else {
                        result += gap;
                    }
                }
                result.append(text, start, end - start);
                if (at != source.npos) {
                    previous = at + text.size();
                }
            }
            return result;
        }

        void selectUnit(std::span<const Row> rows, size_t index, std::string_view source, bool word) {
            size_t first = 0, last = rows.size() - 1;
            size_t previous = 0;
            std::vector<size_t> starts;
            for (size_t i = 0; i < rows.size(); ++i) {
                const auto& text = rows[i].text;
                size_t at = source.empty() ? source.npos : source.find(text, previous);
                bool continued = false;
                if (at != source.npos) {
                    continued = i > 0 && starts.back() != source.npos && !text.empty() && !rows[i - 1].text.empty() &&
                            source.substr(previous, at - previous).find_first_not_of(" \t") == source.npos;
                    previous = at + text.size();
                }
                if (!continued) {
                    if (i > index) {
                        last = i - 1;
                        break;
                    }
                    first = i;
                }
                starts.push_back(at);
            }
            if (starts[index] == source.npos) {
                source = rows[index].text;
                starts[index] = 0;
            }
            size_t begin = starts[first], end = starts[last] + rows[last].text.size();
            if (word) {
                std::string paragraph(source.substr(begin, end - begin));
                size_t hit = starts[index] - begin + selection.anchor.second;
                auto [from, to] = UiInput::wordRange(paragraph, Ui::length(paragraph.substr(0, hit)));
                end = begin + Ui::byteOffset(paragraph, to);
                begin += Ui::byteOffset(paragraph, from);
                while (first < index && starts[first + 1] <= begin) {
                    ++first;
                }
                while (last > index && starts[last] >= end) {
                    --last;
                }
            }
            selection.anchor = {first, begin - starts[first]};
            selection.caret = {last, end - starts[last]};
            selection.anchorText = rows[first].text;
            selection.x = rows[first].x;
            selection.y = rows[first].y;
            selection.value = source.substr(begin, end - begin);
        }
    }

    static bool tracking() {
        return !selection.anchorText.empty();
    }

    bool beginFrame() {
        seen = false;
        if (NewUi::rightClick && !selection.value.empty() && UiInput::focused.empty()) {
            ImVec2 p = ImGui::GetIO().MousePos;
            for (const ImVec4& rect : selection.bounds) {
                if (p.x >= rect.x && p.x < rect.z && p.y >= rect.y && p.y < rect.w) {
                    NewUi::rightClick = false;
                    auto copy = ActionMenuItem::make("复制", Icon::COPY, [value = selection.value] {
                        UiInput::setClipboard(value);
                    });
                    NewUi::openMenu("text#selection", MenuItems{copy->keys("Ctrl+C")}, NewUi::mouseX, NewUi::mouseY,
                                    140.0f);
                    break;
                }
            }
        }
        selection.bounds.clear();
        if (NewUi::pendingClick || NewUi::rightClick || !UiInput::focused.empty()) {
            selection = {};
        }
        if (tracking() && (NewUi::mouseDown || NewUi::pendingRelease) &&
            std::hypot(NewUi::mouseX - selection.pressX, NewUi::mouseY - selection.pressY) >= 3.0f) {
            selection.dragging = true;
        }
        return (selection.dragging || selection.multiClick) && (NewUi::mouseDown || NewUi::pendingRelease);
    }

    void endFrame() {
        if (!seen || (!NewUi::mouseDown && selection.value.empty())) {
            selection = {};
        }
    }

    bool keyPressed(int key) {
        if (selection.value.empty() || !UiInput::focused.empty()) {
            return false;
        }
        if (key == ImGuiKey_Escape) {
            selection = {};
            return true;
        }
        if (key == ImGuiKey_C && UiInput::ctrlDown()) {
            UiInput::setClipboard(selection.value);
            return true;
        }
        return false;
    }

    void exclude(float x, float y, float w, float h) {
        excluded[0] = x;
        excluded[1] = y;
        excluded[2] = w;
        excluded[3] = h;
    }

    static bool shielded() {
        return excluded[2] > 0.0f && excluded[3] > 0.0f && NewUi::mouseX >= excluded[0] &&
                NewUi::mouseX <= excluded[0] + excluded[2] && NewUi::mouseY >= excluded[1] &&
                NewUi::mouseY <= excluded[1] + excluded[3];
    }

    static void block(std::span<const Row> rows, std::string_view source = {}) {
        if (rows.empty() || UiRender::alphaMul < 0.5f || UiRender::scale() <= 0.0f) {
            return;
        }
        float mx = (NewUi::mouseX * UiRender::uiScale - UiRender::transformX(0)) / UiRender::scale();
        float my = (NewUi::mouseY * UiRender::uiScale - UiRender::transformY(0)) / UiRender::scale();
        if (!tracking() || NewUi::pendingClick) {
            if (shielded()) {
                return;
            }
            for (size_t i = 0; i < rows.size(); ++i) {
                const Row& row = rows[i];
                if (my < row.y || my >= row.y + row.h || mx < row.x || row.text.empty()) {
                    continue;
                }
                float w = UiFont::width(row.text, row.family, row.size);
                float scale = UiRender::scale() / UiRender::uiScale;
                if (mx >= row.x + w || !insideClip() ||
                    !NewUi::hit(UiRender::transformX(row.x) / UiRender::uiScale,
                                UiRender::transformY(row.y) / UiRender::uiScale, w * scale, row.h * scale)) {
                    continue;
                }
                UiCursor::text();
                if (NewUi::pendingClick && !NewUi::clickConsumed) {
                    NewUi::clickConsumed = true;
                    selection.anchorText = row.text;
                    selection.x = row.x;
                    selection.y = row.y;
                    selection.pressX = NewUi::mouseX;
                    selection.pressY = NewUi::mouseY;
                    int clicks = ImGui::GetMouseClickedCount(ImGuiMouseButton_Left);
                    selection.anchor = selection.caret = {i, offset(row, mx, clicks == 2)};
                    selection.multiClick = clicks >= 2;
                    if (selection.multiClick) {
                        selectUnit(rows, i, source, clicks == 2);
                    }
                    seen = true;
                }
                return;
            }
            return;
        }
        size_t index = selection.anchor.first;
        if (seen || index >= rows.size()) {
            return;
        }
        const Row& anchor = rows[index];
        if (anchor.text != selection.anchorText || std::abs(anchor.x - selection.x) > 1.0f ||
            std::abs(anchor.y - selection.y) >= anchor.h) {
            return;
        }
        seen = true;
        selection.y = rows[index].y;
        if (!selection.multiClick && selection.dragging && (NewUi::mouseDown || NewUi::pendingRelease)) {
            UiCursor::text();
            size_t i = 0;
            while (i + 1 < rows.size() && my >= (rows[i].y + rows[i].h + rows[i + 1].y) * 0.5f) {
                ++i;
            }
            Position next{i, offset(rows[i], mx)};
            if (next != selection.caret) {
                selection.caret = next;
                auto [first, last] = std::minmax(selection.anchor, selection.caret);
                selection.value = selected(rows, first, last, source);
            }
        }
        auto [first, last] = std::minmax(selection.anchor, selection.caret);
        if (last.first >= rows.size() || first.second > rows[first.first].text.size() ||
            last.second > rows[last.first].text.size()) {
            selection = {};
            return;
        }
        for (size_t i = first.first; i <= last.first; ++i) {
            const Row& row = rows[i];
            float left = i == first.first ? width(row, first.second) : 0.0f;
            float right = width(row, i == last.first ? last.second : row.text.size());
            if (right > left) {
                float u = UiRender::unit();
                ImVec2 a = UiRender::drawList()->GetClipRectMin(), b = UiRender::drawList()->GetClipRectMax();
                selection.bounds.emplace_back(std::max(a.x, UiRender::transformX(row.x + left) * u),
                                              std::max(a.y, UiRender::transformY(row.y) * u),
                                              std::min(b.x, UiRender::transformX(row.x + right) * u),
                                              std::min(b.y, UiRender::transformY(row.y + row.h) * u));
                UiRender::roundRect(row.x + left, row.y, right - left, row.h, 2.0f, UiTheme::selection());
            }
        }
    }

    void paragraph(std::span<const std::string> lines, float x, float y, float h, int family, float size,
                   std::string_view source) {
        if (lines.empty() || (!tracking() && (NewUi::mouseY * UiRender::uiScale < UiRender::transformY(y) ||
                NewUi::mouseY * UiRender::uiScale > UiRender::transformY(y + h * (float) lines.size())))) {
            return;
        }
        std::vector<Row> rows;
        rows.reserve(lines.size());
        for (const auto& line : lines) {
            rows.push_back({line, x, y, h, family, size});
            y += h;
        }
        block(rows, source);
    }

    void span(const std::string& value, float x, float y, float h, int family, float size) {
        Row row{value, x, y, h, family, size};
        block({&row, 1});
    }

    void textLine(const std::string& value, float x, float y, float h, uint32_t rgba, int family, float size,
                  float lineSize) {
        span(value, x, y, h, family, size);
        UiRender::textLine(value, x, y, h, rgba, family, size, lineSize);
    }
}
