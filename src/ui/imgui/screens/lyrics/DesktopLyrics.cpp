#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/theme/ColorMath.h"

#include "imgui.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "imgui_impl_opengl3.h"
#include "ui/imgui/gl/UiGL.h"
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace DesktopLyrics {

    namespace {
        constexpr int LINE_CHOICES[] = {1, 2, 3, 5};
        constexpr int DEFAULT_LINES = 5;
        constexpr uint32_t DEFAULT_PLAYED_COLOR = 0xFFFFFFFFu;
        constexpr uint32_t DEFAULT_UNPLAYED_COLOR = 0xFFB3B3B3u;

        int linesState = -1;
        int alignState = -1;
        int lockedState = -1;
        int yieldState = -1;
        uint32_t playedColorState = 0;
        uint32_t unplayedColorState = 0;
        bool colorDirty = false;
        bool colorUnsaved = false;

        int readInt(const char* key, int fallback) {
            const nlohmann::json& doc = Config::data();
            auto found = doc.find(key);
            return found != doc.end() && found->is_number_integer() ? found->get<int>() : fallback;
        }

        void writeValue(const char* key, int value) {
            Config::data()[key] = value;
            Config::save();
        }

        uint32_t readColor(const char* key, uint32_t fallback) {
            const nlohmann::json& doc = Config::data();
            auto found = doc.find(key);
            if (found != doc.end() && found->is_string()) {
                uint32_t parsed = 0;
                if (ColorMath::parse(found->get<std::string>(), parsed)) {
                    return 0xFF000000u | parsed;
                }
            }
            return fallback;
        }

        void writeColor(const char* key, uint32_t value, uint32_t fallback) {
            uint32_t opaque = 0xFF000000u | value;
            if (opaque == fallback) {
                Config::data().erase(key);
            } else {
                Config::data()[key] = ColorMath::format(opaque);
            }
            colorUnsaved = true;
        }

        void saveColors() {
            if (colorUnsaved) {
                colorUnsaved = false;
                Config::save();
            }
        }
    }

    int lines() {
        if (linesState < 0) {
            int stored = readInt("desktopLyricsLines", DEFAULT_LINES);
            linesState = DEFAULT_LINES;
            for (int choice : LINE_CHOICES) {
                if (choice == stored) {
                    linesState = stored;
                }
            }
        }
        return linesState;
    }

    void setLines(int count) {
        for (int choice : LINE_CHOICES) {
            if (choice == count) {
                linesState = count;
                writeValue("desktopLyricsLines", count);
            }
        }
    }

    int align() {
        if (alignState < 0) {
            alignState = std::clamp(readInt("desktopLyricsAlign", ALIGN_CENTER), (int) ALIGN_LEFT, (int) ALIGN_RIGHT);
        }
        return alignState;
    }

    void setAlign(int value) {
        alignState = std::clamp(value, (int) ALIGN_LEFT, (int) ALIGN_RIGHT);
        writeValue("desktopLyricsAlign", alignState);
    }

    bool locked() {
        if (lockedState < 0) {
            lockedState = Config::data().value("desktopLyricsLocked", false) ? 1 : 0;
        }
        return lockedState == 1;
    }

    void setLocked(bool on) {
        lockedState = on ? 1 : 0;
        Config::data()["desktopLyricsLocked"] = on;
        Config::save();
    }

    bool hiddenOnFullscreen() {
        if (yieldState < 0) {
            yieldState = Config::data().value("desktopLyricsHideFullscreen", false) ? 1 : 0;
        }
        return yieldState == 1;
    }

    void setHiddenOnFullscreen(bool on) {
        yieldState = on ? 1 : 0;
        Config::data()["desktopLyricsHideFullscreen"] = on;
        Config::save();
    }

    uint32_t playedColor() {
        if (playedColorState == 0) {
            playedColorState = readColor("desktopLyricsPlayedColor", DEFAULT_PLAYED_COLOR);
        }
        return playedColorState;
    }

    void setPlayedColor(uint32_t argb) {
        uint32_t next = 0xFF000000u | argb;
        if (next == playedColor()) {
            return;
        }
        playedColorState = next;
        colorDirty = true;
        writeColor("desktopLyricsPlayedColor", next, DEFAULT_PLAYED_COLOR);
    }

    uint32_t defaultPlayedColor() {
        return DEFAULT_PLAYED_COLOR;
    }

    uint32_t unplayedColor() {
        if (unplayedColorState == 0) {
            unplayedColorState = readColor("desktopLyricsUnplayedColor", DEFAULT_UNPLAYED_COLOR);
        }
        return unplayedColorState;
    }

    void setUnplayedColor(uint32_t argb) {
        uint32_t next = 0xFF000000u | argb;
        if (next == unplayedColor()) {
            return;
        }
        unplayedColorState = next;
        colorDirty = true;
        writeColor("desktopLyricsUnplayedColor", next, DEFAULT_UNPLAYED_COLOR);
    }

    uint32_t defaultUnplayedColor() {
        return DEFAULT_UNPLAYED_COLOR;
    }

#if defined(_WIN32)
    namespace {
        constexpr int SIZES[] = {24, 28, 32, 36, 40, 44, 48};
        constexpr int SIZE_COUNT = (int) (sizeof(SIZES) / sizeof(SIZES[0]));
        constexpr int DEFAULT_SIZE = 2;
        constexpr float PAD = 12.0f;
        constexpr float CONTROL_H = 34.0f;
        constexpr float CONTROL_GAP = 4.0f;
        constexpr float TEXT_PAD = 24.0f;
        constexpr float RADIUS = 14.0f;
        constexpr float BUTTON = 30.0f;
        constexpr float BUTTON_GAP = 4.0f;
        constexpr float GROUP_GAP = 14.0f;
        constexpr float ICON = 17.0f;
        constexpr float MIN_WIDTH = 560.0f;
        constexpr float MAX_WIDTH = 1150.0f;
        constexpr float WIDTH_PER_SIZE = 24.0f;
        constexpr float ROW = 1.3f;
        constexpr float ITEM_GAP = 0.42f;
        constexpr float EXTRA_SCALE = 0.6f;
        constexpr float EXTRA_ROW = 1.45f;
        constexpr float EXTRA_GAP = 0.1f;
        constexpr float DOTS = 1.0f;
        constexpr float FIT_MIN = 0.82f;
        constexpr int BALANCE_STEPS = 14;
        constexpr float FEATHER = 0.55f;
        constexpr float LIFT = 0.05f;
        constexpr float WAVE = 0.075f;
        constexpr float GLOW = 0.2f;
        constexpr float PI = 3.14159265f;
        constexpr int LONG_NOTE_MS = 1000;
        constexpr size_t LONG_NOTE_CHARS = 7;
        constexpr double LEAD_MS = 280.0;
        constexpr float STIFFNESS = 150.0f;
        constexpr float DAMPING = 21.5f;
        constexpr float STEP = 1.0f / 240.0f;
        constexpr float FALLOFF[] = {1.0f, 0.58f, 0.3f, 0.14f, 0.06f};
        constexpr int FALLOFF_COUNT = (int) (sizeof(FALLOFF) / sizeof(FALLOFF[0]));
        constexpr float CORE_MARGIN = 0.15f;
        constexpr float INNER_FADE = 0.72f;
        constexpr float MARGIN = 0.35f;
        constexpr float HOVER_DELAY = 0.3f;
        constexpr float DOT_RADIUS = 0.15f;
        constexpr float DOT_SPACING = 2.9f;
        constexpr float PANEL_ALPHA = 100.0f;
        constexpr float SHADOW_BASE = 32.0f;
        constexpr float WIDE_SIGMA = 6.0f;
        constexpr float WIDE_DROP = 1.5f;
        constexpr float WIDE_ALPHA = 0.62f;
        constexpr float TIGHT_ALPHA = 0.62f;
        constexpr float EDGE_SNAP = 16.0f;
        constexpr float BOTTOM_MARGIN = 56.0f;
        constexpr float DRAG_SLOP = 3.0f;
        constexpr double COVER_CHECK = 0.5;

        constexpr float PLAY_ICON = 20.7f;
        constexpr float LOCK_STIFFNESS = 320.0f;
        constexpr float LOCK_DAMPING = 17.0f;
        constexpr float ICON_SHADOW = 2.4f;

        enum Action { PREVIOUS, TOGGLE, NEXT, SMALLER, LARGER, ROWS, ALIGN, LOCK, CLOSE, ACTION_COUNT };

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
            std::vector<Token> tokens;
            std::string text;
            float width = 0.0f;
            float rubyH = 0.0f;
        };

        struct Item {
            int start = 0;
            int duration = 0;
            bool interlude = false;
            bool dynamic = false;
            bool dynamicRoman = false;
            bool duet = false;
            bool stacked = false;
            float size = 0.0f;
            float rowH = 0.0f;
            std::vector<Row> rows;
            std::vector<Row> backing;
            std::vector<Row> roman;
            std::vector<Row> extra;
            float romanSize = 0.0f;
            float extraSize = 0.0f;
            float extraRowH = 0.0f;
            float extraGap = 0.0f;
            float height = 0.0f;
            float tone = 1.0f;
            float y = 0.0f;
            float goal = 0.0f;
            float velocity = 0.0f;
            float focus = 0.0f;
            float alpha = 0.0f;
            float shown = 1.0f;
            float space = 0.0f;
        };

        struct Key {
            std::int64_t song = -1;
            bool ready = false;
            unsigned revision = 0;
            unsigned fonts = 0;
            unsigned desktopFont = 0;
            float scale = 0.0f;
            bool translation = false;
            bool romanization = false;
            bool ruby = true;
            bool swapOrder = false;
            bool fixFuck = true;
            int size = -1;
            std::string title;

            bool operator==(const Key&) const = default;
        };

        struct Button {
            int action = -1;
            float cx = 0.0f;
            float cy = 0.0f;
            float radius = 0.0f;
            bool enabled = true;
        };

        int sizeState = -1;
        int enabledState = -1;
        std::vector<Item> items;
        Key built;
        bool placed = false;
        bool listed = false;
        int highlight = -1;
        int target = 0;
        float hover = 0.0f;
        float lockShown = 0.0f;
        float lockOpen = 1.0f;
        float lockVelocity = 0.0f;
        float lockMove = 0.0f;
        bool lockPlaced = false;
        float playState = 0.0f;
        float presence = 0.0f;
        bool vacant = true;
        float activeScale = 1.0f;
        float shown = 1.0f;
        float lit[ACTION_COUNT] = {};
        float inside = 0.0f;
        bool pointerIn = false;
        float pointerX = -1.0f;
        float pointerY = -1.0f;
        std::vector<Button> buttons;
        bool settled = true;
        bool silhouette = false;
        bool chrome = false;
        float maskCenter = 0.0f;
        float maskCore = 0.0f;
        float regionTop = 0.0f;
        float regionBottom = 0.0f;
        float regionMargin = 1.0f;
        bool romanLines = false;
        bool extraLines = false;
        bool rubyLines = false;
        float stackedHeight = 0.0f;
        float clock = 0.0f;

        uint32_t whiteAlpha(float alpha) {
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return UiRender::color(255, 255, 255, a);
        }

        uint32_t lyricColor(float mixPlayed, float alpha) {
            if (silhouette) {
                return whiteAlpha(alpha);
            }
            uint32_t mixed = UiRender::mix(unplayedColor(), playedColor(), mixPlayed);
            int a = (int) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
            return ((uint32_t) a << 24) | (mixed & 0x00FFFFFFu);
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
            if (std::fabs(next - target) < 0.002f) {
                return target;
            }
            settled = false;
            return next;
        }

        void integrate(Item& item, float dt) {
            float remaining = dt;
            while (remaining > 0.0f) {
                float step = std::min(remaining, STEP);
                float force = STIFFNESS * (item.goal - item.y) - DAMPING * item.velocity;
                item.velocity += force * step;
                item.y += item.velocity * step;
                remaining -= step;
            }
            if (std::fabs(item.goal - item.y) < 0.02f && std::fabs(item.velocity) < 0.05f) {
                item.y = item.goal;
                item.velocity = 0.0f;
            } else {
                settled = false;
            }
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

        std::string trimmedRight(const std::string& text) {
            size_t end = text.size();
            while (end > 0 && text[end - 1] == ' ') {
                end--;
            }
            return text.substr(0, end);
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

        std::string maskObsceneLocal(const std::string& text) {
            std::vector<std::string> chars = characters(text);
            size_t count = 0;
            for (const std::string& ch : chars) {
                if (ch != " ") {
                    count++;
                }
            }
            if (count == 0) {
                return text;
            }
            std::string out;
            out.reserve(text.size());
            bool keptFirst = false;
            for (const std::string& ch : chars) {
                if (ch == " ") {
                    out += ch;
                } else if (count > 1 && !keptFirst) {
                    out += ch;
                    keptFirst = true;
                } else {
                    out.push_back('*');
                }
            }
            return out;
        }

        float rubySizeFor(float fontSize) {
            return std::max(10.0f, std::round(fontSize * 0.36f));
        }

        float rubyBandFor(float fontSize) {
            return rubySizeFor(fontSize) + std::round(fontSize * 0.06f);
        }

        bool hasWordRoman(const std::vector<Lyrics::Word>& words) {
            for (const Lyrics::Word& word : words) {
                if (!word.roman.empty()) {
                    return true;
                }
            }
            return false;
        }

        std::vector<Token> plainTokens(const std::string& text) {
            std::vector<Token> out;
            std::string piece;
            auto flush = [&]() {
                if (!piece.empty()) {
                    Token token;
                    token.text = piece;
                    out.push_back(std::move(token));
                    piece.clear();
                }
            };
            for (size_t at = 0; at < text.size();) {
                size_t length = std::min(charLength((unsigned char) text[at]), text.size() - at);
                char32_t c = decodeAt(text, at, length);
                std::string part = text.substr(at, length);
                if (c == ' ') {
                    piece += part;
                    flush();
                } else if (wide(c)) {
                    flush();
                    piece = part;
                    flush();
                } else {
                    piece += part;
                }
                at += length;
            }
            flush();
            return out;
        }

        void measure(std::vector<Token>& tokens, float size) {
            float rubySize = rubySizeFor(size);
            for (Token& token : tokens) {
                token.baseWidth = UiFont::width(token.text, UiFont::DESKTOP_LYRIC, size);
                token.baseFit = UiFont::width(trimmedRight(token.text), UiFont::DESKTOP_LYRIC, size);
                token.rubyWidth = 0.0f;
                token.baseOffset = 0.0f;
                token.rubyOffsetX = 0.0f;
                if (!token.ruby.empty()) {
                    for (const Lyrics::RubyTag& tag : token.ruby) {
                        token.rubyWidth += UiFont::width(tag.text, UiFont::DESKTOP_LYRIC, rubySize);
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

        float spanOf(const std::vector<Token>& tokens) {
            float x = 0.0f;
            float fit = 0.0f;
            for (const Token& token : tokens) {
                fit = x + token.fit;
                x += token.width;
            }
            return fit;
        }

        std::vector<size_t> breaks(const std::vector<Token>& tokens, float width) {
            std::vector<size_t> starts;
            float x = 0.0f;
            for (size_t i = 0; i < tokens.size(); i++) {
                if (starts.empty() || (x > 0.0f && x + tokens[i].fit > width)) {
                    starts.push_back(i);
                    x = 0.0f;
                }
                x += tokens[i].width;
            }
            return starts;
        }

        std::vector<Row> flowWrapped(std::vector<Token> tokens, float size, float room) {
            std::vector<Row> rows;
            if (tokens.empty()) {
                return rows;
            }
            measure(tokens, size);
            std::vector<size_t> starts = breaks(tokens, room);
            if (starts.size() > 1) {
                float low = room * 0.4f;
                float high = room;
                for (int step = 0; step < BALANCE_STEPS; step++) {
                    float middle = (low + high) * 0.5f;
                    if (breaks(tokens, middle).size() == starts.size()) {
                        high = middle;
                    } else {
                        low = middle;
                    }
                }
                starts = breaks(tokens, high);
            }
            for (size_t r = 0; r < starts.size(); r++) {
                size_t from = starts[r];
                size_t to = r + 1 < starts.size() ? starts[r + 1] : tokens.size();
                Row row;
                float x = 0.0f;
                for (size_t i = from; i < to; i++) {
                    Token token = tokens[i];
                    token.x = x;
                    row.width = x + token.fit;
                    row.text += token.text;
                    x += token.width;
                    row.tokens.push_back(std::move(token));
                }
                row.text = trimmedRight(row.text);
                rows.push_back(std::move(row));
            }
            return rows;
        }

        std::vector<Row> flow(std::vector<Token> tokens, float& size, float room) {
            if (tokens.empty()) {
                return {};
            }
            measure(tokens, size);
            float total = spanOf(tokens);
            if (total > room) {
                float fitted = std::floor(size * room / total);
                if (fitted >= size * FIT_MIN) {
                    size = fitted;
                }
            }
            return flowWrapped(std::move(tokens), size, room);
        }

        std::vector<Row> flowLines(const std::string& text, float& size, float room) {
            std::vector<std::string> paragraphs;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find('\n', start);
                size_t stop = end == std::string::npos ? text.size() : end;
                std::string segment = text.substr(start, stop - start);
                while (!segment.empty() && segment.back() == '\r') {
                    segment.pop_back();
                }
                if (!trimmedRight(segment).empty()) {
                    paragraphs.push_back(std::move(segment));
                }
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            if (paragraphs.empty()) {
                return {};
            }
            if (paragraphs.size() == 1) {
                return flow(plainTokens(paragraphs[0]), size, room);
            }
            std::vector<Row> out;
            for (const std::string& paragraph : paragraphs) {
                std::vector<Row> part = flowWrapped(plainTokens(paragraph), size, room);
                for (Row& row : part) {
                    out.push_back(std::move(row));
                }
            }
            return out;
        }

        bool translationOn() {
            return Config::data().value("lyricTranslation", true);
        }

        bool romanizationOn() {
            return Config::data().value("lyricRomanization", false);
        }

        bool rubyOn() {
            return Config::data().value("lyricRuby", true);
        }

        bool swapOrderOn() {
            return Config::data().value("lyricSwapTranslationRoman", false);
        }

        int sizeIndex() {
            if (sizeState < 0) {
                sizeState = std::clamp(readInt("desktopLyricsSize", DEFAULT_SIZE), 0, SIZE_COUNT - 1);
            }
            return sizeState;
        }

        void setSizeIndex(int index) {
            sizeState = std::clamp(index, 0, SIZE_COUNT - 1);
            writeValue("desktopLyricsSize", sizeState);
        }

        float baseSize() {
            return (float) SIZES[sizeIndex()];
        }

        float rowHeight() {
            return std::round(baseSize() * ROW);
        }

        float extraSize() {
            return std::round(baseSize() * EXTRA_SCALE);
        }

        float extraRowHeight() {
            return std::round(extraSize() * EXTRA_ROW);
        }

        float extraGap() {
            return std::round(baseSize() * EXTRA_GAP);
        }

        float itemGap() {
            return std::round(baseSize() * ITEM_GAP);
        }

        float slotFor(int extraCount, bool withRuby) {
            float slot = rowHeight() + itemGap();
            if (withRuby) {
                slot += rubyBandFor(baseSize());
            }
            if (extraCount > 0) {
                slot += (extraGap() + extraRowHeight()) * (float) extraCount;
            }
            return slot;
        }

        float slotHeight() {
            int bands = listed ? ((romanLines ? 1 : 0) + (extraLines ? 1 : 0)) : (translationOn() ? 1 : 0);
            return slotFor(std::max(translationOn() ? 1 : 0, bands), listed && rubyLines);
        }

        float marginFor(float slot) {
            return std::round(slot * MARGIN);
        }

        float layoutWidth() {
            return std::clamp(std::round(baseSize() * WIDTH_PER_SIZE), MIN_WIDTH, MAX_WIDTH);
        }

        float contentTop() {
            return PAD + CONTROL_H + CONTROL_GAP;
        }

        float contentHeight() {
            float margins = marginFor(slotHeight()) * 2.0f;
            return std::max(slotHeight() * (float) lines() - itemGap(), stackedHeight) + margins;
        }

        float layoutHeight() {
            return contentTop() + contentHeight() + PAD;
        }

        Item textItem(const std::string& text, const std::string& extra, float tone) {
            Item item;
            float room = layoutWidth() - TEXT_PAD * 2.0f;
            item.size = baseSize();
            item.rowH = rowHeight();
            item.rows = flow(plainTokens(text), item.size, room);
            item.tone = tone;
            item.extraSize = extraSize();
            item.extraRowH = extraRowHeight();
            item.extraGap = extraGap();
            if (!trimmedRight(extra).empty()) {
                item.extra = flowLines(extra, item.extraSize, room);
            }
            item.height = (float) item.rows.size() * item.rowH;
            if (!item.extra.empty()) {
                item.height += item.extraGap + (float) item.extra.size() * item.extraRowH;
            }
            return item;
        }

        Item lineItem(const Lyrics::Line& line, bool translation, bool romanization, bool ruby, bool fixFuck) {
            if (line.interlude) {
                Item item;
                item.interlude = true;
                item.start = line.start;
                item.duration = line.duration;
                item.size = baseSize();
                item.rowH = rowHeight();
                item.height = std::round(baseSize() * DOTS);
                item.shown = 0.0f;
                return item;
            }
            Item item = textItem(std::string(), translation ? line.translation : std::string(), 1.0f);
            item.start = line.start;
            item.duration = line.duration;
            item.duet = line.duet;
            float room = layoutWidth() - TEXT_PAD * 2.0f;
            item.romanSize = std::max(10.0f, std::round(extraSize() * 0.92f));
            if (romanization) {
                if (!line.words.empty() && hasWordRoman(line.words)) {
                    std::vector<Token> rTokens;
                    rTokens.reserve(line.words.size());
                    for (const Lyrics::Word& word : line.words) {
                        std::string label = word.roman;
                        if (label.empty()) {
                            label = (!fixFuck && word.obscene) ? maskObsceneLocal(word.text) : word.text;
                        } else if (!word.text.empty() && word.text.back() == ' ' && label.back() != ' ') {
                            label.push_back(' ');
                        }
                        if (label.empty()) {
                            continue;
                        }
                        Token rt;
                        rt.text = std::move(label);
                        rt.start = word.start;
                        rt.duration = word.duration;
                        rTokens.push_back(std::move(rt));
                    }
                    if (!rTokens.empty()) {
                        item.roman = flow(std::move(rTokens), item.romanSize, room);
                        item.dynamicRoman = !item.roman.empty();
                    }
                } else if (!trimmedRight(line.roman).empty()) {
                    item.roman = flowLines(line.roman, item.romanSize, room);
                }
            }
            item.stacked = (item.roman.size() + item.extra.size() > 1) ||
                    (translation && line.translation.find('\n') != std::string::npos) ||
                    (romanization && line.roman.find('\n') != std::string::npos);
            std::vector<Token> tokens;
            if (!line.words.empty()) {
                item.dynamic = true;
                for (const Lyrics::Word& word : line.words) {
                    Token token;
                    token.text = (!fixFuck && word.obscene) ? maskObsceneLocal(word.text) : word.text;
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
            item.size = baseSize();
            item.rows = flow(std::move(tokens), item.size, room);
            float rubyBand = rubyBandFor(item.size);
            float rubyTotal = 0.0f;
            for (Row& row : item.rows) {
                for (const Token& token : row.tokens) {
                    if (!token.ruby.empty()) {
                        row.rubyH = rubyBand;
                        rubyTotal += rubyBand;
                        break;
                    }
                }
            }
            float backRubyTotal = 0.0f;
            if (!line.backgroundWords.empty()) {
                std::vector<Token> backTokens;
                for (const Lyrics::Word& word : line.backgroundWords) {
                    if (word.text.empty()) {
                        continue;
                    }
                    Token bt;
                    bt.text = (!fixFuck && word.obscene) ? maskObsceneLocal(word.text) : word.text;
                    bt.start = word.start;
                    bt.duration = word.duration;
                    if (ruby && Lyrics::hasVisibleRuby(word.text, word.ruby)) {
                        bt.ruby = word.ruby;
                    }
                    backTokens.push_back(std::move(bt));
                }
                if (!backTokens.empty()) {
                    float size = extraSize();
                    item.backing = flow(std::move(backTokens), size, room);
                    float backRubyBand = rubyBandFor(item.extraSize);
                    for (Row& row : item.backing) {
                        for (const Token& token : row.tokens) {
                            if (!token.ruby.empty()) {
                                row.rubyH = backRubyBand;
                                backRubyTotal += backRubyBand;
                                break;
                            }
                        }
                    }
                }
            } else if (!trimmedRight(line.background).empty()) {
                float size = extraSize();
                item.backing = flow(plainTokens(line.background), size, room);
            }
            item.height = (float) item.rows.size() * item.rowH + rubyTotal;
            if (!item.backing.empty()) {
                item.height += item.extraGap + (float) item.backing.size() * item.extraRowH + backRubyTotal;
            }
            if (!item.roman.empty()) {
                item.height += item.extraGap + (float) item.roman.size() * item.extraRowH;
            }
            if (!item.extra.empty()) {
                item.height += item.extraGap + (float) item.extra.size() * item.extraRowH;
            }
            return item;
        }

        Key keyNow() {
            Key key;
            key.translation = translationOn();
            key.romanization = romanizationOn();
            key.ruby = rubyOn();
            key.swapOrder = swapOrderOn();
            key.fixFuck = Config::data().value("fixFuck", true);
            key.size = sizeIndex();
            key.revision = Lyrics::revision();
            key.fonts = UiFont::generation();
            key.desktopFont = UiFont::lyricGeneration(UiFont::LYRIC_DESKTOP);
            key.scale = activeScale;
            const MusicSearch::Song* song = Player::current();
            if (song == nullptr) {
                key.song = 0;
                return key;
            }
            key.song = song->id;
            key.title = song->name + "\n" + song->artists;
            key.ready = Lyrics::state() == Lyrics::State::Ready && Lyrics::song() == song->id && Lyrics::synced() &&
                    !Lyrics::lines().empty();
            return key;
        }

        void rebuild(const Key& key) {
            bool sameList = listed && key.song == built.song && key.revision == built.revision;
            std::vector<Item> next;
            for (const Lyrics::Line& line : Lyrics::lines()) {
                if (!line.credit) {
                    next.push_back(lineItem(line, key.translation, key.romanization, key.ruby, key.fixFuck));
                }
            }
            listed = !next.empty();
            if (sameList && next.size() == items.size()) {
                for (size_t i = 0; i < next.size(); i++) {
                    next[i].y = items[i].y;
                    next[i].velocity = items[i].velocity;
                    next[i].focus = items[i].focus;
                    next[i].alpha = items[i].alpha;
                    next[i].shown = items[i].shown;
                }
            } else {
                placed = false;
            }
            items = std::move(next);
            built = key;
            romanLines = false;
            extraLines = false;
            rubyLines = false;
            settled = false;
            stackedHeight = 0.0f;
            for (const Item& item : items) {
                romanLines = romanLines || !item.roman.empty();
                extraLines = extraLines || !item.extra.empty();
                if (!rubyLines) {
                    for (const Row& row : item.rows) {
                        if (row.rubyH > 0.0f) {
                            rubyLines = true;
                            break;
                        }
                    }
                }
                if (!rubyLines) {
                    for (const Row& row : item.backing) {
                        if (row.rubyH > 0.0f) {
                            rubyLines = true;
                            break;
                        }
                    }
                }
                if (item.stacked) {
                    stackedHeight = std::max(stackedHeight, item.height);
                }
            }
        }

        int indexAt(double ms) {
            int found = -1;
            for (int i = 0; i < (int) items.size(); i++) {
                if (items[(size_t) i].start > ms) {
                    break;
                }
                found = i;
            }
            return found;
        }

        float progressOf(const Token& token, double ms) {
            if (token.duration <= 0) {
                return ms >= token.start ? 1.0f : 0.0f;
            }
            return std::clamp((float) ((ms - token.start) / (double) token.duration), 0.0f, 1.0f);
        }

        float alignedX(float width, float rowWidth, bool duet) {
            int side = align();
            if (duet && side != ALIGN_CENTER) {
                side = side == ALIGN_LEFT ? ALIGN_RIGHT : ALIGN_LEFT;
            }
            if (side == ALIGN_LEFT) {
                return TEXT_PAD;
            }
            if (side == ALIGN_RIGHT) {
                return std::round(width - TEXT_PAD - rowWidth);
            }
            return std::round((width - rowWidth) * 0.5f);
        }

        float itemHeight(const Item& item) {
            return item.space;
        }

        float pixelAligned(float value) {
            return std::round(value * activeScale) / activeScale;
        }

        void update(double ms, float dt) {
            Key key = keyNow();
            if (!(key == built)) {
                if (key.ready) {
                    rebuild(key);
                    vacant = items.empty();
                } else {
                    built = key;
                    vacant = true;
                }
            }
            presence = approach(presence, vacant ? 0.0f : 1.0f, vacant ? 12.0f : 8.0f, dt);
            if (vacant && presence <= 0.0f) {
                items.clear();
                settled = settled && stackedHeight <= 0.0f;
                stackedHeight = 0.0f;
                listed = false;
                placed = false;
                rubyLines = false;
            }
            if (vacant || items.empty()) {
                return;
            }
            highlight = indexAt(ms);
            target = std::max(0, indexAt(ms + LEAD_MS));
            if (target >= (int) items.size()) {
                target = (int) items.size() - 1;
            }
            for (int i = 0; i < (int) items.size(); i++) {
                Item& item = items[(size_t) i];
                if (item.interlude) {
                    bool live = i == highlight && ms < (double) item.start + (double) item.duration;
                    item.shown = approach(item.shown, live ? 1.0f : 0.0f, 9.0f, dt);
                }
            }
            std::vector<float> offsets(items.size(), 0.0f);
            float cursor = 0.0f;
            float gap = itemGap();
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                float share = !item.interlude || (int) i == target ? 1.0f : item.shown;
                item.space = item.height * share;
                offsets[i] = cursor;
                cursor += item.space + gap * share;
            }
            int before = (lines() - 1) / 2;
            const Item& anchorItem = items[(size_t) target];
            int bands = listed ? ((romanLines ? 1 : 0) + (extraLines ? 1 : 0)) : 0;
            float slot = slotFor(bands, listed && rubyLines);
            float region = slot * (float) lines() - gap;
            regionTop = contentTop() + (contentHeight() - region) * 0.5f;
            regionBottom = regionTop + region;
            regionMargin = std::max(1.0f, marginFor(slot));
            float anchor = regionTop + (float) before * slot + (slot - gap - itemHeight(anchorItem)) * 0.5f;
            if (anchorItem.stacked) {
                float edge = marginFor(slotHeight());
                float highest = contentTop() + edge;
                float lowest = contentTop() + contentHeight() - edge - itemHeight(anchorItem);
                anchor = std::max(highest, std::min(anchor, lowest));
            }
            std::vector<bool> sung(items.size(), false);
            for (size_t i = 0; i < items.size(); i++) {
                const Item& item = items[i];
                sung[i] = listed && !item.interlude && ms >= (double) item.start &&
                        ms < (double) item.start + (double) item.duration;
            }
            for (size_t i = 0; i < items.size(); i++) {
                Item& item = items[i];
                item.goal = pixelAligned(anchor + offsets[i] - offsets[(size_t) target]);
                if (!placed) {
                    item.y = item.goal;
                    item.velocity = 0.0f;
                } else {
                    integrate(item, dt);
                }
                int offset = (int) i - target;
                int distance = std::abs(offset);
                for (size_t j = 0; j < items.size(); j++) {
                    if (sung[j]) {
                        distance = std::min(distance, std::abs((int) i - (int) j));
                    }
                }
                bool inside = sung[i] || (offset >= -before && offset <= lines() - 1 - before);
                float falloff = inside ? FALLOFF[std::min(distance, FALLOFF_COUNT - 1)] : 0.0f;
                item.alpha = placed ? approach(item.alpha, falloff, 8.0f, dt) : falloff;
                bool focused = (int) i == highlight || sung[i];
                item.focus = placed ? approach(item.focus, focused ? 1.0f : 0.0f, 8.5f, dt) : (focused ? 1.0f : 0.0f);
            }
            placed = true;
            const Item& focusItem = items[(size_t) target];
            float coreTop = focusItem.y;
            float coreBottom = focusItem.y + itemHeight(focusItem);
            for (size_t i = 0; i < items.size(); i++) {
                if (sung[i] && items[i].focus > 0.5f) {
                    coreTop = std::min(coreTop, items[i].y);
                    coreBottom = std::max(coreBottom, items[i].y + itemHeight(items[i]));
                }
            }
            float pad = rowHeight() * CORE_MARGIN;
            maskCenter = (coreTop + coreBottom) * 0.5f;
            maskCore = (coreBottom - coreTop) * 0.5f + pad;
        }

        void drawEmphasis(const Token& token, float x, float base, float p, const Item& item, float shift, float lift,
                          const UiFont::Mask& mask, float alpha) {
            std::vector<std::string> pieces = characters(trimmedRight(token.text));
            float count = (float) pieces.size();
            float beatBoost = 1.0f + (float) std::min(token.emptyBeat, 4) * 0.12f;
            float swell = std::sin(p * PI) * item.focus * beatBoost;
            float cursor = x;
            for (size_t i = 0; i < pieces.size(); i++) {
                float local = std::clamp(p * (count + 1.0f) - (float) i, 0.0f, 1.0f);
                float rise = std::sin(local * PI) * item.size * WAVE * item.focus * beatBoost;
                float y = base - rise;
                UiFont::setShift(shift - lift - rise);
                if (!silhouette && item.focus > 0.002f && p > 0.0f) {
                    if (swell > 0.01f) {
                        UiFont::Mask halo = mask;
                        halo.lit = mask.lit * GLOW * swell;
                        halo.dim = 0.0f;
                        halo.dimColor = 0;
                        float spread = std::max(1.0f, item.size * 0.035f);
                        for (int d = 0; d < 4; d++) {
                            float ox = d == 0 ? spread : d == 1 ? -spread : 0.0f;
                            float oy = d == 2 ? spread : d == 3 ? -spread : 0.0f;
                            UiFont::drawOnBaselineMasked(pieces[i], cursor + ox, y + oy, lyricColor(1.0f, alpha),
                                                         UiFont::DESKTOP_LYRIC, item.size, halo);
                        }
                    }
                    UiFont::Mask fill = mask;
                    fill.dimColor = lyricColor(0.0f, alpha);
                    UiFont::drawOnBaselineMasked(pieces[i], cursor, y, lyricColor(1.0f, alpha), UiFont::DESKTOP_LYRIC,
                                                 item.size, fill);
                } else {
                    UiFont::drawOnBaseline(pieces[i], cursor, y, lyricColor(0.0f, alpha), UiFont::DESKTOP_LYRIC,
                                           item.size);
                }
                cursor += UiFont::width(pieces[i], UiFont::DESKTOP_LYRIC, item.size);
            }
            UiFont::setShift(shift);
        }

        void drawRow(const Item& item, const Row& row, float x, float rowTop, float base, double ms, float alpha,
                     float shift) {
            float liftMax = UiRender::snapLayout(item.size * LIFT) * item.focus;
            float feather = item.size * FEATHER;
            float rubySize = rubySizeFor(item.size);
            float rubyFeather = rubySize * FEATHER;
            for (const Token& token : row.tokens) {
                std::string text = trimmedRight(token.text);
                if (text.empty()) {
                    continue;
                }
                float p = item.dynamic ? progressOf(token, ms) : 1.0f;
                float tx = x + token.x;
                float baseX = tx + token.baseOffset;
                float lift = item.dynamic ? liftMax * easeOut(p) : 0.0f;
                float ty = base - lift;
                UiFont::Mask mask;
                mask.edge = baseX - feather * 0.5f + p * (token.baseFit + feather);
                mask.feather = feather;
                mask.lit = item.focus;
                mask.dim = 0.0f;
                if (item.dynamic && token.emphasis && item.tone >= 1.0f) {
                    drawEmphasis(token, baseX, ty, p, item, shift, lift, mask, alpha);
                } else {
                    UiFont::setShift(shift - lift);
                    if (item.tone < 1.0f) {
                        UiFont::drawOnBaseline(text, baseX, ty, lyricColor(0.0f, alpha * item.tone),
                                               UiFont::DESKTOP_LYRIC, item.size);
                    } else if (silhouette) {
                        UiFont::drawOnBaseline(text, baseX, ty, lyricColor(0.0f, alpha), UiFont::DESKTOP_LYRIC,
                                               item.size);
                    } else if (item.dynamic) {
                        if (item.focus > 0.002f && p > 0.0f) {
                            UiFont::Mask fill = mask;
                            fill.dimColor = lyricColor(0.0f, alpha);
                            UiFont::drawOnBaselineMasked(text, baseX, ty, lyricColor(1.0f, alpha),
                                                         UiFont::DESKTOP_LYRIC, item.size, fill);
                        } else {
                            UiFont::drawOnBaseline(text, baseX, ty, lyricColor(0.0f, alpha), UiFont::DESKTOP_LYRIC,
                                                   item.size);
                        }
                    } else {
                        UiFont::drawOnBaseline(text, baseX, ty, lyricColor(item.focus, alpha), UiFont::DESKTOP_LYRIC,
                                               item.size);
                    }
                }
                if (!token.ruby.empty() && row.rubyH > 0.0f) {
                    float rubyRise = 0.0f;
                    if (item.dynamic && token.emphasis && item.tone >= 1.0f) {
                        float beatBoost = 1.0f + (float) std::min(token.emptyBeat, 4) * 0.12f;
                        rubyRise = std::sin(p * PI) * item.size * WAVE * item.focus * beatBoost * 0.85f;
                    }
                    UiFont::setShift(shift - lift - rubyRise);
                    float rx = tx + token.rubyOffsetX;
                    float rBase = UiFont::lineBaseline(rowTop - lift - rubyRise, row.rubyH, UiFont::DESKTOP_LYRIC,
                                                       rubySize) +
                            std::round(item.size * 0.04f);
                    float rubyAlpha = alpha * (item.tone < 1.0f ? item.tone : 1.0f);
                    for (const Lyrics::RubyTag& tag : token.ruby) {
                        float tw = UiFont::width(tag.text, UiFont::DESKTOP_LYRIC, rubySize);
                        if (item.tone < 1.0f || silhouette) {
                            UiFont::drawOnBaseline(tag.text, rx, rBase, lyricColor(0.0f, rubyAlpha * 0.88f),
                                                   UiFont::DESKTOP_LYRIC, rubySize);
                        } else if (!item.dynamic) {
                            UiFont::drawOnBaseline(tag.text, rx, rBase, lyricColor(item.focus, rubyAlpha * 0.90f),
                                                   UiFont::DESKTOP_LYRIC, rubySize);
                        } else {
                            float rp = tag.duration > 0
                                    ? std::clamp((float) ((ms - tag.start) / (double) tag.duration), 0.0f, 1.0f)
                                    : (tag.start > 0 ? (ms >= tag.start ? 1.0f : 0.0f) : p);
                            if (item.focus > 0.002f && rp > 0.0f) {
                                UiFont::Mask rMask;
                                rMask.edge = rx - rubyFeather * 0.5f + rp * (tw + rubyFeather);
                                rMask.feather = rubyFeather;
                                rMask.lit = item.focus;
                                rMask.dim = 0.0f;
                                rMask.dimColor = lyricColor(0.0f, rubyAlpha * 0.88f);
                                UiFont::drawOnBaselineMasked(tag.text, rx, rBase, lyricColor(1.0f, rubyAlpha * 0.92f),
                                                             UiFont::DESKTOP_LYRIC, rubySize, rMask);
                            } else {
                                UiFont::drawOnBaseline(tag.text, rx, rBase, lyricColor(0.0f, rubyAlpha * 0.88f),
                                                       UiFont::DESKTOP_LYRIC, rubySize);
                            }
                        }
                        rx += tw;
                    }
                }
                UiFont::setShift(shift);
            }
        }

        void drawDots(const Item& item, float width, float top, double ms, float alpha) {
            float span = std::max(1.0f, (float) item.duration);
            float progress = std::clamp((float) (ms - item.start) / span, 0.0f, 1.0f);
            float breathe = 1.0f + 0.07f * std::sin(clock * 3.4f);
            float scale = easeOut(item.shown) * breathe;
            float radius = item.size * DOT_RADIUS;
            float step = radius * DOT_SPACING;
            float groupW = step * 2.0f + radius * 2.0f;
            float left = alignedX(width, groupW, false) + radius;
            float cy = top + item.space * 0.5f;
            for (int j = 0; j < 3; j++) {
                float on = std::clamp(progress * 3.0f - (float) j, 0.0f, 1.0f);
                UiRender::circle(left + (float) j * step, cy, radius * scale,
                                 lyricColor(on, alpha * (0.4f + 0.6f * on)));
            }
        }

        void drawItems(float width, double ms) {
            float upper = contentTop();
            float lower = contentTop() + contentHeight();
            for (int i = 0; i < (int) items.size(); i++) {
                const Item& item = items[(size_t) i];
                float top = item.y;
                float bottom = top + itemHeight(item);
                if (bottom < upper - item.rowH || top > lower + item.rowH) {
                    continue;
                }
                float alpha = item.alpha;
                if (silhouette) {
                    alpha *= alpha;
                }
                if (alpha <= 0.003f) {
                    continue;
                }
                if (item.interlude) {
                    if (item.shown > 0.01f) {
                        drawDots(item, width, top, ms, alpha);
                    }
                    continue;
                }
                float shift = item.y - item.goal;
                UiFont::setShift(shift);
                float y = top;
                for (const Row& row : item.rows) {
                    float rowTop = y;
                    y += row.rubyH;
                    float base = UiFont::lineBaseline(y, item.rowH, UiFont::DESKTOP_LYRIC, item.size);
                    drawRow(item, row, alignedX(width, row.width, item.duet), rowTop, base, ms, alpha, shift);
                    y += item.rowH;
                }
                if (!item.backing.empty()) {
                    y += item.extraGap;
                    float backRubySize = rubySizeFor(item.extraSize);
                    float backRubyFeather = backRubySize * FEATHER;
                    float backAlpha = alpha * (0.7f + 0.3f * item.focus) * (item.tone < 1.0f ? item.tone : 1.0f);
                    for (const Row& row : item.backing) {
                        float rowTop = y;
                        y += row.rubyH;
                        float base = UiFont::lineBaseline(y, item.extraRowH, UiFont::DESKTOP_LYRIC, item.extraSize);
                        float rowX = alignedX(width, row.width, item.duet);
                        if (row.rubyH > 0.0f && !row.tokens.empty()) {
                            for (const Token& token : row.tokens) {
                                std::string text = trimmedRight(token.text);
                                float tx = rowX + token.x;
                                if (!text.empty()) {
                                    UiFont::drawOnBaseline(text, tx + token.baseOffset, base,
                                                           lyricColor(0.35f * item.focus, backAlpha),
                                                           UiFont::DESKTOP_LYRIC, item.extraSize);
                                }
                                if (!token.ruby.empty()) {
                                    float rx = tx + token.rubyOffsetX;
                                    float rBase = UiFont::lineBaseline(rowTop, row.rubyH, UiFont::DESKTOP_LYRIC,
                                                                       backRubySize) +
                                            std::round(item.extraSize * 0.04f);
                                    for (const Lyrics::RubyTag& tag : token.ruby) {
                                        float tw = UiFont::width(tag.text, UiFont::DESKTOP_LYRIC, backRubySize);
                                        if (item.tone < 1.0f || silhouette) {
                                            UiFont::drawOnBaseline(tag.text, rx, rBase,
                                                                   lyricColor(0.0f, backAlpha * 0.82f),
                                                                   UiFont::DESKTOP_LYRIC, backRubySize);
                                        } else if (!item.dynamic) {
                                            UiFont::drawOnBaseline(tag.text, rx, rBase,
                                                                   lyricColor(0.35f * item.focus, backAlpha * 0.88f),
                                                                   UiFont::DESKTOP_LYRIC, backRubySize);
                                        } else {
                                            float tp = tag.duration > 0
                                                    ? std::clamp((float) ((ms - tag.start) / (double) tag.duration),
                                                                 0.0f, 1.0f)
                                                    : (tag.start > 0 ? (ms >= tag.start ? 1.0f : 0.0f)
                                                                     : ((token.duration > 0 || token.start > 0)
                                                                                ? progressOf(token, ms)
                                                                                : 0.0f));
                                            if (item.focus > 0.002f && tp > 0.0f) {
                                                UiFont::Mask rMask;
                                                rMask.edge = rx - backRubyFeather * 0.5f + tp * (tw + backRubyFeather);
                                                rMask.feather = backRubyFeather;
                                                rMask.lit = item.focus;
                                                rMask.dim = 0.0f;
                                                rMask.dimColor = lyricColor(0.0f, backAlpha * 0.82f);
                                                UiFont::drawOnBaselineMasked(
                                                        tag.text, rx, rBase,
                                                        lyricColor(0.55f * item.focus, backAlpha * 0.90f),
                                                        UiFont::DESKTOP_LYRIC, backRubySize, rMask);
                                            } else {
                                                UiFont::drawOnBaseline(tag.text, rx, rBase,
                                                                       lyricColor(0.0f, backAlpha * 0.82f),
                                                                       UiFont::DESKTOP_LYRIC, backRubySize);
                                            }
                                        }
                                        rx += tw;
                                    }
                                }
                            }
                        } else {
                            UiFont::drawOnBaseline(row.text, rowX, base, lyricColor(0.35f * item.focus, backAlpha),
                                                   UiFont::DESKTOP_LYRIC, item.extraSize);
                        }
                        y += item.extraRowH;
                    }
                }
                auto drawRoman = [&] {
                    if (item.roman.empty()) {
                        return;
                    }
                    y += item.extraGap;
                    float rFeather = item.romanSize * FEATHER;
                    for (const Row& row : item.roman) {
                        float base = UiFont::lineBaseline(y, item.extraRowH, UiFont::DESKTOP_LYRIC, item.romanSize);
                        float rx = alignedX(width, row.width, item.duet);
                        if (item.dynamicRoman) {
                            for (const Token& token : row.tokens) {
                                std::string text = trimmedRight(token.text);
                                if (text.empty()) {
                                    continue;
                                }
                                float tx = rx + token.x;
                                float p = progressOf(token, ms);
                                if (!silhouette && item.focus > 0.002f && p > 0.0f) {
                                    UiFont::Mask mask;
                                    mask.edge = tx - rFeather * 0.5f + p * (token.fit + rFeather);
                                    mask.feather = rFeather;
                                    mask.lit = item.focus;
                                    mask.dim = 0.0f;
                                    mask.dimColor = lyricColor(0.0f, alpha * 0.8f);
                                    UiFont::drawOnBaselineMasked(text, tx, base, lyricColor(1.0f, alpha * 0.9f),
                                                                 UiFont::DESKTOP_LYRIC, item.romanSize, mask);
                                } else {
                                    UiFont::drawOnBaseline(text, tx, base, lyricColor(0.0f, alpha * 0.8f),
                                                           UiFont::DESKTOP_LYRIC, item.romanSize);
                                }
                            }
                        } else {
                            UiFont::drawOnBaseline(row.text, rx, base,
                                                   lyricColor(0.35f * item.focus, alpha * (0.8f + 0.1f * item.focus)),
                                                   UiFont::DESKTOP_LYRIC, item.romanSize);
                        }
                        y += item.extraRowH;
                    }
                };
                auto drawExtra = [&] {
                    if (item.extra.empty()) {
                        return;
                    }
                    y += item.extraGap;
                    for (const Row& row : item.extra) {
                        float base = UiFont::lineBaseline(y, item.extraRowH, UiFont::DESKTOP_LYRIC, item.extraSize);
                        UiFont::drawOnBaseline(row.text, alignedX(width, row.width, item.duet), base,
                                               lyricColor(0.4f * item.focus, alpha * (0.82f + 0.12f * item.focus)),
                                               UiFont::DESKTOP_LYRIC, item.extraSize);
                        y += item.extraRowH;
                    }
                };
                if (built.swapOrder) {
                    drawExtra();
                    drawRoman();
                } else {
                    drawRoman();
                    drawExtra();
                }
                UiFont::setShift(0.0f);
            }
        }

        SvgIcon::Shape shapeOf(int action) {
            switch (action) {
                case PREVIOUS: return SvgIcon::Shape::Previous;
                case NEXT: return SvgIcon::Shape::Next;
                case SMALLER: return SvgIcon::Shape::TextSmaller;
                case LARGER: return SvgIcon::Shape::TextLarger;
                case LOCK: return SvgIcon::Shape::Lock;
                case ROWS: {
                    int count = lines();
                    return count == 1    ? SvgIcon::Shape::Rows1
                            : count == 2 ? SvgIcon::Shape::Rows2
                            : count == 3 ? SvgIcon::Shape::Rows3
                                         : SvgIcon::Shape::Rows5;
                }
                case ALIGN: {
                    int side = align();
                    return side == ALIGN_LEFT     ? SvgIcon::Shape::AlignLeft
                            : side == ALIGN_RIGHT ? SvgIcon::Shape::AlignRight
                                                  : SvgIcon::Shape::AlignCenter;
                }
                default: return SvgIcon::Shape::Close;
            }
        }

        void layoutButtons(float width) {
            buttons.clear();
            float cy = PAD + CONTROL_H * 0.5f;
            const int groups[4][3] = {
                    {PREVIOUS, TOGGLE, NEXT}, {SMALLER, LARGER, -1}, {ROWS, ALIGN, -1}, {LOCK, CLOSE, -1}};
            constexpr int GROUPS = 4;
            int count = 0;
            for (const auto& group : groups) {
                for (int action : group) {
                    count += action >= 0 ? 1 : 0;
                }
            }
            float total =
                    BUTTON * (float) count + BUTTON_GAP * (float) (count - GROUPS) + GROUP_GAP * (float) (GROUPS - 1);
            float x = std::round(width * 0.5f - total * 0.5f);
            bool anySong = Player::current() != nullptr;
            for (const auto& group : groups) {
                bool first = true;
                for (int action : group) {
                    if (action < 0) {
                        continue;
                    }
                    if (!first) {
                        x += BUTTON_GAP;
                    }
                    first = false;
                    bool enabled = true;
                    if (action == PREVIOUS || action == TOGGLE || action == NEXT) {
                        enabled = anySong;
                    } else if (action == SMALLER) {
                        enabled = sizeIndex() > 0;
                    } else if (action == LARGER) {
                        enabled = sizeIndex() < SIZE_COUNT - 1;
                    }
                    float cx = x + BUTTON * 0.5f;
                    if (action == LOCK) {
                        float t = smooth(lockMove);
                        cx = cx + (std::round(width * 0.5f) - cx) * t;
                    }
                    buttons.push_back({action, cx, cy, BUTTON * 0.5f, enabled});
                    x += BUTTON;
                }
                x += GROUP_GAP;
            }
        }

        float visibilityOf(int action) {
            return action == LOCK ? lockShown : hover;
        }

        int actionAt(float x, float y) {
            for (const Button& button : buttons) {
                if (!button.enabled || visibilityOf(button.action) < 0.5f || (locked() && button.action != LOCK)) {
                    continue;
                }
                float dx = x - button.cx;
                float dy = y - button.cy;
                if (dx * dx + dy * dy <= button.radius * button.radius) {
                    return button.action;
                }
            }
            return -1;
        }

        void updateButtons(float dt) {
            int over = pointerIn ? actionAt(pointerX, pointerY) : -1;
            for (int action = 0; action < ACTION_COUNT; action++) {
                lit[action] = approach(lit[action], over == action ? 1.0f : 0.0f, 20.0f, dt);
            }
            float openGoal = locked() ? 0.0f : 1.0f;
            if (!lockPlaced) {
                lockOpen = openGoal;
                lockMove = 1.0f - openGoal;
                lockPlaced = true;
            }
            float remaining = dt;
            while (remaining > 0.0f) {
                float step = std::min(remaining, STEP);
                float force = LOCK_STIFFNESS * (openGoal - lockOpen) - LOCK_DAMPING * lockVelocity;
                lockVelocity += force * step;
                lockOpen += lockVelocity * step;
                remaining -= step;
            }
            if (std::fabs(openGoal - lockOpen) < 0.002f && std::fabs(lockVelocity) < 0.01f) {
                lockOpen = openGoal;
                lockVelocity = 0.0f;
            } else {
                settled = false;
            }
            lockMove = approach(lockMove, locked() ? 1.0f : 0.0f, 9.0f, dt);
            playState = approach(playState, Player::state() == Player::State::Playing ? 0.0f : 1.0f, 14.0f, dt);
        }

        void drawButtons(int pressed) {
            int over = pointerIn ? actionAt(pointerX, pointerY) : -1;
            for (const Button& button : buttons) {
                float visible = visibilityOf(button.action) * shown;
                if (visible <= 0.003f) {
                    continue;
                }
                float glow = lit[button.action];
                float tone = button.enabled ? 0.74f + 0.26f * glow : 0.3f;
                if (pressed == button.action && over == button.action) {
                    tone *= 0.8f;
                }
                uint32_t color = whiteAlpha(tone);
                float saved = UiRender::alphaMul;
                UiRender::alphaMul = saved * visible;
                if (button.action == TOGGLE) {
                    SvgIcon::morph(playState, button.cx, button.cy, PLAY_ICON, color);
                } else if (button.action == LOCK) {
                    SvgIcon::lock(lockOpen, button.cx, button.cy, ICON, color);
                } else {
                    SvgIcon::draw(shapeOf(button.action), button.cx, button.cy, ICON, color);
                }
                UiRender::alphaMul = saved;
            }
        }

        void run(int action) {
            switch (action) {
                case PREVIOUS: Player::previous(); break;
                case TOGGLE: Player::toggle(); break;
                case NEXT: Player::next(); break;
                case SMALLER: setSizeIndex(sizeIndex() - 1); break;
                case LARGER: setSizeIndex(sizeIndex() + 1); break;
                case LOCK: setLocked(!locked()); break;
                case CLOSE: setEnabled(false); break;
                case ROWS: {
                    int index = 0;
                    int count = (int) (sizeof(LINE_CHOICES) / sizeof(LINE_CHOICES[0]));
                    for (int i = 0; i < count; i++) {
                        if (LINE_CHOICES[i] == lines()) {
                            index = i;
                        }
                    }
                    setLines(LINE_CHOICES[(index + 1) % count]);
                    break;
                }
                case ALIGN: setAlign((align() + 1) % 3); break;
                default: break;
            }
        }

        void paint(float width, float height, double ms, int pressed) {
            if (chrome) {
                float open = hover * shown;
                if (!silhouette && open > 0.003f) {
                    float saved = UiRender::alphaMul;
                    UiRender::alphaMul = saved * open;
                    UiRender::roundRect(0.0f, 0.0f, width, height, RADIUS,
                                        UiRender::color(18, 18, 20, (int) PANEL_ALPHA));
                    UiRender::alphaMul = saved;
                }
                drawButtons(pressed);
                return;
            }
            float saved = UiRender::alphaMul;
            UiRender::alphaMul = saved * shown * presence;
            UiRender::scissor(0.0f, contentTop() - 2.0f, width, height - contentTop() + 2.0f);
            drawItems(width, ms);
            UiRender::unscissor();
            UiRender::alphaMul = saved;
        }

        bool chromeShown() {
            return (hover > 0.003f || lockShown > 0.003f) && shown > 0.003f;
        }

        void boxPass(std::vector<float>& data, std::vector<float>& temp, int w, int h, int radius) {
            if (radius <= 0) {
                return;
            }
            temp.resize(data.size());
            float inverse = 1.0f / (float) (radius * 2 + 1);
            for (int y = 0; y < h; y++) {
                const float* src = data.data() + (size_t) y * (size_t) w;
                float* dst = temp.data() + (size_t) y * (size_t) w;
                float sum = 0.0f;
                for (int x = 0; x <= std::min(radius, w - 1); x++) {
                    sum += src[x];
                }
                for (int x = 0; x < w; x++) {
                    dst[x] = sum * inverse;
                    int add = x + radius + 1;
                    int drop = x - radius;
                    if (add < w) {
                        sum += src[add];
                    }
                    if (drop >= 0) {
                        sum -= src[drop];
                    }
                }
            }
            for (int x = 0; x < w; x++) {
                float sum = 0.0f;
                for (int y = 0; y <= std::min(radius, h - 1); y++) {
                    sum += temp[(size_t) y * (size_t) w + (size_t) x];
                }
                for (int y = 0; y < h; y++) {
                    data[(size_t) y * (size_t) w + (size_t) x] = sum * inverse;
                    int add = y + radius + 1;
                    int drop = y - radius;
                    if (add < h) {
                        sum += temp[(size_t) add * (size_t) w + (size_t) x];
                    }
                    if (drop >= 0) {
                        sum -= temp[(size_t) drop * (size_t) w + (size_t) x];
                    }
                }
            }
        }

        void gaussian(std::vector<float>& data, std::vector<float>& temp, int w, int h, float sigma) {
            if (sigma <= 0.3f) {
                return;
            }
            float ideal = std::sqrt(12.0f * sigma * sigma / 3.0f + 1.0f);
            int lower = (int) std::floor(ideal);
            if (lower % 2 == 0) {
                lower--;
            }
            int upper = lower + 2;
            float middle = (12.0f * sigma * sigma - 3.0f * (float) (lower * lower) - 12.0f * (float) lower - 9.0f) /
                    (-4.0f * (float) lower - 4.0f);
            int shorter = (int) std::lround(middle);
            for (int pass = 0; pass < 3; pass++) {
                int size = pass < shorter ? lower : upper;
                boxPass(data, temp, w, h, std::max(0, (size - 1) / 2));
            }
        }
    }

    namespace {
        constexpr GLenum FRAMEBUFFER_BINDING = 0x8CA6;
        constexpr GLenum SCISSOR_TEST = 0x0C11;
        constexpr GLenum BGRA = 0x80E1;
        constexpr const wchar_t* CLASS_NAME = L"BMusicDesktopLyrics";

        HWND window = nullptr;
        HWND host = nullptr;
        HDC memory = nullptr;
        HBITMAP bitmap = nullptr;
        HGDIOBJ oldBitmap = nullptr;
        void* bits = nullptr;
        int surfaceW = 0;
        int surfaceH = 0;
        GLuint texture = 0;
        GLuint framebuffer = 0;
        int targetW = 0;
        int targetH = 0;
        std::vector<unsigned char> pixels;
        std::vector<unsigned char> lastFrame;
        ImDrawList* shadowList = nullptr;
        ImDrawList* contentList = nullptr;
        ImDrawList* chromeList = nullptr;
        ImDrawList* chromeShadowList = nullptr;
        std::vector<unsigned char> chromePixels;
        std::vector<unsigned char> chromeShadowPixels;
        std::vector<float> chromeTight;
        std::vector<float> chromeBloom;
        std::vector<float> fadeRows;
        float lastMask = -1.0f;
        std::vector<unsigned char> shadowPixels;
        std::vector<float> coverage;
        std::vector<float> tight;
        std::vector<float> bloom;
        std::vector<float> scratch;
        bool visible = false;
        bool clickThrough = false;
        bool anchored = false;
        POINT anchor = {0, 0};
        int windowX = 0;
        int windowY = 0;
        int windowW = 0;
        int windowH = 0;
        int pressed = -1;
        bool dragging = false;
        bool moved = false;
        POINT pressPoint = {0, 0};
        POINT pressWindow = {0, 0};
        bool covered = false;
        double lastCover = -1.0;
        HWND lastFront = nullptr;
        std::chrono::steady_clock::time_point lastFrameTime = std::chrono::steady_clock::now();
        bool timed = false;

        RECT workAreaAt(POINT point) {
            HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
            MONITORINFO info = {};
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(monitor, &info)) {
                return info.rcWork;
            }
            RECT fallback = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
            return fallback;
        }

        void loadAnchor() {
            const nlohmann::json& doc = Config::data();
            if (doc.contains("desktopLyricsX") && doc.contains("desktopLyricsY") &&
                doc["desktopLyricsX"].is_number_integer() && doc["desktopLyricsY"].is_number_integer()) {
                POINT stored = {doc["desktopLyricsX"].get<int>(), doc["desktopLyricsY"].get<int>()};
                POINT probe = {stored.x, stored.y - 1};
                if (MonitorFromPoint(probe, MONITOR_DEFAULTTONULL) != nullptr) {
                    anchor = stored;
                    anchored = true;
                    return;
                }
            }
            POINT origin = {0, 0};
            RECT work = workAreaAt(origin);
            anchor.x = (work.left + work.right) / 2;
            anchor.y = work.bottom - (int) std::lround(BOTTOM_MARGIN * activeScale);
            anchored = true;
        }

        void saveAnchor() {
            Config::data()["desktopLyricsX"] = (int) anchor.x;
            Config::data()["desktopLyricsY"] = (int) anchor.y;
            Config::save();
        }

        void clampPlacement(int& x, int& y, int w, int h, bool snap) {
            POINT center = {x + w / 2, y + h / 2};
            RECT work = workAreaAt(center);
            if (snap) {
                int edge = (int) std::lround(EDGE_SNAP * activeScale);
                int middle = (work.left + work.right) / 2;
                if (std::abs(x - work.left) <= edge) {
                    x = work.left;
                }
                if (std::abs(x + w - work.right) <= edge) {
                    x = work.right - w;
                }
                if (std::abs(x + w / 2 - middle) <= edge) {
                    x = middle - w / 2;
                }
                if (std::abs(y + h - work.bottom) <= edge) {
                    y = work.bottom - h;
                }
                if (std::abs(y - work.top) <= edge) {
                    y = work.top;
                }
            }
            x = std::clamp(x, (int) work.left, std::max((int) work.left, (int) work.right - w));
            y = std::clamp(y, (int) work.top, std::max((int) work.top, (int) work.bottom - h));
        }

        void place(int w, int h) {
            if (!anchored) {
                loadAnchor();
            }
            int x = anchor.x - w / 2;
            int y = anchor.y - h;
            clampPlacement(x, y, w, h, false);
            windowX = x;
            windowY = y;
            windowW = w;
            windowH = h;
        }

        void setClickThrough(bool through) {
            if (window == nullptr || through == clickThrough) {
                return;
            }
            LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
            style = through ? (style | WS_EX_TRANSPARENT) : (style & ~(LONG_PTR) WS_EX_TRANSPARENT);
            SetWindowLongPtrW(window, GWL_EXSTYLE, style);
            clickThrough = through;
        }

        POINT localPoint(POINT screen) {
            return {screen.x - windowX, screen.y - windowY};
        }

        int actionAtScreen(POINT screen) {
            POINT local = localPoint(screen);
            return actionAt((float) local.x / activeScale, (float) local.y / activeScale);
        }

        void applyCursor(POINT cursor) {
            auto id = dragging ? IDC_SIZEALL : actionAtScreen(cursor) >= 0 ? IDC_HAND : IDC_ARROW;
            HCURSOR shape = LoadCursor(nullptr, id);
            if (GetCursor() != shape) {
                SetCursor(shape);
            }
        }

        LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
            switch (message) {
                case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
                case WM_SETCURSOR:
                    if (LOWORD(lParam) == HTCLIENT) {
                        POINT cursor;
                        if (GetCursorPos(&cursor)) {
                            applyCursor(cursor);
                            return TRUE;
                        }
                    }
                    break;
                case WM_LBUTTONDOWN: {
                    POINT cursor;
                    if (!GetCursorPos(&cursor)) {
                        return 0;
                    }
                    pressed = actionAtScreen(cursor);
                    dragging = pressed < 0 && !locked();
                    moved = false;
                    pressPoint = cursor;
                    pressWindow = {windowX, windowY};
                    SetCapture(hwnd);
                    applyCursor(cursor);
                    return 0;
                }
                case WM_MOUSEMOVE:
                    if (dragging && GetCapture() == hwnd) {
                        POINT cursor;
                        if (!GetCursorPos(&cursor)) {
                            return 0;
                        }
                        int dx = cursor.x - pressPoint.x;
                        int dy = cursor.y - pressPoint.y;
                        if (!moved && std::abs(dx) + std::abs(dy) < (int) std::lround(DRAG_SLOP * activeScale)) {
                            return 0;
                        }
                        moved = true;
                        int x = pressWindow.x + dx;
                        int y = pressWindow.y + dy;
                        clampPlacement(x, y, windowW, windowH, true);
                        windowX = x;
                        windowY = y;
                        anchor = {x + windowW / 2, y + windowH};
                        SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                    }
                    return 0;
                case WM_LBUTTONUP: {
                    int action = pressed;
                    bool wasMoved = dragging && moved;
                    pressed = -1;
                    dragging = false;
                    moved = false;
                    if (GetCapture() == hwnd) {
                        ReleaseCapture();
                    }
                    if (wasMoved) {
                        saveAnchor();
                    }
                    POINT cursor;
                    if (action >= 0 && GetCursorPos(&cursor) && actionAtScreen(cursor) == action) {
                        run(action);
                    }
                    claimCursor();
                    return 0;
                }
                case WM_CAPTURECHANGED:
                    if (dragging && moved) {
                        saveAnchor();
                    }
                    pressed = -1;
                    dragging = false;
                    moved = false;
                    return 0;
                case WM_DISPLAYCHANGE: anchored = false; break;
                case WM_CLOSE:
                    if (host != nullptr && IsWindow(host)) {
                        PostMessageW(host, WM_CLOSE, 0, 0);
                    }
                    return 0;
                case WM_NCDESTROY:
                    if (hwnd == window) {
                        window = nullptr;
                        visible = false;
                        clickThrough = false;
                    }
                    break;
                default: break;
            }
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }

        bool ensureWindow() {
            if (window != nullptr) {
                return true;
            }
            HINSTANCE instance = GetModuleHandleW(nullptr);
            static bool registered = false;
            if (!registered) {
                WNDCLASSEXW type = {};
                type.cbSize = sizeof(type);
                type.lpfnWndProc = procedure;
                type.hInstance = instance;
                type.hCursor = LoadCursor(nullptr, IDC_ARROW);
                type.lpszClassName = CLASS_NAME;
                registered = RegisterClassExW(&type) != 0;
                if (!registered) {
                    return false;
                }
            }
            window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, CLASS_NAME,
                                     L"B Music", WS_POPUP, windowX, windowY, std::max(1, windowW), std::max(1, windowH),
                                     nullptr, nullptr, instance, nullptr);
            clickThrough = false;
            visible = false;
            return window != nullptr;
        }

        bool ensureSurface(int w, int h) {
            if (bitmap != nullptr && surfaceW == w && surfaceH == h) {
                return true;
            }
            if (memory == nullptr) {
                memory = CreateCompatibleDC(nullptr);
            }
            if (bitmap != nullptr) {
                SelectObject(memory, oldBitmap);
                DeleteObject(bitmap);
                bitmap = nullptr;
            }
            BITMAPINFO info = {};
            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = w;
            info.bmiHeader.biHeight = -h;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            bitmap = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap == nullptr) {
                return false;
            }
            oldBitmap = SelectObject(memory, bitmap);
            surfaceW = w;
            surfaceH = h;
            lastFrame.clear();
            return true;
        }

        bool ensureTarget(int w, int h) {
            if (framebuffer != 0 && targetW == w && targetH == h) {
                return true;
            }
            if (texture == 0) {
                UiGL::GenTextures(1, &texture);
            }
            if (framebuffer == 0) {
                UiGL::GenFramebuffers(1, &framebuffer);
            }
            GLint bound = 0;
            UiGL::GetIntegerv(UGL_TEXTURE_BINDING_2D, &bound);
            UiGL::BindTexture(UGL_TEXTURE_2D, texture);
            UiGL::TexParameteri(UGL_TEXTURE_2D, UGL_TEXTURE_MIN_FILTER, UGL_LINEAR);
            UiGL::TexImage2D(UGL_TEXTURE_2D, 0, UGL_RGBA8, w, h, 0, UGL_RGBA, UGL_UNSIGNED_BYTE, nullptr);
            UiGL::BindTexture(UGL_TEXTURE_2D, (GLuint) bound);
            GLint previousTarget = 0;
            UiGL::GetIntegerv(FRAMEBUFFER_BINDING, &previousTarget);
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, framebuffer);
            UiGL::FramebufferTexture2D(UGL_FRAMEBUFFER, UGL_COLOR_ATTACHMENT0, UGL_TEXTURE_2D, texture, 0);
            bool complete = UiGL::CheckFramebufferStatus(UGL_FRAMEBUFFER) == UGL_FRAMEBUFFER_COMPLETE;
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, (GLuint) previousTarget);
            targetW = w;
            targetH = h;
            return complete;
        }

        bool coveredByFullscreen() {
            HWND front = GetForegroundWindow();
            if (front == nullptr || front == window || front == GetShellWindow() || front == GetDesktopWindow()) {
                return false;
            }
            DWORD process = 0;
            GetWindowThreadProcessId(front, &process);
            if (process == GetCurrentProcessId()) {
                return false;
            }
            wchar_t name[64] = {};
            GetClassNameW(front, name, 64);
            if (std::wcscmp(name, L"WorkerW") == 0 || std::wcscmp(name, L"Progman") == 0 ||
                std::wcscmp(name, L"Shell_TrayWnd") == 0) {
                return false;
            }
            RECT frontRect;
            if (!GetWindowRect(front, &frontRect)) {
                return false;
            }
            POINT center = {windowX + windowW / 2, windowY + windowH / 2};
            HMONITOR monitor = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
            if (MonitorFromWindow(front, MONITOR_DEFAULTTONULL) != monitor) {
                return false;
            }
            MONITORINFO info = {};
            info.cbSize = sizeof(info);
            if (!GetMonitorInfoW(monitor, &info)) {
                return false;
            }
            const RECT& screen = info.rcMonitor;
            return frontRect.left <= screen.left && frontRect.top <= screen.top && frontRect.right >= screen.right &&
                    frontRect.bottom >= screen.bottom;
        }

        void hide() {
            if (window != nullptr && visible) {
                ShowWindow(window, SW_HIDE);
            }
            visible = false;
            items.clear();
            built = Key();
            placed = false;
            vacant = true;
            presence = 0.0f;
            hover = 0.0f;
            lockShown = 0.0f;
            inside = 0.0f;
            timed = false;
        }

        bool renderPass(ImDrawList* list, int w, int h, std::vector<unsigned char>& out) {
            ImDrawData data;
            data.Valid = true;
            data.DisplayPos = ImVec2(0.0f, 0.0f);
            data.DisplaySize = ImVec2((float) w, (float) h);
            data.FramebufferScale = ImVec2(1.0f, 1.0f);
            ImFontAtlas* atlas = ImGui::GetIO().Fonts;
            data.Textures = atlas != nullptr ? &atlas->TexList : &ImGui::GetPlatformIO().Textures;
            data.AddDrawList(list);
            GLint previousTarget = 0;
            GLint viewport[4] = {0, 0, 0, 0};
            UiGL::GetIntegerv(FRAMEBUFFER_BINDING, &previousTarget);
            UiGL::GetIntegerv(UGL_VIEWPORT, viewport);
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, framebuffer);
            UiGL::Viewport(0, 0, w, h);
            UiGL::Disable(SCISSOR_TEST);
            UiGL::ClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            UiGL::Clear(UGL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(&data);
            out.resize((size_t) w * (size_t) h * 4);
            UiGL::PixelStorei(UGL_PACK_ALIGNMENT, 4);
            UiGL::ReadPixels(0, 0, w, h, BGRA, UGL_UNSIGNED_BYTE, out.data());
            UiGL::BindFramebuffer(UGL_FRAMEBUFFER, (GLuint) previousTarget);
            UiGL::Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            return true;
        }

        void loadCoverage(const std::vector<unsigned char>& source, int w, int h) {
            coverage.resize((size_t) w * (size_t) h);
            for (int y = 0; y < h; y++) {
                const unsigned char* src = source.data() + (size_t) (h - 1 - y) * (size_t) w * 4;
                float* dst = coverage.data() + (size_t) y * (size_t) w;
                for (int x = 0; x < w; x++) {
                    dst[x] = (float) src[x * 4 + 3] / 255.0f;
                }
            }
        }

        void softenTight(int w, int h, std::vector<float>& out) {
            out = coverage;
            scratch.resize(out.size());
            for (int y = 0; y < h; y++) {
                const float* src = out.data() + (size_t) y * (size_t) w;
                float* dst = scratch.data() + (size_t) y * (size_t) w;
                for (int x = 0; x < w; x++) {
                    float left = x > 0 ? src[x - 1] : 0.0f;
                    float right = x + 1 < w ? src[x + 1] : 0.0f;
                    dst[x] = (left + src[x] * 2.0f + right) * 0.25f;
                }
            }
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    size_t at = (size_t) y * (size_t) w + (size_t) x;
                    float up = y > 0 ? scratch[at - (size_t) w] : 0.0f;
                    float down = y + 1 < h ? scratch[at + (size_t) w] : 0.0f;
                    out[at] = (up + scratch[at] * 2.0f + down) * 0.25f;
                }
            }
        }

        void softenWide(int w, int h, int halfW, int halfH, float sigma, std::vector<float>& out) {
            out.assign((size_t) halfW * (size_t) halfH, 0.0f);
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    out[(size_t) (y / 2) * (size_t) halfW + (size_t) (x / 2)] +=
                            coverage[(size_t) y * (size_t) w + (size_t) x] * 0.25f;
                }
            }
            gaussian(out, scratch, halfW, halfH, sigma * 0.5f);
        }

        float sampleWide(const std::vector<float>& field, int halfW, int halfH, float x, float y) {
            float fx = std::clamp(x, 0.0f, (float) (halfW - 1));
            float fy = std::clamp(y, 0.0f, (float) (halfH - 1));
            int x0 = (int) fx;
            int y0 = (int) fy;
            int x1 = std::min(x0 + 1, halfW - 1);
            int y1 = std::min(y0 + 1, halfH - 1);
            float tx = fx - (float) x0;
            float ty = fy - (float) y0;
            const float* row0 = field.data() + (size_t) y0 * (size_t) halfW;
            const float* row1 = field.data() + (size_t) y1 * (size_t) halfW;
            float top = row0[x0] + (row0[x1] - row0[x0]) * tx;
            float bottom = row1[x0] + (row1[x1] - row1[x0]) * tx;
            return top + (bottom - top) * ty;
        }

        float fadeAt(float y) {
            float coreTop = maskCenter - maskCore;
            float coreBottom = maskCenter + maskCore;
            if (y >= coreTop && y <= coreBottom) {
                return 1.0f;
            }
            if (y < coreTop) {
                if (y >= regionTop) {
                    float t = (coreTop - y) / std::max(1.0f, coreTop - regionTop);
                    return 1.0f - (1.0f - INNER_FADE) * smooth(t);
                }
                float start = std::min(coreTop, regionTop);
                float base = coreTop < regionTop ? 1.0f : INNER_FADE;
                return base * (1.0f - smooth((start - y) / regionMargin));
            }
            if (y <= regionBottom) {
                float t = (y - coreBottom) / std::max(1.0f, regionBottom - coreBottom);
                return 1.0f - (1.0f - INNER_FADE) * smooth(t);
            }
            float start = std::max(coreBottom, regionBottom);
            float base = coreBottom > regionBottom ? 1.0f : INNER_FADE;
            return base * (1.0f - smooth((y - start) / regionMargin));
        }

        float shadeAt(const std::vector<float>& tightField, const std::vector<float>& wideField, int w, int halfW,
                      int halfH, int x, int y, float sy, float gain) {
            float inner = tightField[(size_t) y * (size_t) w + (size_t) x] * TIGHT_ALPHA * gain;
            float outer = sampleWide(wideField, halfW, halfH, ((float) x + 0.5f) * 0.5f - 0.5f, sy) * WIDE_ALPHA * gain;
            return 1.0f - (1.0f - std::min(inner, 1.0f)) * (1.0f - std::min(outer, 1.0f));
        }

        void compose(int w, int h, bool withChrome) {
            float unit = baseSize() / SHADOW_BASE * activeScale;
            float sigma = WIDE_SIGMA * unit;
            float drop = WIDE_DROP * unit;
            int halfW = (w + 1) / 2;
            int halfH = (h + 1) / 2;
            loadCoverage(shadowPixels, w, h);
            softenTight(w, h, tight);
            softenWide(w, h, halfW, halfH, sigma, bloom);
            if (withChrome) {
                loadCoverage(chromeShadowPixels, w, h);
                softenTight(w, h, chromeTight);
                softenWide(w, h, halfW, halfH, WIDE_SIGMA * activeScale * 0.6f, chromeBloom);
            }
            fadeRows.resize((size_t) h);
            for (int y = 0; y < h; y++) {
                fadeRows[(size_t) y] = fadeAt(((float) y + 0.5f) / activeScale);
            }
            unsigned char* out = (unsigned char*) bits;
            size_t stride = (size_t) w * 4;
            for (int y = 0; y < h; y++) {
                const unsigned char* src = pixels.data() + (size_t) (h - 1 - y) * stride;
                const unsigned char* frame = withChrome ? chromePixels.data() + (size_t) (h - 1 - y) * stride : nullptr;
                unsigned char* dst = out + (size_t) y * stride;
                float sy = ((float) y - drop + 0.5f) * 0.5f - 0.5f;
                float chromeSy = ((float) y - activeScale + 0.5f) * 0.5f - 0.5f;
                float fade = fadeRows[(size_t) y];
                for (int x = 0; x < w; x++) {
                    float a = (float) src[3] / 255.0f;
                    float b = std::min(a, (float) src[0] / 255.0f);
                    float g = std::min(a, (float) src[1] / 255.0f);
                    float r = std::min(a, (float) src[2] / 255.0f);
                    float shade = shadeAt(tight, bloom, w, halfW, halfH, x, y, sy, 1.0f);
                    a *= fade;
                    b *= fade;
                    g *= fade;
                    r *= fade;
                    shade *= fade;
                    float alpha = a + shade * (1.0f - a);
                    if (frame != nullptr) {
                        float ca = (float) frame[3] / 255.0f;
                        float cb = std::min(ca, (float) frame[0] / 255.0f);
                        float cg = std::min(ca, (float) frame[1] / 255.0f);
                        float cr = std::min(ca, (float) frame[2] / 255.0f);
                        float cs = shadeAt(chromeTight, chromeBloom, w, halfW, halfH, x, y, chromeSy, ICON_SHADOW);
                        float under = ca + cs * (1.0f - ca);
                        float keep = 1.0f - alpha;
                        b += cb * keep;
                        g += cg * keep;
                        r += cr * keep;
                        alpha += under * keep;
                        frame += 4;
                    }
                    unsigned char outA = (unsigned char) std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
                    dst[0] = std::min(outA, (unsigned char) std::lround(std::clamp(b, 0.0f, 1.0f) * 255.0f));
                    dst[1] = std::min(outA, (unsigned char) std::lround(std::clamp(g, 0.0f, 1.0f) * 255.0f));
                    dst[2] = std::min(outA, (unsigned char) std::lround(std::clamp(r, 0.0f, 1.0f) * 255.0f));
                    dst[3] = outA;
                    src += 4;
                    dst += 4;
                }
            }
        }

        bool remember(const std::vector<unsigned char>& data, size_t offset) {
            bool same = lastFrame.size() >= offset + data.size() &&
                    std::memcmp(lastFrame.data() + offset, data.data(), data.size()) == 0;
            if (lastFrame.size() < offset + data.size()) {
                lastFrame.resize(offset + data.size());
            }
            std::memcpy(lastFrame.data() + offset, data.data(), data.size());
            return same;
        }

        void present(int w, int h) {
            bool withChrome = chromeShown();
            renderPass(shadowList, w, h, shadowPixels);
            renderPass(contentList, w, h, pixels);
            if (withChrome) {
                renderPass(chromeList, w, h, chromePixels);
                renderPass(chromeShadowList, w, h, chromeShadowPixels);
            } else {
                chromePixels.assign((size_t) w * (size_t) h * 4, 0);
                chromeShadowPixels.assign((size_t) w * (size_t) h * 4, 0);
            }
            RECT placedRect = {0, 0, 0, 0};
            GetWindowRect(window, &placedRect);
            bool still = placedRect.left == windowX && placedRect.top == windowY &&
                    placedRect.right - placedRect.left == w && placedRect.bottom - placedRect.top == h;
            size_t bytes = (size_t) w * (size_t) h * 4;
            if (lastFrame.size() != bytes * 4) {
                lastFrame.clear();
            }
            bool same = remember(pixels, 0);
            same = remember(shadowPixels, bytes) && same;
            same = remember(chromePixels, bytes * 2) && same;
            same = remember(chromeShadowPixels, bytes * 3) && same;
            float mask = maskCenter * 1000.0f + maskCore + regionTop * 7.0f + regionBottom * 13.0f;
            same = same && mask == lastMask;
            lastMask = mask;
            if (same && still && visible) {
                return;
            }
            compose(w, h, withChrome);
            POINT position = {windowX, windowY};
            SIZE size = {w, h};
            POINT source = {0, 0};
            BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            HDC screen = GetDC(nullptr);
            UpdateLayeredWindow(window, screen, &position, &size, memory, &source, 0, &blend, ULW_ALPHA);
            ReleaseDC(nullptr, screen);
            if (!visible) {
                ShowWindow(window, SW_SHOWNOACTIVATE);
                SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                visible = true;
            }
        }

        enum Layer { LAYER_SHADOW, LAYER_TEXT, LAYER_CHROME, LAYER_CHROME_SHADOW };

        void paintList(ImDrawList*& list, int layer, int w, int h, float width, float height, double ms) {
            if (list == nullptr) {
                list = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
            }
            list->_ResetForNewFrame();
            list->Flags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedLinesUseTex |
                    ImDrawListFlags_AntiAliasedFill | ImDrawListFlags_AllowVtxOffset;
            list->PushClipRect(ImVec2(0.0f, 0.0f), ImVec2((float) w, (float) h));
            list->PushTexture(ImGui::GetIO().Fonts->TexRef);
            UiRender::reset();
            UiRender::uiScale = activeScale / (float) UiRender::guiScale();
            silhouette = layer == LAYER_SHADOW || layer == LAYER_CHROME_SHADOW;
            chrome = layer == LAYER_CHROME || layer == LAYER_CHROME_SHADOW;
            UiRender::begin(list);
            UiFont::setShift(0.0f);
            paint(width, height, ms, pressed);
            UiRender::end();
            UiFont::setShift(0.0f);
            silhouette = false;
            chrome = false;
        }
    }

    bool supported() {
        return true;
    }

    void setHost(void* handle) {
        host = static_cast<HWND>(handle);
    }

    bool enabled() {
        if (enabledState < 0) {
            enabledState = Config::data().value("desktopLyrics", false) ? 1 : 0;
        }
        return enabledState == 1;
    }

    void setEnabled(bool on) {
        enabledState = on ? 1 : 0;
        Config::data()["desktopLyrics"] = on;
        Config::save();
        if (!on) {
            hide();
        }
    }

    bool busy() {
        if (!enabled() || window == nullptr) {
            return false;
        }
        if (covered && shown <= 0.0f) {
            return false;
        }
        return Player::state() == Player::State::Playing || !settled || colorDirty || dragging || pressed >= 0 ||
                pointerIn;
    }

    bool claimCursor() {
        if (window == nullptr || !visible) {
            return false;
        }
        POINT cursor;
        if (!GetCursorPos(&cursor)) {
            return false;
        }
        HWND target = GetCapture();
        if (target == nullptr && !clickThrough) {
            target = WindowFromPoint(cursor);
        }
        if (target != window) {
            return false;
        }
        applyCursor(cursor);
        return true;
    }

    void frame(float scale) {
        if (!NewUi::mouseDown) {
            saveColors();
        }
        if (!enabled()) {
            if (window != nullptr && visible) {
                hide();
            }
            return;
        }
        if (!UiGL::loaded()) {
            return;
        }
        activeScale = std::max(0.5f, scale);
        auto now = std::chrono::steady_clock::now();
        float dt = timed ? std::clamp(std::chrono::duration<float>(now - lastFrameTime).count(), 0.0f, 0.1f) : 0.0f;
        lastFrameTime = now;
        timed = true;
        clock += dt;
        settled = true;
        float width = layoutWidth();
        float height = layoutHeight();
        int w = (int) std::lround(width * activeScale);
        int h = (int) std::lround(height * activeScale);
        if (!dragging) {
            place(w, h);
        } else {
            windowW = w;
            windowH = h;
        }
        if (!ensureWindow() || !ensureSurface(w, h) || !ensureTarget(w, h)) {
            return;
        }
        double seconds = std::chrono::duration<double>(now.time_since_epoch()).count();
        if (lastCover < 0.0 || seconds - lastCover >= COVER_CHECK) {
            lastCover = seconds;
            covered = hiddenOnFullscreen() && coveredByFullscreen();
            HWND front = GetForegroundWindow();
            if (front != lastFront) {
                lastFront = front;
                if (visible && !covered) {
                    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
        }
        POINT cursor;
        GetCursorPos(&cursor);
        pointerIn = !covered && cursor.x >= windowX && cursor.x < windowX + w && cursor.y >= windowY &&
                cursor.y < windowY + h;
        pointerX = (float) (cursor.x - windowX) / activeScale;
        pointerY = (float) (cursor.y - windowY) / activeScale;
        inside = pointerIn || dragging ? inside + dt : 0.0f;
        bool engaged = inside >= HOVER_DELAY || dragging || pressed >= 0;
        hover = approach(hover, !locked() && engaged ? 1.0f : 0.0f, 14.0f, dt);
        lockShown = approach(lockShown, engaged ? 1.0f : 0.0f, 14.0f, dt);
        shown = approach(shown, covered ? 0.0f : 1.0f, 10.0f, dt);
        if (colorDirty) {
            colorDirty = false;
            settled = false;
        }
        ImGuiIO& io = ImGui::GetIO();
        ImVec2 savedSize = io.DisplaySize;
        ImVec2 savedFramebuffer = io.DisplayFramebufferScale;
        float savedUi = UiRender::uiScale;
        float savedAlpha = UiRender::alphaMul;
        float savedX = UiRender::offsetX;
        float savedY = UiRender::offsetY;
        float savedFactor = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        io.DisplaySize = ImVec2((float) w, (float) h);
        io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);
        UiRender::reset();
        UiRender::uiScale = activeScale / (float) UiRender::guiScale();
        double ms = Player::position() * 1000.0;
        UiFont::setFlat(true);
        update(ms, dt);
        layoutButtons(width);
        updateButtons(dt);
        paintList(shadowList, LAYER_SHADOW, w, h, width, height, ms);
        paintList(contentList, LAYER_TEXT, w, h, width, height, ms);
        if (chromeShown()) {
            paintList(chromeList, LAYER_CHROME, w, h, width, height, ms);
            paintList(chromeShadowList, LAYER_CHROME_SHADOW, w, h, width, height, ms);
        }
        UiFont::setFlat(false);
        io.DisplaySize = savedSize;
        io.DisplayFramebufferScale = savedFramebuffer;
        UiRender::uiScale = savedUi;
        UiRender::alphaMul = savedAlpha;
        UiRender::offsetX = savedX;
        UiRender::offsetY = savedY;
        UiRender::scaleFactor = savedFactor;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;

        present(w, h);
        bool overUnlock = locked() && pointerIn && actionAt(pointerX, pointerY) == LOCK;
        setClickThrough(locked() && !overUnlock && pressed < 0);
    }

    void shutdown() {
        saveColors();
        if (window != nullptr) {
            DestroyWindow(window);
            window = nullptr;
        }
        if (bitmap != nullptr) {
            SelectObject(memory, oldBitmap);
            DeleteObject(bitmap);
            bitmap = nullptr;
        }
        if (memory != nullptr) {
            DeleteDC(memory);
            memory = nullptr;
        }
        if (framebuffer != 0) {
            UiGL::DeleteFramebuffers(1, &framebuffer);
            framebuffer = 0;
        }
        if (texture != 0) {
            UiGL::DeleteTextures(1, &texture);
            texture = 0;
        }
        if (shadowList != nullptr) {
            IM_DELETE(shadowList);
            shadowList = nullptr;
        }
        if (contentList != nullptr) {
            IM_DELETE(contentList);
            contentList = nullptr;
        }
        if (chromeList != nullptr) {
            IM_DELETE(chromeList);
            chromeList = nullptr;
        }
        if (chromeShadowList != nullptr) {
            IM_DELETE(chromeShadowList);
            chromeShadowList = nullptr;
        }
    }
#else
    bool supported() {
        return false;
    }

    void setHost(void*) {}

    bool enabled() {
        return false;
    }

    void setEnabled(bool on) {
        Config::data()["desktopLyrics"] = on;
        Config::save();
    }

    bool busy() {
        return false;
    }

    bool claimCursor() {
        return false;
    }

    void frame(float) {}

    void shutdown() {}
#endif
}
