#include "ui/imgui/screens/lyrics/LyricsView.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsMotion.h"
#include "ui/imgui/screens/lyrics/LyricsText.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <compare>
#include <cstdio>
#include <string>
#include <vector>

namespace LyricsView {

    namespace {
        constexpr float PI = 3.14159265f;
        constexpr float INACTIVE = 0.34f;
        constexpr float BROWSE = 0.6f;
        constexpr float ANCHOR = 0.34f;
        constexpr double LEAD_MS = 280.0;
        constexpr float STIFFNESS = 150.0f;
        constexpr float DAMPING = 21.5f;
        constexpr float STEP = 1.0f / 240.0f;
        constexpr float IDLE_RETURN = 3.0f;
        constexpr float FEATHER = 0.55f;
        constexpr float LIFT = 0.05f;
        constexpr float WAVE = 0.075f;
        constexpr float GLOW = 0.2f;
        constexpr int LONG_NOTE_MS = 1000;
        constexpr size_t LONG_NOTE_CHARS = 7;
        constexpr float BLUR_STEPS[] = {1.0f, 2.2f, 3.4f, 4.6f};
        constexpr int BLUR_COUNT = 4;
        constexpr float SIGMA_SCALE = 0.75f;
        constexpr float SIGMA_MIN = 1.0f;
        constexpr float DOT_RADIUS = 0.2f;
        constexpr float DOT_SPACING = 2.9f;
        constexpr float EDGE_FADE = 0.16f;
        constexpr float TOGGLE = 30.0f;
        constexpr float TOGGLE_GAP = 6.0f;
        constexpr float VOLUME_W = 168.0f;
        constexpr float VOLUME_GAP = 8.0f;
        constexpr float VOLUME_PAD = 16.0f;
        constexpr float VOLUME_TRACK = 4.0f;
        constexpr float PAD_X = 16.0f;
        constexpr float WHEEL_ROWS = 1.8f;
        constexpr int BALANCE_STEPS = 14;
        constexpr const char* LYRIC_MENU = "menu#lyric";
        constexpr float MENU_WIDTH = 176.0f;
        constexpr float DRAG_THRESHOLD = 5.0f;
        constexpr float TOUCH_DRAG_THRESHOLD = 10.0f;
        constexpr float SELECT_RADIUS = 0.3f;
        constexpr float SELECT_PAD_X = 0.2f;
        constexpr float SELECT_PAD_Y = 0.07f;
        constexpr float SELECT_ALPHA = 0.2f;
        constexpr float EDGE_SCROLL_BASE = 160.0f;
        constexpr float EDGE_SCROLL_GAIN = 3.5f;
        constexpr float EDGE_SCROLL_MAX_OVER = 160.0f;

        struct Metrics {
            float size = 32.0f;
            float rowH = 40.0f;
            float gap = 24.0f;
            float extraSize = 18.0f;
            float extraRowH = 26.0f;
            float extraGap = 6.0f;
            float creditSize = 13.0f;
            float creditRowH = 21.0f;
            float creditGap = 3.0f;
            float dotsH = 34.0f;
            float padY = 10.0f;
            float backSize = 23.0f;
            float backRowH = 31.0f;
            float backGap = 22.0f;
            float backPadY = 8.0f;
            float noteSize = 14.0f;
            float noteRowH = 21.0f;
            float noteGap = 2.0f;
        };

        struct Token {
            std::string text;
            float x = 0.0f;
            float width = 0.0f;
            float fit = 0.0f;
            int start = 0;
            int duration = 0;
            bool emphasis = false;
        };

        struct Row {
            float y = 0.0f;
            float width = 0.0f;
            std::string text;
            bool trailingSpace = false;
            std::vector<Token> tokens;
        };

        struct Item {
            int start = 0;
            int duration = 0;
            bool interlude = false;
            bool credit = false;
            bool dynamic = false;
            bool right = false;
            bool backing = false;
            std::vector<Row> rows;
            std::vector<Row> extra;
            std::string original;
            std::string translation;
            float height = 0.0f;
            float width = 0.0f;
            float y = 0.0f;
            float goal = 0.0f;
            float velocity = 0.0f;
            float shown = 0.0f;
            float focus = 0.0f;
            float blur = 0.0f;
            float hover = 0.0f;
            float dim = INACTIVE;
        };

        std::vector<Item> items;
        unsigned builtRevision = ~0u;
        float builtWidth = -1.0f;
        bool builtTranslation = true;
        unsigned builtFonts = 0;
        int scrollIndex = -1;
        bool placed = false;
        float lineShift = 0.0f;
        float rowSpan = 0.0f;

        float alignOf(const Row& row) {
            return rowSpan > 0.0f ? std::max(0.0f, rowSpan - row.width) : 0.0f;
        }
        bool volumeOpen = false;
        bool volumeDrag = false;
        bool browsing = false;
        float browse = 0.0f;
        float browseShown = 0.0f;
        float idle = 0.0f;
        float reveal = 0.0f;
        float clock = 0.0f;
        int menuLine = -1;

        void closeLyricMenu() {
            if (NewUi::menuOwner == LYRIC_MENU) {
                NewUi::closeMenu();
            }
            menuLine = -1;
        }

        std::string timestampOf(int ms) {
            int clamped = std::max(0, ms);
            int minutes = clamped / 60000;
            int seconds = (clamped / 1000) % 60;
            int millis = clamped % 1000;
            char out[24];
            std::snprintf(out, sizeof(out), "[%02d:%02d.%03d]", minutes, seconds, millis);
            return out;
        }

        struct TextPos {
            int item = -1;
            bool extra = false;
            int row = 0;
            size_t byte = 0;

            auto operator<=>(const TextPos&) const = default;
        };

        struct VisualRow {
            int item = -1;
            bool extra = false;
            int row = 0;
            const std::string* text = nullptr;
            bool trailingSpace = false;
            float x = 0.0f;
            float y = 0.0f;
            float w = 0.0f;
            float h = 0.0f;
            int family = 0;
            float size = 0.0f;
        };

        struct SelectRect {
            float x0 = 0.0f;
            float y0 = 0.0f;
            float x1 = 0.0f;
            float y1 = 0.0f;
        };

        struct Selection {
            bool pressing = false;
            bool dragging = false;
            bool altLocked = false;
            bool hasRange = false;
            bool hadSelectionAtPress = false;
            float pressX = 0.0f;
            float pressY = 0.0f;
            float threshold = DRAG_THRESHOLD;
            int pressItem = -1;
            TextPos anchor{};
            TextPos caret{};
            std::string text;
            std::vector<SelectRect> bounds;
        };

        Selection selection;
        bool selectionHeld = false;

        void clearSelection() {
            selection = {};
        }

        float prefixWidth(const std::string& text, size_t bytes, int family, float size) {
            if (bytes == 0) {
                return 0.0f;
            }
            if (bytes >= text.size()) {
                return UiFont::width(text, family, size);
            }
            return UiFont::width(text.substr(0, bytes), family, size);
        }

        size_t byteOffsetAt(const VisualRow& row, float mx) {
            const std::string& text = *row.text;
            size_t lo = 0;
            size_t hi = text.size();
            while (lo < hi) {
                size_t mid = (lo + hi) / 2;
                while (mid > lo && ((unsigned char) text[mid] & 0xC0) == 0x80) {
                    --mid;
                }
                size_t next = mid + 1;
                while (next < hi && ((unsigned char) text[next] & 0xC0) == 0x80) {
                    ++next;
                }
                float leftW = prefixWidth(text, mid, row.family, row.size);
                float rightW = prefixWidth(text, next, row.family, row.size);
                if (mx < row.x + (leftW + rightW) * 0.5f) {
                    hi = mid;
                } else {
                    lo = next;
                }
            }
            return lo;
        }

        std::vector<VisualRow> collectVisualRows(float x, float y, float w, const Metrics& m) {
            std::vector<VisualRow> out;
            float left = x + PAD_X;
            auto append = [&](int itemIndex, bool isExtra, const Item& item, const std::vector<Row>& rows, float rowH,
                              int family, float size) {
                float spanW = item.right ? (w - PAD_X * 2.0f) : 0.0f;
                float top = y + item.y + browseShown;
                for (int r = 0; r < (int) rows.size(); r++) {
                    const Row& row = rows[(size_t) r];
                    if (row.text.empty()) {
                        continue;
                    }
                    VisualRow vr;
                    vr.item = itemIndex;
                    vr.extra = isExtra;
                    vr.row = r;
                    vr.text = &row.text;
                    vr.trailingSpace = row.trailingSpace;
                    vr.x = left + (spanW > 0.0f ? std::max(0.0f, spanW - row.width) : 0.0f);
                    vr.y = top + row.y;
                    vr.w = row.width;
                    vr.h = rowH;
                    vr.family = family;
                    vr.size = size;
                    out.push_back(vr);
                }
            };
            for (int i = 0; i < (int) items.size(); i++) {
                const Item& item = items[(size_t) i];
                if (item.interlude) {
                    continue;
                }
                if (item.credit) {
                    append(i, false, item, item.rows, m.creditRowH, UiFont::SCROLL_NOTE, m.creditSize);
                } else if (item.backing) {
                    append(i, false, item, item.rows, m.backRowH, UiFont::SCROLL_NOTE, m.backSize);
                    append(i, true, item, item.extra, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize);
                } else {
                    append(i, false, item, item.rows, m.rowH, UiFont::SCROLL_LYRIC, m.size);
                    append(i, true, item, item.extra, m.extraRowH, UiFont::SCROLL_NOTE, m.extraSize);
                }
            }
            return out;
        }

        TextPos textPosAt(const std::vector<VisualRow>& rows, float mx, float my, float viewTop, float viewBottom) {
            if (rows.empty()) {
                return {};
            }
            float cy = std::clamp(my, viewTop, viewBottom);
            if (cy < rows.front().y && my < rows.front().y) {
                return {rows.front().item, rows.front().extra, rows.front().row, 0};
            }
            if (cy > rows.back().y + rows.back().h && my > rows.back().y + rows.back().h) {
                return {rows.back().item, rows.back().extra, rows.back().row, rows.back().text->size()};
            }
            size_t i = 0;
            while (i + 1 < rows.size() && cy >= (rows[i].y + rows[i].h + rows[i + 1].y) * 0.5f) {
                ++i;
            }
            return {rows[i].item, rows[i].extra, rows[i].row, byteOffsetAt(rows[i], mx)};
        }

        void rebuildSelectionText(const std::vector<VisualRow>& rows) {
            if (selection.anchor == selection.caret) {
                selection.text.clear();
                selection.hasRange = false;
                return;
            }
            auto [first, last] = std::minmax(selection.anchor, selection.caret);
            std::string result;
            const VisualRow* prev = nullptr;
            for (const VisualRow& vr : rows) {
                TextPos rowStart{vr.item, vr.extra, vr.row, 0};
                TextPos rowEnd{vr.item, vr.extra, vr.row, vr.text->size()};
                if (rowEnd < first || rowStart > last) {
                    continue;
                }
                size_t b0 = (vr.item == first.item && vr.extra == first.extra && vr.row == first.row)
                        ? std::min(first.byte, vr.text->size())
                        : 0;
                size_t b1 = (vr.item == last.item && vr.extra == last.extra && vr.row == last.row)
                        ? std::min(last.byte, vr.text->size())
                        : vr.text->size();
                if (b1 <= b0) {
                    continue;
                }
                if (prev != nullptr) {
                    if (prev->item == vr.item && prev->extra == vr.extra) {
                        if (prev->trailingSpace) {
                            result += ' ';
                        }
                    } else {
                        result += '\n';
                    }
                }
                result.append(*vr.text, b0, b1 - b0);
                prev = &vr;
            }
            selection.text = std::move(result);
            selection.hasRange = !selection.text.empty();
        }

        bool hitSelectionBounds(float mx, float my) {
            for (const SelectRect& rect : selection.bounds) {
                if (mx >= rect.x0 && mx <= rect.x1 && my >= rect.y0 && my <= rect.y1) {
                    return true;
                }
            }
            return false;
        }

        bool hitVisualRow(const std::vector<VisualRow>& rows, float mx, float my) {
            for (const VisualRow& vr : rows) {
                if (mx >= vr.x && mx <= vr.x + vr.w && my >= vr.y && my <= vr.y + vr.h) {
                    return true;
                }
            }
            return false;
        }

        uint32_t white(float alpha);

        float edgeFade(float y0, float y1, float top, float bottom);

        struct SelectedRow {
            UiRender::Slab slab;
            bool fromStart = false;
            bool toEnd = false;
            int item = -1;
            bool credit = false;
            float fade = 0.0f;
            float size = 0.0f;
        };

        void drawSelectedRows(const std::vector<SelectedRow>& rows, float viewTop, float viewBottom) {
            float size = rows.front().size;
            float radius = size * SELECT_RADIUS;
            std::vector<UiRender::Slab> slabs;
            slabs.reserve(rows.size());
            for (const SelectedRow& row : rows) {
                UiRender::Slab slab = row.slab;
                slab.x0 -= row.fromStart ? size * SELECT_PAD_X : 1.5f;
                slab.x1 += row.toEnd ? size * SELECT_PAD_X : 1.5f;
                slabs.push_back(slab);
            }
            slabs.front().y0 -= size * SELECT_PAD_Y;
            slabs.back().y1 += size * SELECT_PAD_Y;
            for (size_t i = 1; i < slabs.size(); i++) {
                slabs[i - 1].y1 = slabs[i].y0 = (slabs[i - 1].y1 + slabs[i].y0) * 0.5f;
            }
            for (size_t pass = 1; pass < slabs.size(); pass++) {
                for (size_t i = 1; i < slabs.size(); i++) {
                    UiRender::Slab& a = slabs[i - 1];
                    UiRender::Slab& b = slabs[i];
                    if (rows[i - 1].fromStart && rows[i].fromStart && std::fabs(a.x0 - b.x0) < radius) {
                        a.x0 = b.x0 = std::min(a.x0, b.x0);
                    }
                    if (rows[i - 1].toEnd && rows[i].toEnd && std::fabs(a.x1 - b.x1) < radius) {
                        a.x1 = b.x1 = std::max(a.x1, b.x1);
                    }
                }
            }
            uint32_t ink = white(SELECT_ALPHA * rows.front().fade);
            std::vector<UiRender::Slab> joined;
            for (const UiRender::Slab& slab : slabs) {
                if (!joined.empty() &&
                    std::min(joined.back().x1, slab.x1) - std::max(joined.back().x0, slab.x0) < radius * 2.0f) {
                    UiRender::slabs(joined, radius, ink);
                    joined.clear();
                }
                joined.push_back(slab);
                float top = std::max(viewTop, slab.y0);
                float bottom = std::min(viewBottom, slab.y1);
                if (bottom > top) {
                    selection.bounds.push_back({slab.x0, top, slab.x1, bottom});
                }
            }
            UiRender::slabs(joined, radius, ink);
        }

        void drawSelection(const std::vector<VisualRow>& rows, const TextPos& first, const TextPos& last, float y,
                           float viewTop, float viewBottom, float alpha) {
            std::vector<SelectedRow> group;
            for (const VisualRow& row : rows) {
                TextPos rowStart{row.item, row.extra, row.row, 0};
                TextPos rowEnd{row.item, row.extra, row.row, row.text->size()};
                if (rowEnd < first || rowStart > last) {
                    continue;
                }
                size_t from = first > rowStart ? first.byte : 0;
                size_t to = last < rowEnd ? last.byte : row.text->size();
                if (to <= from) {
                    continue;
                }
                const Item& item = items[(size_t) row.item];
                float top = y + item.y + browseShown;
                SelectedRow next;
                next.fade = edgeFade(top, top + item.height, viewTop, viewBottom) * alpha;
                if (next.fade <= 0.002f) {
                    continue;
                }
                next.slab = {row.x + prefixWidth(*row.text, from, row.family, row.size), row.y,
                             row.x + prefixWidth(*row.text, to, row.family, row.size), row.y + row.h};
                next.fromStart = from == 0;
                next.toEnd = to == row.text->size();
                next.item = row.item;
                next.credit = item.credit;
                next.size = row.size;
                if (!group.empty()) {
                    const SelectedRow& back = group.back();
                    bool credits = back.credit && next.credit && std::fabs(back.fade - next.fade) < 0.02f;
                    if (back.item != next.item && !credits) {
                        drawSelectedRows(group, viewTop, viewBottom);
                        group.clear();
                    }
                }
                group.push_back(next);
            }
            if (!group.empty()) {
                drawSelectedRows(group, viewTop, viewBottom);
            }
        }

        void openLyricMenu(int index, bool synced, float x, float y, const std::string& selectedText = {}) {
            bool hasLine = index >= 0 && index < (int) items.size() && !items[(size_t) index].interlude &&
                    !items[(size_t) index].credit && !items[(size_t) index].original.empty();
            if (selectedText.empty() && !hasLine) {
                return;
            }
            if (volumeOpen) {
                volumeOpen = false;
            }
            std::string original = hasLine ? items[(size_t) index].original : std::string();
            std::string translation = hasLine ? items[(size_t) index].translation : std::string();
            int startMs = hasLine ? items[(size_t) index].start : 0;
            menuLine = selectedText.empty() && hasLine ? index : -1;
            NewUi::openMenu(
                    LYRIC_MENU,
                    [selectedText, hasLine, original, translation, startMs, synced] {
                        MenuItems entries;
                        if (!selectedText.empty()) {
                            entries.push_back(ActionMenuItem::make("复制选中内容", Icon::COPY, [selectedText] {
                                                  UiInput::setClipboard(selectedText);
                                                  Notices::add(Notices::Kind::Done, "已复制选中歌词", 1500);
                                              })->keys("Ctrl+C"));
                            if (hasLine) {
                                entries.push_back(std::make_shared<SeparatorMenuItem>());
                            }
                        }
                        if (hasLine) {
                            entries.push_back(ActionMenuItem::make("复制原文", Icon::COPY, [original] {
                                UiInput::setClipboard(original);
                                Notices::add(Notices::Kind::Done, "原文已复制", 1500);
                            }));
                            if (!translation.empty()) {
                                entries.push_back(ActionMenuItem::make("复制译文", Icon::COPY, [translation] {
                                    UiInput::setClipboard(translation);
                                    Notices::add(Notices::Kind::Done, "译文已复制", 1500);
                                }));
                            }
                            if (synced) {
                                std::string stamp = timestampOf(startMs);
                                entries.push_back(ActionMenuItem::make("复制时间戳", Icon::COPY, [stamp] {
                                                      UiInput::setClipboard(stamp);
                                                      Notices::add(Notices::Kind::Done, "时间戳已复制", 1500);
                                                  })->keys(stamp));
                            }
                        }
                        return entries;
                    },
                    x, y, MENU_WIDTH);
        }

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        float smooth(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float easeOut(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            float inverse = 1.0f - t;
            return 1.0f - inverse * inverse * inverse;
        }

        float approach(float value, float target, float speed, float dt) {
            float next = target + (value - target) * std::exp(-speed * dt);
            return std::fabs(next - target) < 0.0005f ? target : next;
        }

        Metrics metricsFor(float width) {
            Metrics m;
            m.size = std::clamp(width * 0.058f, 22.0f, 40.0f);
            m.rowH = m.size * 1.3f;
            m.gap = m.size * 0.8f;
            m.extraSize = m.size * 0.56f;
            m.extraRowH = m.extraSize * 1.5f;
            m.extraGap = m.size * 0.18f;
            m.creditSize = m.extraSize;
            m.creditRowH = m.extraRowH;
            m.creditGap = m.extraGap * 0.5f;
            m.dotsH = m.size * 1.1f;
            m.padY = m.size * 0.34f;
            m.backSize = m.size * 0.72f;
            m.backRowH = m.backSize * 1.34f;
            m.backGap = m.size * 0.68f;
            m.backPadY = m.size * 0.24f;
            m.noteSize = std::max(11.0f, m.extraSize * 0.8f);
            m.noteRowH = m.noteSize * 1.5f;
            m.noteGap = m.size * 0.06f;
            return m;
        }

        bool translationOn() {
            return LyricsFeed::translation(Config::data().value("lyricTranslation", true));
        }

        void setTranslation(bool on) {
            Config::data()["lyricTranslation"] = on;
            Config::save();
        }

        size_t charLength(unsigned char lead) {
            if (lead < 0x80) {
                return 1;
            }
            if ((lead & 0xE0) == 0xC0) {
                return 2;
            }
            if ((lead & 0xF0) == 0xE0) {
                return 3;
            }
            return (lead & 0xF8) == 0xF0 ? 4 : 1;
        }

        char32_t decodeAt(const std::string& text, size_t at, size_t length) {
            unsigned char lead = (unsigned char) text[at];
            if (length == 1) {
                return lead;
            }
            char32_t value = length == 2 ? (lead & 0x1F) : length == 3 ? (lead & 0x0F) : (lead & 0x07);
            for (size_t i = 1; i < length && at + i < text.size(); i++) {
                value = (value << 6) | ((unsigned char) text[at + i] & 0x3F);
            }
            return value;
        }

        bool wide(char32_t c) {
            return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) ||
                    (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x20000 && c <= 0x2FA1F);
        }

        std::vector<std::string> characters(const std::string& text) {
            std::vector<std::string> out;
            for (size_t at = 0; at < text.size();) {
                size_t length = std::min(charLength((unsigned char) text[at]), text.size() - at);
                out.push_back(text.substr(at, length));
                at += length;
            }
            return out;
        }

        std::string trimmedRight(const std::string& text) {
            size_t end = text.size();
            while (end > 0 && text[end - 1] == ' ') {
                end--;
            }
            return text.substr(0, end);
        }

        std::string trimmed(const std::string& text) {
            size_t start = 0;
            size_t end = text.size();
            while (start < end && text[start] == ' ') {
                start++;
            }
            while (end > start && text[end - 1] == ' ') {
                end--;
            }
            return text.substr(start, end - start);
        }

        std::vector<Token> plainTokens(const std::string& text) {
            std::vector<Token> out;
            std::string current;
            auto flush = [&]() {
                if (!current.empty()) {
                    Token token;
                    token.text = current;
                    out.push_back(std::move(token));
                    current.clear();
                }
            };
            for (size_t at = 0; at < text.size();) {
                size_t length = std::min(charLength((unsigned char) text[at]), text.size() - at);
                char32_t c = decodeAt(text, at, length);
                std::string piece = text.substr(at, length);
                if (c == ' ') {
                    current += piece;
                    flush();
                } else if (wide(c)) {
                    flush();
                    current = piece;
                    flush();
                } else {
                    current += piece;
                }
                at += length;
            }
            flush();
            return out;
        }

        bool emphasisFor(const Lyrics::Word& word) {
            if (word.duration < LONG_NOTE_MS) {
                return false;
            }
            std::string core = trimmedRight(word.text);
            size_t count = 0;
            bool letters = false;
            for (const std::string& piece : characters(core)) {
                count++;
                char32_t c = decodeAt(piece, 0, piece.size());
                if (wide(c) || std::isalnum((unsigned char) piece[0]) != 0 || piece.size() > 1) {
                    letters = true;
                }
            }
            return letters && count > 0 && count <= LONG_NOTE_CHARS;
        }

        void measure(std::vector<Token>& tokens, int family, float size) {
            for (Token& token : tokens) {
                token.width = UiFont::width(token.text, family, size);
                token.fit = UiFont::width(trimmedRight(token.text), family, size);
            }
        }

        struct Unit {
            size_t first = 0;
            size_t last = 0;
            float width = 0.0f;
            float fit = 0.0f;
        };

        std::vector<Unit> unitsOf(const std::vector<Token>& tokens, bool phrases) {
            std::vector<Unit> units;
            Unit unit;
            bool open = false;
            for (size_t i = 0; i < tokens.size(); i++) {
                if (!open) {
                    unit = Unit();
                    unit.first = i;
                    open = true;
                }
                unit.fit = unit.width + tokens[i].fit;
                unit.width += tokens[i].width;
                unit.last = i;
                bool ends = !phrases || tokens[i].text.back() == ' ' || i + 1 == tokens.size();
                if (ends) {
                    units.push_back(unit);
                    open = false;
                }
            }
            return units;
        }

        std::vector<size_t> breaks(const std::vector<Unit>& units, float width) {
            std::vector<size_t> starts;
            float x = 0.0f;
            for (size_t i = 0; i < units.size(); i++) {
                if (starts.empty() || (x > 0.0f && x + units[i].fit > width)) {
                    starts.push_back(i);
                    x = 0.0f;
                }
                x += units[i].width;
            }
            return starts;
        }

        void flow(std::vector<Token>& tokens, float maxWidth, float rowH, std::vector<Row>& rows) {
            if (tokens.empty()) {
                return;
            }
            std::vector<Unit> units = unitsOf(tokens, true);
            for (const Unit& unit : units) {
                if (unit.fit > maxWidth) {
                    units = unitsOf(tokens, false);
                    break;
                }
            }
            std::vector<size_t> starts = breaks(units, maxWidth);
            if (starts.size() > 1) {
                float total = 0.0f;
                for (const Unit& unit : units) {
                    total += unit.width;
                }
                float low = std::min(maxWidth, total / (float) starts.size());
                float high = maxWidth;
                for (int step = 0; step < BALANCE_STEPS; step++) {
                    float middle = (low + high) * 0.5f;
                    if (breaks(units, middle).size() == starts.size()) {
                        high = middle;
                    } else {
                        low = middle;
                    }
                }
                starts = breaks(units, high);
            }
            for (size_t r = 0; r < starts.size(); r++) {
                size_t from = units[starts[r]].first;
                size_t to = r + 1 < starts.size() ? units[starts[r + 1]].first : tokens.size();
                Row row;
                row.y = (float) r * rowH;
                float x = 0.0f;
                for (size_t i = from; i < to; i++) {
                    tokens[i].x = x;
                    row.width = std::max(row.width, x + tokens[i].fit);
                    row.text += tokens[i].text;
                    x += tokens[i].width;
                    row.tokens.push_back(tokens[i]);
                }
                row.trailingSpace = !row.text.empty() && row.text.back() == ' ';
                row.text = trimmedRight(row.text);
                rows.push_back(std::move(row));
            }
        }

        void textRows(const std::string& text, int family, float size, float rowH, float top, float maxWidth,
                      std::vector<Row>& rows) {
            std::vector<Token> tokens = plainTokens(text);
            measure(tokens, family, size);
            std::vector<Row> flowed;
            flow(tokens, maxWidth, rowH, flowed);
            for (Row& row : flowed) {
                row.y += top;
                row.tokens.clear();
                rows.push_back(std::move(row));
            }
        }

        std::vector<Token> backTokens(const Lyrics::Line& line) {
            std::vector<Token> tokens;
            if (line.backgroundWords.empty()) {
                std::string text = trimmedRight(line.background);
                if (!text.empty()) {
                    LyricsText::unwrap(text, text);
                    tokens = plainTokens(text);
                }
                return tokens;
            }
            std::vector<Lyrics::Word> words = line.backgroundWords;
            LyricsText::unwrap(words.front().text, words.back().text);
            for (const Lyrics::Word& word : words) {
                if (word.text.empty()) {
                    continue;
                }
                Token token;
                token.text = word.text;
                token.start = word.start;
                token.duration = word.duration;
                tokens.push_back(std::move(token));
            }
            return tokens;
        }

        void appendItems(const Lyrics::Line& line, const Metrics& m, float maxWidth, bool translation,
                         std::vector<Item>& out) {
            Item item;
            item.start = line.start;
            item.duration = line.duration;
            item.interlude = line.interlude;
            item.credit = line.credit;
            item.right = line.duet;
            if (item.interlude) {
                item.height = m.dotsH;
                out.push_back(std::move(item));
                return;
            }
            if (item.credit) {
                std::vector<Row> rows;
                textRows(line.text, UiFont::SCROLL_NOTE, m.creditSize, m.creditRowH, 0.0f, maxWidth, rows);
                item.rows = std::move(rows);
                item.height = (float) item.rows.size() * m.creditRowH;
                item.shown = 1.0f;
                for (const Row& row : item.rows) {
                    item.width = std::max(item.width, row.width);
                }
                out.push_back(std::move(item));
                return;
            }
            item.original = line.text;
            item.translation = line.translation;
            std::vector<Token> tokens;
            if (!line.words.empty()) {
                item.dynamic = true;
                for (const Lyrics::Word& word : line.words) {
                    Token token;
                    token.text = word.text;
                    token.start = word.start;
                    token.duration = word.duration;
                    token.emphasis = emphasisFor(word);
                    tokens.push_back(std::move(token));
                }
            } else {
                tokens = plainTokens(line.text);
            }
            measure(tokens, UiFont::SCROLL_LYRIC, m.size);
            flow(tokens, maxWidth, m.rowH, item.rows);
            float height = (float) item.rows.size() * m.rowH;
            if (translation && !line.translation.empty()) {
                textRows(line.translation, UiFont::SCROLL_NOTE, m.extraSize, m.extraRowH, height + m.extraGap, maxWidth,
                         item.extra);
                height += m.extraGap + (float) item.extra.size() * m.extraRowH;
            }
            item.height = height;
            item.shown = 1.0f;
            for (const Row& row : item.rows) {
                item.width = std::max(item.width, row.width);
            }
            for (const Row& row : item.extra) {
                item.width = std::max(item.width, row.width);
            }
            out.push_back(std::move(item));

            std::vector<Token> echo = backTokens(line);
            if (!echo.empty()) {
                Item back;
                back.backing = true;
                back.right = line.duet;
                back.dynamic = !line.backgroundWords.empty();
                if (back.dynamic) {
                    int minStart = echo.front().start;
                    int maxEnd = echo.front().start + echo.front().duration;
                    for (const Token& token : echo) {
                        minStart = std::min(minStart, token.start);
                        maxEnd = std::max(maxEnd, token.start + token.duration);
                    }
                    back.start = minStart;
                    back.duration = std::max(0, maxEnd - minStart);
                } else {
                    back.start = line.start;
                    back.duration = line.duration;
                }
                std::string original;
                for (const Token& token : echo) {
                    original += token.text;
                }
                back.original = trimmed(original);
                back.translation = line.backgroundTranslation;
                measure(echo, UiFont::SCROLL_NOTE, m.backSize);
                flow(echo, maxWidth, m.backRowH, back.rows);
                float backHeight = (float) back.rows.size() * m.backRowH;
                if (translation && !line.backgroundTranslation.empty()) {
                    textRows(line.backgroundTranslation, UiFont::SCROLL_NOTE, m.noteSize, m.noteRowH,
                             backHeight + m.noteGap, maxWidth, back.extra);
                    backHeight += m.noteGap + (float) back.extra.size() * m.noteRowH;
                }
                back.height = backHeight;
                back.shown = 1.0f;
                for (const Row& row : back.rows) {
                    back.width = std::max(back.width, row.width);
                }
                for (const Row& row : back.extra) {
                    back.width = std::max(back.width, row.width);
                }
                out.push_back(std::move(back));
            }
        }

        void build(float width, const Metrics& m, unsigned revision, bool translation) {
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            float maxWidth = std::max(80.0f, width - PAD_X * 2.0f);
            std::vector<Item> next;
            next.reserve(lines.size());
            for (const Lyrics::Line& line : lines) {
                appendItems(line, m, maxWidth, translation, next);
            }
            bool same = revision == builtRevision && next.size() == items.size();
            if (same) {
                for (size_t i = 0; i < next.size(); i++) {
                    next[i].y = items[i].y;
                    next[i].velocity = items[i].velocity;
                    next[i].shown = items[i].shown;
                    next[i].focus = items[i].focus;
                    next[i].blur = items[i].blur;
                    next[i].hover = items[i].hover;
                    next[i].dim = items[i].dim;
                }
            } else {
                placed = false;
                scrollIndex = -1;
                browsing = false;
                browse = 0.0f;
                browseShown = 0.0f;
                reveal = 0.0f;
                if (!LyricsFeed::offline()) {
                    closeLyricMenu();
                }
            }
            if (!LyricsFeed::offline()) {
                clearSelection();
            }
            items = std::move(next);
            builtRevision = revision;
            builtWidth = width;
            builtTranslation = translation;
            builtFonts = UiFont::lyricGeneration();
        }

        int indexAt(double ms) {
            int found = -1;
            int foundStart = -1;
            for (int i = 0; i < (int) items.size(); i++) {
                const Item& item = items[(size_t) i];
                if (item.credit) {
                    break;
                }
                if (item.start > ms) {
                    continue;
                }
                if (found < 0 || item.start > foundStart || (item.start == foundStart && !item.backing) ||
                    (!item.backing && items[(size_t) found].backing)) {
                    found = i;
                    foundStart = item.start;
                }
            }
            return found;
        }

        bool interludeLive(const Item& item, double ms) {
            return item.interlude && ms >= item.start && ms < item.start + item.duration;
        }

        void integrate(Item& item, float target, float dt) {
            float remaining = dt;
            while (remaining > 0.0f) {
                float step = std::min(remaining, STEP);
                float force = STIFFNESS * (target - item.y) - DAMPING * item.velocity;
                item.velocity += force * step;
                item.y += item.velocity * step;
                remaining -= step;
            }
            if (std::fabs(target - item.y) < 0.002f && std::fabs(item.velocity) < 0.02f) {
                item.y = target;
                item.velocity = 0.0f;
            }
        }

        float blurFor(int distance) {
            if (distance <= 0) {
                return 0.0f;
            }
            return BLUR_STEPS[std::min(distance, BLUR_COUNT) - 1];
        }

        void blurRegion(float x, float y, float w, float h, float amount, float k, bool& first) {
            float sigma = amount * k * SIGMA_SCALE;
            float weight = std::clamp(sigma / SIGMA_MIN, 0.0f, 1.0f);
            if (weight <= 0.01f) {
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * weight;
            UiRender::gaussianBlur(x, y, w, h, 6.0f, std::max(sigma, SIGMA_MIN) * 2.0f, first);
            UiRender::alphaMul = saved;
            first = false;
        }

        float edgeFade(float y0, float y1, float top, float bottom) {
            float zone = std::max(1.0f, (bottom - top) * EDGE_FADE);
            float center = (y0 + y1) * 0.5f;
            return smooth(std::min((center - top) / zone, (bottom - center) / zone));
        }

        float progressOf(const Token& token, double ms) {
            if (token.duration <= 0) {
                return ms >= token.start ? 1.0f : 0.0f;
            }
            return std::clamp((float) ((ms - token.start) / (double) token.duration), 0.0f, 1.0f);
        }

        void drawEmphasis(const Token& token, float x, float base, float p, float focus, float size,
                          const UiFont::Mask& mask, float baseLift) {
            std::vector<std::string> pieces = characters(trimmedRight(token.text));
            float count = (float) pieces.size();
            float swell = std::sin(p * PI) * focus;
            float cursor = x;
            for (size_t i = 0; i < pieces.size(); i++) {
                float local = std::clamp(p * (count + 1.0f) - (float) i, 0.0f, 1.0f);
                float rise = std::sin(local * PI) * size * WAVE * focus;
                float y = base - rise;
                UiFont::setShift(lineShift - baseLift - rise);
                if (swell > 0.01f) {
                    UiFont::Mask halo = mask;
                    halo.lit = mask.lit * GLOW * swell;
                    halo.dim = 0.0f;
                    float spread = std::max(1.0f, size * 0.035f);
                    for (int d = 0; d < 4; d++) {
                        float ox = d == 0 ? spread : d == 1 ? -spread : 0.0f;
                        float oy = d == 2 ? spread : d == 3 ? -spread : 0.0f;
                        UiFont::drawOnBaselineMasked(pieces[i], cursor + ox, y + oy, 0xFFFFFFFFu, UiFont::SCROLL_LYRIC, size,
                                                     halo);
                    }
                }
                UiFont::drawOnBaselineMasked(pieces[i], cursor, y, 0xFFFFFFFFu, UiFont::SCROLL_LYRIC, size, mask);
                cursor += UiFont::width(pieces[i], UiFont::SCROLL_LYRIC, size);
            }
        }

        void drawDynamic(const Item& item, float left, float top, double ms, bool live, float fade, const Metrics& m) {
            float lit = (item.dim + (1.0f - item.dim) * item.focus) * fade;
            float dim = item.dim * fade;
            float feather = m.size * FEATHER;
            for (const Row& row : item.rows) {
                float base = UiFont::lineBaseline(top + row.y, m.rowH, UiFont::SCROLL_LYRIC, m.size);
                for (const Token& token : row.tokens) {
                    float p = live ? progressOf(token, ms) : 1.0f;
                    float x = left + alignOf(row) + token.x;
                    UiFont::Mask mask;
                    mask.edge = x - feather * 0.5f + p * (token.fit + feather);
                    mask.feather = feather;
                    mask.lit = lit;
                    mask.dim = dim;
                    float lift = UiRender::snapLayout(m.size * LIFT) * easeOut(p) * item.focus;
                    UiFont::setShift(lineShift - lift);
                    if (token.emphasis && live) {
                        drawEmphasis(token, x, base - lift, p, item.focus, m.size, mask, lift);
                    } else {
                        UiFont::drawOnBaselineMasked(trimmedRight(token.text), x, base - lift, 0xFFFFFFFFu,
                                                     UiFont::SCROLL_LYRIC, m.size, mask);
                    }
                    UiFont::setShift(lineShift);
                }
            }
        }

        void drawDots(const Item& item, float left, float top, double ms, float fade, const Metrics& m) {
            float elapsed = (float) (ms - item.start);
            float remaining = (float) (item.start + item.duration - ms);
            float span = std::max(1.0f, (float) item.duration);
            float progress = std::clamp(elapsed / span, 0.0f, 1.0f);
            float opening = easeOut(elapsed / 320.0f);
            float closing = std::clamp(remaining / 480.0f, 0.0f, 1.0f);
            float pop = closing > 0.55f ? 1.0f + (1.0f - closing) / 0.45f * 0.2f : closing / 0.55f * 1.2f;
            float breathe = 1.0f + 0.07f * std::sin(clock * 3.4f);
            float scale = std::max(0.0f, opening * breathe * pop) * item.shown;
            float alpha = fade * std::min(1.0f, closing * 2.0f) * item.shown;
            float radius = m.size * DOT_RADIUS;
            float cy = top + item.height * item.shown * 0.5f;
            for (int j = 0; j < 3; j++) {
                float lit = std::clamp(progress * 3.0f - (float) j, 0.0f, 1.0f);
                float cx = left + radius + (float) j * radius * DOT_SPACING;
                UiRender::circle(cx, cy, radius * scale, white((0.28f + 0.72f * lit) * alpha));
            }
        }

        void waiting(float left, float cy, float alpha, const Metrics& m) {
            float radius = m.size * DOT_RADIUS * 0.8f;
            for (int j = 0; j < 3; j++) {
                float phase = clock * 4.0f - (float) j * 0.7f;
                float pulse = 0.5f + 0.5f * std::sin(phase);
                float cx = left + radius + (float) j * radius * DOT_SPACING;
                UiRender::circle(cx, cy, radius * (0.8f + 0.2f * pulse), white((0.2f + 0.35f * pulse) * alpha));
            }
        }

        void drawRows(const std::vector<Row>& rows, float left, float top, float rowH, int family, float size,
                      float alpha) {
            if (alpha <= 0.003f) {
                return;
            }
            for (const Row& row : rows) {
                float base = UiFont::lineBaseline(top + row.y, rowH, family, size);
                UiFont::drawOnBaseline(row.text, left + alignOf(row), base, white(alpha), family, size);
            }
        }

        void drawBack(const Item& item, float left, float top, double ms, bool live, float fade, const Metrics& m) {
            float rest = item.dim * 0.92f;
            float feather = m.backSize * FEATHER;
            for (const Row& row : item.rows) {
                float base = UiFont::lineBaseline(top + row.y, m.backRowH, UiFont::SCROLL_NOTE, m.backSize);
                for (const Token& token : row.tokens) {
                    float p = live ? progressOf(token, ms) : 1.0f;
                    float x = left + alignOf(row) + token.x;
                    UiFont::Mask mask;
                    mask.edge = x - feather * 0.5f + p * (token.fit + feather);
                    mask.feather = feather;
                    mask.lit = (rest + (0.86f - rest) * item.focus) * fade;
                    mask.dim = rest * fade;
                    UiFont::drawOnBaselineMasked(trimmedRight(token.text), x, base, 0xFFFFFFFFu, UiFont::SCROLL_NOTE,
                                                 m.backSize, mask);
                }
            }
        }

        void translationButton(float x, float y, bool blocked) {
            bool on = translationOn();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float lit = UiState::motion("lyrics#translation", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#translationOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Languages, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * lit));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "隐藏翻译" : "显示翻译", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                setTranslation(!on);
            }
        }

        SvgIcon::Shape volumeShape() {
            if (Player::muted() || Player::volume() <= 0.0f) {
                return SvgIcon::Shape::VolumeMute;
            }
            return Player::volume() < 0.5f ? SvgIcon::Shape::VolumeLow : SvgIcon::Shape::VolumeHigh;
        }

        std::string volumeHint() {
            float level = Player::muted() ? 0.0f : std::clamp(Player::volume(), 0.0f, 1.0f);
            return std::to_string((int) std::lround(level * 100.0f)) + "%";
        }

        bool nudgeVolume() {
            if (NewUi::wheel() == 0.0f) {
                return false;
            }
            float base = Player::muted() ? 0.0f : Player::volume();
            Player::setVolume(std::clamp(base + NewUi::wheel() * 0.05f, 0.0f, 1.0f));
            Player::setMuted(false);
            Player::remember();
            return true;
        }

        void volumeButton(float x, float y, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            bool scrolled = hovered && nudgeVolume();
            float lit = UiState::motion("lyrics#volume", hovered || volumeOpen ? 1.0f : 0.0f, 18.0f);
            SvgIcon::draw(volumeShape(), x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f, white(0.62f + 0.38f * lit));
            if (hovered) {
                UiCursor::hand();
                if (!volumeOpen) {
                    Page::tooltip(volumeHint(), x, y, TOGGLE, TOGGLE);
                    NewUi::tooltipKey = "lyrics#volume";
                    if (scrolled) {
                        NewUi::tooltipImmediate("lyrics#volume");
                    }
                }
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                volumeOpen = !volumeOpen;
            }
        }

        void desktopButton(float x, float y, bool blocked) {
            bool on = DesktopLyrics::enabled();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float glow = UiState::motion("lyrics#desktop", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#desktopOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Captions, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "关闭桌面歌词" : "打开桌面歌词", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                DesktopLyrics::setEnabled(!on);
            }
        }

        void volumePanel(float x, float y, float buttonX, float buttonY, bool blocked) {
            if (volumeOpen && !volumeDrag &&
                (!UiOverlays::isEmpty() ||
                 ((NewUi::pendingClick || NewUi::rightClick) && !NewUi::rawHit(x, y, VOLUME_W, TOGGLE) &&
                  !NewUi::rawHit(buttonX, buttonY, TOGGLE, TOGGLE)))) {
                volumeOpen = false;
            }
            float open = UiState::motion("lyrics#volumeOpen", volumeOpen ? 1.0f : 0.0f, 16.0f);
            if (open < 0.01f) {
                return;
            }
            float shownX = x + (1.0f - open) * 8.0f;
            float trackX = shownX + VOLUME_PAD;
            float trackW = VOLUME_W - VOLUME_PAD * 2.0f;
            float cy = y + TOGGLE * 0.5f;
            bool live = !blocked && volumeOpen;
            if (live && NewUi::press(x, y, VOLUME_W, TOGGLE)) {
                volumeDrag = true;
            }
            float level = Player::muted() ? 0.0f : std::clamp(Player::volume(), 0.0f, 1.0f);
            if (volumeDrag) {
                if (!NewUi::mouseDown) {
                    volumeDrag = false;
                    Player::remember();
                } else {
                    level = std::clamp((NewUi::mouseX - trackX) / trackW, 0.0f, 1.0f);
                    Player::setVolume(level);
                    Player::setMuted(false);
                }
            }
            if (live && NewUi::hit(x, y, VOLUME_W, TOGGLE)) {
                UiCursor::hand();
                nudgeVolume();
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * open;
            UiRender::roundRect(shownX, y, VOLUME_W, TOGGLE, TOGGLE * 0.5f, white(0.14f));
            UiRender::roundRect(trackX, cy - VOLUME_TRACK * 0.5f, trackW, VOLUME_TRACK, VOLUME_TRACK * 0.5f,
                                white(0.22f));
            if (level > 0.0f) {
                UiRender::roundRect(trackX, cy - VOLUME_TRACK * 0.5f, std::max(VOLUME_TRACK, trackW * level),
                                    VOLUME_TRACK, VOLUME_TRACK * 0.5f, white(0.92f));
            }
            UiRender::alphaMul = saved;
        }

    }

    namespace {
        int motionState = -1;

        struct Rail {
            float x = 0.0f;
            float translationY = 0.0f;
            float volumeY = 0.0f;
            float panelX = 0.0f;
            float desktopY = 0.0f;
            float modeY = 0.0f;
            float exportY = 0.0f;
            bool translation = false;
            bool desktop = false;
            bool exporting = false;
        };

        Rail railFor(float x, float y, float w, float h) {
            Rail rail;
            rail.x = x + w - TOGGLE;
            rail.translationY = y + h - TOGGLE - 4.0f;
            rail.translation = Lyrics::translated();
            rail.volumeY = rail.translation ? rail.translationY - TOGGLE - TOGGLE_GAP : rail.translationY;
            rail.panelX = rail.x - VOLUME_GAP - VOLUME_W;
            rail.desktop = DesktopLyrics::supported();
            rail.desktopY = rail.volumeY - TOGGLE - TOGGLE_GAP;
            rail.modeY = (rail.desktop ? rail.desktopY : rail.volumeY) - TOGGLE - TOGGLE_GAP;
            rail.exporting = LyricsExport::available() || LyricsExport::running();
            rail.exportY = rail.modeY - TOGGLE - TOGGLE_GAP;
            return rail;
        }

        bool overRail(const Rail& rail) {
            return (rail.translation && NewUi::rawHit(rail.x, rail.translationY, TOGGLE, TOGGLE)) ||
                    (rail.desktop && NewUi::rawHit(rail.x, rail.desktopY, TOGGLE, TOGGLE)) ||
                    NewUi::rawHit(rail.x, rail.volumeY, TOGGLE, TOGGLE) ||
                    NewUi::rawHit(rail.x, rail.modeY, TOGGLE, TOGGLE) ||
                    (rail.exporting && NewUi::rawHit(rail.x, rail.exportY, TOGGLE, TOGGLE)) ||
                    ((volumeOpen || volumeDrag) && NewUi::rawHit(rail.panelX, rail.volumeY, VOLUME_W, TOGGLE));
        }

        void modeButton(float x, float y, bool blocked) {
            bool on = motion();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float glow = UiState::motion("lyrics#mode", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#modeOn", on ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Clapperboard, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(on ? "切换到滚动歌词" : "切换到动态歌词", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                setMotion(!on);
            }
        }

        void exportButton(float x, float y, bool blocked) {
            bool busy = LyricsExport::running();
            bool hovered = !blocked && NewUi::hit(x, y, TOGGLE, TOGGLE);
            float glow = UiState::motion("lyrics#export", hovered ? 1.0f : 0.0f, 18.0f);
            float active = UiState::motion("lyrics#exportOn", busy ? 1.0f : 0.0f, 14.0f);
            float base = 0.4f + 0.52f * active;
            SvgIcon::draw(SvgIcon::Shape::Video, x + TOGGLE * 0.5f, y + TOGGLE * 0.5f, 17.0f,
                          white(base + (1.0f - base) * 0.45f * glow));
            if (hovered) {
                UiCursor::hand();
                Page::tooltip(busy ? "查看导出进度" : "导出歌词视频", x, y, TOGGLE, TOGGLE);
            }
            if (!blocked && NewUi::click(x, y, TOGGLE, TOGGLE)) {
                UiSound::request(UiSound::TICK);
                LyricsExport::open();
            }
        }

        void drawRail(const Rail& rail, bool blocked) {
            if (rail.translation) {
                translationButton(rail.x, rail.translationY, blocked);
            }
            volumePanel(rail.panelX, rail.volumeY, rail.x, rail.volumeY, blocked);
            volumeButton(rail.x, rail.volumeY, blocked);
            if (rail.desktop) {
                desktopButton(rail.x, rail.desktopY, blocked);
            }
            modeButton(rail.x, rail.modeY, blocked);
            if (rail.exporting) {
                exportButton(rail.x, rail.exportY, blocked);
            }
        }
    }

    bool motion() {
        if (motionState < 0) {
            motionState = Config::data().value("lyricMode", std::string("scroll")) == "motion" ? 1 : 0;
        }
        return motionState == 1;
    }

    bool staged() {
        Lyrics::State state = Lyrics::state();
        return motion() && (state == Lyrics::State::Loading || (state == Lyrics::State::Ready && Lyrics::synced()));
    }

    float railRow(float right, float cy, bool blocked) {
        float y = cy - TOGGLE * 0.5f;
        float x = right - TOGGLE;
        if (Lyrics::translated()) {
            translationButton(x, y, blocked);
            x -= TOGGLE + TOGGLE_GAP;
        }
        float volumeX = x;
        volumePanel(volumeX + TOGGLE - VOLUME_W, y - TOGGLE - VOLUME_GAP, volumeX, y, blocked);
        volumeButton(volumeX, y, blocked);
        x -= TOGGLE + TOGGLE_GAP;
        if (DesktopLyrics::supported()) {
            desktopButton(x, y, blocked);
            x -= TOGGLE + TOGGLE_GAP;
        }
        modeButton(x, y, blocked);
        if (LyricsExport::available() || LyricsExport::running()) {
            x -= TOGGLE + TOGGLE_GAP;
            exportButton(x, y, blocked);
        }
        if (!blocked && NewUi::rightClick &&
            (NewUi::hit(x, y, right - x, TOGGLE) ||
             ((volumeOpen || volumeDrag) &&
              NewUi::hit(volumeX + TOGGLE - VOLUME_W, y - TOGGLE - VOLUME_GAP, VOLUME_W, TOGGLE)))) {
            NewUi::rightClick = false;
        }
        return x;
    }

    void setMotion(bool on) {
        if (on) {
            closeLyricMenu();
            clearSelection();
        }
        motionState = on ? 1 : 0;
        Config::data()["lyricMode"] = on ? "motion" : "scroll";
        Config::save();
        LyricsMotion::reset();
    }

    void reset() {
        closeLyricMenu();
        clearSelection();
        LyricsMotion::reset();
        volumeOpen = false;
        volumeDrag = false;
        items.clear();
        builtRevision = ~0u;
        builtWidth = -1.0f;
        placed = false;
        scrollIndex = -1;
        browsing = false;
        browse = 0.0f;
        browseShown = 0.0f;
        reveal = 0.0f;
    }

    namespace {
        struct Scene {
            std::vector<Item> items;
            unsigned builtRevision = ~0u;
            float builtWidth = -1.0f;
            bool builtTranslation = true;
            unsigned builtFonts = 0;
            int scrollIndex = -1;
            bool placed = false;
            bool browsing = false;
            float browse = 0.0f;
            float browseShown = 0.0f;
            float idle = 0.0f;
            float reveal = 0.0f;
            float clock = 0.0f;
        };

        Scene parked;

        void swapScene() {
            std::swap(items, parked.items);
            std::swap(builtRevision, parked.builtRevision);
            std::swap(builtWidth, parked.builtWidth);
            std::swap(builtTranslation, parked.builtTranslation);
            std::swap(builtFonts, parked.builtFonts);
            std::swap(scrollIndex, parked.scrollIndex);
            std::swap(placed, parked.placed);
            std::swap(browsing, parked.browsing);
            std::swap(browse, parked.browse);
            std::swap(browseShown, parked.browseShown);
            std::swap(idle, parked.idle);
            std::swap(reveal, parked.reveal);
            std::swap(clock, parked.clock);
        }

        void scroll(float x, float y, float w, float h, float alpha, bool blocked, float dt, const Metrics& m) {
            bool offline = LyricsFeed::offline();
            auto options = LyricsAppearance::options();
            unsigned revision = LyricsFeed::revision();
            bool translation = translationOn();
            if (revision != builtRevision || std::fabs(w - builtWidth) > 0.5f || translation != builtTranslation ||
                UiFont::lyricGeneration() != builtFonts) {
                build(w, m, revision, translation);
            }
            if (items.empty()) {
                if (!offline) {
                    closeLyricMenu();
                    clearSelection();
                }
                return;
            }
            bool synced = LyricsFeed::synced();
            double ms = LyricsFeed::position() * 1000.0;
            int highlight = synced ? indexAt(ms) : -1;
            int target = synced ? indexAt(ms + LEAD_MS) : -1;
            reveal = approach(reveal, 1.0f, 5.0f, dt);

            std::vector<float> offsets(items.size(), 0.0f);
            float cursor = 0.0f;
            bool creditsStarted = false;
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                if (item.interlude) {
                    bool live = synced && interludeLive(item, ms) && (int) i == highlight;
                    item.shown = approach(item.shown, live ? 1.0f : 0.0f, 9.0f, dt);
                }
                if (item.credit && !creditsStarted) {
                    creditsStarted = true;
                    cursor += m.gap * 0.8f;
                }
                offsets[i] = cursor;
                float share = item.interlude ? item.shown : 1.0f;
                float stepGap = item.credit ? m.creditGap
                        : (!item.interlude && i + 1 < items.size() && items[i + 1].backing ? m.backGap : m.gap);
                cursor += (item.height + stepGap) * share;
            }
            float contentHeight = cursor;

            int heldIndex = scrollIndex;
            bool released = false;
            if (!offline) {
                bool hold = selection.pressing || selection.dragging || selection.hasRange;
                released = selectionHeld && !hold;
                selectionHeld = hold;
            }
            if (offline || !selectionHeld || scrollIndex < 0 || scrollIndex >= (int) items.size()) {
                scrollIndex = target;
            }

            float anchor = synced ? h * ANCHOR : m.padY * 2.0f;
            float origin = synced && scrollIndex >= 0 ? offsets[(size_t) scrollIndex] : 0.0f;
            if (released && browsing && synced && heldIndex >= 0 && heldIndex < (int) items.size()) {
                float moved = origin - offsets[(size_t) heldIndex];
                browse += moved;
                browseShown += moved;
                for (Item& item : items) {
                    item.y -= moved;
                }
            }

            Rail rail = railFor(x, y, w, h);
            bool onToggle = !offline && overRail(rail);
            bool inside = NewUi::hit(x, y, w, h);
            float wheel = !blocked && inside && !onToggle ? NewUi::wheel() : 0.0f;
            if (wheel != 0.0f) {
                browsing = true;
                idle = 0.0f;
                browse += wheel * m.rowH * WHEEL_ROWS;
            }
            if (!offline && !blocked && selection.dragging) {
                if (NewUi::mouseY < y) {
                    float over = std::min(y - NewUi::mouseY, EDGE_SCROLL_MAX_OVER);
                    browsing = true;
                    idle = 0.0f;
                    browse += (EDGE_SCROLL_BASE + over * EDGE_SCROLL_GAIN) * dt;
                } else if (NewUi::mouseY > y + h) {
                    float over = std::min(NewUi::mouseY - (y + h), EDGE_SCROLL_MAX_OVER);
                    browsing = true;
                    idle = 0.0f;
                    browse -= (EDGE_SCROLL_BASE + over * EDGE_SCROLL_GAIN) * dt;
                }
            }
            bool menuOpen = !offline && NewUi::menuOwner == LYRIC_MENU;
            if (!menuOpen && !offline) {
                menuLine = -1;
            }
            if (browsing) {
                if (!menuOpen && (offline || (!selection.dragging && !selection.hasRange))) {
                    idle += dt;
                }
                float low = h * 0.5f - (anchor + contentHeight - origin);
                float high = h * 0.5f - anchor + origin;
                browse = std::clamp(browse, std::min(low, 0.0f), std::max(high, 0.0f));
                if (idle > IDLE_RETURN && synced) {
                    browsing = false;
                    browse = 0.0f;
                }
            }
            browseShown = approach(browseShown, browsing ? browse : 0.0f, 16.0f, dt);

            for (size_t i = 0; i < items.size(); i++) {
                float goal = anchor + offsets[i] - origin;
                items[i].goal = goal;
                if (!placed || !options.spring) {
                    items[i].y = goal;
                    items[i].velocity = 0.0f;
                } else {
                    integrate(items[i], goal, dt);
                }
            }
            placed = true;

            float left = x + PAD_X;
            float viewTop = y;
            float viewBottom = y + h;
            float fadeIn = reveal * alpha;
            int hovered = -1;
            int clicked = -1;
            std::vector<VisualRow> visualRows;
            bool altHeld = !offline && ImGui::GetIO().KeyAlt;

            for (size_t i = 0; i < items.size(); i++) {
                const Item& item = items[i];
                float top = y + item.y + browseShown;
                float span = item.interlude ? item.height * item.shown : item.height;
                float bottom = top + span;
                bool visible = bottom >= viewTop - m.rowH && top <= viewBottom + m.rowH;
                float fade = edgeFade(top, bottom, viewTop, viewBottom) * fadeIn;
                float padY = item.backing ? m.backPadY : m.padY;
                float hitTop = std::max(viewTop, top - padY);
                float hitBottom = std::min(viewBottom, top + span + padY);
                bool over = visible && fade > 0.002f && !blocked && !onToggle && !item.credit && span > 1.0f &&
                        hitBottom > hitTop && NewUi::hit(x, hitTop, w, hitBottom - hitTop);
                if (over) {
                    hovered = (int) i;
                }
            }

            if (!offline) {
                if (blocked) {
                    clearSelection();
                } else {
                    visualRows = collectVisualRows(x, y, w, m);
                    if (selection.pressing && NewUi::touchScrolling()) {
                        clearSelection();
                    }
                    if (!UiInput::focused.empty()) {
                        clearSelection();
                    } else if (NewUi::pendingClick && !UiOverlays::blocks(NewUi::mouseX, NewUi::mouseY) &&
                               (!inside || onToggle)) {
                        clearSelection();
                    }
                    if (!onToggle && inside && NewUi::press(x, y, w, h)) {
                        if (UiInput::shiftDown() && selection.hasRange && !visualRows.empty()) {
                            selection.caret = textPosAt(visualRows, NewUi::mouseX, NewUi::mouseY, viewTop, viewBottom);
                            rebuildSelectionText(visualRows);
                            selection.pressing = true;
                            selection.dragging = true;
                            selection.altLocked = true;
                            selection.pressItem = -1;
                            selection.hadSelectionAtPress = true;
                        } else {
                            bool hadSel = selection.hasRange;
                            bool altNow = ImGui::GetIO().KeyAlt;
                            selection.pressing = true;
                            selection.altLocked = altNow;
                            selection.dragging = altNow;
                            selection.pressX = NewUi::mouseX;
                            selection.pressY = NewUi::mouseY;
                            selection.threshold = NewUi::touchDown() ? TOUCH_DRAG_THRESHOLD : DRAG_THRESHOLD;
                            selection.pressItem = hovered;
                            selection.hadSelectionAtPress = hadSel;
                            selection.hasRange = false;
                            selection.text.clear();
                            selection.bounds.clear();
                            if (!visualRows.empty()) {
                                selection.anchor = selection.caret =
                                        textPosAt(visualRows, NewUi::mouseX, NewUi::mouseY, viewTop, viewBottom);
                            }
                        }
                    }
                    if (selection.pressing && NewUi::mouseDown) {
                        if (ImGui::GetIO().KeyAlt) {
                            selection.altLocked = true;
                            selection.dragging = true;
                        }
                        float dist = std::hypot(NewUi::mouseX - selection.pressX, NewUi::mouseY - selection.pressY);
                        if (!selection.dragging && dist >= selection.threshold) {
                            selection.dragging = true;
                        }
                        if (selection.dragging && !visualRows.empty()) {
                            selection.caret = textPosAt(visualRows, NewUi::mouseX, NewUi::mouseY, viewTop, viewBottom);
                            rebuildSelectionText(visualRows);
                        }
                    }
                    if (selection.pressing && (!NewUi::mouseDown || NewUi::pendingRelease)) {
                        if (ImGui::GetIO().KeyAlt) {
                            selection.altLocked = true;
                        }
                        float dist = std::hypot(NewUi::mouseX - selection.pressX, NewUi::mouseY - selection.pressY);
                        bool isSelection = selection.dragging || selection.altLocked || dist >= selection.threshold;
                        int pressItem = selection.pressItem;
                        bool hadSel = selection.hadSelectionAtPress;
                        if (isSelection) {
                            if (!visualRows.empty()) {
                                selection.caret =
                                        textPosAt(visualRows, NewUi::mouseX, NewUi::mouseY, viewTop, viewBottom);
                                rebuildSelectionText(visualRows);
                            }
                            if (!selection.hasRange) {
                                clearSelection();
                            }
                        } else {
                            bool shouldSeek = !hadSel && synced && pressItem >= 0 && pressItem < (int) items.size() &&
                                    inside && !onToggle;
                            clearSelection();
                            if (shouldSeek) {
                                clicked = pressItem;
                            }
                        }
                        selection.pressing = false;
                        selection.dragging = false;
                        selection.altLocked = false;
                        selection.pressItem = -1;
                        selection.hadSelectionAtPress = false;
                    }
                    if ((selection.hasRange || selection.pressing) && NewUi::takeEscape()) {
                        clearSelection();
                    }
                    if (UiInput::focused.empty() && !NewUi::capturingShortcut() && UiInput::ctrlDown() &&
                        !ImGui::GetIO().KeyAlt) {
                        if (selection.hasRange && !selection.text.empty() &&
                            ImGui::IsKeyPressed(ImGuiKey_C, false)) {
                            UiInput::setClipboard(selection.text);
                            Notices::add(Notices::Kind::Done, "已复制选中歌词", 1500);
                        }
                        if (UiOverlays::isEmpty() && !visualRows.empty() && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
                            const VisualRow& firstRow = visualRows.front();
                            const VisualRow& lastRow = visualRows.back();
                            selection.anchor = {firstRow.item, firstRow.extra, firstRow.row, 0};
                            selection.caret = {lastRow.item, lastRow.extra, lastRow.row, lastRow.text->size()};
                            rebuildSelectionText(visualRows);
                        }
                    }
                }
                selection.bounds.clear();
            }

            TextPos selFirst{};
            TextPos selLast{};
            if (!offline && selection.hasRange) {
                auto [first, last] = std::minmax(selection.anchor, selection.caret);
                selFirst = first;
                selLast = last;
            }
            bool dragOrAlt = !offline && (selection.dragging || altHeld);
            bool hasSelRange = !offline && selection.hasRange;

            UiRender::scissor(x - PAD_X, y, w + PAD_X * 2.0f, h);
            if (hasSelRange) {
                drawSelection(visualRows, selFirst, selLast, y, viewTop, viewBottom, fadeIn);
            }
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                int distance = highlight < 0 ? (int) i + 1 : std::abs((int) i - highlight);
                float top = y + item.y + browseShown;
                float span = item.interlude ? item.height * item.shown : item.height;
                float bottom = top + span;
                bool visible = bottom >= viewTop - m.rowH && top <= viewBottom + m.rowH;
                float fade = edgeFade(top, bottom, viewTop, viewBottom) * fadeIn;
                float padY = item.backing ? m.backPadY : m.padY;
                float hitTop = std::max(viewTop, top - padY);
                float hitBottom = std::min(viewBottom, top + span + padY);
                bool over = visible && !blocked && !onToggle && !item.credit && span > 1.0f && hitBottom > hitTop &&
                        NewUi::hit(x, hitTop, w, hitBottom - hitTop);
                bool picked = menuOpen && (int) i == menuLine;
                bool itemSelected = hasSelRange && (int) i >= selFirst.item && (int) i <= selLast.item;
                item.hover = approach(item.hover,
                                      ((synced && over && !dragOrAlt && !hasSelRange) || picked) ? 1.0f : 0.0f, 14.0f,
                                      dt);
                bool sung = synced && !item.interlude && !item.credit && ms >= (double) item.start &&
                        ms < (double) item.start + (double) item.duration;
                bool sameStart = synced && !item.interlude && !item.credit && highlight >= 0 &&
                        items[(size_t) highlight].start == item.start &&
                        (item.duration <= 0 || ms < (double) item.start + (double) item.duration);
                bool focused = ((int) i == highlight || sung || sameStart) && !item.credit;
                item.focus = approach(item.focus, focused ? 1.0f : 0.0f, 8.5f, dt);
                bool clearForSelect = itemSelected || (!offline && selection.dragging);
                float blurGoal = !options.blur || browsing || !synced || item.credit || over || picked || focused ||
                                clearForSelect
                        ? 0.0f
                        : blurFor(distance);
                item.blur = approach(item.blur, blurGoal, 7.0f, dt);
                item.dim = approach(item.dim, browsing || !synced || over || picked || clearForSelect ? BROWSE : INACTIVE,
                                    6.0f, dt);
                if (!visible || fade <= 0.002f) {
                    continue;
                }
                lineShift = (item.y - item.goal) + (browseShown - (browsing ? browse : 0.0f));
                rowSpan = item.right ? w - PAD_X * 2.0f : 0.0f;
                UiFont::setShift(lineShift);
                if (item.hover > 0.01f) {
                    float radius = item.backing ? 11.0f : 14.0f;
                    UiRender::roundRect(x - PAD_X * 0.25f, top - padY, w, span + padY * 2.0f, radius,
                                        white(0.08f * item.hover * fade));
                }
                if (item.interlude) {
                    if (item.shown > 0.01f) {
                        drawDots(item, left, top, ms, fade, m);
                    }
                    continue;
                }
                if (item.credit) {
                    drawRows(item.rows, left, top, m.creditRowH, UiFont::SCROLL_NOTE, m.creditSize, 0.42f * fade);
                    continue;
                }
                bool live = (int) i == highlight || sung || sameStart;
                float extraAlpha = (item.dim * 0.92f + (0.74f - item.dim * 0.92f) * item.focus) * fade;
                if (item.backing) {
                    if (options.words && synced && item.dynamic && item.focus > 0.01f) {
                        drawBack(item, left, top, ms, live, fade, m);
                    } else {
                        drawRows(item.rows, left, top, m.backRowH, UiFont::SCROLL_NOTE, m.backSize, extraAlpha);
                    }
                    drawRows(item.extra, left, top, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize, extraAlpha * 0.82f);
                    continue;
                }
                if (options.words && item.dynamic && item.focus > 0.01f) {
                    drawDynamic(item, left, top, ms, live, fade, m);
                } else {
                    drawRows(item.rows, left, top, m.rowH, UiFont::SCROLL_LYRIC, m.size,
                             (item.dim + (1.0f - item.dim) * item.focus) * fade);
                }
                drawRows(item.extra, left, top, m.extraRowH, UiFont::SCROLL_NOTE, m.extraSize, extraAlpha);
            }
            lineShift = 0.0f;
            rowSpan = 0.0f;
            UiFont::setShift(0.0f);
            if (!offline && !blocked) {
                if (selection.dragging || (!onToggle && inside && altHeld) ||
                    (!onToggle && inside && hasSelRange && hitSelectionBounds(NewUi::mouseX, NewUi::mouseY))) {
                    UiCursor::text();
                } else if (hovered >= 0 && synced && !hasSelRange) {
                    UiCursor::hand();
                } else if (!onToggle && inside && !synced && hitVisualRow(visualRows, NewUi::mouseX, NewUi::mouseY)) {
                    UiCursor::text();
                }
                if (inside && !onToggle && NewUi::rightClick) {
                    if (hasSelRange && !selection.text.empty() && hitSelectionBounds(NewUi::mouseX, NewUi::mouseY)) {
                        NewUi::rightClick = false;
                        openLyricMenu(hovered, synced, NewUi::mouseX, NewUi::mouseY, selection.text);
                    } else if (hovered >= 0 && !items[(size_t) hovered].interlude &&
                               !items[(size_t) hovered].original.empty()) {
                        clearSelection();
                        NewUi::rightClick = false;
                        openLyricMenu(hovered, synced, NewUi::mouseX, NewUi::mouseY);
                    } else {
                        clearSelection();
                    }
                } else if (onToggle && NewUi::rightClick && !NewUi::overlayBlocks(NewUi::mouseX, NewUi::mouseY) &&
                           !UiOverlays::blocks(NewUi::mouseX, NewUi::mouseY)) {
                    NewUi::rightClick = false;
                }
            }
            float k = UiRender::uiScale * UiRender::pixelScale();
            bool first = true;
            for (Item& item : items) {
                if (item.blur <= 0.05f) {
                    continue;
                }
                float top = y + item.y + browseShown;
                float span = item.interlude ? item.height * item.shown : item.height;
                if (span < 1.0f || top + span < viewTop || top > viewBottom) {
                    continue;
                }
                float pad = std::min((item.backing ? m.backGap : m.gap) * 0.45f, m.size * 0.4f);
                float y0 = std::max(viewTop, top - pad);
                float y1 = std::min(viewBottom, top + span + pad);
                if (y1 - y0 < 1.0f) {
                    continue;
                }
                float regionX = left + (item.right ? std::max(0.0f, w - PAD_X * 2.0f - item.width) : 0.0f) - pad;
                blurRegion(regionX, y0, item.width + pad * 2.0f, y1 - y0, item.blur, k, first);
            }
            UiRender::unscissor();
            if (!offline) {
                drawRail(rail, blocked);
            }
            if (clicked >= 0) {
                UiSound::request(UiSound::TICK);
                Player::seek(items[(size_t) clicked].start / 1000.0);
                if (Player::state() == Player::State::Paused) {
                    Player::resume();
                }
                browsing = false;
                browse = 0.0f;
            }
        }
    }

    void drawOffline(float x, float y, float w, float h, bool motionMode, bool fresh) {
        swapScene();
        LyricsMotion::swapScene();
        if (fresh) {
            items.clear();
            builtRevision = ~0u;
            builtWidth = -1.0f;
            placed = false;
            scrollIndex = -1;
            browsing = false;
            browse = 0.0f;
            browseShown = 0.0f;
            reveal = 0.0f;
            clock = 0.0f;
            LyricsMotion::reset();
        }
        float dt = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
        clock += dt;
        if (motionMode) {
            LyricsMotion::draw(x, y, w, h, 1.0f);
        } else if (w >= 60.0f && h >= 60.0f) {
            scroll(x, y, w, h, 1.0f, true, dt, metricsFor(w));
        }
        LyricsMotion::swapScene();
        swapScene();
    }

    void draw(float x, float y, float w, float h, float alpha, bool blocked) {
        float dt = std::clamp(LyricsFeed::delta(), 0.0f, 0.05f);
        clock += dt;
        if (w < 60.0f || h < 60.0f) {
            clearSelection();
            return;
        }
        Metrics m = metricsFor(w);
        if (Lyrics::state() == Lyrics::State::Loading) {
            closeLyricMenu();
            clearSelection();
            waiting(staged() ? x + w * 0.5f - m.size * 0.5f : x + PAD_X, y + h * (staged() ? 0.48f : ANCHOR), alpha, m);
            return;
        }
        if (Lyrics::state() != Lyrics::State::Ready) {
            closeLyricMenu();
            clearSelection();
            return;
        }
        if (staged()) {
            closeLyricMenu();
            clearSelection();
            LyricsMotion::draw(x, y, w, h, alpha);
            return;
        }
        scroll(x, y, w, h, alpha, blocked, dt, m);
    }
}
