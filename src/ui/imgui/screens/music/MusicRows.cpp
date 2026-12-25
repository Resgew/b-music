#include "ui/imgui/screens/music/MusicRows.h"
#include "ui/imgui/screens/music/SongSelection.h"
#include "ui/imgui/screens/music/MusicMenus.h"
#include "ui/imgui/panel/Icon.h"
#include "app/music/Account.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/LocalIndex.h"
#include "app/music/MusicSearch.h"
#include "app/music/SongRights.h"
#include "app/player/Player.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SvgIcon.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiCursor.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiSelection.h"
#include "ui/imgui/panel/UiSound.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/theme/ThemePaintSpec.h"

#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string_view>

namespace MusicRows {

    namespace {
        constexpr float DRAG_START = 6.0f;

        bool sameLocalPath(std::string_view a, std::string_view b) {
            if (a.empty() || b.empty()) {
                return false;
            }
            if (a == b) {
                return true;
            }
#ifdef _WIN32
            if (a.size() != b.size()) {
                return false;
            }
            for (size_t i = 0; i < a.size(); i++) {
                char ca = a[i] == '/' ? '\\' : a[i];
                char cb = b[i] == '/' ? '\\' : b[i];
                if (ca >= 'A' && ca <= 'Z') {
                    ca = (char) (ca + ('a' - 'A'));
                }
                if (cb >= 'A' && cb <= 'Z') {
                    cb = (char) (cb + ('a' - 'A'));
                }
                if (ca != cb) {
                    return false;
                }
            }
            return true;
#else
            return false;
#endif
        }
        constexpr float BADGE_GRID = 24.0f;
        constexpr float BADGE_FONT = 9.0f;
        constexpr float BADGE_LEFT = 17.6f;
        constexpr float BADGE_MIDDLE = 5.7f;
        constexpr float BADGE_CUT_X = 20.6f;
        constexpr float BADGE_CUT_Y = 5.40f;
        constexpr float BADGE_CUT_R = 5.02f;

        constexpr float BADGE_FONT_MIN = 8.0f;
        constexpr float CROWN_SIZE = 13.0f;
        constexpr float CROWN_WIDTH = 12.0f;
        constexpr float CROWN_STROKE = 1.2f;
        constexpr float TAG_GAP = 8.0f;
        constexpr float MIN_TITLE = 3.0f * UiWidgets::TEXT_BODY;

        // Cloud disk items and podcast programs are permanently marked Exempt with session 0.
        // Catalog cloud-matched songs carry the current session ID so they keep their VIP badge.
        bool permanentlyExempt(const MusicSearch::Song& song) {
            return song.copyright == MusicSearch::Copyright::Exempt && !song.copyrightSession;
        }

        float vipSpace(const MusicSearch::Song& song, bool missing, float room) {
            if (!song.vip || missing || song.id <= 0 || song.name.empty() || !song.file.empty() ||
                permanentlyExempt(song)) {
                return 0.0f;
            }
            float space = TAG_GAP + CROWN_WIDTH;
            return room >= space + MIN_TITLE ? space : 0.0f;
        }

        void crown(float x, float centerY) {
            SvgIcon::draw(SvgIcon::Shape::Crown, x + CROWN_WIDTH * 0.5f, centerY, CROWN_SIZE,
                          UiTheme::isLight() ? UiRender::color(158, 108, 36) : UiRender::color(232, 194, 128), false,
                          CROWN_STROKE);
        }

        int badgeFamily(const std::string& count) {
            return count.find_first_not_of("0123456789wk+") == std::string::npos ? UiFont::DIGITS : UiFont::MEDIUM;
        }

        SvgIcon::Badge badgeOf(const std::string& count, float iconSize) {
            float unit = iconSize / BADGE_GRID;
            float center = BADGE_GRID * 0.5f;
            float font = std::max(BADGE_FONT * unit, BADGE_FONT_MIN);
            float grow = font / (BADGE_FONT * unit);
            return SvgIcon::Badge{count,
                                  badgeFamily(count),
                                  font,
                                  (BADGE_LEFT - center) * unit,
                                  (BADGE_MIDDLE - center) * unit,
                                  (BADGE_CUT_X - center) * unit,
                                  (BADGE_CUT_Y - center) * unit,
                                  BADGE_CUT_R * unit * grow};
        }
        constexpr float ICON = 40.0f;
        constexpr float ICON_RADIUS = 8.0f;
        constexpr float PAD = 12.0f;
        constexpr float SNAP_BIAS = 0.01f;
        constexpr double FLASH_HOLD = 0.35;
        constexpr double FLASH_FADE = 0.65;

        double flashAt = -10.0;

        bool inLocateCircle(const Locate& b) {
            float r = b.size * 0.5f;
            float dx = NewUi::mouseX - (b.x + r);
            float dy = NewUi::mouseY - (b.y + r);
            return dx * dx + dy * dy <= r * r && NewUi::hit(b.x, b.y, b.size, b.size);
        }

        std::string lowered(const std::string& text) {
            std::string out = text;
            for (char& c : out) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return out;
        }

        uint32_t lead() {
            return UiRender::mix(UiTheme::textMuted(), UiTheme::textSecondary(), 0.35f);
        }

        void heart(const std::string& key, std::int64_t song, const std::string& name, float cx, float cy,
                   bool blocked) {
            bool liked = Library::likes(song);
            if (!heartButton("rows#like#" + key, liked, cx, cy, 13.0f, blocked)) {
                return;
            }
            if (!Account::signedIn()) {
                LoginDialog::open();
            } else {
                Library::like(song, !liked, name);
            }
        }
    }

    std::string clock(std::int64_t ms) {
        if (ms <= 0) {
            return std::string();
        }
        std::int64_t seconds = ms / 1000;
        char out[16];
        std::snprintf(out, sizeof(out), "%02lld:%02lld", (long long) (seconds / 60), (long long) (seconds % 60));
        return out;
    }

    std::string amount(std::int64_t value) {
        char out[32];
        if (value >= 100000000) {
            std::snprintf(out, sizeof(out), "%.1f亿", value / 100000000.0);
        } else if (value >= 10000) {
            std::snprintf(out, sizeof(out), "%.1f万", value / 10000.0);
        } else {
            return value > 0 ? std::to_string(value) : std::string();
        }
        std::string text = out;
        size_t dot = text.find(".0");
        if (dot != std::string::npos && (dot + 2 == text.size() || (unsigned char) text[dot + 2] >= 0x80)) {
            text.erase(dot, 2);
        }
        return text;
    }

    std::string day(std::int64_t ms) {
        if (ms <= 0) {
            return std::string();
        }
        using namespace std::chrono;
        year_month_day date{floor<days>(sys_time<milliseconds>(milliseconds(ms)))};
        char out[16];
        std::snprintf(out, sizeof(out), "%04d-%02u-%02u", (int) date.year(), (unsigned) date.month(),
                      (unsigned) date.day());
        return out;
    }

    std::string moment(std::int64_t ms) {
        if (ms <= 0) {
            return std::string();
        }
        std::time_t seconds = (std::time_t)(ms / 1000);
        std::tm local{};
#if defined(_WIN32)
        if (localtime_s(&local, &seconds) != 0) {
            return std::string();
        }
#else
        if (localtime_r(&seconds, &local) == nullptr) {
            return std::string();
        }
#endif
        char out[32];
        std::snprintf(out, sizeof(out), "%04d-%02d-%02d %02d:%02d", local.tm_year + 1900, local.tm_mon + 1,
                      local.tm_mday, local.tm_hour, local.tm_min);
        return out;
    }

    std::string joined(std::initializer_list<std::string> parts) {
        std::string out;
        for (const std::string& part : parts) {
            if (part.empty()) {
                continue;
            }
            if (!out.empty()) {
                out += " ";
            }
            out += part;
        }
        return out;
    }

    std::string counted(int value, const char* unit) {
        return value > 0 ? std::to_string(value) + unit : std::string();
    }

    CopyrightHint copyrightHint(const MusicSearch::Song* song) {
        if (!song) {
            return {};
        }
        bool missing = Player::copyrightMissing(*song);
        return {missing, missing && !SongRights::unblock()};
    }

    constexpr const char* COPYRIGHT_SUFFIX = " (无版权)";

    std::string songTitle(const std::string& name, bool missing) {
        return missing ? name + COPYRIGHT_SUFFIX : name;
    }

    std::string songTitle(const std::string& name, bool missing, int font, float size, float width) {
        if (!missing) {
            return UiFont::fitEnd(name, font, size, width);
        }
        const std::string suffix = COPYRIGHT_SUFFIX;
        float room = width - UiFont::width(suffix, font, size);
        if (room <= 0.0f) {
            return UiFont::fitEnd("(无版权)", font, size, width);
        }
        return UiFont::fitEnd(name, font, size, room) + suffix;
    }

    void truncatedTooltip(const std::string& full, const std::string& shown, float x, float y, float w, float h,
                          bool blocked) {
        if (!blocked && !full.empty() && w > 0.0f && shown != full && NewUi::hit(x, y, w, h)) {
            Page::tooltip(full, x, y, w, h);
        }
    }

    float queueTitle(const MusicSearch::Song& song, bool missing, float x, float y, float h, float room, int font,
                     uint32_t ink, bool blocked) {
        float vipW = vipSpace(song, missing, room);
        auto title = songTitle(song.name, missing, font, UiWidgets::TEXT_CONTROL, room - vipW);
        UiRender::textLine(title, x, y, h, ink, font, UiWidgets::TEXT_CONTROL);
        float titleW = UiFont::width(title, font, UiWidgets::TEXT_CONTROL);
        truncatedTooltip(songTitle(song.name, missing), title, x, y, titleW, h, blocked);
        if (vipW > 0.0f) {
            crown(x + titleW + TAG_GAP, y + h * 0.5f);
        }
        return titleW + vipW;
    }

    Row songRow(const MusicSearch::Song& song) {
        Row row;
        row.key = "song#" + std::to_string(song.id);
        row.cover = song.cover;
        row.title = song.name;
        if (song.mvId > 0) {
            row.badge = "MV";
            row.accent = true;
            row.mvLink = song.mvId;
        }
        row.note = song.translation;
        row.detail = song.artists;
        row.artistIds = song.artistIds;
        row.artistNames = song.artistNames;
        if (song.album != song.name) {
            row.extra = song.album;
            row.albumLink = song.albumId;
        }
        if (!song.lyric.empty()) {
            row.lyric = song.lyric.front();
            if (song.lyric.size() > 1) {
                row.lyric += "　" + song.lyric[1];
            }
        }
        row.stat = clock(song.durationMs);
        row.song = song.id;
        row.track = std::make_shared<MusicSearch::Song>(song);
        return row;
    }

    Row songRow(const MusicSearch::Song& song, std::int64_t source) {
        Row row = songRow(song);
        row.source = source;
        return row;
    }

    CoverBox cover(const std::string& url, float x, float y, float size, float radius, int glyph) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        int pixels = std::max(1, (int) std::lround(size * k));
        uint32_t texture = url.empty() ? 0 : Covers::texture(url, pixels);
        if (UiRender::scaleFactor == 1.0f) {
            x = std::floor(x * k + 0.5f + SNAP_BIAS) / k;
            y = std::floor(y * k + 0.5f + SNAP_BIAS) / k;
        }
        if (texture == 0) {
            UiRender::roundRect(x, y, size, size, radius, UiTheme::surfaceRaised());
            UiWidgets::icon(Ui::glyph(glyph), x + size * 0.5f, y + size * 0.5f, UiTheme::textFaint(), size * 0.3f);
            return {x, y, size};
        }
        float shown = (float) pixels / k;
        UiRender::roundTexture(texture, x, y, shown, shown, radius, 0.0f, 0u, shown, shown);
        return {x, y, shown};
    }

    uint32_t coverTint(const std::string& url, float size) {
        float k = UiRender::uiScale * UiRender::pixelScale();
        return Covers::tint(url, std::max(1, (int) std::lround(size * k)));
    }

    void prefetch(const std::string& url) {
        if (url.empty()) {
            return;
        }
        float k = UiRender::uiScale * UiRender::pixelScale();
        Covers::texture(url, std::max(1, (int) std::lround(ICON * k)));
    }

    float marked(const std::string& text, const std::string& highlight, float x, float y, float h, float room,
                 float size, uint32_t ink, int family, bool selectable, bool* truncated) {
        if (truncated != nullptr) {
            *truncated = false;
        }
        if (room <= 4.0f || text.empty()) {
            return 0.0f;
        }
        std::string shown = UiFont::fitEnd(text, family, size, room);
        if (truncated != nullptr) {
            *truncated = shown != text;
        }
        if (selectable) {
            UiSelection::span(shown, x, y, h, family, size);
        }
        std::string needle = lowered(Ui::trim(highlight));
        size_t at = needle.empty() ? std::string::npos : lowered(shown).find(needle);
        if (at == std::string::npos) {
            UiRender::textLine(shown, x, y, h, ink, family, size);
            return UiFont::width(shown, family, size);
        }
        std::string before = shown.substr(0, at);
        std::string match = shown.substr(at, needle.size());
        std::string after = shown.substr(at + needle.size());
        float cursor = x;
        UiRender::textLine(before, cursor, y, h, ink, family, size);
        cursor += UiFont::width(before, family, size);
        UiRender::textLine(match, cursor, y, h, UiTheme::accentText(), family, size);
        cursor += UiFont::width(match, family, size);
        UiRender::textLine(after, cursor, y, h, ink, family, size);
        cursor += UiFont::width(after, family, size);
        return cursor - x;
    }

    bool heartButton(const std::string& id, bool liked, float cx, float cy, float size, bool blocked,
                     const std::string& note, const std::string& count) {
        float x = cx - GLYPH_HIT * 0.5f;
        float y = cy - GLYPH_HIT * 0.5f;
        bool hovered = !blocked && NewUi::hit(x, y, GLYPH_HIT, GLYPH_HIT);
        float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        uint32_t ink = liked ? UiRender::mix(UiTheme::danger(), 0xFFFFFFFFu, 0.12f * lit)
                             : UiRender::mix(UiTheme::textFaint(), UiTheme::textPrimary(), lit);
        float iconSize = size * 1.15f;
        if (count.empty()) {
            SvgIcon::draw(SvgIcon::Shape::Heart, cx, cy, iconSize, ink, liked);
        } else {
            uint32_t labelRest = UiTheme::isLight() ? UiTheme::textMuted() : UiTheme::textSecondary();
            uint32_t label = liked ? ink : UiRender::mix(labelRest, UiTheme::textPrimary(), lit);
            SvgIcon::draw(SvgIcon::Shape::Heart, cx, cy, iconSize, ink, liked, badgeOf(count, iconSize), label);
        }
        if (hovered) {
            UiCursor::hand();
            std::string hint = liked ? "取消喜欢" : "喜欢";
            Page::tooltip(note.empty() ? hint : hint + " " + note, x, y, GLYPH_HIT, GLYPH_HIT);
        }
        if (!blocked && NewUi::click(x, y, GLYPH_HIT, GLYPH_HIT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    bool commentButton(const std::string& id, float cx, float cy, float size, bool blocked, const std::string& count) {
        float x = cx - GLYPH_HIT * 0.5f;
        float y = cy - GLYPH_HIT * 0.5f;
        bool hovered = !blocked && NewUi::hit(x, y, GLYPH_HIT, GLYPH_HIT);
        float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        uint32_t ink = UiRender::mix(UiTheme::textFaint(), UiTheme::textPrimary(), lit);
        float iconSize = size * 1.15f;
        if (count.empty()) {
            SvgIcon::draw(SvgIcon::Shape::Comment, cx, cy, iconSize, ink);
        } else {
            uint32_t labelRest = UiTheme::isLight() ? UiTheme::textMuted() : UiTheme::textSecondary();
            uint32_t label = UiRender::mix(labelRest, UiTheme::textPrimary(), lit);
            SvgIcon::draw(SvgIcon::Shape::Comment, cx, cy, iconSize, ink, false, badgeOf(count, iconSize), label);
        }
        if (hovered) {
            UiCursor::hand();
            Page::tooltip("评论", x, y, GLYPH_HIT, GLYPH_HIT);
        }
        if (!blocked && NewUi::click(x, y, GLYPH_HIT, GLYPH_HIT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    void badgeIcon(int shape, float cx, float cy, float size, uint32_t ink, bool filled, const std::string& count,
                   uint32_t label) {
        float iconSize = size * 1.15f;
        if (count.empty()) {
            SvgIcon::draw((SvgIcon::Shape) shape, cx, cy, iconSize, ink, filled);
        } else {
            SvgIcon::draw((SvgIcon::Shape) shape, cx, cy, iconSize, ink, filled, badgeOf(count, iconSize), label);
        }
    }

    float badgeReach(const std::string& count, float size) {
        if (count.empty()) {
            return 0.0f;
        }
        SvgIcon::Badge badge = badgeOf(count, size * 1.15f);
        return badge.left + UiFont::width(count, badge.family, badge.size);
    }

    bool badgeButton(const std::string& id, int shape, const std::string& hint, const std::string& count, float cx,
                     float cy, float size, uint32_t rest, uint32_t hover, bool blocked) {
        float x = cx - GLYPH_HIT * 0.5f;
        float y = cy - GLYPH_HIT * 0.5f;
        bool hovered = !blocked && NewUi::hit(x, y, GLYPH_HIT, GLYPH_HIT);
        float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        uint32_t ink = UiRender::mix(rest, hover, lit);
        float iconSize = size * 1.15f;
        if (count.empty()) {
            SvgIcon::draw((SvgIcon::Shape) shape, cx, cy, iconSize, ink);
        } else {
            uint32_t label = UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), lit);
            SvgIcon::draw((SvgIcon::Shape) shape, cx, cy, iconSize, ink, false, badgeOf(count, iconSize), label);
        }
        if (hovered) {
            UiCursor::hand();
            Page::tooltip(hint, x, y, GLYPH_HIT, GLYPH_HIT);
        }
        if (!blocked && NewUi::click(x, y, GLYPH_HIT, GLYPH_HIT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    bool morphButton(const std::string& id, bool playing, float cx, float cy, float size, uint32_t rest, uint32_t hover,
                     bool blocked, bool locked) {
        float x = cx - GLYPH_HIT * 0.5f;
        float y = cy - GLYPH_HIT * 0.5f;
        bool hovered = !blocked && NewUi::hit(x, y, GLYPH_HIT, GLYPH_HIT);
        float lit = UiState::motion(id + "#hover", hovered && !locked ? 1.0f : 0.0f, 20.0f);
        float t = UiState::motion(id + "#morph", playing ? 0.0f : 1.0f, 14.0f);
        if (locked) {
            float savedAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedAlpha * 0.45f;
            SvgIcon::morph(t, cx, cy, size * 1.15f, rest);
            UiRender::alphaMul = savedAlpha;
            if (hovered) {
                Page::tooltip("无版权", x, y, GLYPH_HIT, GLYPH_HIT);
            }
            return false;
        }
        SvgIcon::morph(t, cx, cy, size * 1.15f, UiRender::mix(rest, hover, lit));
        if (hovered) {
            UiCursor::hand();
            Page::tooltip(playing ? "暂停" : "播放", x, y, GLYPH_HIT, GLYPH_HIT);
        }
        if (!blocked && NewUi::click(x, y, GLYPH_HIT, GLYPH_HIT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    bool shapeButton(const std::string& id, int shape, const std::string& hint, float cx, float cy, float size,
                     uint32_t rest, uint32_t hover, bool blocked, bool filled) {
        float x = cx - GLYPH_HIT * 0.5f;
        float y = cy - GLYPH_HIT * 0.5f;
        bool hovered = !blocked && NewUi::hit(x, y, GLYPH_HIT, GLYPH_HIT);
        float lit = UiState::motion(id + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        SvgIcon::draw((SvgIcon::Shape) shape, cx, cy, size * 1.15f, UiRender::mix(rest, hover, lit), filled);
        if (hovered) {
            UiCursor::hand();
            Page::tooltip(hint, x, y, GLYPH_HIT, GLYPH_HIT);
        }
        if (!blocked && NewUi::click(x, y, GLYPH_HIT, GLYPH_HIT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    bool glyphButton(const std::string& id, int glyph, const std::string& hint, float cx, float cy, float size,
                     uint32_t rest, uint32_t hover, bool enabled, bool blocked) {
        float x = cx - GLYPH_HIT * 0.5f;
        float y = cy - GLYPH_HIT * 0.5f;
        bool hovered = !blocked && NewUi::hit(x, y, GLYPH_HIT, GLYPH_HIT);
        float lit = UiState::motion(id + "#hover", hovered && enabled ? 1.0f : 0.0f, 20.0f);
        UiWidgets::icon(Ui::glyph(glyph), cx, cy, UiRender::mix(rest, hover, lit), size);
        if (hovered) {
            Page::tooltip(hint, x, y, GLYPH_HIT, GLYPH_HIT);
        }
        if (!enabled) {
            return false;
        }
        if (hovered) {
            UiCursor::hand();
        }
        if (!blocked && NewUi::click(x, y, GLYPH_HIT, GLYPH_HIT)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    void TrackDrag::press(std::uint64_t key, int index, float y) {
        if (!NewUi::pendingClick || !NewUi::mouseDown || NewUi::clickConsumed || NewUi::touchDown()) {
            return;
        }
        owner = key;
        pressSerial = NewUi::pressSerial;
        active = false;
        from = index;
        pressY = NewUi::mouseY;
        grab = pressY - y;
    }

    bool TrackDrag::update(std::uint64_t key, int count, bool blocked) {
        if (from < 0) {
            return false;
        }
        if (pressSerial != NewUi::pressSerial) {
            *this = {};
            return false;
        }
        bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (blocked || key != owner || from >= count || escape || ImGui::GetIO().AppFocusLost ||
            !ImGui::IsMousePosValid() || (!NewUi::mouseDown && !NewUi::pendingRelease)) {
            if (escape) {
                NewUi::escapePending = false;
            }
            NewUi::cancelClick();
            *this = {};
            return false;
        }
        if (!active && NewUi::mouseDown && std::fabs(NewUi::mouseY - pressY) > DRAG_START) {
            active = true;
            NewUi::cancelClick();
        }
        if (!active && !NewUi::mouseDown) {
            *this = {};
        }
        return active;
    }

    std::optional<TrackMove> TrackDrag::draw(const TrackFrame& frame, float y, int count, bool keepVisible,
                                             const std::function<void(int, int, float)>& drawRow) {
        const auto& [x, top, width, bottom, rowH, raised, border] = frame;
        float dragY = NewUi::mouseY - grab;
        if (keepVisible) {
            dragY = std::clamp(dragY, top, std::max(top, bottom - rowH));
        }
        dragY = std::clamp(dragY, y, y + (float) (count - 1) * rowH);
        int to = std::clamp((int) std::lround((dragY - y) / rowH), 0, count - 1);
        int first = std::max(0, (int) std::floor((top - y) / rowH) - 1);
        int last = std::min(count - 1, (int) std::ceil((bottom - y) / rowH) + 1);
        for (int i = first; i <= last; i++) {
            if (i == from) {
                continue;
            }
            int slot = i;
            if (from < to && i > from && i <= to) {
                slot = i - 1;
            } else if (from > to && i >= to && i < from) {
                slot = i + 1;
            }
            drawRow(i, slot, y + (float) slot * rowH);
        }
        UiRender::roundRect(x, dragY, width, rowH, Page::CARD_RADIUS, raised);
        UiRender::outline(x, dragY, width, rowH, Page::CARD_RADIUS, border);
        drawRow(from, to, dragY);
        UiCursor::hand();
        if (NewUi::mouseDown) {
            return std::nullopt;
        }
        TrackMove move{(size_t) from, (size_t) to};
        *this = {};
        if (move.from == move.to) {
            return std::nullopt;
        }
        return move;
    }

    void card(float x, float y, float w, float rowH, int count, float top, float bottom) {
        if (count <= 0) {
            return;
        }
        Page::card(x, y, w, rowH * (float) count);
        int first = std::max(1, (int) std::floor((top - y) / rowH));
        int last = std::min(count - 1, (int) std::ceil((bottom - y) / rowH));
        for (int i = first; i <= last; i++) {
            UiRender::hLine(x + 14.0f, x + w - 14.0f, y + (float) i * rowH,
                            UiTheme::rowDivider(UiTheme::outlineSoft()));
        }
    }

    bool row(const Row& item, float x, float y, float w, float h, int index, int count, const std::string& highlight,
             bool blocked, const SongSelection::List* selection, int position) {
        size_t place = (size_t) (position < 0 ? index : position);
        if (selection) {
            blocked = selection->input(place, x, y, w, h, blocked);
        }
        bool selecting = selection && selection->active();
        float right = x + w - PAD;
        float heartX = right - 6.0f;
        bool overLink = false;
        bool hovered = !blocked && NewUi::hit(x, y, w, h);
        float lit = UiState::motion("rows#" + item.key + "#hover", hovered ? 1.0f : 0.0f, 20.0f);
        if (lit > 0.001f) {
            UiRender::roundRect(x, y, w, h, Page::CARD_RADIUS, UiTheme::overlay(Ui::round(14 * lit)),
                                Page::rowCorners(index, count));
        }
        const MusicSearch::Song* playing = Player::current();
        const std::string& playingFile = Player::activeLocalPath();
        bool active = playing != nullptr &&
                ((item.song > 0 && playing->id == item.song &&
                  (!item.local || (item.track && sameLocalPath(playingFile, item.track->file)))) ||
                 (item.voice > 0 && playing->id == item.voice) ||
                 (item.local && item.track && sameLocalPath(playingFile, item.track->file)));
        if (active) {
            float flash = playingFlash();
            if (flash > 0.001f) {
                UiRender::roundRect(x, y, w, h, Page::CARD_RADIUS, UiTheme::accentSoft(Ui::round(44 * flash)),
                                    Page::rowCorners(index, count));
            }
        }
        float iconY = y + (h - ICON) * 0.5f;
        cover(item.cover, x + PAD, iconY, ICON, item.round ? ICON * 0.5f : ICON_RADIUS, item.glyph);
        if (selection) {
            selection->mark(place, x + PAD + ICON / 2, iconY + ICON / 2, ICON);
        }
        float textX = x + PAD + ICON + PAD;
        float limit = right;
        bool play = false;
        float cy = y + h * 0.5f;
        if (!selecting && item.song > 0) {
            heart(item.key, item.song, item.title, heartX, cy, blocked);
            limit = heartX - 20.0f;
        }
        auto [missing, locked] = copyrightHint(item.local ? nullptr : item.track.get());
        bool slots = item.track || (item.song > 0 && item.remove);
        if (!item.stat.empty()) {
            float statW = UiFont::width(item.stat, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            float statX = limit - statW;
            UiRender::textLine(item.stat, statX, y, h, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_SMALL,
                               0.0f);
            if (item.statGlyph != 0) {
                UiWidgets::icon(Ui::glyph(item.statGlyph), statX - 10.0f, cy, UiTheme::textFaint(), 8.0f);
                statX -= 18.0f;
            }
            limit = statX - (slots ? 6.0f : 20.0f);
        }
        if (!selecting && item.song > 0 && item.track && !item.local) {
            float downloadX = limit - GLYPH_HIT * 0.5f;
            bool downloaded = Downloads::downloaded(item.song);
            bool saved = downloaded || LocalIndex::hasLocal(item.song);
            bool waiting = !saved && Downloads::pending(item.song);
            bool overDownload =
                    !blocked && NewUi::hit(downloadX - GLYPH_HIT * 0.5f, cy - GLYPH_HIT * 0.5f, GLYPH_HIT, GLYPH_HIT);
            if (saved) {
                UiWidgets::icon(Ui::glyph(Icon::CHECK), downloadX, cy, UiTheme::accentText(), 11.0f);
                if (overDownload) {
                    Page::tooltip(downloaded ? "已下载" : "本地已有", downloadX - GLYPH_HIT * 0.5f,
                                  cy - GLYPH_HIT * 0.5f, GLYPH_HIT, GLYPH_HIT);
                }
            } else if (waiting) {
                UiWidgets::icon(Ui::glyph(Icon::DOWNLOAD), downloadX, cy, UiTheme::accentText(), 11.0f);
                if (overDownload) {
                    Page::tooltip("下载中", downloadX - GLYPH_HIT * 0.5f, cy - GLYPH_HIT * 0.5f, GLYPH_HIT, GLYPH_HIT);
                }
            } else if (lit > 0.01f || overDownload) {
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * std::max(lit, overDownload ? 1.0f : 0.0f);
                if (locked) {
                    UiWidgets::icon(Ui::glyph(Icon::DOWNLOAD), downloadX, cy, UiTheme::textFaint(), 11.0f);
                    if (overDownload) {
                        Page::tooltip("无版权", downloadX - GLYPH_HIT * 0.5f, cy - GLYPH_HIT * 0.5f, GLYPH_HIT,
                                      GLYPH_HIT);
                    }
                } else if (glyphButton(item.key + "#download", Icon::DOWNLOAD, "下载", downloadX, cy, 12.0f,
                                       UiTheme::textFaint(), UiTheme::textPrimary(), true, blocked)) {
                    Downloads::add(*item.track);
                }
                UiRender::alphaMul = savedAlpha;
            }
            limit = downloadX - GLYPH_HIT * 0.5f - 2.0f;
        }
        if (!selecting && item.track) {
            float playX = limit - GLYPH_HIT * 0.5f;
            bool overPlay = hovered && NewUi::hit(limit - GLYPH_HIT, cy - GLYPH_HIT * 0.5f, GLYPH_HIT, GLYPH_HIT);
            if (lit > 0.01f || overPlay) {
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * (overPlay ? 1.0f : lit);
                play = glyphButton(item.key + "#play", Icon::PLAY, locked ? "无版权" : "播放", playX, cy, 12.0f,
                                   UiTheme::textFaint(), UiTheme::textPrimary(), !locked, blocked);
                UiRender::alphaMul = savedAlpha;
            }
            limit = playX - GLYPH_HIT * 0.5f - 2.0f;
        }
        if (!selecting && item.song > 0 && item.remove) {
            float removeX = limit - GLYPH_HIT * 0.5f;
            bool overRemove =
                    !blocked && NewUi::hit(removeX - GLYPH_HIT * 0.5f, cy - GLYPH_HIT * 0.5f, GLYPH_HIT, GLYPH_HIT);
            if (lit > 0.01f || overRemove) {
                float savedAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedAlpha * std::max(lit, overRemove ? 1.0f : 0.0f);
                if (glyphButton(item.key + "#remove", Icon::TRASH, "删除", removeX, cy, 12.0f, UiTheme::textFaint(),
                                UiTheme::danger(), true, blocked)) {
                    item.remove(removeX, cy + GLYPH_HIT * 0.5f);
                }
                UiRender::alphaMul = savedAlpha;
            }
            limit = removeX - GLYPH_HIT * 0.5f - 2.0f;
        }
        if (slots && !selecting) {
            limit -= 14.0f;
        }
        int lines = 1 + (item.detail.empty() && item.extra.empty() ? 0 : 1) + (item.lyric.empty() ? 0 : 1);
        float blockH = 20.0f + (float) (lines - 1) * 20.0f;
        float titleY = y + (h - blockH) * 0.5f;
        const std::string lockLabel = "无版权";
        float lockW = missing ? UiFont::width(lockLabel, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 20.0f : 0.0f;
        float vipW = item.track && !item.local ? vipSpace(*item.track, missing, limit - textX) : 0.0f;
        float tagW =
                item.badge.empty() ? 0.0f : UiFont::width(item.badge, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 12.0f;
        float badgeReserve =
                tagW > 0.0f && limit - textX >= MIN_TITLE + lockW + vipW + TAG_GAP + tagW ? TAG_GAP + tagW : 0.0f;
        float textLimit = limit - vipW - badgeReserve;
        uint32_t titleInk = locked ? UiTheme::textFaint() : active ? UiTheme::accentText() : UiTheme::textPrimary();
        bool titleTruncated = false;
        float titleW = marked(item.title, highlight, textX, titleY, 20.0f, textLimit - textX - lockW,
                              UiWidgets::TEXT_BODY, titleInk, UiFont::MEDIUM, false, &titleTruncated);
        if (titleTruncated && titleW > 0.0f && !blocked && NewUi::hit(textX, titleY, titleW, 20.0f)) {
            Page::tooltip(item.title, textX, titleY, titleW, 20.0f);
        }
        float tagX = textX + titleW + TAG_GAP;
        if (missing && tagX + lockW - TAG_GAP <= textLimit + 0.5f) {
            tagX += Page::tag(lockLabel, tagX, titleY + 10.0f - Page::ROW_H * 0.5f, UiTheme::surfaceRaised(),
                              UiTheme::textFaint()) +
                    TAG_GAP;
        }
        if (!item.note.empty() && tagX + 12.0f < textLimit) {
            std::string note = UiFont::fitEnd(item.note, UiFont::MEDIUM, UiWidgets::TEXT_BODY, textLimit - tagX);
            if (!note.empty() && note != "…") {
                UiRender::textLine(note, tagX, titleY, 20.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                                   UiWidgets::TEXT_BODY, 0.0f);
                float noteW = UiFont::width(note, UiFont::MEDIUM, UiWidgets::TEXT_BODY);
                truncatedTooltip(item.note, note, tagX, titleY, noteW, 20.0f, blocked);
                tagX += noteW + TAG_GAP;
            }
        }
        if (vipW > 0.0f) {
            crown(tagX, titleY + 10.0f);
            tagX += vipW;
        }
        if (tagW > 0.0f && tagX + tagW <= limit + 0.5f) {
            tagX = std::min(tagX, limit - tagW);
            float tagY = titleY + 10.0f - Page::ROW_H * 0.5f;
            bool overTag = item.mvLink > 0 && !blocked && NewUi::hit(tagX, titleY + 1.0f, tagW, 18.0f);
            float tagLit = UiState::motion("rows#" + item.key + "#tag", overTag ? 1.0f : 0.0f, 20.0f);
            uint32_t fill = item.accent ? UiTheme::accentSoft(40 + Ui::round(30 * tagLit)) : UiTheme::surfaceRaised();
            uint32_t ink = item.accent ? UiTheme::accentText() : UiTheme::textSecondary();
            Page::tag(item.badge, tagX, tagY, fill, ink);
            if (overTag) {
                overLink = true;
                UiCursor::hand();
                Page::tooltip("播放 MV", tagX, titleY + 1.0f, tagW, 18.0f);
                if (NewUi::click(tagX, titleY + 1.0f, tagW, 18.0f)) {
                    UiSound::request(UiSound::TICK);
                    MainWindow::showMv(item.mvLink);
                }
            }
        }
        float lineY = titleY + 21.0f;
        if (!item.detail.empty() || !item.extra.empty()) {
            float cursor = textX;
            bool linked = !item.artistNames.empty() &&
                    std::any_of(item.artistIds.begin(), item.artistIds.end(), [](std::int64_t id) { return id > 0; });
            if (linked) {
                for (size_t i = 0; i < item.artistNames.size() && cursor < limit; i++) {
                    if (i > 0) {
                        cursor += marked(" / ", std::string(), cursor, lineY, 18.0f, limit - cursor,
                                         UiWidgets::TEXT_SMALL, lead(), UiFont::MEDIUM);
                    }
                    std::int64_t artist = i < item.artistIds.size() ? item.artistIds[i] : 0;
                    float nameW = std::min(UiFont::width(item.artistNames[i], UiFont::MEDIUM, UiWidgets::TEXT_SMALL),
                                           std::max(0.0f, limit - cursor));
                    bool over = artist > 0 && !blocked && NewUi::hit(cursor, lineY, nameW, 18.0f);
                    cursor += marked(item.artistNames[i], highlight, cursor, lineY, 18.0f, limit - cursor,
                                     UiWidgets::TEXT_SMALL, over ? UiTheme::textPrimary() : lead(), UiFont::MEDIUM);
                    if (over) {
                        overLink = true;
                        UiCursor::hand();
                        if (NewUi::click(cursor - nameW, lineY, nameW, 18.0f)) {
                            UiSound::request(UiSound::TICK);
                            MainWindow::showArtist(artist);
                        }
                    }
                }
            } else if (!item.detail.empty()) {
                cursor += marked(item.detail, highlight, cursor, lineY, 18.0f, limit - cursor, UiWidgets::TEXT_SMALL,
                                 lead(), UiFont::MEDIUM);
            }
            if (!item.extra.empty() && cursor < limit) {
                if (cursor > textX) {
                    cursor += UiFont::width(" ", UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                }
                float extraW = std::min(UiFont::width(item.extra, UiFont::MEDIUM, UiWidgets::TEXT_SMALL),
                                        std::max(0.0f, limit - cursor));
                bool over = item.albumLink > 0 && !blocked && NewUi::hit(cursor, lineY, extraW, 18.0f);
                marked(item.extra, highlight, cursor, lineY, 18.0f, limit - cursor, UiWidgets::TEXT_SMALL,
                       over ? UiTheme::textPrimary() : UiTheme::textMuted(), UiFont::MEDIUM);
                if (over) {
                    overLink = true;
                    UiCursor::hand();
                    if (NewUi::click(cursor, lineY, extraW, 18.0f)) {
                        UiSound::request(UiSound::TICK);
                        MainWindow::showAlbum(item.albumLink);
                    }
                }
            }
            lineY += 20.0f;
        }
        if (!item.lyric.empty()) {
            marked(item.lyric, highlight, textX, lineY, 18.0f, limit - textX, UiWidgets::TEXT_SMALL,
                   UiTheme::textFaint(), UiFont::MEDIUM);
        }
        if (!blocked && NewUi::rightClick && NewUi::hit(x, y, w, h) && (item.track || item.playlist > 0)) {
            NewUi::rightClick = false;
            if (item.track) {
                MusicMenus::song(*item.track, item.source, NewUi::mouseX, NewUi::mouseY);
            } else {
                MusicMenus::playlist(item.playlist, item.title, item.detail, NewUi::mouseX, NewUi::mouseY);
            }
        }
        if (item.track) {
            if (!locked && !play && !blocked && !overLink && NewUi::click(x, y, w, h)) {
                static std::string lastTrack;
                static double lastTrackClick = -10.0;
                double now = ImGui::GetTime();
                bool twice = item.key == lastTrack && now - lastTrackClick < 0.35;
                lastTrack = twice ? std::string() : item.key;
                lastTrackClick = now;
                UiSound::request(UiSound::TICK);
                return twice;
            }
            return play;
        }
        if (!blocked && !overLink && NewUi::click(x, y, w, h)) {
            UiSound::request(UiSound::TICK);
            if (item.voice > 0) {
                static std::string lastVoice;
                static double lastClick = -10.0;
                double now = ImGui::GetTime();
                bool twice = item.key == lastVoice && now - lastClick < 0.35;
                lastVoice = twice ? std::string() : item.key;
                lastClick = now;
                return twice;
            }
            return true;
        }
        return false;
    }

    int list(const std::vector<Row>& items, float x, float y, float w, float h, float top, float bottom,
             const std::string& highlight, bool blocked, const SongSelection::List* selection) {
        int count = (int) items.size();
        card(x, y, w, h, count, top, bottom);
        int clicked = -1;
        for (int i = 0; i < count; i++) {
            float rowY = y + (float) i * h;
            if (rowY + h < top || rowY > bottom) {
                continue;
            }
            if (row(items[(size_t) i], x, rowY, w, h, i, count, highlight, blocked, selection)) {
                clicked = i;
            }
        }
        return clicked;
    }

    void open(const Row& item) {
        if (item.playlist > 0) {
            MainWindow::showPlaylist(item.playlist);
        } else if (item.mv > 0) {
            MainWindow::showMv(item.mv);
        } else if (item.album > 0) {
            MainWindow::showAlbum(item.album);
        } else if (item.artist > 0) {
            MainWindow::showArtist(item.artist);
        } else if (item.user > 0) {
            MainWindow::showUser(item.user);
        } else if (item.radio > 0) {
            MainWindow::showRadio(item.radio);
        }
    }

    bool linked(const std::vector<std::int64_t>& ids) {
        return std::any_of(ids.begin(), ids.end(), [](std::int64_t id) { return id > 0; });
    }

    bool textLink(const std::string& id, const std::string& text, float x, float y, float h, float room, float size,
                  uint32_t ink, uint32_t hover, bool blocked, int family) {
        std::string shown = UiFont::fitEnd(text, family, size, std::max(0.0f, room));
        float w = UiFont::width(shown, family, size);
        bool over = !blocked && NewUi::hit(x, y, w, h);
        float lit = UiState::motion(id + "#link", over ? 1.0f : 0.0f, 20.0f);
        UiRender::textLine(shown, x, y, h, UiRender::mix(ink, hover, lit), family, size);
        if (!over) {
            return false;
        }
        UiCursor::hand();
        if (NewUi::click(x, y, w, h)) {
            UiSound::request(UiSound::TICK);
            return true;
        }
        return false;
    }

    bool artistLinks(const std::string& id, const std::vector<std::string>& names, const std::vector<std::int64_t>& ids,
                     float x, float y, float h, float room, float size, uint32_t ink, uint32_t hover, bool blocked) {
        bool clicked = false;
        float cursor = x;
        float limit = x + room;
        float gapW = UiFont::width(" / ", UiFont::MEDIUM, size);
        for (size_t i = 0; i < names.size() && cursor < limit; i++) {
            if (i > 0) {
                UiRender::textLine(" / ", cursor, y, h, ink, UiFont::MEDIUM, size);
                cursor += gapW;
            }
            std::int64_t artist = i < ids.size() ? ids[i] : 0;
            std::string shown = UiFont::fitEnd(names[i], UiFont::MEDIUM, size, std::max(0.0f, limit - cursor));
            if (artist > 0) {
                if (textLink(id + "#" + std::to_string(i), shown, cursor, y, h, limit - cursor, size, ink, hover,
                             blocked, UiFont::MEDIUM)) {
                    MainWindow::showArtist(artist);
                    clicked = true;
                }
            } else {
                UiSelection::textLine(shown, cursor, y, h, ink, UiFont::MEDIUM, size);
            }
            cursor += UiFont::width(shown, UiFont::MEDIUM, size);
        }
        return clicked;
    }

    void songs(const std::string& id, const std::vector<MusicSearch::Song>& tracks, float x, float y, float w,
               float top, float bottom, bool blocked) {
        SongSelection::List selection(id, tracks);
        int count = (int) tracks.size();
        card(x, y, w, ROW_H, count, top, bottom);
        int first = std::max(0, (int) std::floor((top - y) / ROW_H));
        int last = std::min(count - 1, (int) std::ceil((bottom - y) / ROW_H));
        for (int i = first; i <= last; i++) {
            Row item = songRow(tracks[(size_t) i]);
            item.key = id + "#" + item.key;
            if (row(item, x, y + (float) i * ROW_H, w, ROW_H, i, count, std::string(), blocked, &selection)) {
                Player::play(tracks, (size_t) i);
            }
        }
        for (int i = std::max(0, first - 8); i <= std::min(count - 1, last + 8); i++) {
            if (i < first || i > last) {
                prefetch(tracks[(size_t) i].cover);
            }
        }
    }

    bool isPlaying(const MusicSearch::Song& song, bool local) {
        const MusicSearch::Song* playing = Player::current();
        if (playing == nullptr) {
            return false;
        }
        if (local) {
            return sameLocalPath(Player::activeLocalPath(), song.file);
        }
        return song.id > 0 && playing->id == song.id;
    }

    int playingIndex(const std::vector<MusicSearch::Song>& tracks, bool local) {
        for (size_t i = 0; i < tracks.size(); i++) {
            if (isPlaying(tracks[i], local)) {
                return (int) i;
            }
        }
        return -1;
    }

    void flashPlaying() {
        flashAt = ImGui::GetTime();
        UiState::keepAnimating();
    }

    float playingFlash() {
        double elapsed = ImGui::GetTime() - flashAt;
        if (elapsed < 0.0 || elapsed >= FLASH_HOLD + FLASH_FADE) {
            return 0.0f;
        }
        UiState::keepAnimating();
        if (elapsed < FLASH_HOLD) {
            return 1.0f;
        }
        return 1.0f - (float) ((elapsed - FLASH_HOLD) / FLASH_FADE);
    }

    Locate prepareLocate(const std::string& id, float right, float bottom, bool visible, bool busy, bool blocked) {
        Locate button;
        button.id = id;
        button.size = LOCATE_SIZE;
        button.x = right - LOCATE_SIZE - LOCATE_MARGIN;
        auto surface = id == "queue#locate" ? SongSelection::Surface::Queue : SongSelection::Surface::Page;
        button.y = bottom - LOCATE_SIZE - LOCATE_MARGIN - (SongSelection::active(surface) ? SongSelection::SPACE : 0);
        button.visible = visible;
        button.busy = busy;
        button.hovered = visible && !blocked && inLocateCircle(button);
        return button;
    }

    bool drawLocate(const Locate& button, bool blocked) {
        float shown = UiState::motionFrom(button.id + "#show", button.visible ? 1.0f : 0.0f, 18.0f, 0.0f);
        if (shown < 0.005f) {
            return false;
        }
        bool active = button.visible && !blocked && inLocateCircle(button);
        float hover = UiState::motion(button.id + "#hover", active ? 1.0f : 0.0f, 20.0f);
        float savedAlpha = UiRender::alphaMul;
        UiRender::alphaMul = savedAlpha * shown;
        float r = button.size * 0.5f;
        float cx = button.x + r;
        float cy = button.y + r;
        UiRender::shadow(button.x, button.y, button.size, button.size, r, 14.0f, 4.0f,
                         UiRender::color(0, 0, 0, UiTheme::isLight() ? 42 : 90));
        UiWidgets::overlayPanel(button.x, button.y, button.size, button.size, r, UiTheme::menu(), 0xF,
                                ThemePaintSpec::MENU);
        if (hover > 0.001f) {
            UiRender::roundRect(button.x, button.y, button.size, button.size, r,
                                UiTheme::overlay(Ui::round(22 * hover)));
        }
        if (button.busy) {
            Page::spinner(cx, cy, 7.5f, UiTheme::accent());
        } else {
            UiWidgets::icon(Ui::glyph(Icon::LOCATE), cx, cy,
                            UiRender::mix(UiTheme::textSecondary(), UiTheme::textPrimary(), hover), 17.0f);
        }
        UiRender::alphaMul = savedAlpha;
        if (active) {
            UiCursor::hand();
            Page::tooltip(button.busy ? "正在定位当前播放" : "定位到当前播放", button.x, button.y, button.size,
                          button.size);
            if (NewUi::click(button.x, button.y, button.size, button.size)) {
                UiSound::request(UiSound::TICK);
                UiState::keepAnimating();
                return true;
            }
        }
        return false;
    }

    float locateTarget(float listOffset, int index, float rowH, float viewH, float maxScroll) {
        float rowOffset = listOffset + (float) index * rowH;
        return std::clamp(rowOffset - (viewH - rowH) * 0.5f, 0.0f, std::max(0.0f, maxScroll));
    }
}
