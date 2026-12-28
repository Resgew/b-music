#include "ui/imgui/screens/lyrics/AnthologyView.h"
#include "app/music/Anthology.h"
#include "app/music/Lyrics.h"
#include "app/player/Player.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace AnthologyView {

    namespace {
        constexpr float FADE_BAND = 22.0f;
        constexpr float RULE_W = 28.0f;
        constexpr size_t POEM_LINE_CHARS = 24;
        constexpr float AUTO_REFRESH_SECONDS = 60.0f;

        struct LayoutLine {
            std::string text;
            float y = 0.0f;
            float h = 0.0f;
            float fontSize = 0.0f;
            float width = 0.0f;
            float visualCenter = 0.0f;
            int family = UiFont::SERIF;
            float alpha = 1.0f;
            bool rule = false;
        };

        struct Layout {
            std::vector<LayoutLine> lines;
            float totalH = 0.0f;
            bool centered = true;
        };

        std::int64_t lastSongId = -1;
        std::string lastSongName;
        std::string lastSongArtists;
        unsigned lastRevision = 0;
        Lyrics::Script lastScript = Lyrics::Script::Original;
        size_t lastCount = 0;
        size_t currentIndex = 0;
        bool hasPicked = false;
        bool hasEntry = false;
        Anthology::Entry cachedLocalized;
        Layout cachedLayout;
        bool hasLayout = false;
        float cachedLayoutW = 0.0f;
        float cachedLayoutH = 0.0f;
        unsigned cachedFontGen = 0;
        float cachedDrawScale = 0.0f;
        float fade = 1.0f;
        float elapsed = 0.0f;
        float scroll = 0.0f;
        float scrollTarget = 0.0f;

        uint32_t white(float alpha) {
            int a = static_cast<int>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
            return (static_cast<uint32_t>(a) << 24) | 0x00FFFFFFu;
        }

        float approach(float value, float target, float speed, float dt) {
            return target + (value - target) * std::exp(-speed * dt);
        }

        char32_t decodeUtf8(const std::string& text, size_t& pos) {
            unsigned char b0 = static_cast<unsigned char>(text[pos++]);
            if (b0 < 0x80) {
                return b0;
            }
            if ((b0 & 0xE0) == 0xC0 && pos < text.size()) {
                char32_t cp = (b0 & 0x1F) << 6;
                cp |= static_cast<unsigned char>(text[pos++]) & 0x3F;
                return cp;
            }
            if ((b0 & 0xF0) == 0xE0 && pos + 1 < text.size()) {
                char32_t cp = (b0 & 0x0F) << 12;
                cp |= (static_cast<unsigned char>(text[pos++]) & 0x3F) << 6;
                cp |= static_cast<unsigned char>(text[pos++]) & 0x3F;
                return cp;
            }
            if ((b0 & 0xF8) == 0xF0 && pos + 2 < text.size()) {
                char32_t cp = (b0 & 0x07) << 18;
                cp |= (static_cast<unsigned char>(text[pos++]) & 0x3F) << 12;
                cp |= (static_cast<unsigned char>(text[pos++]) & 0x3F) << 6;
                cp |= static_cast<unsigned char>(text[pos++]) & 0x3F;
                return cp;
            }
            return b0;
        }

        bool isSpaceCp(char32_t cp) {
            return cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' || cp == 0x3000;
        }

        bool isLeadingPunct(char32_t cp) {
            switch (cp) {
                case 0x201C:
                case 0x2018:
                case 0x300C:
                case 0x300E:
                case 0x300A:
                case 0x3008:
                case 0xFF08:
                case 0x3010:
                case 0x3014:
                case '"':
                case '\'':
                case '(': return true;
                default: return false;
            }
        }

        bool isTrailingPunct(char32_t cp) {
            switch (cp) {
                case 0xFF0C:
                case 0x3002:
                case 0x3001:
                case 0xFF1B:
                case 0xFF1A:
                case 0xFF1F:
                case 0xFF01:
                case 0x201D:
                case 0x2019:
                case 0x300D:
                case 0x300F:
                case 0x300B:
                case 0x3009:
                case 0xFF09:
                case 0x3011:
                case 0x3015:
                case 0x2026:
                case 0x2014:
                case 0x00B7:
                case ',':
                case '.':
                case ';':
                case ':':
                case '?':
                case '!':
                case '"':
                case '\'':
                case ')': return true;
                default: return false;
            }
        }

        float visualCenterX(const std::string& text, int family, float fontSize, float fullWidth) {
            struct Span {
                size_t start;
                size_t end;
                char32_t cp;
            };
            std::vector<Span> spans;
            size_t pos = 0;
            while (pos < text.size()) {
                size_t start = pos;
                char32_t cp = decodeUtf8(text, pos);
                spans.push_back({start, pos, cp});
            }
            size_t first = 0;
            while (first < spans.size() && (isSpaceCp(spans[first].cp) || isLeadingPunct(spans[first].cp))) {
                ++first;
            }
            size_t last = spans.size();
            while (last > first && (isSpaceCp(spans[last - 1].cp) || isTrailingPunct(spans[last - 1].cp))) {
                --last;
            }
            if (first >= last) {
                return fullWidth * 0.5f;
            }
            size_t coreStart = spans[first].start;
            size_t coreEnd = spans[last - 1].end;
            if (coreStart == 0 && coreEnd == text.size()) {
                return fullWidth * 0.5f;
            }
            float leadW = coreStart > 0 ? UiFont::width(text.substr(0, coreStart), family, fontSize) : 0.0f;
            float coreW = UiFont::width(text.substr(coreStart, coreEnd - coreStart), family, fontSize);
            return leadW + coreW * 0.5f;
        }

        size_t utf8Length(const std::string& text) {
            size_t count = 0;
            for (unsigned char c : text) {
                if ((c & 0xC0) != 0x80) {
                    ++count;
                }
            }
            return count;
        }

        std::string formatMeta(const Anthology::Entry& entry) {
            if (!entry.dynasty.empty() && !entry.author.empty()) {
                return entry.dynasty + " · " + entry.author;
            }
            return entry.dynasty.empty() ? entry.author : entry.dynasty;
        }

        bool isCenteredPoem(const Anthology::Entry& entry, float bodySize, float maxWidth) {
            for (const auto& line : entry.lines) {
                if (line.empty()) {
                    continue;
                }
                if (utf8Length(line) > POEM_LINE_CHARS) {
                    return false;
                }
                if (UiFont::width(line, UiFont::SERIF, bodySize) > maxWidth) {
                    return false;
                }
            }
            return true;
        }

        LayoutLine makeTextLine(const std::string& text, float y, float h, float fontSize, int family, float alpha,
                                bool needCenter) {
            LayoutLine line;
            line.text = text;
            line.y = y;
            line.h = h;
            line.fontSize = fontSize;
            if (needCenter) {
                line.width = UiFont::width(text, family, fontSize);
                line.visualCenter = visualCenterX(text, family, fontSize, line.width);
            }
            line.family = family;
            line.alpha = alpha;
            return line;
        }

        Layout buildLayout(const Anthology::Entry& entry, float w, float h, float maxTextW, float scaleMul) {
            Layout out;
            float scaleT = std::clamp((std::min(w, h) - 380.0f) / 260.0f, 0.0f, 1.0f);
            float titleSize = (21.0f + 6.0f * scaleT) * scaleMul;
            float metaSize = (13.0f + 2.0f * scaleT) * scaleMul;
            float bodySize = (18.5f + 4.5f * scaleT) * scaleMul;
            float titleLineH = std::round(titleSize * 1.42f);
            float metaLineH = std::round(metaSize * 1.5f);
            float bodyLineH = std::round(bodySize * 1.65f);

            out.centered = isCenteredPoem(entry, bodySize, maxTextW);
            float y = 0.0f;

            if (!entry.title.empty()) {
                auto wrapped = UiFont::wrap(entry.title, UiFont::SERIF, titleSize, maxTextW);
                if (wrapped.empty()) {
                    wrapped.push_back(entry.title);
                }
                for (const auto& row : wrapped) {
                    out.lines.push_back(
                            makeTextLine(row, y, titleLineH, titleSize, UiFont::SERIF, 0.95f, out.centered));
                    y += titleLineH;
                }
            }

            std::string meta = formatMeta(entry);
            if (!meta.empty()) {
                if (y > 0.0f) {
                    y += std::round(6.0f * scaleMul);
                }
                auto wrapped = UiFont::wrap(meta, UiFont::SERIF, metaSize, maxTextW);
                if (wrapped.empty()) {
                    wrapped.push_back(meta);
                }
                for (const auto& row : wrapped) {
                    out.lines.push_back(makeTextLine(row, y, metaLineH, metaSize, UiFont::SERIF, 0.58f, out.centered));
                    y += metaLineH;
                }
            }

            if (y > 0.0f && !entry.lines.empty()) {
                y += std::round(14.0f * scaleMul);
                LayoutLine rule;
                rule.y = y;
                rule.h = 1.0f;
                rule.width = RULE_W;
                rule.visualCenter = RULE_W * 0.5f;
                rule.alpha = 0.22f;
                rule.rule = true;
                out.lines.push_back(std::move(rule));
                y += 1.0f + std::round(16.0f * scaleMul);
            }

            for (size_t i = 0; i < entry.lines.size(); ++i) {
                const auto& raw = entry.lines[i];
                if (raw.empty()) {
                    y += std::round(bodyLineH * 0.55f);
                    continue;
                }
                if (out.centered) {
                    out.lines.push_back(makeTextLine(raw, y, bodyLineH, bodySize, UiFont::SERIF, 0.86f, true));
                    y += bodyLineH;
                    if (i + 1 < entry.lines.size() && !entry.lines[i + 1].empty()) {
                        y += std::round(5.0f * scaleMul);
                    }
                } else {
                    auto wrapped = UiFont::wrap(raw, UiFont::SERIF, bodySize, maxTextW);
                    if (wrapped.empty()) {
                        wrapped.push_back(raw);
                    }
                    for (const auto& row : wrapped) {
                        out.lines.push_back(makeTextLine(row, y, bodyLineH, bodySize, UiFont::SERIF, 0.86f, false));
                        y += bodyLineH;
                    }
                    if (i + 1 < entry.lines.size() && !entry.lines[i + 1].empty()) {
                        y += std::round(6.0f * scaleMul);
                    }
                }
            }

            out.totalH = y;
            return out;
        }

        void drawStatus(float x, float y, float w, float h, float alpha, const std::string& title,
                        const std::string& hint) {
            float titleSize = 18.0f;
            float hintSize = 13.0f;
            float padX = std::clamp(w * 0.08f, 18.0f, 44.0f);
            float maxW = std::max(60.0f, w - padX * 2.0f);
            std::vector<std::string> hintRows;
            if (!hint.empty()) {
                hintRows = UiFont::wrap(hint, UiFont::MEDIUM, hintSize, maxW);
            }
            float titleH = 28.0f;
            float hintRowH = 20.0f;
            float totalH = titleH + (hintRows.empty() ? 0.0f : 8.0f + hintRowH * static_cast<float>(hintRows.size()));
            float top = y + std::max(0.0f, (h - totalH) * 0.5f);
            float titleW = UiFont::width(title, UiFont::SERIF, titleSize);
            UiRender::textLine(title, x + (w - titleW) * 0.5f, top, titleH, white(0.72f * alpha), UiFont::SERIF,
                               titleSize);
            float rowY = top + titleH + 8.0f;
            for (const auto& row : hintRows) {
                float rw = UiFont::width(row, UiFont::MEDIUM, hintSize);
                UiRender::textLine(row, x + (w - rw) * 0.5f, rowY, hintRowH, white(0.45f * alpha), UiFont::MEDIUM,
                                   hintSize);
                rowY += hintRowH;
            }
        }

        void drawEmpty(float x, float y, float w, float h, float alpha) {
            if (Anthology::source() == Anthology::Source::Builtin) {
                drawStatus(x, y, w, h, alpha, "内置文选不可用", {});
            } else {
                drawStatus(x, y, w, h, alpha, "未找到本地文选",
                           "可在「设置 → 歌词 → 文选」中选择 .txt / .md / .json 文件或目录");
            }
        }
    }

    void refresh() {
        if (Anthology::loading()) {
            return;
        }
        size_t total = Anthology::count();
        if (total == 0) {
            return;
        }
        currentIndex = Anthology::pickRandom(currentIndex, hasPicked);
        hasPicked = true;
        hasEntry = false;
        hasLayout = false;
        fade = 0.0f;
        scroll = 0.0f;
        scrollTarget = 0.0f;
        elapsed = 0.0f;
    }

    void reset() {
        scroll = 0.0f;
        scrollTarget = 0.0f;
        elapsed = 0.0f;
    }

    void draw(float x, float y, float w, float h, float alpha, bool blocked) {
        if (w < 80.0f || h < 80.0f || alpha <= 0.001f) {
            return;
        }
        float dt = std::clamp(UiRender::deltaTime(), 0.0f, 0.05f);
        bool isLoading = Anthology::loading();
        size_t total = Anthology::count();
        unsigned rev = Anthology::revision();
        Lyrics::Script script = Lyrics::script();

        if (isLoading) {
            UiState::keepAnimating();
        }

        const MusicSearch::Song* song = Player::current();
        std::int64_t songId = song != nullptr ? song->id : 0;
        std::string songName = song != nullptr ? song->name : std::string();
        std::string songArtists = song != nullptr ? song->artists : std::string();

        bool songChanged = songId != lastSongId || songName != lastSongName || songArtists != lastSongArtists;
        bool sourceChanged = rev != lastRevision || total != lastCount;
        if (isLoading) {
            if (songChanged || sourceChanged) {
                lastSongId = songId;
                lastSongName = songName;
                lastSongArtists = songArtists;
                lastRevision = rev;
                lastCount = total;
                hasPicked = false;
                hasEntry = false;
                hasLayout = false;
            }
            elapsed = 0.0f;
            drawStatus(x, y, w, h, alpha, "正在加载文选…", {});
            return;
        }

        if (songChanged || sourceChanged || (!hasPicked && total > 0)) {
            lastSongId = songId;
            lastSongName = songName;
            lastSongArtists = songArtists;
            lastRevision = rev;
            lastCount = total;
            if (total > 0) {
                currentIndex = Anthology::pickRandom(currentIndex, hasPicked && !sourceChanged);
                hasPicked = true;
            } else {
                currentIndex = 0;
                hasPicked = false;
            }
            hasEntry = false;
            hasLayout = false;
            fade = 0.0f;
            scroll = 0.0f;
            scrollTarget = 0.0f;
            elapsed = 0.0f;
        }
        if (script != lastScript) {
            lastScript = script;
            hasEntry = false;
            hasLayout = false;
        }

        if (total == 0) {
            elapsed = 0.0f;
            drawEmpty(x, y, w, h, alpha);
            return;
        }

        if (Anthology::refreshMode() == Anthology::RefreshMode::EveryMinute && total > 1) {
            if (Player::state() == Player::State::Playing) {
                elapsed += dt;
                if (elapsed >= AUTO_REFRESH_SECONDS) {
                    refresh();
                }
            }
        } else {
            elapsed = 0.0f;
        }

        if (currentIndex >= total) {
            currentIndex = Anthology::pickRandom(currentIndex, hasPicked);
            hasPicked = true;
            hasEntry = false;
            hasLayout = false;
        }
        const Anthology::Entry* raw = Anthology::at(currentIndex);
        if (raw == nullptr) {
            drawEmpty(x, y, w, h, alpha);
            return;
        }
        if (!hasEntry) {
            cachedLocalized = Anthology::localized(*raw);
            hasEntry = true;
            hasLayout = false;
        }

        fade = approach(fade, 1.0f, 8.0f, dt);
        if (fade > 0.995f) {
            fade = 1.0f;
        }
        float contentAlpha = alpha * fade;

        float bodyY = y + 8.0f;
        float bodyH = std::max(40.0f, h - 16.0f);
        float padX = std::clamp(w * 0.08f, 18.0f, 44.0f);
        float maxTextW = std::min(520.0f, std::max(0.0f, w - padX * 2.0f));
        if (maxTextW < 60.0f) {
            return;
        }

        unsigned fontGen = UiFont::generation();
        float drawScale = UiRender::stableScale() * UiRender::rasterScale;
        if (!hasLayout || std::abs(w - cachedLayoutW) > 0.25f || std::abs(h - cachedLayoutH) > 0.25f ||
            fontGen != cachedFontGen || std::abs(drawScale - cachedDrawScale) > 0.001f) {
            Layout built = buildLayout(cachedLocalized, w, h, maxTextW, 1.0f);
            if (built.totalH > bodyH && built.totalH > 1.0f) {
                float fitScale = std::clamp(bodyH / built.totalH, 0.78f, 1.0f);
                built = buildLayout(cachedLocalized, w, h, maxTextW, fitScale);
            }
            cachedLayout = std::move(built);
            cachedLayoutW = w;
            cachedLayoutH = h;
            cachedFontGen = fontGen;
            cachedDrawScale = drawScale;
            hasLayout = true;
        }
        const Layout& layout = cachedLayout;

        float maxScroll = std::max(0.0f, layout.totalH - bodyH);
        bool scrollable = maxScroll > 0.5f;
        if (scrollable) {
            if (!blocked && NewUi::hit(x, bodyY, w, bodyH)) {
                float wheel = NewUi::wheel();
                if (wheel != 0.0f) {
                    scrollTarget = std::clamp(scrollTarget - wheel * 48.0f, 0.0f, maxScroll);
                    elapsed = 0.0f;
                }
            }
            scrollTarget = std::clamp(scrollTarget, 0.0f, maxScroll);
            scroll = approach(scroll, scrollTarget, 12.0f, dt);
            if (std::abs(scroll - scrollTarget) < 0.25f) {
                scroll = scrollTarget;
            }
        } else {
            scroll = 0.0f;
            scrollTarget = 0.0f;
        }

        float blockLeft = x + (w - maxTextW) * 0.5f;
        float baseY = scrollable ? bodyY - scroll : bodyY + (bodyH - layout.totalH) * 0.5f;

        if (scrollable) {
            UiRender::scissor(x, bodyY, w, bodyH);
            UiFont::Fade edges;
            edges.left = -10000.0f;
            edges.right = 10000.0f;
            edges.top = scroll > 0.5f ? bodyY : -10000.0f;
            edges.bottom = scroll < maxScroll - 0.5f ? bodyY + bodyH : 10000.0f;
            edges.band = std::min(FADE_BAND, bodyH * 0.12f);
            edges.strength = 1.0f;
            UiFont::setFade(edges);
        }

        for (const auto& line : layout.lines) {
            float ly = baseY + line.y;
            if (scrollable && (ly + line.h < bodyY - 2.0f || ly > bodyY + bodyH + 2.0f)) {
                continue;
            }
            float lx = layout.centered ? x + w * 0.5f - line.visualCenter : blockLeft;
            if (line.rule) {
                UiRender::rect(lx, ly, line.width, line.h, white(line.alpha * contentAlpha));
            } else {
                UiRender::textLine(line.text, lx, ly, line.h, white(line.alpha * contentAlpha), line.family,
                                   line.fontSize);
            }
        }

        if (scrollable) {
            UiFont::clearFade();
            UiRender::unscissor();
        }
    }
}
