#include "ui/imgui/screens/music/MusicGrid.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Page.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace MusicGrid {

    namespace {
        constexpr float GAP = 20.0f;
        constexpr float ROW_GAP = 22.0f;
        constexpr float MIN_CELL = 148.0f;
        constexpr float WIDE_CELL = 220.0f;
        constexpr float RADIUS = 10.0f;
        constexpr float TITLE_GAP = 8.0f;
        constexpr float TITLE_H = 20.0f;
        constexpr float DETAIL_H = 18.0f;
        constexpr float BADGE_H = 20.0f;
        constexpr float BADGE_INSET = 8.0f;
        constexpr float PERSON_MIN = 180.0f;
        constexpr float PERSON_GAP = 12.0f;
        constexpr float PERSON_H = 64.0f;
        constexpr float PERSON_AVATAR = 40.0f;
        constexpr float PERSON_PAD = 10.0f;
        constexpr float REFLOW_DURATION = 0.22f;
        constexpr float REFLOW_SHIFT = 14.0f;

        struct GridMotion {
            int cols = 0;
            int fromCols = 0;
            float lastW = 0.0f;
            float fromW = 0.0f;
            float progress = 1.0f;
            long long frame = 0;
        };

        std::unordered_map<std::string, GridMotion> gridMotions;

        int personColumns(float width) {
            return std::max(1, (int) ((width + PERSON_GAP) / (PERSON_MIN + PERSON_GAP)));
        }

        bool person(const std::string& id, const MusicSearch::User& user, float x, float y, float w, bool blocked) {
            bool hovered = !blocked && NewUi::hit(x, y, w, PERSON_H);
            float lit = UiState::motion(id + "#" + std::to_string(user.id) + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, y, w, PERSON_H, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * lit)));
            }
            MusicRows::cover(user.avatar, x + PERSON_PAD, y + (PERSON_H - PERSON_AVATAR) * 0.5f, PERSON_AVATAR,
                             PERSON_AVATAR * 0.5f, Icon::USER);
            float textX = x + PERSON_PAD + PERSON_AVATAR + 12.0f;
            float room = std::max(0.0f, x + w - PERSON_PAD - textX);
            std::string name = UiFont::fitEnd(user.nickname, UiFont::MEDIUM, UiWidgets::TEXT_BODY, room);
            std::string signature;
            for (char c : user.signature) {
                signature += c == '\n' || c == '\r' ? ' ' : c;
            }
            if (signature.empty()) {
                UiRender::textLine(name, textX, y, PERSON_H, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_BODY);
            } else {
                UiRender::textLine(name, textX, y + 12.0f, 20.0f, UiTheme::textPrimary(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_BODY);
                UiRender::textLine(UiFont::fitEnd(signature, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, room), textX,
                                   y + 33.0f, 18.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, PERSON_H)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }

        int columns(float width, bool wide) {
            float cell = wide ? WIDE_CELL : MIN_CELL;
            return std::max(1, (int) ((width + GAP) / (cell + GAP)));
        }

        float cellWidth(float width, int count) {
            return std::max(1.0f, (width - GAP * (float) (count - 1)) / (float) count);
        }

        float coverHeight(float cell, bool wide) {
            return wide ? std::round(cell * 9.0f / 16.0f) : cell;
        }

        float rowHeight(float cell, bool wide) {
            return coverHeight(cell, wide) + TITLE_GAP + TITLE_H + DETAIL_H + ROW_GAP;
        }

        void wideCover(const std::string& url, float x, float y, float w, float h, int glyph) {
            float k = UiRender::uiScale * UiRender::pixelScale();
            int pw = std::max(1, (int) std::lround(w * k));
            int ph = std::max(1, (int) std::lround(h * k));
            uint32_t texture = url.empty() ? 0 : Covers::texture(url, pw, ph);
            if (texture == 0) {
                UiRender::roundRect(x, y, w, h, RADIUS, UiTheme::surfaceRaised());
                UiWidgets::icon(Ui::glyph(glyph), x + w * 0.5f, y + h * 0.5f, UiTheme::textFaint(), h * 0.22f);
                return;
            }
            UiRender::textureRound(texture, x, y, w, h, RADIUS, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu, 0xF);
        }

        void badge(const std::string& text, float right, float top) {
            float textW = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float w = 7.0f + 9.0f + 5.0f + textW + 8.0f;
            float x = right - BADGE_INSET - w;
            float y = top + BADGE_INSET;
            UiRender::roundRect(x, y, w, BADGE_H, BADGE_H * 0.5f, 0x8C000000u);
            UiWidgets::icon(Ui::glyph(Icon::PLAY), x + 7.0f + 4.5f, y + BADGE_H * 0.5f, 0xFFFFFFFFu, 8.0f);
            UiRender::textLine(text, x + 7.0f + 9.0f + 5.0f, y, BADGE_H, 0xFFFFFFFFu, UiFont::MEDIUM,
                               UiWidgets::TEXT_SMALL);
        }

        bool cell(const std::string& id, const Card& card, float x, float y, float w, bool wide, bool blocked) {
            float coverH = coverHeight(w, wide);
            float total = coverH + TITLE_GAP + TITLE_H + DETAIL_H;
            bool hovered = !blocked && NewUi::hit(x, y, w, total);
            if (hovered && card.menu && NewUi::rightClick) {
                NewUi::rightClick = false;
                card.menu(NewUi::mouseX, NewUi::mouseY);
            }
            float lit = UiState::motion(id + "#" + card.key + "#hover", hovered ? 1.0f : 0.0f, 18.0f);
            float radius = card.round ? w * 0.5f : RADIUS;
            MusicRows::CoverBox box = {x, y, w};
            float shadeH = coverH;
            if (card.paint && !wide) {
                card.paint(x, y, w, radius);
            } else if (wide) {
                wideCover(card.cover, x, y, w, coverH, card.glyph);
            } else {
                box = MusicRows::cover(card.cover, x, y, w, radius, card.glyph);
                shadeH = box.size;
            }
            if (lit > 0.001f) {
                UiRender::roundRect(box.x, box.y, box.size, shadeH, radius,
                                    UiRender::color(0, 0, 0, Ui::round(46 * lit)));
            }
            if (!card.badge.empty() && !card.round) {
                badge(card.badge, x + w, y);
            }
            float textY = y + coverH + TITLE_GAP;
            std::string title = UiFont::fitEnd(card.title, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w);
            uint32_t ink = UiTheme::textPrimary();
            if (card.round) {
                Page::centredText(title, x + w * 0.5f, textY, TITLE_H, ink, UiWidgets::TEXT_CONTROL);
            } else {
                UiRender::textLine(title, x, textY, TITLE_H, ink, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
            if (!card.detail.empty()) {
                std::string detail = UiFont::fitEnd(card.detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL, w);
                if (card.round) {
                    float detailW = UiFont::width(detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                    UiRender::textLine(detail, x + (w - detailW) * 0.5f, textY + TITLE_H, DETAIL_H,
                                       UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                } else {
                    UiRender::textLine(detail, x, textY + TITLE_H, DETAIL_H, UiTheme::textMuted(), UiFont::MEDIUM,
                                       UiWidgets::TEXT_SMALL);
                }
            }
            if (hovered) {
                UiCursor::hand();
            }
            if (!blocked && NewUi::click(x, y, w, total)) {
                UiSound::request(UiSound::TICK);
                return true;
            }
            return false;
        }
    }

    float height(size_t count, float width, bool wide) {
        if (count == 0) {
            return 0.0f;
        }
        int cols = columns(width, wide);
        int rows = ((int) count + cols - 1) / cols;
        return (float) rows * rowHeight(cellWidth(width, cols), wide);
    }

    int draw(const std::string& id, const std::vector<Card>& cards, float x, float y, float w, float top, float bottom,
             bool wide, bool blocked) {
        int cols = columns(w, wide);
        float cellW = cellWidth(w, cols);
        float rowH = rowHeight(cellW, wide);
        GridMotion& motion = gridMotions[wide ? id + "#wide" : id];
        long long nowFrame = NewUi::frameCounter;
        bool fresh = motion.frame == 0 || nowFrame - motion.frame > 2;
        if (fresh) {
            motion.cols = cols;
            motion.fromCols = cols;
            motion.lastW = cellW;
            motion.fromW = cellW;
            motion.progress = 1.0f;
        } else if (cols != motion.cols) {
            float curEase = 1.0f - std::pow(1.0f - motion.progress, 3.0f);
            motion.fromW = motion.progress < 1.0f ? UiRender::lerp(motion.fromW, motion.lastW, curEase) : motion.lastW;
            motion.fromCols = motion.cols;
            motion.cols = cols;
            motion.progress = 0.0f;
        }
        motion.lastW = cellW;
        motion.frame = nowFrame;

        bool animating = motion.progress < 1.0f && motion.fromCols > 0;
        float ease = 1.0f;
        if (animating) {
            motion.progress = std::min(1.0f, motion.progress + UiRender::deltaTime() / REFLOW_DURATION);
            float inv = 1.0f - motion.progress;
            ease = 1.0f - inv * inv * inv;
            if (motion.progress < 1.0f) {
                UiState::keepAnimating();
            } else {
                animating = false;
            }
        }

        float drawW = animating ? UiRender::lerp(motion.fromW, cellW, ease) : cellW;
        int clicked = -1;
        for (size_t i = 0; i < cards.size(); i++) {
            int row = (int) i / cols;
            int col = (int) i % cols;
            float targetY = y + (float) row * rowH;
            if (targetY + rowH < top - REFLOW_SHIFT || targetY > bottom + REFLOW_SHIFT) {
                continue;
            }
            float targetX = x + (float) col * (cellW + GAP);
            float drawX = targetX;
            float drawY = targetY;
            float cardAlpha = 1.0f;
            if (animating) {
                int oldRow = (int) i / motion.fromCols;
                int oldCol = (int) i % motion.fromCols;
                if (oldRow == row) {
                    float oldX = x + (float) oldCol * (motion.fromW + GAP);
                    drawX = UiRender::lerp(oldX, targetX, ease);
                } else {
                    float dir = oldRow > row ? 1.0f : -1.0f;
                    drawY = targetY + dir * REFLOW_SHIFT * (1.0f - ease);
                    cardAlpha = 0.25f + 0.75f * ease;
                }
            }
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * cardAlpha;
            if (cell(id, cards[i], drawX, drawY, drawW, wide, blocked)) {
                clicked = (int) i;
            }
            UiRender::alphaMul = savedAlpha;
        }
        return clicked;
    }

    float peopleHeight(size_t count, float width) {
        int columns = personColumns(width);
        int rows = ((int) count + columns - 1) / columns;
        return (float) rows * PERSON_H;
    }

    int people(const std::string& id, const std::vector<MusicSearch::User>& users, float x, float y, float w, float top,
               float bottom, bool blocked) {
        int columns = personColumns(w);
        float cellW = (w - PERSON_GAP * (float) (columns - 1)) / (float) columns;
        int count = (int) users.size();
        int rows = (count + columns - 1) / columns;
        int first = std::max(0, (int) std::floor((top - y) / PERSON_H));
        int last = std::min(rows - 1, (int) std::ceil((bottom - y) / PERSON_H));
        int clicked = -1;
        for (int r = first; r <= last; r++) {
            for (int c = 0; c < columns; c++) {
                int index = r * columns + c;
                if (index >= count) {
                    break;
                }
                if (person(id, users[(size_t) index], x + (float) c * (cellW + PERSON_GAP), y + (float) r * PERSON_H,
                           cellW, blocked)) {
                    clicked = index;
                }
            }
        }
        return clicked;
    }

    float footerHeight(bool shown) {
        return shown ? STATUS_H : END_GAP;
    }

    void message(const std::string& text, float left, float right, float y, float h) {
        float w = UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        UiRender::textLine(text, (left + right - w) * 0.5f, y, h, UiTheme::textMuted(), UiFont::MEDIUM,
                           UiWidgets::TEXT_CONTROL);
    }

    bool footer(const std::string& id, const std::string& problem, bool busy, bool empty, const std::string& none,
                float left, float right, float y, bool blocked) {
        if (!problem.empty()) {
            const std::string retry = "重试";
            float textW = UiFont::width(problem, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float buttonW = Page::buttonWidth(retry, Icon::REFRESH);
            float x = (left + right - textW - 12.0f - buttonW) * 0.5f;
            UiRender::textLine(problem, x, y, STATUS_H, UiTheme::danger(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            return Page::button(id + "#retry", retry, x + textW + 12.0f, y + (STATUS_H - 28.0f) * 0.5f, buttonW, false,
                                blocked, Icon::REFRESH, 28.0f);
        }
        if (busy) {
            Page::spinner((left + right) * 0.5f, y + STATUS_H * 0.5f, 7.0f, UiTheme::accent());
        } else if (empty && !none.empty()) {
            message(none, left, right, y, STATUS_H);
        }
        return false;
    }
}
