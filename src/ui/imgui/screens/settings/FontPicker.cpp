#include "ui/imgui/screens/settings/FontPicker.h"
#include "ui/imgui/panel/FontCatalog.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/lyrics/LyricFonts.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/widget/InputWidget.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace FontPicker {

    namespace {
        constexpr const char* DIALOG = "fontPicker";
        constexpr const char* FIND = "fontPicker#find";
        constexpr float WIDTH = 480.0f;
        constexpr float ROW = 30.0f;
        constexpr float LIST_H = ROW * 8.0f;
        constexpr float STYLE_W = 160.0f;
        constexpr float GUTTER = 12.0f;
        constexpr float RAIL = 8.0f;
        constexpr float PREVIEW_H = 68.0f;
        constexpr float PREVIEW_SIZE = 24.0f;
        constexpr float HEIGHT = Dialog::HEADER + Dialog::FIELD_H + Dialog::SPACE + LIST_H + Dialog::SPACE + PREVIEW_H +
                Dialog::GAP + Dialog::FOOTER;
        constexpr int FIND_LIMIT = 40;
        constexpr int SCROLL_HEFT = 600;
        constexpr int MOTION_HEFT = 500;
        constexpr int UI_HEFT = 400;
        const char* const SAMPLE = "晚风吹过旧街角 Lyrics 0123";

        struct Lane {
            float target = 0.0f;
            float shown = 0.0f;
        };

        int slot = 0;
        bool uiMode = false;
        LyricFonts::Choice picked;
        std::vector<int> shown;
        std::string builtQuery;
        bool built = false;
        bool reveal = false;
        Lane familyLane;
        Lane styleLane;

        std::string lowered(const std::string& text) {
            std::string out = text;
            for (char& c : out) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return out;
        }

        bool sameFace(int saved, int listed) {
            return saved == listed || ((saved >> 16) == 0 && (saved & 0xFFFF) == (listed & 0xFFFF));
        }

        bool holds(const FontCatalog::Family& family) {
            if (picked.file.empty()) {
                return false;
            }
            if (picked.name == family.name) {
                return true;
            }
            return std::any_of(family.styles.begin(), family.styles.end(), [](const FontCatalog::Style& style) {
                return style.file == picked.file && sameFace(picked.face, style.face);
            });
        }

        void preview() {
            UiFont::LyricFont font;
            font.file = picked.file;
            font.face = picked.face;
            font.weight = picked.weight;
            UiFont::requestLyricFont(UiFont::LYRIC_PREVIEW, font);
            ThemeFonts::suspendUserFont(uiMode && picked.file.empty());
        }

        void rebuild(const std::string& query) {
            const std::vector<FontCatalog::Family>& families = FontCatalog::families();
            std::string needle = lowered(query);
            shown.clear();
            for (size_t i = 0; i < families.size(); i++) {
                if (needle.empty() || lowered(families[i].name).find(needle) != std::string::npos ||
                    lowered(families[i].alias).find(needle) != std::string::npos) {
                    shown.push_back((int) i);
                }
            }
            builtQuery = query;
            built = true;
            familyLane = Lane();
            if (reveal && needle.empty() && !picked.file.empty()) {
                for (size_t i = 0; i < shown.size(); i++) {
                    if (holds(families[(size_t) shown[i]])) {
                        float limit = std::max(0.0f, (float) (shown.size() + 1) * ROW - LIST_H);
                        float at = std::clamp(((float) i - 2.0f) * ROW, 0.0f, limit);
                        familyLane.target = at;
                        familyLane.shown = at;
                        break;
                    }
                }
            }
            reveal = false;
        }

        void choose(const FontCatalog::Family& family, const FontCatalog::Style& style) {
            picked.name = family.name;
            picked.style = style.name;
            picked.file = style.file;
            picked.face = style.face;
            picked.weight = style.weight;
            preview();
        }

        float scroll(Lane& lane, float x, float y, float w, float h, float content) {
            float limit = std::max(0.0f, content - h);
            if (NewUi::hit(x, y, w, h) && NewUi::wheel() != 0.0f) {
                lane.target -= NewUi::wheel() * ROW * 2.0f;
            }
            lane.target = std::clamp(lane.target, 0.0f, limit);
            lane.shown = std::clamp(UiRender::approach(lane.shown, lane.target, 18.0f), 0.0f, limit);
            if (std::fabs(lane.shown - lane.target) > 0.1f) {
                UiState::keepAnimating();
            }
            return UiRender::snapLayout(lane.shown);
        }

        void thumb(const Lane& lane, float x, float y, float h, float content) {
            if (content <= h + 0.5f) {
                return;
            }
            float size = std::max(24.0f, h * h / content);
            float at = lane.shown / (content - h) * (h - size);
            UiRender::roundRect(x, y + at, 3.0f, size, 1.5f, UiTheme::textFaint());
        }

        bool row(const std::string& id, const std::string& text, float x, float y, float w, bool selected, bool live) {
            bool hovered = live && NewUi::hit(x, y, w, ROW);
            float lit = UiState::motion(id, hovered ? 1.0f : 0.0f, 20.0f);
            if (selected) {
                UiRender::roundRect(x, y + 1.0f, w, ROW - 2.0f, 6.0f, UiTheme::accentSoft(46));
            } else if (lit > 0.01f) {
                UiRender::roundRect(x, y + 1.0f, w, ROW - 2.0f, 6.0f, UiTheme::overlay(Ui::round(16 * lit)));
            }
            uint32_t ink = selected ? UiTheme::textPrimary()
                                    : UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit);
            UiRender::textLine(UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w - 20.0f), x + 10.0f, y,
                               ROW, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (hovered) {
                UiCursor::hand();
                if (NewUi::click(x, y, w, ROW)) {
                    UiSound::request(UiSound::TICK);
                    return true;
                }
            }
            return false;
        }

        void findField(float x, float y, float w) {
            bool focused = UiInput::isFocused(FIND);
            bool hovered = NewUi::hit(x, y, w, Dialog::FIELD_H);
            UiRender::roundRect(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS, UiTheme::surfaceRaised());
            if (focused) {
                UiRender::outline(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS, UiTheme::accent());
            } else if (hovered) {
                UiRender::outline(x, y, w, Dialog::FIELD_H, Dialog::FIELD_RADIUS,
                                  UiTheme::border(UiTheme::outlineSoft()));
            }
            UiWidgets::icon(Ui::glyph(Icon::SEARCH), x + 16.0f, y + Dialog::FIELD_H * 0.5f, UiTheme::textMuted(),
                            12.0f);
            InputWidget input(FIND);
            input.area(x + 30.0f, std::max(20.0f, w - 40.0f), UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(FIND_LIMIT)
                    .hint("搜索字体")
                    .bounds(x, y, w - 6.0f, Dialog::FIELD_H);
            input.paint();
        }

        void families(float x, float y, float w) {
            const std::vector<FontCatalog::Family>& all = FontCatalog::families();
            bool leading = builtQuery.empty();
            int count = (int) shown.size() + (leading ? 1 : 0);
            float content = (float) count * ROW;
            float offset = scroll(familyLane, x, y, w, LIST_H, content);
            bool inside = NewUi::hit(x, y, w, LIST_H);
            float rowW = content > LIST_H + 0.5f ? w - RAIL : w;
            UiRender::scissor(x, y, w, LIST_H);
            int first = std::max(0, (int) std::floor(offset / ROW));
            int last = std::min(count - 1, (int) std::ceil((offset + LIST_H) / ROW));
            for (int i = first; i <= last; i++) {
                float rowY = y + (float) i * ROW - offset;
                if (leading && i == 0) {
                    if (row("fontPicker#default", "默认字体", x, rowY, rowW, picked.file.empty(), inside)) {
                        picked = LyricFonts::Choice();
                        preview();
                    }
                    continue;
                }
                int index = shown[(size_t) (i - (leading ? 1 : 0))];
                const FontCatalog::Family& family = all[(size_t) index];
                bool selected = holds(family);
                if (row("fontPicker#family#" + std::to_string(index), family.name, x, rowY, rowW, selected, inside) &&
                    !selected) {
                    int preferred = uiMode ? UI_HEFT : (slot == UiFont::LYRIC_SCROLL ? SCROLL_HEFT : MOTION_HEFT);
                    const FontCatalog::Style* style = FontCatalog::pick(family, preferred);
                    if (style != nullptr) {
                        choose(family, *style);
                        styleLane = Lane();
                    }
                }
            }
            UiRender::unscissor();
            thumb(familyLane, x + w - 3.0f, y, LIST_H, content);
            if (count == 0) {
                Page::centredText("没有找到字体", x + w * 0.5f, y, LIST_H, UiTheme::textMuted(),
                                  UiWidgets::TEXT_CONTROL);
            }
        }

        void styles(float x, float y, float w) {
            if (picked.file.empty()) {
                return;
            }
            const FontCatalog::Family* family = nullptr;
            for (const FontCatalog::Family& item : FontCatalog::families()) {
                if (holds(item)) {
                    family = &item;
                    break;
                }
            }
            if (family == nullptr) {
                return;
            }
            int count = (int) family->styles.size();
            int chosen = -1;
            for (int pass = 0; pass < 2 && chosen < 0; pass++) {
                for (int i = 0; i < count; i++) {
                    const FontCatalog::Style& style = family->styles[(size_t) i];
                    if (style.file == picked.file && sameFace(picked.face, style.face) &&
                        style.weight == picked.weight && (pass == 1 || style.name == picked.style)) {
                        chosen = i;
                        break;
                    }
                }
            }
            float content = (float) count * ROW;
            float offset = scroll(styleLane, x, y, w, LIST_H, content);
            bool inside = NewUi::hit(x, y, w, LIST_H);
            float rowW = content > LIST_H + 0.5f ? w - RAIL : w;
            UiRender::scissor(x, y, w, LIST_H);
            for (int i = 0; i < count; i++) {
                float rowY = y + (float) i * ROW - offset;
                if (rowY + ROW < y || rowY > y + LIST_H) {
                    continue;
                }
                const FontCatalog::Style& style = family->styles[(size_t) i];
                bool selected = i == chosen;
                if (row("fontPicker#style#" + std::to_string(i), style.name, x, rowY, rowW, selected, inside) &&
                    !selected) {
                    choose(*family, style);
                }
            }
            UiRender::unscissor();
            thumb(styleLane, x + w - 3.0f, y, LIST_H, content);
        }

        void body(float x, float y, float w, float h) {
            const char* heading =
                    uiMode ? "界面字体" : (slot == UiFont::LYRIC_SCROLL ? "滚动歌词字体" : "动态歌词字体");
            if (Dialog::header(DIALOG, heading, x, y, w)) {
                return;
            }
            float left = x + Dialog::PAD;
            float width = w - Dialog::PAD * 2.0f;
            float top = y + Dialog::HEADER;
            findField(left, top, width);
            float listY = top + Dialog::FIELD_H + Dialog::SPACE;
            if (!FontCatalog::ready()) {
                UiState::keepAnimating();
                Page::spinner(left + width * 0.5f, listY + LIST_H * 0.5f - 14.0f, 9.0f, UiTheme::textMuted());
                Page::centredText("正在读取字体列表", left + width * 0.5f, listY + LIST_H * 0.5f + 4.0f, 20.0f,
                                  UiTheme::textMuted(), UiWidgets::TEXT_CONTROL);
            } else {
                std::string query = UiInput::get(FIND);
                if (!built || query != builtQuery) {
                    rebuild(query);
                }
                float familyW = width - STYLE_W - GUTTER * 2.0f - 1.0f;
                families(left, listY, familyW);
                UiRender::rect(left + familyW + GUTTER, listY, 1.0f, LIST_H, UiTheme::divider());
                styles(left + width - STYLE_W, listY, STYLE_W);
            }
            float previewY = listY + LIST_H + Dialog::SPACE;
            UiRender::roundRect(left, previewY, width, PREVIEW_H, Dialog::FIELD_RADIUS, UiTheme::surfaceSunken());
            int family = UiFont::PREVIEW;
            if (picked.file.empty()) {
                family = uiMode ? UiFont::MEDIUM : (slot == UiFont::LYRIC_SCROLL ? UiFont::STRONG : UiFont::SERIF);
            }
            std::string sample = UiFont::fitEnd(SAMPLE, family, PREVIEW_SIZE, width - 32.0f);
            float sampleW = UiFont::width(sample, family, PREVIEW_SIZE);
            UiRender::textLine(sample, left + (width - sampleW) * 0.5f, previewY, PREVIEW_H, UiTheme::textPrimary(),
                               family, PREVIEW_SIZE);
            Dialog::fit(previewY + PREVIEW_H);
            int pressed =
                    Dialog::footer(x, y, w, h, {{"fontPicker#cancel", "取消"}, {"fontPicker#confirm", "确定", true}});
            if (pressed == 1) {
                if (uiMode) {
                    ThemeFonts::Choice choice;
                    choice.name = picked.name;
                    choice.style = picked.style;
                    choice.file = picked.file;
                    choice.face = picked.face;
                    choice.weight = picked.weight;
                    if (!choice.file.empty()) {
                        for (const FontCatalog::Family& item : FontCatalog::families()) {
                            if (holds(item)) {
                                int boldTarget = std::clamp(picked.weight > 0 ? picked.weight + 200 : 700, 600, 700);
                                if (const FontCatalog::Style* bold = FontCatalog::pick(item, boldTarget)) {
                                    choice.boldFile = bold->file;
                                    choice.boldFace = bold->face;
                                    choice.boldWeight = bold->weight;
                                }
                                break;
                            }
                        }
                    }
                    ThemeFonts::setUserFont(choice);
                } else {
                    LyricFonts::set(slot, picked);
                }
                Dialog::close();
                return;
            }
            if (pressed == 0) {
                Dialog::close();
            }
        }

        void closed() {
            UiFont::requestLyricFont(UiFont::LYRIC_PREVIEW, UiFont::LyricFont());
            ThemeFonts::suspendUserFont(false);
            if (UiInput::isFocused(FIND)) {
                UiInput::focused.clear();
            }
        }
    }

    void open(int target) {
        uiMode = false;
        slot = target;
        picked = LyricFonts::current(slot);
        built = false;
        reveal = true;
        familyLane = Lane();
        styleLane = Lane();
        UiInput::set(FIND, "");
        FontCatalog::load();
        preview();
        Dialog::open(DIALOG, WIDTH, HEIGHT, body, closed);
    }

    void openUi() {
        uiMode = true;
        slot = 0;
        ThemeFonts::Choice current = ThemeFonts::userFont();
        picked = LyricFonts::Choice();
        picked.name = current.name;
        picked.style = current.style;
        picked.file = current.file;
        picked.face = current.face;
        picked.weight = current.weight;
        built = false;
        reveal = true;
        familyLane = Lane();
        styleLane = Lane();
        UiInput::set(FIND, "");
        FontCatalog::load();
        preview();
        Dialog::open(DIALOG, WIDTH, HEIGHT, body, closed);
    }
}
