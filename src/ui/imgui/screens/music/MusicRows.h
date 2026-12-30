#pragma once

#include <cstdint>
#include "ui/imgui/panel/Icon.h"
#include "ui/imgui/panel/UiTheme.h"
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace MusicSearch {
    struct Song;
}

namespace SongSelection { struct List; }

namespace MusicRows {

    constexpr float ROW_H = 56.0f;
    constexpr float LYRIC_ROW_H = 76.0f;
    constexpr float GLYPH_HIT = 24.0f;
    constexpr float LOCATE_SIZE = 38.0f;
    constexpr float LOCATE_MARGIN = 16.0f;

    struct TrackFrame {
        float x;
        float top;
        float width;
        float bottom;
        float rowH;
        uint32_t raised = UiTheme::surfaceRaised();
        uint32_t border = UiTheme::border(UiTheme::outlineSoft());
    };

    struct TrackMove {
        size_t from;
        size_t to;
    };

    struct TrackDrag {
        std::uint64_t owner = 0;
        long long pressSerial = 0;
        int from = -1;
        float pressY = 0.0f;
        float grab = 0.0f;
        bool active = false;

        void press(std::uint64_t key, int index, float y);
        bool update(std::uint64_t key, int count, bool blocked);
        std::optional<TrackMove> draw(const TrackFrame& frame, float y, int count, bool keepVisible,
                                      const std::function<void(int source, int place, float rowY)>& drawRow);
    };

    struct Locate {
        std::string id;
        float x = 0.0f;
        float y = 0.0f;
        float size = LOCATE_SIZE;
        bool visible = false;
        bool busy = false;
        bool hovered = false;
    };

    struct Row {
        std::string key;
        std::string cover;
        bool round = false;
        int glyph = Icon::MUSIC;
        std::string title;
        std::string note;
        std::string badge;
        bool accent = false;
        std::string detail;
        std::string extra;
        std::string lyric;
        std::string stat;
        int statGlyph = 0;
        std::int64_t song = 0;
        std::int64_t playlist = 0;
        std::int64_t mv = 0;
        std::int64_t album = 0;
        std::int64_t artist = 0;
        std::int64_t user = 0;
        std::int64_t radio = 0;
        std::int64_t voice = 0;
        std::vector<std::int64_t> artistIds;
        std::vector<std::string> artistNames;
        std::int64_t albumLink = 0;
        std::int64_t mvLink = 0;
        std::shared_ptr<MusicSearch::Song> track;
        bool local = false;
        std::int64_t source = 0;
        std::function<void(float x, float y)> remove;
    };

    struct CoverBox {
        float x = 0.0f;
        float y = 0.0f;
        float size = 0.0f;
    };

    struct CopyrightHint {
        bool missing = false;
        bool locked = false;
    };

    CopyrightHint copyrightHint(const MusicSearch::Song* song);
    std::string songTitle(const std::string& name, bool missing);
    std::string songTitle(const std::string& name, bool missing, int font, float size, float width);
    void truncatedTooltip(const std::string& full, const std::string& shown, float x, float y, float w, float h,
                          bool blocked = false);
    float queueTitle(const MusicSearch::Song& song, bool missing, float x, float y, float h, float room, int font,
                     uint32_t ink, bool blocked = false);
    std::string clock(std::int64_t ms);
    std::string amount(std::int64_t value);
    std::string day(std::int64_t ms);
    std::string moment(std::int64_t ms);
    std::string joined(std::initializer_list<std::string> parts);
    std::string counted(int value, const char* unit);
    Row songRow(const MusicSearch::Song& song);
    Row songRow(const MusicSearch::Song& song, std::int64_t source);

    CoverBox cover(const std::string& url, float x, float y, float size, float radius, int glyph);
    void prefetch(const std::string& url);
    void vipMark(float x, float centerY, bool light);
    uint32_t coverTint(const std::string& url, float size);
    float marked(const std::string& text, const std::string& highlight, float x, float y, float h, float room,
                 float size, uint32_t ink, int family, bool selectable = false, bool* truncated = nullptr);
    bool heartButton(const std::string& id, bool liked, float cx, float cy, float size, bool blocked,
                     const std::string& note = std::string(), const std::string& count = std::string());
    bool commentButton(const std::string& id, float cx, float cy, float size, bool blocked, const std::string& count);
    void badgeIcon(int shape, float cx, float cy, float size, uint32_t ink, bool filled, const std::string& count,
                   uint32_t label);
    float badgeReach(const std::string& count, float size);
    bool badgeButton(const std::string& id, int shape, const std::string& hint, const std::string& count, float cx,
                     float cy, float size, uint32_t rest, uint32_t hover, bool blocked);
    bool morphButton(const std::string& id, bool playing, float cx, float cy, float size, uint32_t rest, uint32_t hover,
                     bool blocked, bool locked = false);
    bool shapeButton(const std::string& id, int shape, const std::string& hint, float cx, float cy, float size,
                     uint32_t rest, uint32_t hover, bool blocked, bool filled = false);
    bool glyphButton(const std::string& id, int glyph, const std::string& hint, float cx, float cy, float size,
                     uint32_t rest, uint32_t hover, bool enabled, bool blocked);
    void card(float x, float y, float w, float rowH, int count, float top, float bottom);
    bool row(const Row& item, float x, float y, float w, float h, int index, int count, const std::string& highlight,
             bool blocked, const SongSelection::List* selection = nullptr, int position = -1);
    int list(const std::vector<Row>& items, float x, float y, float w, float h, float top, float bottom,
             const std::string& highlight, bool blocked, const SongSelection::List* selection = nullptr);
    void open(const Row& item);
    bool textLink(const std::string& id, const std::string& text, float x, float y, float h, float room, float size,
                  uint32_t ink, uint32_t hover, bool blocked, int family = 0);
    bool artistLinks(const std::string& id, const std::vector<std::string>& names, const std::vector<std::int64_t>& ids,
                     float x, float y, float h, float room, float size, uint32_t ink, uint32_t hover, bool blocked);
    bool linked(const std::vector<std::int64_t>& ids);
    void songs(const std::string& id, const std::vector<MusicSearch::Song>& tracks, float x, float y, float w,
               float top, float bottom, bool blocked);
    bool isPlaying(const MusicSearch::Song& song, bool local = false);
    int playingIndex(const std::vector<MusicSearch::Song>& tracks, bool local = false);
    void flashPlaying();
    float playingFlash();
    Locate prepareLocate(const std::string& id, float right, float bottom, bool visible, bool busy = false,
                         bool blocked = false);
    bool drawLocate(const Locate& button, bool blocked = false);
    float locateTarget(float listOffset, int index, float rowH, float viewH, float maxScroll);
}
