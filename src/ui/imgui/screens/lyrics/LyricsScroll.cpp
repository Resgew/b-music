#include "ui/imgui/screens/lyrics/LyricsScroll.h"
#include "ui/imgui/screens/lyrics/LyricsAppearance.h"
#include "ui/imgui/screens/lyrics/LyricsFeed.h"
#include "ui/imgui/screens/lyrics/LyricsText.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/overlay/UiOverlays.h"
#include "ui/imgui/panel/Icon.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiSpring.h"
#include "ui/imgui/theme/ThemeStyle.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <compare>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace LyricsScroll {

    namespace {
        constexpr float PI = 3.14159265f;
        constexpr float INACTIVE = 0.34f;
        constexpr float BROWSE = 0.6f;
        constexpr double LEAD_MS = 280.0;
        constexpr float STIFFNESS = 150.0f;
        constexpr float DAMPING = 21.5f;
        constexpr float IDLE_RETURN = 3.0f;
        constexpr float REBOUND_WAIT = 0.09f;
        constexpr float RUBBER_C = 0.55f;
        constexpr float PRESS_SCALE = 0.97f;
        constexpr float SCALE_INACTIVE_FULL = 0.945f;
        constexpr float SCALE_INACTIVE_COMPACT = 0.97f;
        constexpr float CASCADE_STEP_FULL = 0.046f;
        constexpr float CASCADE_MAX_FULL = 0.38f;
        constexpr float CASCADE_STEP_COMPACT = 0.024f;
        constexpr float CASCADE_MAX_COMPACT = 0.18f;
        constexpr float SEEK_CASCADE_STEP_FULL = 0.010f;
        constexpr float SEEK_CASCADE_MAX = 0.08f;
        constexpr double INTERLUDE_EXIT_LEAD_MS = 360.0;
        constexpr double BACKING_TAIL_MS = 180.0;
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

        struct Token {
            std::string text;
            std::string roman;
            float x = 0.0f;
            float width = 0.0f;
            float fit = 0.0f;
            float baseWidth = 0.0f;
            float baseFit = 0.0f;
            float rubyWidth = 0.0f;
            float baseOffset = 0.0f;
            float rubyOffsetX = 0.0f;
            int start = 0;
            int duration = 0;
            bool emphasis = false;
            bool obscene = false;
            int emptyBeat = 0;
            std::vector<Lyrics::RubyTag> ruby;
        };

        struct Row {
            float y = 0.0f;
            float rubyOffset = 0.0f;
            float width = 0.0f;
            std::string text;
            bool trailingSpace = false;
            bool trailingNewline = false;
            std::vector<Token> tokens;
        };

        struct Item {
            int start = 0;
            int duration = 0;
            bool interlude = false;
            bool credit = false;
            bool dynamic = false;
            bool dynamicRoman = false;
            bool right = false;
            bool backing = false;
            int owner = -1;
            std::vector<Row> rows;
            std::vector<Row> romanRows;
            std::vector<Row> extra;
            std::string original;
            std::string roman;
            std::string translation;
            float height = 0.0f;
            float width = 0.0f;
            UiSpring::State ySpring{};
            float goal = 0.0f;
            float targetGoal = 0.0f;
            float pendingGoal = 0.0f;
            float delay = 0.0f;
            bool fastSpring = false;
            int group = 0;
            UiSpring::State scaleSpring{1.0f, 0.0f};
            UiSpring::State pressSpring{1.0f, 0.0f};
            UiSpring::State shownSpring{0.0f, 0.0f};
            float shown = 0.0f;
            float focus = 0.0f;
            float blur = 0.0f;
            float hover = 0.0f;
            float dim = INACTIVE;
        };

        struct ScaledBounds {
            float x0 = 0.0f;
            float x1 = 0.0f;
            float y0 = 0.0f;
            float y1 = 0.0f;
            float pivotX = 0.0f;
            float pivotY = 0.0f;
        };

        struct ScopedItemScale {
            float savedScale = 1.0f;
            float savedPivotX = 0.0f;
            float savedPivotY = 0.0f;
            float savedOffsetX = 0.0f;
            float savedOffsetY = 0.0f;
            bool active = false;

            ScopedItemScale(float logicalPivotX, float logicalPivotY, float localScale) {
                if (std::fabs(localScale - 1.0f) < 0.0005f) {
                    return;
                }
                savedScale = UiRender::scaleFactor;
                savedPivotX = UiRender::pivotX;
                savedPivotY = UiRender::pivotY;
                savedOffsetX = UiRender::offsetX;
                savedOffsetY = UiRender::offsetY;
                float parentScale = UiRender::settledScale();
                float guiPivotX = UiRender::transformX(logicalPivotX);
                float guiPivotY = UiRender::transformY(logicalPivotY);
                UiRender::pivotX = guiPivotX;
                UiRender::pivotY = guiPivotY;
                UiRender::offsetX = guiPivotX - logicalPivotX * UiRender::uiScale;
                UiRender::offsetY = guiPivotY - logicalPivotY * UiRender::uiScale;
                UiRender::scaleFactor = parentScale * localScale;
                active = true;
            }

            ~ScopedItemScale() {
                if (!active) {
                    return;
                }
                UiRender::scaleFactor = savedScale;
                UiRender::pivotX = savedPivotX;
                UiRender::pivotY = savedPivotY;
                UiRender::offsetX = savedOffsetX;
                UiRender::offsetY = savedOffsetY;
            }
        };

        float drawScaleOf(const Item& item) {
            return item.scaleSpring.value * item.pressSpring.value;
        }

        ScaledBounds scaledBoundsOf(const Item& item, float x, float w, float top, float span, float scale) {
            float left = x + PAD_X;
            float rightEdge = x + w - PAD_X;
            float rawX0 = item.right ? std::max(left, rightEdge - item.width) : left;
            float rawX1 = rawX0 + item.width;
            float pivotX = item.right ? rightEdge : left;
            float pivotY = top + span * 0.5f;
            ScaledBounds out;
            out.pivotX = pivotX;
            out.pivotY = pivotY;
            out.x0 = pivotX + (rawX0 - pivotX) * scale;
            out.x1 = pivotX + (rawX1 - pivotX) * scale;
            out.y0 = pivotY + (top - pivotY) * scale;
            out.y1 = pivotY + (top + span - pivotY) * scale;
            return out;
        }

        ScaledBounds clippedBoundsOf(const Item& item, float x, float w, float baseTop, float top, float span,
                                     float scale) {
            ScaledBounds sb = scaledBoundsOf(item, x, w, top, span, scale);
            if (item.backing && item.shown < 0.999f) {
                float clipBottom = baseTop + item.height * item.shown;
                sb.y1 = std::max(sb.y0, std::min(sb.y1, clipBottom));
            }
            return sb;
        }

        float rubberBand(float offset, float minVal, float maxVal, float dim) {
            if (offset >= minVal && offset <= maxVal) {
                return offset;
            }
            float d = std::max(120.0f, dim);
            if (offset < minVal) {
                float over = minVal - offset;
                float damped = (over * RUBBER_C * d) / (over * RUBBER_C + d);
                return minVal - damped;
            }
            float over = offset - maxVal;
            float damped = (over * RUBBER_C * d) / (over * RUBBER_C + d);
            return maxVal + damped;
        }

        struct TextPos {
            int item = -1;
            int part = 0;
            int row = 0;
            size_t byte = 0;

            auto operator<=>(const TextPos&) const = default;
        };

        struct VisualRow {
            int item = -1;
            int part = 0;
            int row = 0;
            const std::string* text = nullptr;
            const std::vector<Token>* tokens = nullptr;
            bool trailingSpace = false;
            bool trailingNewline = false;
            bool hasRubySpacing = false;
            float x = 0.0f;
            float y = 0.0f;
            float w = 0.0f;
            float h = 0.0f;
            int family = 0;
            float size = 0.0f;
            float baseSize = 0.0f;
            float scale = 1.0f;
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
            uint64_t textSignature = 0;
            bool textSignatureValid = false;
            std::vector<SelectRect> bounds;
        };

        uint64_t selectionSignature(const std::vector<VisualRow>& rows, const TextPos& anchor, const TextPos& caret) {
            uint64_t hash = 14695981039346656037ull;
            auto mix = [&hash](uint64_t value) {
                hash ^= value;
                hash *= 1099511628211ull;
            };
            auto mixPos = [&mix](const TextPos& pos) {
                mix((uint64_t) (uint32_t) pos.item);
                mix((uint64_t) (uint32_t) pos.part);
                mix((uint64_t) (uint32_t) pos.row);
                mix((uint64_t) pos.byte);
            };
            mixPos(anchor);
            mixPos(caret);
            auto [first, last] = std::minmax(anchor, caret);
            for (const VisualRow& vr : rows) {
                TextPos rowStart{vr.item, vr.part, vr.row, 0};
                TextPos rowEnd{vr.item, vr.part, vr.row, vr.text->size()};
                if (rowEnd < first || rowStart > last) {
                    continue;
                }
                mix((uint64_t) (uint32_t) vr.item);
                mix((uint64_t) (uint32_t) vr.part);
                mix((uint64_t) (uint32_t) vr.row);
                mix((uint64_t) vr.text->size());
                mix(vr.trailingSpace ? 1ull : 0ull);
                mix(vr.trailingNewline ? 1ull : 0ull);
            }
            return hash;
        }

        struct SelectedRow {
            UiRender::Slab slab;
            bool fromStart = false;
            bool toEnd = false;
            int item = -1;
            bool credit = false;
            float fade = 0.0f;
            float size = 0.0f;
            float baseSize = 0.0f;
        };

        struct Unit {
            size_t first = 0;
            size_t last = 0;
            float width = 0.0f;
            float fit = 0.0f;
        };

        uint32_t white(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | 0x00FFFFFFu;
        }

        float smooth(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float smoother(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
        }

        float backingSlideOf(const Item& item, const Metrics& m) {
            if (!item.backing) {
                return 0.0f;
            }
            return -(1.0f - smoother(item.shown)) * (m.backGap * 0.55f + m.backRowH * 0.25f);
        }

        float backingAlphaOf(const Item& item) {
            if (!item.backing) {
                return 1.0f;
            }
            return smoother((item.shown - 0.16f) / 0.80f);
        }

        bool backingVisible(const Item& item) {
            return !item.backing || backingAlphaOf(item) > 0.003f;
        }

        float backingFoldScaleOf(const Item& item) {
            if (!item.backing || item.shown >= 0.999f) {
                return 1.0f;
            }
            return 0.94f + 0.06f * smoother(item.shown);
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

        float edgeFade(float y0, float y1, float top, float bottom) {
            float zone = std::max(1.0f, (bottom - top) * EDGE_FADE);
            float center = (y0 + y1) * 0.5f;
            return smooth(std::min((center - top) / zone, (bottom - center) / zone));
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

        float prefixWidth(const std::string& text, size_t bytes, int family, float size) {
            if (bytes == 0) {
                return 0.0f;
            }
            if (bytes >= text.size()) {
                return UiFont::width(text, family, size);
            }
            return UiFont::width(text.substr(0, bytes), family, size);
        }

        float rowPrefixWidth(const VisualRow& row, size_t bytes, bool asStart = false) {
            if (!row.hasRubySpacing || row.tokens == nullptr || row.tokens->empty()) {
                return prefixWidth(*row.text, bytes, row.family, row.size);
            }
            if (!asStart && bytes == 0) {
                return 0.0f;
            }
            float baseSize = row.scale > 0.0001f ? row.size / row.scale : row.size;
            size_t pos = 0;
            const Token* lastNonEmpty = nullptr;
            for (const Token& tok : *row.tokens) {
                size_t len = tok.text.size();
                if (len == 0) {
                    continue;
                }
                lastNonEmpty = &tok;
                if (asStart ? (bytes < pos + len) : (bytes <= pos + len)) {
                    size_t local = std::min(bytes - pos, len);
                    return (tok.x + tok.baseOffset + prefixWidth(tok.text, local, row.family, baseSize)) * row.scale;
                }
                pos += len;
            }
            if (lastNonEmpty == nullptr) {
                return prefixWidth(*row.text, bytes, row.family, row.size);
            }
            return (lastNonEmpty->x + lastNonEmpty->baseOffset + lastNonEmpty->baseFit) * row.scale;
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
                float leftW = rowPrefixWidth(row, mid, true);
                float rightW = rowPrefixWidth(row, next, false);
                if (mx < row.x + (leftW + rightW) * 0.5f) {
                    hi = mid;
                } else {
                    lo = next;
                }
            }
            return lo;
        }

        TextPos textPosAt(const std::vector<VisualRow>& rows, float mx, float my, float viewTop, float viewBottom) {
            if (rows.empty()) {
                return {};
            }
            float cy = std::clamp(my, viewTop, viewBottom);
            if (cy < rows.front().y && my < rows.front().y) {
                return {rows.front().item, rows.front().part, rows.front().row, 0};
            }
            if (cy > rows.back().y + rows.back().h && my > rows.back().y + rows.back().h) {
                return {rows.back().item, rows.back().part, rows.back().row, rows.back().text->size()};
            }
            size_t i = 0;
            while (i + 1 < rows.size() && cy >= (rows[i].y + rows[i].h + rows[i + 1].y) * 0.5f) {
                ++i;
            }
            return {rows[i].item, rows[i].part, rows[i].row, byteOffsetAt(rows[i], mx)};
        }

        bool hitVisualRow(const std::vector<VisualRow>& rows, float mx, float my) {
            for (const VisualRow& vr : rows) {
                if (mx >= vr.x && mx <= vr.x + vr.w && my >= vr.y && my <= vr.y + vr.h) {
                    return true;
                }
            }
            return false;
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
            if (word.duration < LONG_NOTE_MS && word.emptyBeat <= 0) {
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

        float rubySizeFor(float fontSize) {
            return std::max(10.0f, std::round(fontSize * 0.36f));
        }

        float applyRubyOffsets(std::vector<Row>& rows, float fontSize, float rowH) {
            float rubyBand = rubySizeFor(fontSize) + std::round(fontSize * 0.06f);
            float cursorY = 0.0f;
            for (Row& row : rows) {
                bool hasRuby = false;
                for (const Token& token : row.tokens) {
                    if (!token.ruby.empty()) {
                        hasRuby = true;
                        break;
                    }
                }
                row.rubyOffset = hasRuby ? rubyBand : 0.0f;
                row.y = cursorY + row.rubyOffset;
                cursorY += row.rubyOffset + rowH;
            }
            return cursorY;
        }

        bool hasWordRoman(const std::vector<Lyrics::Word>& words) {
            for (const Lyrics::Word& word : words) {
                if (!word.roman.empty()) {
                    return true;
                }
            }
            return false;
        }

        std::vector<Token> buildRomanTokens(const std::vector<Lyrics::Word>& words, bool fixFuck) {
            std::vector<Token> out;
            out.reserve(words.size());
            for (const Lyrics::Word& word : words) {
                std::string label = word.roman;
                if (label.empty()) {
                    label = (!fixFuck && word.obscene) ? LyricsText::maskObscene(word.text) : word.text;
                } else if (!word.text.empty() && word.text.back() == ' ' && label.back() != ' ') {
                    label.push_back(' ');
                }
                if (label.empty()) {
                    continue;
                }
                Token token;
                token.text = std::move(label);
                token.start = word.start;
                token.duration = word.duration;
                out.push_back(std::move(token));
            }
            return out;
        }

        void measure(std::vector<Token>& tokens, int family, float size, int rubyFamily = UiFont::SCROLL_NOTE) {
            float rubySize = rubySizeFor(size);
            for (Token& token : tokens) {
                token.baseWidth = UiFont::width(token.text, family, size);
                token.baseFit = UiFont::width(trimmedRight(token.text), family, size);
                token.rubyWidth = 0.0f;
                token.baseOffset = 0.0f;
                token.rubyOffsetX = 0.0f;
                if (!token.ruby.empty()) {
                    for (const Lyrics::RubyTag& tag : token.ruby) {
                        token.rubyWidth += UiFont::width(tag.text, rubyFamily, rubySize);
                    }
                    float pad = token.rubyWidth > token.baseFit ? std::round(rubySize * 0.14f) : 0.0f;
                    float slotFit = std::max(token.baseFit, token.rubyWidth + pad * 2.0f);
                    float trail = std::max(0.0f, token.baseWidth - token.baseFit);
                    token.fit = slotFit;
                    token.width = slotFit + trail;
                    token.baseOffset = (slotFit - token.baseFit) * 0.5f;
                    token.rubyOffsetX = (slotFit - token.rubyWidth) * 0.5f;
                } else {
                    token.width = token.baseWidth;
                    token.fit = token.baseFit;
                }
            }
        }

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
            std::vector<std::string> paragraphs;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find('\n', start);
                size_t stop = end == std::string::npos ? text.size() : end;
                std::string segment = text.substr(start, stop - start);
                while (!segment.empty() && segment.back() == '\r') {
                    segment.pop_back();
                }
                if (!trimmed(segment).empty()) {
                    paragraphs.push_back(std::move(segment));
                }
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            float cursorY = top;
            for (size_t p = 0; p < paragraphs.size(); p++) {
                std::vector<Token> tokens = plainTokens(paragraphs[p]);
                measure(tokens, family, size);
                std::vector<Row> flowed;
                flow(tokens, maxWidth, rowH, flowed);
                for (Row& row : flowed) {
                    row.y += cursorY;
                    row.tokens.clear();
                    rows.push_back(std::move(row));
                }
                if (p + 1 < paragraphs.size() && !flowed.empty()) {
                    rows.back().trailingNewline = true;
                }
                cursorY += (float) flowed.size() * rowH;
            }
        }

        std::vector<Token> backTokens(const Lyrics::Line& line, bool fixFuck, bool ruby) {
            std::vector<Token> tokens;
            if (line.backgroundWords.empty()) {
                std::string text = trimmedRight(line.background);
                if (!text.empty()) {
                    tokens = plainTokens(text);
                }
                return tokens;
            }
            for (const Lyrics::Word& word : line.backgroundWords) {
                if (word.text.empty()) {
                    continue;
                }
                Token token;
                token.text = (!fixFuck && word.obscene) ? LyricsText::maskObscene(word.text) : word.text;
                token.roman = word.roman;
                token.start = word.start;
                token.duration = word.duration;
                token.obscene = word.obscene;
                token.emptyBeat = word.emptyBeat;
                if (ruby && Lyrics::hasVisibleRuby(word.text, word.ruby)) {
                    token.ruby = word.ruby;
                }
                tokens.push_back(std::move(token));
            }
            return tokens;
        }

        float romanSizeFor(const Metrics& m) {
            return std::max(11.0f, std::round(m.extraSize * 0.88f));
        }

        float romanRowHFor(const Metrics& m) {
            return romanSizeFor(m) * 1.45f;
        }

        void appendItems(const Lyrics::Line& line, const Metrics& m, float maxWidth, bool translation,
                         bool romanization, bool ruby, bool swapOrder, bool fixFuck, std::vector<Item>& out) {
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
            item.roman = line.roman;
            item.translation = line.translation;
            std::vector<Token> tokens;
            if (!line.words.empty()) {
                item.dynamic = true;
                for (const Lyrics::Word& word : line.words) {
                    Token token;
                    token.text = (!fixFuck && word.obscene) ? LyricsText::maskObscene(word.text) : word.text;
                    token.roman = word.roman;
                    token.start = word.start;
                    token.duration = word.duration;
                    token.emphasis = emphasisFor(word);
                    token.obscene = word.obscene;
                    token.emptyBeat = word.emptyBeat;
                    if (ruby && Lyrics::hasVisibleRuby(word.text, word.ruby)) {
                        token.ruby = word.ruby;
                    }
                    tokens.push_back(std::move(token));
                }
            } else {
                tokens = plainTokens(line.text);
            }
            measure(tokens, UiFont::SCROLL_LYRIC, m.size);
            flow(tokens, maxWidth, m.rowH, item.rows);
            float height = applyRubyOffsets(item.rows, m.size, m.rowH);
            bool hasSub = false;
            auto addRoman = [&] {
                if (!romanization) {
                    return;
                }
                float gap = hasSub ? m.extraGap * 0.55f : m.extraGap;
                float romanSize = romanSizeFor(m);
                float romanRowH = romanRowHFor(m);
                if (!line.words.empty() && hasWordRoman(line.words)) {
                    std::vector<Token> romanTokens = buildRomanTokens(line.words, fixFuck);
                    if (!romanTokens.empty()) {
                        measure(romanTokens, UiFont::SCROLL_NOTE, romanSize);
                        flow(romanTokens, maxWidth, romanRowH, item.romanRows);
                        for (Row& row : item.romanRows) {
                            row.y += height + gap;
                        }
                        if (!item.romanRows.empty()) {
                            item.dynamicRoman = true;
                            height += gap + (float) item.romanRows.size() * romanRowH;
                            hasSub = true;
                            return;
                        }
                    }
                }
                if (line.roman.empty()) {
                    return;
                }
                textRows(line.roman, UiFont::SCROLL_NOTE, romanSize, romanRowH, height + gap, maxWidth,
                         item.romanRows);
                height += gap + (float) item.romanRows.size() * romanRowH;
                hasSub = true;
            };
            auto addTranslation = [&] {
                if (!translation || line.translation.empty()) {
                    return;
                }
                float gap = hasSub ? m.extraGap * 0.55f : m.extraGap;
                textRows(line.translation, UiFont::SCROLL_NOTE, m.extraSize, m.extraRowH, height + gap, maxWidth,
                         item.extra);
                height += gap + (float) item.extra.size() * m.extraRowH;
                hasSub = true;
            };
            if (swapOrder) {
                addTranslation();
                addRoman();
            } else {
                addRoman();
                addTranslation();
            }
            item.height = height;
            item.shown = 1.0f;
            for (const Row& row : item.rows) {
                item.width = std::max(item.width, row.width);
            }
            for (const Row& row : item.romanRows) {
                item.width = std::max(item.width, row.width);
            }
            for (const Row& row : item.extra) {
                item.width = std::max(item.width, row.width);
            }
            out.push_back(std::move(item));
            int ownerIndex = (int) out.size() - 1;

            std::vector<Token> echo = backTokens(line, fixFuck, ruby);
            if (!echo.empty()) {
                Item back;
                back.backing = true;
                back.owner = ownerIndex;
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
                } else if (line.backgroundDuration > 0) {
                    back.start = line.backgroundStart;
                    back.duration = line.backgroundDuration;
                } else {
                    back.start = line.start;
                    back.duration = line.duration;
                }
                std::string original;
                for (const Token& token : echo) {
                    original += token.text;
                }
                back.original = trimmed(original);
                back.roman = line.backgroundRoman;
                back.translation = line.backgroundTranslation;
                measure(echo, UiFont::SCROLL_NOTE, m.backSize);
                flow(echo, maxWidth, m.backRowH, back.rows);
                float backHeight = applyRubyOffsets(back.rows, m.backSize, m.backRowH);
                auto addBackRoman = [&] {
                    if (!romanization) {
                        return;
                    }
                    if (!line.backgroundWords.empty() && hasWordRoman(line.backgroundWords)) {
                        std::vector<Token> romanTokens = buildRomanTokens(line.backgroundWords, fixFuck);
                        if (!romanTokens.empty()) {
                            measure(romanTokens, UiFont::SCROLL_NOTE, m.noteSize);
                            flow(romanTokens, maxWidth, m.noteRowH, back.romanRows);
                            for (Row& row : back.romanRows) {
                                row.y += backHeight + m.noteGap;
                            }
                            if (!back.romanRows.empty()) {
                                back.dynamicRoman = true;
                                backHeight += m.noteGap + (float) back.romanRows.size() * m.noteRowH;
                                return;
                            }
                        }
                    }
                    if (line.backgroundRoman.empty()) {
                        return;
                    }
                    textRows(line.backgroundRoman, UiFont::SCROLL_NOTE, m.noteSize, m.noteRowH,
                             backHeight + m.noteGap, maxWidth, back.romanRows);
                    backHeight += m.noteGap + (float) back.romanRows.size() * m.noteRowH;
                };
                auto addBackTranslation = [&] {
                    if (!translation || line.backgroundTranslation.empty()) {
                        return;
                    }
                    textRows(line.backgroundTranslation, UiFont::SCROLL_NOTE, m.noteSize, m.noteRowH,
                             backHeight + m.noteGap, maxWidth, back.extra);
                    backHeight += m.noteGap + (float) back.extra.size() * m.noteRowH;
                };
                if (swapOrder) {
                    addBackTranslation();
                    addBackRoman();
                } else {
                    addBackRoman();
                    addBackTranslation();
                }
                back.height = backHeight;
                back.shown = 1.0f;
                for (const Row& row : back.rows) {
                    back.width = std::max(back.width, row.width);
                }
                for (const Row& row : back.romanRows) {
                    back.width = std::max(back.width, row.width);
                }
                for (const Row& row : back.extra) {
                    back.width = std::max(back.width, row.width);
                }
                out.push_back(std::move(back));
            }
        }

        bool interludeLive(const Item& item, double ms) {
            return item.interlude && ms >= item.start && ms < item.start + item.duration;
        }

        float blurFor(int distance) {
            if (distance <= 0) {
                return 0.0f;
            }
            return BLUR_STEPS[std::min(distance, BLUR_COUNT) - 1];
        }

        float progressOf(const Token& token, double ms) {
            if (token.duration <= 0) {
                return ms >= token.start ? 1.0f : 0.0f;
            }
            return std::clamp((float) ((ms - token.start) / (double) token.duration), 0.0f, 1.0f);
        }
    }

    struct View::State {
        std::vector<Item> items;
        unsigned builtRevision = ~0u;
        float builtWidth = -1.0f;
        bool builtTranslation = true;
        bool builtRomanization = true;
        bool builtRuby = true;
        bool builtSwapOrder = false;
        bool builtFixFuck = true;
        unsigned builtFonts = 0;
        int scrollIndex = -1;
        int scrollEndIndex = -1;
        int prevScrollIndex = -1;
        float prevScrollPos = 0.0f;
        float heldScrollPos = 0.0f;
        bool prevAppleSpring = false;
        bool placed = false;
        float lineShift = 0.0f;
        float rowSpan = 0.0f;
        bool browsing = false;
        bool rebounding = false;
        float browse = 0.0f;
        float browseShown = 0.0f;
        UiSpring::State browseSpring{0.0f, 0.0f};
        float wheelIdle = 0.0f;
        float lastMouseX = -1.0f;
        float lastMouseY = -1.0f;
        float idle = 0.0f;
        float reveal = 0.0f;
        float clock = 0.0f;
        int menuLine = -1;
        Selection selection;
        bool selectionHeld = false;
        bool moving = false;
        bool drawn = false;
        bool menuOpened = false;

        float ease(float value, float target, float speed, float dt) {
            float next = approach(value, target, speed, dt);
            moving = moving || next != target;
            return next;
        }

        float alignOf(const Row& row) {
            return rowSpan > 0.0f ? std::max(0.0f, rowSpan - row.width) : 0.0f;
        }

        void closeLyricMenu() {
            if (NewUi::menuOwner == LYRIC_MENU) {
                NewUi::closeMenu();
            }
            menuLine = -1;
        }

        void clearSelection() {
            selection = {};
        }

        std::vector<VisualRow> collectVisualRows(float x, float y, float w, const Metrics& m) {
            std::vector<VisualRow> out;
            float left = x + PAD_X;
            auto append = [&](int itemIndex, int part, const Item& item, const std::vector<Row>& rows, float rowH,
                              int family, float size) {
                float spanW = item.right ? (w - PAD_X * 2.0f) : 0.0f;
                float baseTop = y + item.ySpring.value + browseShown;
                float top = baseTop + backingSlideOf(item, m);
                bool clipped = item.backing && item.shown < 0.999f;
                float clipBottom = baseTop + item.height * item.shown;
                float scale = drawScaleOf(item) * backingFoldScaleOf(item);
                float itemSize = item.credit ? m.creditSize : (item.backing ? m.backSize : m.size);
                bool scaled = std::fabs(scale - 1.0f) >= 0.001f;
                float pivotX = item.right ? (x + w - PAD_X) : left;
                float pivotY = top + item.height * 0.5f;
                for (int r = 0; r < (int) rows.size(); r++) {
                    const Row& row = rows[(size_t) r];
                    if (row.text.empty()) {
                        continue;
                    }
                    float rx = left + (spanW > 0.0f ? std::max(0.0f, spanW - row.width) : 0.0f);
                    float ry = top + row.y;
                    float rw = row.width;
                    float rh = rowH;
                    if (scaled) {
                        rx = pivotX + (rx - pivotX) * scale;
                        ry = pivotY + (ry - pivotY) * scale;
                        rw *= scale;
                        rh *= scale;
                    }
                    if (clipped) {
                        if (ry >= clipBottom) {
                            continue;
                        }
                        rh = std::min(rh, clipBottom - ry);
                        if (rh <= 0.5f) {
                            continue;
                        }
                    }
                    VisualRow vr;
                    vr.item = itemIndex;
                    vr.part = part;
                    vr.row = r;
                    vr.text = &row.text;
                    vr.tokens = &row.tokens;
                    vr.trailingSpace = row.trailingSpace;
                    vr.trailingNewline = row.trailingNewline;
                    for (const Token& tok : row.tokens) {
                        if (tok.baseOffset > 0.01f) {
                            vr.hasRubySpacing = true;
                            break;
                        }
                    }
                    vr.x = rx;
                    vr.y = ry;
                    vr.w = rw;
                    vr.h = rh;
                    vr.family = family;
                    vr.size = size * scale;
                    vr.baseSize = itemSize * scale;
                    vr.scale = scale;
                    out.push_back(vr);
                }
            };
            for (int i = 0; i < (int) items.size(); i++) {
                const Item& item = items[(size_t) i];
                if (item.interlude) {
                    continue;
                }
                if (item.credit) {
                    append(i, 0, item, item.rows, m.creditRowH, UiFont::SCROLL_NOTE, m.creditSize);
                } else if (item.backing) {
                    if (!backingVisible(item)) {
                        continue;
                    }
                    append(i, 0, item, item.rows, m.backRowH, UiFont::SCROLL_NOTE, m.backSize);
                    if (builtSwapOrder) {
                        append(i, 1, item, item.extra, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize);
                        append(i, 2, item, item.romanRows, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize);
                    } else {
                        append(i, 1, item, item.romanRows, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize);
                        append(i, 2, item, item.extra, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize);
                    }
                } else {
                    append(i, 0, item, item.rows, m.rowH, UiFont::SCROLL_LYRIC, m.size);
                    if (builtSwapOrder) {
                        append(i, 1, item, item.extra, m.extraRowH, UiFont::SCROLL_NOTE, m.extraSize);
                        append(i, 2, item, item.romanRows, romanRowHFor(m), UiFont::SCROLL_NOTE, romanSizeFor(m));
                    } else {
                        append(i, 1, item, item.romanRows, romanRowHFor(m), UiFont::SCROLL_NOTE, romanSizeFor(m));
                        append(i, 2, item, item.extra, m.extraRowH, UiFont::SCROLL_NOTE, m.extraSize);
                    }
                }
            }
            return out;
        }

        void rebuildSelectionText(const std::vector<VisualRow>& rows) {
            if (selection.anchor == selection.caret) {
                selection.text.clear();
                selection.hasRange = false;
                selection.textSignature = 0;
                selection.textSignatureValid = false;
                return;
            }
            auto [first, last] = std::minmax(selection.anchor, selection.caret);
            std::string result;
            const VisualRow* prev = nullptr;
            for (const VisualRow& vr : rows) {
                TextPos rowStart{vr.item, vr.part, vr.row, 0};
                TextPos rowEnd{vr.item, vr.part, vr.row, vr.text->size()};
                if (rowEnd < first || rowStart > last) {
                    continue;
                }
                size_t b0 = (vr.item == first.item && vr.part == first.part && vr.row == first.row)
                        ? std::min(first.byte, vr.text->size())
                        : 0;
                size_t b1 = (vr.item == last.item && vr.part == last.part && vr.row == last.row)
                        ? std::min(last.byte, vr.text->size())
                        : vr.text->size();
                if (b1 <= b0) {
                    continue;
                }
                if (prev != nullptr) {
                    if (prev->item == vr.item && prev->part == vr.part) {
                        if (prev->trailingNewline) {
                            result += '\n';
                        } else if (prev->trailingSpace) {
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
            selection.textSignature = selectionSignature(rows, selection.anchor, selection.caret);
            selection.textSignatureValid = selection.hasRange;
        }

        bool hitSelectionBounds(float mx, float my) {
            for (const SelectRect& rect : selection.bounds) {
                if (mx >= rect.x0 && mx <= rect.x1 && my >= rect.y0 && my <= rect.y1) {
                    return true;
                }
            }
            return false;
        }

        void drawSelectedRows(const std::vector<SelectedRow>& rows, float viewTop, float viewBottom) {
            float baseSize = rows.front().baseSize;
            for (const SelectedRow& row : rows) {
                baseSize = std::max(baseSize, row.baseSize);
            }
            float radius = std::max(0.0f, baseSize * SELECT_RADIUS);
            std::vector<UiRender::Slab> slabs;
            slabs.reserve(rows.size());
            for (const SelectedRow& row : rows) {
                UiRender::Slab slab = row.slab;
                slab.x0 -= row.fromStart ? row.size * SELECT_PAD_X : 1.5f;
                slab.x1 += row.toEnd ? row.size * SELECT_PAD_X : 1.5f;
                slabs.push_back(slab);
            }
            slabs.front().y0 -= rows.front().size * SELECT_PAD_Y;
            slabs.back().y1 += rows.back().size * SELECT_PAD_Y;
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
                           float viewTop, float viewBottom, float alpha, const Metrics& m) {
            std::vector<SelectedRow> group;
            for (const VisualRow& row : rows) {
                TextPos rowStart{row.item, row.part, row.row, 0};
                TextPos rowEnd{row.item, row.part, row.row, row.text->size()};
                if (rowEnd < first || rowStart > last) {
                    continue;
                }
                size_t from = first > rowStart ? first.byte : 0;
                size_t to = last < rowEnd ? last.byte : row.text->size();
                if (to <= from) {
                    continue;
                }
                const Item& item = items[(size_t) row.item];
                float baseTop = y + item.ySpring.value + browseShown;
                float top = baseTop + backingSlideOf(item, m);
                float span = (item.backing && item.shown < 0.999f)
                        ? std::max(0.0f, std::min(top + item.height, baseTop + item.height * item.shown) - top)
                        : item.height;
                SelectedRow next;
                next.fade = edgeFade(top, top + span, viewTop, viewBottom) * alpha * backingAlphaOf(item);
                if (next.fade <= 0.002f) {
                    continue;
                }
                next.slab = {row.x + rowPrefixWidth(row, from, true), row.y, row.x + rowPrefixWidth(row, to, false),
                             row.y + row.h};
                next.fromStart = from == 0;
                next.toEnd = to == row.text->size();
                next.item = row.item;
                next.credit = item.credit;
                next.size = row.size;
                next.baseSize = row.baseSize;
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
            menuOpened = true;
            std::string original = hasLine ? items[(size_t) index].original : std::string();
            std::string roman = hasLine ? items[(size_t) index].roman : std::string();
            std::string translation = hasLine ? items[(size_t) index].translation : std::string();
            int startMs = hasLine ? items[(size_t) index].start : 0;
            menuLine = selectedText.empty() && hasLine ? index : -1;
            NewUi::openMenu(
                    LYRIC_MENU,
                    [selectedText, hasLine, original, roman, translation, startMs, synced] {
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
                            if (!roman.empty()) {
                                entries.push_back(ActionMenuItem::make("复制罗马音", Icon::COPY, [roman] {
                                    UiInput::setClipboard(roman);
                                    Notices::add(Notices::Kind::Done, "罗马音已复制", 1500);
                                }));
                            }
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

        void build(float width, const Metrics& m, unsigned revision, bool translation, bool romanization, bool ruby,
                   bool swapOrder, bool fixFuck) {
            const std::vector<Lyrics::Line>& lines = LyricsFeed::lines();
            float maxWidth = std::max(80.0f, width - PAD_X * 2.0f);
            std::vector<Item> next;
            next.reserve(lines.size());
            for (const Lyrics::Line& line : lines) {
                appendItems(line, m, maxWidth, translation, romanization, ruby, swapOrder, fixFuck, next);
            }
            int currentGroup = -1;
            for (Item& item : next) {
                if (!item.backing || currentGroup < 0) {
                    currentGroup++;
                }
                item.group = currentGroup;
                item.shownSpring.snap(item.shown);
            }
            bool same = revision == builtRevision && next.size() == items.size();
            if (same) {
                for (size_t i = 0; i < next.size(); i++) {
                    next[i].ySpring = items[i].ySpring;
                    next[i].targetGoal = items[i].targetGoal;
                    next[i].pendingGoal = items[i].pendingGoal;
                    next[i].delay = items[i].delay;
                    next[i].fastSpring = items[i].fastSpring;
                    next[i].scaleSpring = items[i].scaleSpring;
                    next[i].pressSpring = items[i].pressSpring;
                    next[i].shownSpring = items[i].shownSpring;
                    next[i].shown = items[i].shown;
                    next[i].focus = items[i].focus;
                    next[i].blur = items[i].blur;
                    next[i].hover = items[i].hover;
                    next[i].dim = items[i].dim;
                }
            } else {
                placed = false;
                scrollIndex = -1;
                scrollEndIndex = -1;
                prevScrollIndex = -1;
                prevScrollPos = 0.0f;
                heldScrollPos = 0.0f;
                browsing = false;
                rebounding = false;
                browse = 0.0f;
                browseShown = 0.0f;
                browseSpring.snap(0.0f);
                wheelIdle = 0.0f;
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
            builtRomanization = romanization;
            builtRuby = ruby;
            builtSwapOrder = swapOrder;
            builtFixFuck = fixFuck;
            builtFonts = UiFont::lyricGeneration(UiFont::LYRIC_SCROLL);
        }

        bool backingActive(size_t i, double ms, int highlight, int target, bool synced) const {
            if (!synced) {
                return true;
            }
            const Item& item = items[i];
            if (item.owner < 0 || item.owner >= (int) items.size()) {
                return true;
            }
            const Item& parent = items[(size_t) item.owner];
            double parentEnd = parent.duration > 0 ? (double) parent.start + (double) parent.duration
                                                   : (double) parent.start;
            double backEnd = item.duration > 0 ? (double) item.start + (double) item.duration + BACKING_TAIL_MS
                                               : parentEnd + BACKING_TAIL_MS;
            double activeEnd = std::max(parentEnd, backEnd);
            bool parentActive = item.owner == highlight || item.owner == target ||
                    (parent.duration > 0 && ms >= (double) parent.start && ms < parentEnd);
            bool backActive = (int) i == highlight || (int) i == target ||
                    (item.duration > 0 && ms >= (double) item.start - LEAD_MS && ms < backEnd);
            bool inSpan = parent.duration > 0 && ms >= (double) parent.start - LEAD_MS && ms < activeEnd;
            return parentActive || backActive || inSpan;
        }

        struct ActiveRange {
            int first = -1;
            int last = -1;
            bool hasLive = false;
            int liveGroups = 0;
        };

        int groupBounds(int ownerIndex, double& outStart, double& outEnd) const {
            const Item& item = items[(size_t) ownerIndex];
            double start = (double) item.start;
            double end = item.duration > 0 ? (double) item.start + (double) item.duration : start;
            int lastItem = ownerIndex;
            for (int j = ownerIndex + 1; j < (int) items.size(); j++) {
                const Item& back = items[(size_t) j];
                if (!back.backing || back.owner != ownerIndex) {
                    break;
                }
                start = std::min(start, (double) back.start);
                double backEnd = back.duration > 0 ? (double) back.start + (double) back.duration : end;
                end = std::max(end, backEnd);
                lastItem = j;
            }
            outStart = start;
            outEnd = end;
            return lastItem;
        }

        int latestAt(double ms) const {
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

        ActiveRange rangeAt(double ms, bool spring) const {
            if (spring) {
                return activeRangeAt(ms);
            }
            int latest = latestAt(ms);
            return {latest, latest, false, 0};
        }

        ActiveRange activeRangeAt(double ms) const {
            ActiveRange live;
            int fallbackFirst = -1;
            int fallbackLast = -1;
            double fallbackStart = -1.0;
            for (int i = 0; i < (int) items.size(); i++) {
                const Item& item = items[(size_t) i];
                if (item.credit) {
                    break;
                }
                if (item.backing) {
                    continue;
                }
                double groupStart = 0.0;
                double groupEnd = 0.0;
                int groupLast = groupBounds(i, groupStart, groupEnd);
                if (groupEnd > groupStart && ms >= groupStart && ms < groupEnd) {
                    if (!live.hasLive) {
                        live.first = i;
                        live.hasLive = true;
                    }
                    live.last = std::max(live.last, groupLast);
                    live.liveGroups++;
                }
                if (groupStart <= ms) {
                    if (fallbackFirst < 0 || groupStart > fallbackStart) {
                        fallbackFirst = i;
                        fallbackLast = groupLast;
                        fallbackStart = groupStart;
                    } else if (groupStart == fallbackStart) {
                        fallbackLast = std::max(fallbackLast, groupLast);
                    }
                }
            }
            if (live.hasLive) {
                return live;
            }
            if (fallbackFirst >= 0) {
                return {fallbackFirst, fallbackLast, false, 0};
            }
            return {};
        }

        void absorbBrowseIntoItems() {
            float offset = browseSpring.value;
            float vel = browseSpring.velocity;
            if (std::fabs(offset) > 0.0001f || std::fabs(vel) > 0.0001f) {
                for (Item& item : items) {
                    item.ySpring.value += offset;
                    item.ySpring.velocity += vel;
                }
            }
            browsing = false;
            rebounding = false;
            browse = 0.0f;
            browseShown = 0.0f;
            browseSpring.snap(0.0f);
            wheelIdle = 0.0f;
            idle = 0.0f;
        }

        void drawTokenRuby(const Token& token, float x, float rowTop, float rubyOffset, float fontSize, int family,
                           double ms, bool live, bool masked, float lit, float dim) {
            if (token.ruby.empty() || rubyOffset <= 0.0f) {
                return;
            }
            float rubySize = rubySizeFor(fontSize);
            float rx = x + token.rubyOffsetX;
            float rBase = UiFont::lineBaseline(rowTop - rubyOffset, rubyOffset, family, rubySize) +
                    std::round(fontSize * 0.04f);
            float feather = rubySize * FEATHER;
            for (const Lyrics::RubyTag& tag : token.ruby) {
                float tw = UiFont::width(tag.text, family, rubySize);
                if (masked) {
                    float p = 1.0f;
                    if (live) {
                        if (tag.duration > 0) {
                            p = std::clamp((float) ((ms - tag.start) / (double) tag.duration), 0.0f, 1.0f);
                        } else if (tag.start > 0) {
                            p = ms >= tag.start ? 1.0f : 0.0f;
                        } else {
                            p = progressOf(token, ms);
                        }
                    }
                    UiFont::Mask mask;
                    mask.edge = rx - feather * 0.5f + p * (tw + feather);
                    mask.feather = feather;
                    mask.lit = lit * 0.90f;
                    mask.dim = dim * 0.90f;
                    UiFont::drawOnBaselineMasked(tag.text, rx, rBase, 0xFFFFFFFFu, family, rubySize, mask);
                } else {
                    UiFont::drawOnBaseline(tag.text, rx, rBase, white(lit * 0.90f), family, rubySize);
                }
                rx += tw;
            }
        }

        void drawRowsWithRuby(const std::vector<Row>& rows, float left, float top, float rowH, int family, float size,
                              float alpha) {
            if (alpha <= 0.003f) {
                return;
            }
            for (const Row& row : rows) {
                float rowLeft = left + alignOf(row);
                float base = UiFont::lineBaseline(top + row.y, rowH, family, size);
                if (row.rubyOffset > 0.0f && !row.tokens.empty()) {
                    for (const Token& token : row.tokens) {
                        std::string text = trimmedRight(token.text);
                        if (!text.empty()) {
                            UiFont::drawOnBaseline(text, rowLeft + token.x + token.baseOffset, base, white(alpha),
                                                   family, size);
                        }
                        drawTokenRuby(token, rowLeft + token.x, top + row.y, row.rubyOffset, size, UiFont::SCROLL_NOTE,
                                      0.0, false, false, alpha, alpha);
                    }
                } else {
                    UiFont::drawOnBaseline(row.text, rowLeft, base, white(alpha), family, size);
                }
            }
        }

        void drawDynamicRoman(const std::vector<Row>& rows, float left, float top, float rowH, float size, double ms,
                              bool live, float lit, float dim) {
            float feather = size * FEATHER;
            for (const Row& row : rows) {
                float base = UiFont::lineBaseline(top + row.y, rowH, UiFont::SCROLL_NOTE, size);
                for (const Token& token : row.tokens) {
                    float p = live ? progressOf(token, ms) : 1.0f;
                    float x = left + alignOf(row) + token.x;
                    UiFont::Mask mask;
                    mask.edge = x - feather * 0.5f + p * (token.fit + feather);
                    mask.feather = feather;
                    mask.lit = lit;
                    mask.dim = dim;
                    UiFont::drawOnBaselineMasked(trimmedRight(token.text), x, base, 0xFFFFFFFFu, UiFont::SCROLL_NOTE,
                                                 size, mask);
                }
            }
        }

        void drawEmphasis(const Token& token, float x, float base, float p, float focus, float size,
                          const UiFont::Mask& mask, float baseLift) {
            std::vector<std::string> pieces = characters(trimmedRight(token.text));
            float count = (float) pieces.size();
            float beatBoost = 1.0f + (float) std::min(token.emptyBeat, 4) * 0.12f;
            float swell = std::sin(p * PI) * focus * beatBoost;
            float cursor = x;
            for (size_t i = 0; i < pieces.size(); i++) {
                float local = std::clamp(p * (count + 1.0f) - (float) i, 0.0f, 1.0f);
                float rise = std::sin(local * PI) * size * WAVE * focus * beatBoost;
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
                        UiFont::drawOnBaselineMasked(pieces[i], cursor + ox, y + oy, 0xFFFFFFFFu, UiFont::SCROLL_LYRIC,
                                                     size, halo);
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
                    float baseX = x + token.baseOffset;
                    UiFont::Mask mask;
                    mask.edge = baseX - feather * 0.5f + p * (token.baseFit + feather);
                    mask.feather = feather;
                    mask.lit = lit;
                    mask.dim = dim;
                    float lift = UiRender::snapLayout(m.size * LIFT) * easeOut(p) * item.focus;
                    UiFont::setShift(lineShift - lift);
                    if (token.emphasis && live) {
                        drawEmphasis(token, baseX, base - lift, p, item.focus, m.size, mask, lift);
                    } else {
                        UiFont::drawOnBaselineMasked(trimmedRight(token.text), baseX, base - lift, 0xFFFFFFFFu,
                                                     UiFont::SCROLL_LYRIC, m.size, mask);
                    }
                    if (!token.ruby.empty() && row.rubyOffset > 0.0f) {
                        float rubyRise = 0.0f;
                        if (token.emphasis && live) {
                            float beatBoost = 1.0f + (float) std::min(token.emptyBeat, 4) * 0.12f;
                            rubyRise = std::sin(p * PI) * m.size * WAVE * item.focus * beatBoost * 0.85f;
                        }
                        UiFont::setShift(lineShift - lift - rubyRise);
                        drawTokenRuby(token, x, top + row.y - lift - rubyRise, row.rubyOffset, m.size,
                                      UiFont::SCROLL_NOTE, ms, live, true, lit, dim);
                    }
                    UiFont::setShift(lineShift);
                }
            }
        }

        void drawDots(const Item& item, float left, float top, double ms, float fade, const Metrics& m, float shown) {
            float elapsed = (float) (ms - item.start);
            float remaining = (float) (item.start + item.duration - ms);
            float span = std::max(1.0f, (float) item.duration);
            float progress = std::clamp(elapsed / span, 0.0f, 1.0f);
            float opening = easeOut(elapsed / 320.0f);
            float closing = std::clamp(remaining / 480.0f, 0.0f, 1.0f);
            float pop = closing > 0.55f ? 1.0f + (1.0f - closing) / 0.45f * 0.2f : closing / 0.55f * 1.2f;
            float breathe = 1.0f + 0.07f * std::sin(clock * 3.4f);
            float scale = std::max(0.0f, opening * breathe * pop) * std::max(0.0f, shown);
            float alpha = fade * std::min(1.0f, closing * 2.0f) * std::clamp(shown, 0.0f, 1.0f);
            float radius = m.size * DOT_RADIUS;
            float cy = top + item.height * std::clamp(shown, 0.0f, 1.0f) * 0.5f;
            for (int j = 0; j < 3; j++) {
                float lit = std::clamp(progress * 3.0f - (float) j, 0.0f, 1.0f);
                float cx = left + radius + (float) j * radius * DOT_SPACING;
                UiRender::circle(cx, cy, radius * scale, white((0.28f + 0.72f * lit) * alpha));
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
            float lit = (rest + (0.86f - rest) * item.focus) * fade;
            float dim = rest * fade;
            for (const Row& row : item.rows) {
                float base = UiFont::lineBaseline(top + row.y, m.backRowH, UiFont::SCROLL_NOTE, m.backSize);
                for (const Token& token : row.tokens) {
                    float p = live ? progressOf(token, ms) : 1.0f;
                    float x = left + alignOf(row) + token.x;
                    float baseX = x + token.baseOffset;
                    UiFont::Mask mask;
                    mask.edge = baseX - feather * 0.5f + p * (token.baseFit + feather);
                    mask.feather = feather;
                    mask.lit = lit;
                    mask.dim = dim;
                    UiFont::drawOnBaselineMasked(trimmedRight(token.text), baseX, base, 0xFFFFFFFFu,
                                                 UiFont::SCROLL_NOTE, m.backSize, mask);
                    if (!token.ruby.empty() && row.rubyOffset > 0.0f) {
                        drawTokenRuby(token, x, top + row.y, row.rubyOffset, m.backSize, UiFont::SCROLL_NOTE, ms, live,
                                      true, lit, dim);
                    }
                }
            }
        }

        void paint(const Frame& frame, const Metrics& m) {
            float x = frame.x;
            float y = frame.y;
            float w = frame.w;
            float h = frame.h;
            float dt = frame.delta;
            bool blocked = frame.blocked;
            moving = false;
            drawn = false;
            menuOpened = false;
            clock += dt;
            bool offline = LyricsFeed::offline();
            auto options = LyricsAppearance::options();
            bool animOn = offline || !options.spring || ThemeStyle::animations();
            bool appleSpring = animOn && options.spring;
            bool compact = frame.compact;
            const UiSpring::Params plainParams = UiSpring::Params::fromStiffness(STIFFNESS, DAMPING);
            const UiSpring::Params normalPosParams =
                    UiSpring::Params::fromResponse(compact ? 0.46f : 0.54f, compact ? 0.94f : 0.92f);
            const UiSpring::Params seekPosParams = UiSpring::Params::fromResponse(compact ? 0.36f : 0.42f, 0.96f);
            const UiSpring::Params scaleParams = UiSpring::Params::fromResponse(0.40f, 0.82f);
            const UiSpring::Params pressParams = UiSpring::Params::fromResponse(0.22f, 0.78f);
            const UiSpring::Params browseParams = UiSpring::Params::fromResponse(0.22f, 0.95f);
            const UiSpring::Params reboundParams = UiSpring::Params::fromResponse(0.42f, 0.85f);
            const UiSpring::Params interludeInParams = UiSpring::Params::fromResponse(0.38f, 0.74f);
            const UiSpring::Params interludeOutParams = UiSpring::Params::fromResponse(0.28f, 0.92f);
            const UiSpring::Params backingInParams = UiSpring::Params::fromResponse(0.64f, 1.0f);
            const UiSpring::Params backingOutParams = UiSpring::Params::fromResponse(0.54f, 1.0f);
            const float cascadeStep = compact ? CASCADE_STEP_COMPACT : CASCADE_STEP_FULL;
            const float cascadeMax = compact ? CASCADE_MAX_COMPACT : CASCADE_MAX_FULL;
            const float seekCascadeStep = compact ? 0.0f : SEEK_CASCADE_STEP_FULL;
            const float inactiveScale = compact ? SCALE_INACTIVE_COMPACT : SCALE_INACTIVE_FULL;
            unsigned revision = LyricsFeed::revision();
            bool translation = translationOn();
            bool romanization = romanizationOn();
            bool ruby = rubyOn();
            bool swapOrder = LyricsFeed::swapSubLyrics(Config::data().value("lyricSwapTranslationRoman", false));
            bool fixFuck = Config::data().value("fixFuck", true);
            if (revision != builtRevision || std::fabs(w - builtWidth) > 0.5f || translation != builtTranslation ||
                romanization != builtRomanization || ruby != builtRuby || swapOrder != builtSwapOrder ||
                fixFuck != builtFixFuck || UiFont::lyricGeneration(UiFont::LYRIC_SCROLL) != builtFonts) {
                build(w, m, revision, translation, romanization, ruby, swapOrder, fixFuck);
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
            ActiveRange nowRange = synced ? rangeAt(ms, options.spring) : ActiveRange{};
            ActiveRange leadRange = synced ? rangeAt(ms + LEAD_MS, options.spring) : ActiveRange{};
            ActiveRange scrollRange = nowRange;
            if (synced) {
                if (!nowRange.hasLive) {
                    scrollRange = leadRange;
                } else if (nowRange.liveGroups <= 1 && leadRange.first >= 0 && leadRange.first > nowRange.first) {
                    scrollRange = leadRange;
                } else if (leadRange.hasLive && leadRange.first == nowRange.first && leadRange.last > nowRange.last) {
                    scrollRange.last = leadRange.last;
                }
            }
            int highlight = nowRange.first;
            int highlightLast = nowRange.last >= nowRange.first ? nowRange.last : nowRange.first;
            int target = scrollRange.first;
            drawn = true;
            reveal = animOn ? ease(reveal, 1.0f, 5.0f, dt) : 1.0f;

            bool menuOpen = !offline && NewUi::menuOwner == LYRIC_MENU;
            if (!menuOpen && !offline) {
                menuLine = -1;
            }
            bool prevHasSel = !offline && selection.hasRange;
            int prevSelFirst = -1;
            int prevSelLast = -1;
            if (prevHasSel) {
                auto [first, last] = std::minmax(selection.anchor, selection.caret);
                prevSelFirst = first.item;
                prevSelLast = last.item;
            }
            bool foldBacking = options.foldBacking && synced;
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                if (item.interlude) {
                    if (appleSpring) {
                        double remaining = (double) (item.start + item.duration) - ms;
                        bool wantShown = synced && interludeLive(item, ms) && (int) i == highlight &&
                                remaining > INTERLUDE_EXIT_LEAD_MS;
                        const UiSpring::Params& ip = wantShown ? interludeInParams : interludeOutParams;
                        if (item.shownSpring.step(wantShown ? 1.0f : 0.0f, ip, dt, 0.001f, 0.01f)) {
                            moving = true;
                        }
                        item.shown = std::clamp(item.shownSpring.value, 0.0f, 1.0f);
                    } else if (animOn) {
                        bool live = synced && interludeLive(item, ms) && (int) i == highlight;
                        item.shown = ease(item.shown, live ? 1.0f : 0.0f, 9.0f, dt);
                        item.shownSpring.snap(item.shown);
                    } else {
                        bool live = synced && interludeLive(item, ms) && (int) i == highlight;
                        item.shown = live ? 1.0f : 0.0f;
                        item.shownSpring.snap(item.shown);
                    }
                } else if (item.backing) {
                    bool holdOpen = (menuOpen && menuLine == (int) i) ||
                            (prevHasSel && (int) i >= prevSelFirst && (int) i <= prevSelLast);
                    bool wantShown = !foldBacking || holdOpen || backingActive(i, ms, highlight, target, synced);
                    if (!placed || !animOn) {
                        item.shown = wantShown ? 1.0f : 0.0f;
                        item.shownSpring.snap(item.shown);
                    } else if (appleSpring) {
                        const UiSpring::Params& bp = wantShown ? backingInParams : backingOutParams;
                        if (item.shownSpring.step(wantShown ? 1.0f : 0.0f, bp, dt, 0.001f, 0.01f)) {
                            moving = true;
                        }
                        item.shown = std::clamp(item.shownSpring.value, 0.0f, 1.0f);
                    } else {
                        item.shown = ease(item.shown, wantShown ? 1.0f : 0.0f, 5.5f, dt);
                        item.shownSpring.snap(item.shown);
                    }
                }
            }

            std::vector<float> offsets(items.size(), 0.0f);
            float cursor = 0.0f;
            bool creditsStarted = false;
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                if (item.credit && !creditsStarted) {
                    creditsStarted = true;
                    cursor += m.gap * 0.8f;
                }
                offsets[i] = cursor;
                float share = (item.interlude || item.backing) ? item.shown : 1.0f;
                float stepGap = item.credit
                        ? m.creditGap
                        : (!item.interlude && i + 1 < items.size() && items[i + 1].backing
                                   ? (m.gap + (m.backGap - m.gap) * items[i + 1].shown)
                                   : m.gap);
                cursor += (item.height + stepGap) * share;
            }
            float contentHeight = cursor;

            bool released = false;
            if (!offline) {
                bool hold = selection.pressing || selection.dragging || selection.hasRange;
                if (!selectionHeld && hold) {
                    heldScrollPos = prevScrollPos;
                }
                released = selectionHeld && !hold;
                selectionHeld = hold;
            }
            if (offline || !selectionHeld || scrollIndex < 0 || scrollIndex >= (int) items.size()) {
                scrollIndex = scrollRange.first;
                scrollEndIndex = scrollRange.last;
            }
            if (scrollEndIndex < scrollIndex || scrollEndIndex >= (int) items.size()) {
                scrollEndIndex = scrollIndex;
            }

            float baseAnchor = synced ? (frame.anchor > 0.0f ? frame.anchor : h * anchorShare()) : m.padY * 2.0f;
            float anchor = baseAnchor;
            float origin = synced && scrollIndex >= 0 ? offsets[(size_t) scrollIndex] : 0.0f;
            if (synced && scrollIndex >= 0 && scrollEndIndex > scrollIndex && frame.anchor <= 0.0f) {
                float spanTop = offsets[(size_t) scrollIndex];
                float spanBottom = spanTop;
                for (int k = scrollIndex; k <= scrollEndIndex; k++) {
                    const Item& act = items[(size_t) k];
                    float actSpan = (act.interlude || act.backing) ? act.height * act.shown : act.height;
                    if (actSpan > 0.0f) {
                        spanBottom = std::max(spanBottom, offsets[(size_t) k] + actSpan);
                    }
                }
                float spanHeight = std::max(0.0f, spanBottom - spanTop);
                float safeTop = std::min(baseAnchor, std::max(m.padY, h * 0.10f));
                float safeBottom = std::max(safeTop + 1.0f, h * (1.0f - EDGE_FADE * 0.65f));
                if (baseAnchor + spanHeight > safeBottom) {
                    float avail = safeBottom - safeTop;
                    anchor = spanHeight <= avail ? std::max(safeTop, safeBottom - spanHeight) : safeTop;
                }
            }
            float scrollPos = origin - anchor;
            if (released && browsing && synced && scrollIndex >= 0 && scrollIndex < (int) items.size()) {
                float moved = scrollPos - heldScrollPos;
                browse += moved;
                browseShown += moved;
                browseSpring.value += moved;
                for (Item& item : items) {
                    item.ySpring.value -= moved;
                    item.targetGoal -= moved;
                    item.pendingGoal -= moved;
                }
            }

            bool covered = !offline && frame.covered;
            bool inside = NewUi::hit(x, y, w, h);
            float wheel = !blocked && inside && !covered ? NewUi::wheel() : 0.0f;
            if (wheel != 0.0f) {
                browsing = true;
                rebounding = false;
                idle = 0.0f;
                wheelIdle = 0.0f;
                browse += wheel * m.rowH * WHEEL_ROWS;
            }
            if (!offline && !blocked && selection.dragging) {
                if (NewUi::mouseY < y) {
                    float over = std::min(y - NewUi::mouseY, EDGE_SCROLL_MAX_OVER);
                    browsing = true;
                    rebounding = false;
                    idle = 0.0f;
                    wheelIdle = 0.0f;
                    browse += (EDGE_SCROLL_BASE + over * EDGE_SCROLL_GAIN) * dt;
                } else if (NewUi::mouseY > y + h) {
                    float over = std::min(NewUi::mouseY - (y + h), EDGE_SCROLL_MAX_OVER);
                    browsing = true;
                    rebounding = false;
                    idle = 0.0f;
                    wheelIdle = 0.0f;
                    browse -= (EDGE_SCROLL_BASE + over * EDGE_SCROLL_GAIN) * dt;
                }
            }
            menuOpen = !offline && NewUi::menuOwner == LYRIC_MENU;
            if (!menuOpen && !offline) {
                menuLine = -1;
            }
            float minBrowse = std::min(h * 0.5f - (anchor + contentHeight - origin), 0.0f);
            float maxBrowse = std::max(h * 0.5f - anchor + origin, 0.0f);
            float rubberDim = compact ? std::max(120.0f, h * 0.65f) : h;
            if (placed && prevAppleSpring != appleSpring) {
                for (Item& item : items) {
                    item.delay = 0.0f;
                    item.fastSpring = false;
                    item.targetGoal = item.goal;
                    item.pendingGoal = item.goal;
                }
                if (!appleSpring) {
                    rebounding = false;
                    browse = std::clamp(browse, minBrowse, maxBrowse);
                    browseShown = browseSpring.value;
                    browseSpring.snap(browseShown);
                }
            }
            prevAppleSpring = appleSpring;
            bool mouseMovedInside = !offline && inside && !covered && lastMouseX >= 0.0f &&
                    std::hypot(NewUi::mouseX - lastMouseX, NewUi::mouseY - lastMouseY) > 0.5f;
            lastMouseX = NewUi::mouseX;
            lastMouseY = NewUi::mouseY;
            float browseTarget = 0.0f;
            if (appleSpring) {
                if (browsing) {
                    if (!menuOpen && (offline || (!selection.dragging && !selection.hasRange))) {
                        idle += dt;
                        if (mouseMovedInside) {
                            idle = std::min(idle, IDLE_RETURN * 0.35f);
                        }
                    }
                    float maxOver = rubberDim * 2.5f;
                    browse = std::clamp(browse, minBrowse - maxOver, maxBrowse + maxOver);
                    moving = moving || synced;
                    if (wheel == 0.0f && (offline || !selection.dragging)) {
                        wheelIdle += dt;
                    }
                    bool outOfBounds = browse < minBrowse || browse > maxBrowse;
                    if (idle > IDLE_RETURN && synced) {
                        absorbBrowseIntoItems();
                        browseTarget = 0.0f;
                    } else {
                        if (outOfBounds && wheelIdle > REBOUND_WAIT) {
                            browse = std::clamp(browse, minBrowse, maxBrowse);
                            rebounding = true;
                        }
                        if (rebounding) {
                            browse = std::clamp(browse, minBrowse, maxBrowse);
                            browseTarget = browse;
                            if (browseSpring.step(browseTarget, reboundParams, dt, 0.05f, 0.2f)) {
                                moving = true;
                            } else {
                                rebounding = false;
                            }
                        } else {
                            browseTarget = rubberBand(browse, minBrowse, maxBrowse, rubberDim);
                            if (browseSpring.step(browseTarget, browseParams, dt, 0.05f, 0.2f)) {
                                moving = true;
                            }
                        }
                        browseShown = browseSpring.value;
                    }
                } else {
                    rebounding = false;
                    browseTarget = 0.0f;
                    if (browseSpring.step(0.0f, browseParams, dt, 0.05f, 0.2f)) {
                        moving = true;
                    }
                    browseShown = browseSpring.value;
                }
            } else {
                rebounding = false;
                if (browsing) {
                    if (!menuOpen && (offline || (!selection.dragging && !selection.hasRange))) {
                        idle += dt;
                    }
                    browse = std::clamp(browse, minBrowse, maxBrowse);
                    moving = moving || synced;
                    if (idle > IDLE_RETURN && synced) {
                        browsing = false;
                        browse = 0.0f;
                    }
                }
                browseTarget = browsing ? browse : 0.0f;
                if (animOn) {
                    browseShown = ease(browseShown, browseTarget, 16.0f, dt);
                } else {
                    browseShown = browseTarget;
                }
                browseSpring.snap(browseShown);
            }

            if (!placed || !animOn) {
                for (size_t i = 0; i < items.size(); i++) {
                    float goal = anchor + offsets[i] - origin;
                    items[i].goal = goal;
                    items[i].targetGoal = goal;
                    items[i].pendingGoal = goal;
                    items[i].delay = 0.0f;
                    items[i].fastSpring = false;
                    items[i].ySpring.snap(goal);
                }
            } else if (!appleSpring) {
                for (size_t i = 0; i < items.size(); i++) {
                    float goal = anchor + offsets[i] - origin;
                    items[i].goal = goal;
                    items[i].targetGoal = goal;
                    items[i].pendingGoal = goal;
                    items[i].delay = 0.0f;
                    items[i].fastSpring = false;
                    if (items[i].ySpring.step(goal, plainParams, dt)) {
                        moving = true;
                    }
                }
            } else {
                bool indexChanged = synced && scrollIndex != prevScrollIndex && scrollIndex >= 0;
                if (indexChanged) {
                    int jumpLines = prevScrollIndex >= 0 ? std::abs(scrollIndex - prevScrollIndex) : 999;
                    float deltaOrigin = scrollPos - prevScrollPos;
                    bool largeJump = (prevScrollIndex < 0) || (jumpLines > 2) || (std::fabs(deltaOrigin) > h * 0.85f);
                    float bufTop = -m.rowH * 2.0f;
                    float bufBottom = h + m.rowH * 2.0f;
                    int visFirst = -1;
                    int visLast = -1;
                    for (int i = 0; i < (int) items.size(); i++) {
                        float localTop = items[(size_t) i].ySpring.value + browseShown;
                        float localSpan = (items[(size_t) i].interlude || items[(size_t) i].backing)
                                ? items[(size_t) i].height * items[(size_t) i].shown
                                : items[(size_t) i].height;
                        if (localTop + localSpan >= bufTop && localTop <= bufBottom) {
                            if (visFirst < 0) {
                                visFirst = i;
                            }
                            visLast = i;
                        }
                    }
                    std::vector<float> newDelays(items.size(), 0.0f);
                    if (visFirst >= 0 && visLast >= visFirst) {
                        int rank = 0;
                        int lastGroup = -1;
                        if (deltaOrigin >= 0.0f) {
                            for (int i = visFirst; i <= visLast; i++) {
                                int g = items[(size_t) i].group;
                                if (lastGroup >= 0 && g != lastGroup) {
                                    rank++;
                                }
                                lastGroup = g;
                                float rawDelay = (float) rank * (largeJump ? seekCascadeStep : cascadeStep);
                                newDelays[(size_t) i] = std::min(largeJump ? SEEK_CASCADE_MAX : cascadeMax, rawDelay);
                            }
                        } else {
                            for (int i = visLast; i >= visFirst; i--) {
                                int g = items[(size_t) i].group;
                                if (lastGroup >= 0 && g != lastGroup) {
                                    rank++;
                                }
                                lastGroup = g;
                                float rawDelay = (float) rank * (largeJump ? seekCascadeStep : cascadeStep);
                                newDelays[(size_t) i] = std::min(largeJump ? SEEK_CASCADE_MAX : cascadeMax, rawDelay);
                            }
                        }
                    }
                    for (size_t i = 0; i < items.size(); i++) {
                        Item& item = items[i];
                        float goal = anchor + offsets[i] - origin;
                        item.goal = goal;
                        float localTop = item.ySpring.value + browseShown;
                        float localSpan = (item.interlude || item.backing) ? item.height * item.shown : item.height;
                        bool inView = localTop + localSpan >= bufTop && localTop <= bufBottom;
                        if (largeJump && !inView && std::fabs(goal - item.ySpring.value) > h * 1.6f) {
                            float clampedOffset = item.ySpring.value > goal ? h * 1.35f : -h * 1.35f;
                            item.ySpring.snap(goal + clampedOffset);
                        }
                        item.pendingGoal = goal;
                        item.fastSpring = largeJump;
                        float newDelay = newDelays[i];
                        if (newDelay <= 0.0f) {
                            item.delay = 0.0f;
                            item.targetGoal = goal;
                        } else if (item.delay > 0.0f) {
                            item.delay = std::min(item.delay, newDelay);
                        } else if (item.ySpring.velocity * (-deltaOrigin) > 40.0f) {
                            item.delay = newDelay * 0.65f;
                        } else {
                            item.delay = newDelay;
                        }
                    }
                } else {
                    for (size_t i = 0; i < items.size(); i++) {
                        Item& item = items[i];
                        float goal = anchor + offsets[i] - origin;
                        item.goal = goal;
                        if (item.delay > 0.0f) {
                            item.pendingGoal = goal;
                        } else {
                            item.targetGoal = goal;
                            item.pendingGoal = goal;
                        }
                    }
                }
                for (size_t i = 0; i < items.size(); i++) {
                    Item& item = items[i];
                    if (item.delay > 0.0f) {
                        item.delay -= dt;
                        moving = true;
                        if (item.delay <= 0.0f) {
                            item.delay = 0.0f;
                            item.targetGoal = item.pendingGoal;
                        }
                    }
                    const UiSpring::Params& posParams = item.fastSpring ? seekPosParams : normalPosParams;
                    if (item.ySpring.step(item.targetGoal, posParams, dt)) {
                        moving = true;
                    } else if (item.delay <= 0.0f) {
                        item.fastSpring = false;
                    }
                }
            }
            if (placed && animOn && foldBacking) {
                for (size_t i = 0; i < items.size(); i++) {
                    Item& item = items[i];
                    if (!item.backing || item.shown >= 0.999f || item.owner < 0 || item.owner >= (int) items.size()) {
                        continue;
                    }
                    const Item& parent = items[(size_t) item.owner];
                    float gap = m.gap + (m.backGap - m.gap) * item.shown;
                    item.ySpring.value = parent.ySpring.value + parent.height + gap;
                    item.ySpring.velocity = parent.ySpring.velocity;
                    item.targetGoal = item.goal;
                    item.pendingGoal = item.goal;
                    item.delay = parent.delay;
                }
            }
            if (placed && animOn && (options.spring || foldBacking)) {
                int prevVisible = -1;
                for (size_t i = 0; i < items.size(); i++) {
                    Item& cur = items[i];
                    bool curFolded = (cur.interlude || cur.backing) && cur.shown <= 0.001f;
                    if (curFolded) {
                        continue;
                    }
                    float curSpan = (cur.interlude || cur.backing) ? cur.height * cur.shown : cur.height;
                    if (prevVisible >= 0) {
                        const Item& prev = items[(size_t) prevVisible];
                        float prevSpan = (prev.interlude || prev.backing) ? prev.height * prev.shown : prev.height;
                        float prevLocalTop = prev.ySpring.value + browseShown;
                        float curLocalTop = cur.ySpring.value + browseShown;
                        bool inWindow = curLocalTop + curSpan >= -m.rowH * 2.0f && prevLocalTop <= h + m.rowH * 2.0f;
                        if (inWindow && cur.goal > prev.goal && prevSpan > 0.0f && curSpan > 0.0f &&
                            (cur.credit || prev.backing || (prevSpan > 2.0f && curSpan > 2.0f))) {
                            float minGap = -m.gap * 0.15f;
                            if (prev.credit && cur.credit) {
                                minGap = m.creditGap;
                            } else if (!prev.credit && cur.credit) {
                                minGap = m.gap * 0.8f;
                            } else if (prev.backing) {
                                minGap = 0.0f;
                            }
                            float floorY = prev.ySpring.value + prevSpan + minGap;
                            if (cur.ySpring.value < floorY) {
                                cur.ySpring.value = floorY;
                                if (cur.ySpring.velocity < prev.ySpring.velocity) {
                                    cur.ySpring.velocity = prev.ySpring.velocity;
                                }
                                if (cur.targetGoal < floorY && cur.goal > cur.targetGoal) {
                                    cur.targetGoal = std::min(cur.goal, floorY);
                                }
                                moving = true;
                            }
                        }
                    }
                    prevVisible = (int) i;
                }
            }
            prevScrollIndex = scrollIndex;
            prevScrollPos = scrollPos;
            placed = true;

            float left = x + PAD_X;
            float viewTop = y;
            float viewBottom = y + h;
            float fadeIn = reveal * frame.alpha;
            int hovered = -1;
            int clicked = -1;
            std::vector<VisualRow> visualRows;
            bool altHeld = !offline && ImGui::GetIO().KeyAlt;

            for (size_t i = 0; i < items.size(); i++) {
                const Item& item = items[i];
                if (!backingVisible(item)) {
                    continue;
                }
                float baseTop = y + item.ySpring.value + browseShown;
                float top = baseTop + backingSlideOf(item, m);
                float span = item.interlude ? item.height * item.shown : item.height;
                float drawScale = item.interlude ? 1.0f : drawScaleOf(item) * backingFoldScaleOf(item);
                ScaledBounds sb = clippedBoundsOf(item, x, w, baseTop, top, span, drawScale);
                bool visible = sb.y1 >= viewTop - m.rowH && sb.y0 <= viewBottom + m.rowH;
                float fade = edgeFade(sb.y0, sb.y1, viewTop, viewBottom) * fadeIn;
                float padY = item.backing ? m.backPadY * item.shown : m.padY;
                float hitTop = std::max(viewTop, sb.y0 - padY);
                float hitBottom = std::min(viewBottom, sb.y1 + padY);
                bool over = visible && fade > 0.002f && !blocked && !covered && !item.credit &&
                        sb.y1 - sb.y0 > 1.0f && hitBottom > hitTop && NewUi::hit(x, hitTop, w, hitBottom - hitTop);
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
                               (!inside || covered)) {
                        clearSelection();
                    }
                    if (!covered && inside && NewUi::press(x, y, w, h)) {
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
                            selection.textSignature = 0;
                            selection.textSignatureValid = false;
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
                                    inside && !covered;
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
                    if (selection.hasRange) {
                        uint64_t sig = selectionSignature(visualRows, selection.anchor, selection.caret);
                        if (!selection.textSignatureValid || sig != selection.textSignature) {
                            rebuildSelectionText(visualRows);
                        }
                    }
                    if (!frame.suppressShortcuts && UiInput::focused.empty() && !NewUi::capturingShortcut() &&
                        UiInput::ctrlDown() && !ImGui::GetIO().KeyAlt) {
                        if (selection.hasRange && !selection.text.empty() && ImGui::IsKeyPressed(ImGuiKey_C, false)) {
                            UiInput::setClipboard(selection.text);
                            Notices::add(Notices::Kind::Done, "已复制选中歌词", 1500);
                        }
                        if (UiOverlays::isEmpty() && !visualRows.empty() && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
                            const VisualRow& firstRow = visualRows.front();
                            const VisualRow& lastRow = visualRows.back();
                            selection.anchor = {firstRow.item, firstRow.part, firstRow.row, 0};
                            selection.caret = {lastRow.item, lastRow.part, lastRow.row, lastRow.text->size()};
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
                drawSelection(visualRows, selFirst, selLast, y, viewTop, viewBottom, fadeIn, m);
            }
            UiFont::Fade edges;
            edges.left = -10000.0f;
            edges.top = viewTop;
            edges.right = 10000.0f;
            edges.bottom = viewBottom;
            edges.band = std::max(1.0f, h * EDGE_FADE);
            edges.strength = 1.0f;
            UiFont::setFade(edges);
            struct BlurredItem {
                size_t index = 0;
                float baseTop = 0.0f;
                float top = 0.0f;
                float span = 0.0f;
                float scale = 1.0f;
                bool live = false;
            };
            std::vector<BlurredItem> blurredItems;
            auto drawLyricText = [&](const Item& item, float top, bool live) {
                if (item.credit) {
                    drawRows(item.rows, left, top, m.creditRowH, UiFont::SCROLL_NOTE, m.creditSize, 0.42f * fadeIn);
                    return;
                }
                float extraAlpha = (item.dim * 0.92f + (0.74f - item.dim * 0.92f) * item.focus) * fadeIn;
                if (item.backing) {
                    float backAlpha = backingAlphaOf(item);
                    if (backAlpha <= 0.003f) {
                        return;
                    }
                    if (options.words && synced && item.dynamic && item.focus > 0.01f) {
                        drawBack(item, left, top, ms, live, fadeIn * backAlpha, m);
                    } else {
                        drawRowsWithRuby(item.rows, left, top, m.backRowH, UiFont::SCROLL_NOTE, m.backSize,
                                         extraAlpha * backAlpha);
                    }
                    if (options.words && synced && item.dynamicRoman && item.focus > 0.01f) {
                        float rest = item.dim * 0.68f * fadeIn * backAlpha;
                        float lit = extraAlpha * 0.85f * backAlpha;
                        drawDynamicRoman(item.romanRows, left, top, m.noteRowH, m.noteSize, ms, live, lit, rest);
                    } else {
                        drawRows(item.romanRows, left, top, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize,
                                 extraAlpha * 0.72f * backAlpha);
                    }
                    drawRows(item.extra, left, top, m.noteRowH, UiFont::SCROLL_NOTE, m.noteSize,
                             extraAlpha * 0.82f * backAlpha);
                    return;
                }
                if (options.words && item.dynamic && item.focus > 0.01f) {
                    drawDynamic(item, left, top, ms, live, fadeIn, m);
                } else {
                    drawRowsWithRuby(item.rows, left, top, m.rowH, UiFont::SCROLL_LYRIC, m.size,
                                     (item.dim + (1.0f - item.dim) * item.focus) * fadeIn);
                }
                if (options.words && item.dynamicRoman && item.focus > 0.01f) {
                    float rest = item.dim * 0.76f * fadeIn;
                    float lit = (item.dim * 0.76f + (0.9f - item.dim * 0.76f) * item.focus) * fadeIn;
                    drawDynamicRoman(item.romanRows, left, top, romanRowHFor(m), romanSizeFor(m), ms, live, lit, rest);
                } else {
                    drawRows(item.romanRows, left, top, romanRowHFor(m), UiFont::SCROLL_NOTE, romanSizeFor(m),
                             extraAlpha * 0.82f);
                }
                drawRows(item.extra, left, top, m.extraRowH, UiFont::SCROLL_NOTE, m.extraSize, extraAlpha);
            };
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                int distance = highlight < 0
                        ? (int) i + 1
                        : ((int) i < highlight ? highlight - (int) i
                                               : ((int) i > highlightLast ? (int) i - highlightLast : 0));
                float baseTop = y + item.ySpring.value + browseShown;
                float top = baseTop + backingSlideOf(item, m);
                float span = item.interlude ? item.height * item.shown : item.height;
                bool folded = item.backing && item.shown <= 0.005f;
                if (folded) {
                    item.blur = 0.0f;
                    item.hover = 0.0f;
                    item.focus = 0.0f;
                    item.scaleSpring.snap(1.0f);
                    item.pressSpring.snap(1.0f);
                    continue;
                }
                float prevScale = item.interlude ? 1.0f : drawScaleOf(item) * backingFoldScaleOf(item);
                ScaledBounds hitBounds = clippedBoundsOf(item, x, w, baseTop, top, span, prevScale);
                bool visible = hitBounds.y1 >= viewTop - m.rowH && hitBounds.y0 <= viewBottom + m.rowH;
                float fade = edgeFade(hitBounds.y0, hitBounds.y1, viewTop, viewBottom) * fadeIn;
                float padY = item.backing ? m.backPadY * item.shown : m.padY;
                float hitTop = std::max(viewTop, hitBounds.y0 - padY);
                float hitBottom = std::min(viewBottom, hitBounds.y1 + padY);
                bool over = visible && backingVisible(item) && !blocked && !covered && !item.credit &&
                        (hitBounds.y1 - hitBounds.y0) > 1.0f && hitBottom > hitTop &&
                        NewUi::hit(x, hitTop, w, hitBottom - hitTop);
                bool picked = menuOpen && (int) i == menuLine;
                bool itemSelected = hasSelRange && (int) i >= selFirst.item && (int) i <= selLast.item;
                bool sung = synced && !item.interlude && !item.credit && ms >= (double) item.start &&
                        ms < (double) item.start + (double) item.duration;
                bool sameStart = synced && !item.interlude && !item.credit && highlight >= 0 &&
                        items[(size_t) highlight].start == item.start &&
                        (item.duration <= 0 || ms < (double) item.start + (double) item.duration);
                bool focused = ((int) i == highlight || sung || sameStart) && !item.credit;
                bool parentFocused = false;
                if (item.backing && item.owner >= 0 && item.owner < (int) items.size()) {
                    const Item& parent = items[(size_t) item.owner];
                    bool parentSung = synced && parent.duration > 0 && ms >= (double) parent.start &&
                            ms < (double) parent.start + (double) parent.duration;
                    bool parentSameStart = synced && highlight >= 0 &&
                            items[(size_t) highlight].start == parent.start &&
                            (parent.duration <= 0 || ms < (double) parent.start + (double) parent.duration);
                    parentFocused = item.owner == highlight || parentSung || parentSameStart;
                }
                bool clearForSelect = itemSelected || (!offline && selection.dragging);
                bool backingKeepClear = foldBacking && item.backing && (parentFocused || item.shown < 0.999f);
                float hoverGoal = ((synced && over && !dragOrAlt && !hasSelRange) || picked) ? 1.0f : 0.0f;
                float focusGoal = focused ? 1.0f : 0.0f;
                float blurGoal = !options.blur || browsing || !synced || item.credit || over || picked || focused ||
                                clearForSelect || backingKeepClear
                        ? 0.0f
                        : blurFor(distance);
                float dimGoal = browsing || !synced || over || picked || clearForSelect ? BROWSE : INACTIVE;
                bool clearScale = !appleSpring || browsing || !synced || item.credit || item.interlude || focused ||
                        over || picked || clearForSelect || backingKeepClear;
                float scaleGoal = clearScale ? 1.0f : inactiveScale;
                bool pressedHere = appleSpring && !offline && selection.pressing && !selection.dragging &&
                        selection.pressItem == (int) i && !item.credit;
                float pressGoal = pressedHere ? PRESS_SCALE : 1.0f;
                if (animOn) {
                    item.hover = ease(item.hover, hoverGoal, 14.0f, dt);
                    item.focus = ease(item.focus, focusGoal, 8.5f, dt);
                    item.blur = ease(item.blur, blurGoal, 7.0f, dt);
                    item.dim = ease(item.dim, dimGoal, 6.0f, dt);
                    if (appleSpring) {
                        if (item.scaleSpring.step(scaleGoal, scaleParams, dt, 0.0005f, 0.005f)) {
                            moving = true;
                        }
                        if (item.pressSpring.step(pressGoal, pressParams, dt, 0.0005f, 0.005f)) {
                            moving = true;
                        }
                    } else {
                        item.scaleSpring.snap(1.0f);
                        item.pressSpring.snap(1.0f);
                    }
                } else {
                    item.hover = hoverGoal;
                    item.focus = focusGoal;
                    item.blur = blurGoal;
                    item.dim = dimGoal;
                    item.scaleSpring.snap(1.0f);
                    item.pressSpring.snap(1.0f);
                }
                if (!visible || fadeIn <= 0.002f) {
                    continue;
                }
                float drawScale = item.interlude ? 1.0f : drawScaleOf(item) * backingFoldScaleOf(item);
                float pivotX = item.right ? (x + w - PAD_X) : left;
                float pivotY = top + span * 0.5f;
                lineShift = (item.ySpring.value - item.targetGoal) + (browseShown - browseTarget);
                rowSpan = item.right ? w - PAD_X * 2.0f : 0.0f;
                UiFont::setShift(lineShift);
                bool backingClipped = item.backing && item.shown < 0.999f;
                float backingClipBottom = baseTop + item.height * item.shown;
                if (item.hover > 0.01f) {
                    float radius = item.backing ? 11.0f : 14.0f;
                    float rectSpan =
                            backingClipped ? std::max(0.0f, std::min(top + span, backingClipBottom) - top) : span;
                    if (!backingClipped) {
                        ScopedItemScale scoped(pivotX, pivotY, drawScale);
                        UiRender::roundRect(x - PAD_X * 0.25f, top - padY, w, rectSpan + padY * 2.0f, radius,
                                            white(0.08f * item.hover * fade * backingAlphaOf(item)));
                    } else if (rectSpan > 0.5f && backingClipBottom + padY > viewTop) {
                        UiRender::scissor(x - PAD_X, viewTop, w + PAD_X * 2.0f, backingClipBottom + padY - viewTop);
                        {
                            ScopedItemScale scoped(pivotX, pivotY, drawScale);
                            UiRender::roundRect(x - PAD_X * 0.25f, top - padY, w, rectSpan + padY * 2.0f, radius,
                                                white(0.08f * item.hover * fade * backingAlphaOf(item)));
                        }
                        UiRender::unscissor();
                    }
                }
                if (item.interlude) {
                    if (item.shownSpring.value > 0.01f) {
                        drawDots(item, left, top, ms, fade, m, appleSpring ? item.shownSpring.value : item.shown);
                    }
                    continue;
                }
                bool live = (int) i == highlight || sung || sameStart;
                if (!item.credit && item.blur > 0.01f) {
                    blurredItems.push_back({i, baseTop, top, span, drawScale, live});
                    continue;
                }
                if (backingClipped) {
                    if (backingClipBottom > viewTop) {
                        UiRender::scissor(x - PAD_X, viewTop, w + PAD_X * 2.0f, backingClipBottom - viewTop);
                        {
                            ScopedItemScale scoped(pivotX, pivotY, drawScale);
                            drawLyricText(item, top, live);
                        }
                        UiRender::unscissor();
                    }
                } else {
                    ScopedItemScale scoped(pivotX, pivotY, drawScale);
                    drawLyricText(item, top, live);
                }
            }
            if (!blurredItems.empty()) {
                UiRender::beginBlurLayer();
                for (const BlurredItem& entry : blurredItems) {
                    const Item& item = items[entry.index];
                    float pivotX = item.right ? (x + w - PAD_X) : left;
                    float pivotY = entry.top + entry.span * 0.5f;
                    lineShift = (item.ySpring.value - item.targetGoal) + (browseShown - browseTarget);
                    rowSpan = item.right ? w - PAD_X * 2.0f : 0.0f;
                    UiFont::setShift(lineShift);
                    bool backingClipped = item.backing && item.shown < 0.999f;
                    float backingClipBottom = entry.baseTop + item.height * item.shown;
                    if (backingClipped) {
                        if (backingClipBottom > viewTop) {
                            UiRender::scissor(x - PAD_X, viewTop, w + PAD_X * 2.0f, backingClipBottom - viewTop);
                            {
                                ScopedItemScale scoped(pivotX, pivotY, entry.scale);
                                drawLyricText(item, entry.top, entry.live);
                            }
                            UiRender::unscissor();
                        }
                    } else {
                        ScopedItemScale scoped(pivotX, pivotY, entry.scale);
                        drawLyricText(item, entry.top, entry.live);
                    }
                }
                UiRender::endBlurLayer();
                lineShift = 0.0f;
                rowSpan = 0.0f;
                UiFont::setShift(0.0f);
                float k = UiRender::uiScale * UiRender::pixelScale();
                for (size_t j = 0; j < blurredItems.size(); j++) {
                    const BlurredItem& entry = blurredItems[j];
                    const Item& item = items[entry.index];
                    ScaledBounds sb =
                            clippedBoundsOf(item, x, w, entry.baseTop, entry.top, entry.span, entry.scale);
                    if (sb.y1 - sb.y0 < 1.0f || sb.y1 < viewTop || sb.y0 > viewBottom) {
                        continue;
                    }
                    float sigmaLogical = item.blur * SIGMA_SCALE;
                    float sigma = sigmaLogical * k;
                    float weight = std::clamp(sigma / SIGMA_MIN, 0.0f, 1.0f);
                    float basePad = std::min((item.backing ? m.backGap : m.gap) * 0.45f, m.size * 0.4f);
                    float padX = std::max(basePad, sigmaLogical * 3.0f + 4.0f);
                    float padY = std::max(basePad, sigmaLogical * 2.5f + 2.0f);
                    float y0 = sb.y0 - padY;
                    float y1 = sb.y1 + padY;
                    if (j > 0) {
                        const BlurredItem& prevEntry = blurredItems[j - 1];
                        const Item& prevItem = items[prevEntry.index];
                        ScaledBounds prevSb = clippedBoundsOf(prevItem, x, w, prevEntry.baseTop, prevEntry.top,
                                                              prevEntry.span, prevEntry.scale);
                        y0 = std::max(y0, (prevSb.y1 + sb.y0) * 0.5f);
                    }
                    if (j + 1 < blurredItems.size()) {
                        const BlurredItem& nextEntry = blurredItems[j + 1];
                        const Item& nextItem = items[nextEntry.index];
                        ScaledBounds nextSb = clippedBoundsOf(nextItem, x, w, nextEntry.baseTop, nextEntry.top,
                                                              nextEntry.span, nextEntry.scale);
                        y1 = std::min(y1, (sb.y1 + nextSb.y0) * 0.5f);
                    }
                    if (item.backing && item.shown < 0.999f) {
                        y1 = std::min(y1, entry.baseTop + item.height * item.shown);
                    }
                    y0 = std::max(viewTop, y0);
                    y1 = std::min(viewBottom, y1);
                    if (y1 - y0 < 1.0f) {
                        continue;
                    }
                    float regionX = sb.x0 - padX;
                    UiRender::blurLayerRegion(regionX, y0, (sb.x1 - sb.x0) + padX * 2.0f, y1 - y0,
                                              std::max(sigma, SIGMA_MIN) * 2.0f, weight);
                }
            }
            lineShift = 0.0f;
            rowSpan = 0.0f;
            UiFont::setShift(0.0f);
            UiFont::clearFade();
            if (!offline && !blocked) {
                if (selection.dragging || (!covered && inside && altHeld) ||
                    (!covered && inside && hasSelRange && hitSelectionBounds(NewUi::mouseX, NewUi::mouseY))) {
                    UiCursor::text();
                } else if (hovered >= 0 && synced && !hasSelRange) {
                    UiCursor::hand();
                } else if (!covered && inside && !synced && hitVisualRow(visualRows, NewUi::mouseX, NewUi::mouseY)) {
                    UiCursor::text();
                }
                if (inside && !covered && NewUi::rightClick) {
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
                } else if (covered && NewUi::rightClick && !NewUi::overlayBlocks(NewUi::mouseX, NewUi::mouseY) &&
                           !UiOverlays::blocks(NewUi::mouseX, NewUi::mouseY)) {
                    NewUi::rightClick = false;
                }
            }
            UiRender::unscissor();
            if (clicked >= 0) {
                UiSound::request(UiSound::TICK);
                Player::seek(items[(size_t) clicked].start / 1000.0);
                if (Player::state() == Player::State::Paused) {
                    Player::resume();
                }
                if (appleSpring) {
                    absorbBrowseIntoItems();
                } else {
                    browsing = false;
                    rebounding = false;
                    browse = 0.0f;
                }
            }
        }
    };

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
        m.backGap = m.size * 0.28f;
        m.backPadY = m.size * 0.24f;
        m.noteSize = std::max(11.0f, m.extraSize * 0.8f);
        m.noteRowH = m.noteSize * 1.5f;
        m.noteGap = m.size * 0.06f;
        return m;
    }

    float anchorShare() {
        return LyricsAppearance::options().spring ? SPRING_ANCHOR : ANCHOR;
    }

    bool translationOn() {
        return LyricsFeed::translation(Config::data().value("lyricTranslation", true));
    }

    void setTranslation(bool on) {
        Config::data()["lyricTranslation"] = on;
        Config::save();
    }

    bool romanizationOn() {
        return LyricsFeed::romanization(Config::data().value("lyricRomanization", false));
    }

    void setRomanization(bool on) {
        Config::data()["lyricRomanization"] = on;
        Config::save();
    }

    bool rubyOn() {
        return LyricsFeed::ruby(Config::data().value("lyricRuby", true));
    }

    void setRuby(bool on) {
        Config::data()["lyricRuby"] = on;
        Config::save();
    }

    void waiting(float left, float cy, float alpha, float clock, const Metrics& m) {
        float radius = m.size * DOT_RADIUS * 0.8f;
        for (int j = 0; j < 3; j++) {
            float phase = clock * 4.0f - (float) j * 0.7f;
            float pulse = 0.5f + 0.5f * std::sin(phase);
            float cx = left + radius + (float) j * radius * DOT_SPACING;
            UiRender::circle(cx, cy, radius * (0.8f + 0.2f * pulse), white((0.2f + 0.35f * pulse) * alpha));
        }
    }

    View::View() : state(std::make_unique<State>()) {}

    View::~View() = default;

    Result View::draw(const Frame& frame, const Metrics& metrics) {
        state->paint(frame, metrics);
        return {state->drawn, state->moving, state->menuOpened};
    }

    bool View::hasSelection() const {
        return state->selection.hasRange || state->selection.pressing;
    }

    void View::clearSelection() {
        state->clearSelection();
    }

    void View::release() {
        state->closeLyricMenu();
        state->clearSelection();
    }

    void View::clear() {
        state = std::make_unique<State>();
    }
}
