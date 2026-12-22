#pragma once

#include "app/music/MusicSearch.h"

#include <functional>
#include <string>
#include <vector>

namespace SongSelection {
    constexpr std::int64_t QUEUE = -4;
    constexpr std::int64_t DOWNLOADS = -5;
    constexpr float SPACE = 64.0f;

    enum class Surface { Page, Queue, Recognition };
    using Getter = std::function<const MusicSearch::Song&(size_t)>;

    using Resource = std::function<std::uint64_t(size_t)>;

    struct List {
        std::string key;
        size_t count;
        Getter get;
        std::int64_t source;
        Surface surface;
        Resource resource;

        List(std::string key, size_t count, Getter get, std::int64_t source = 0,
             Surface surface = Surface::Page, bool enabled = true, Resource resource = {});
        List(std::string key, const std::vector<MusicSearch::Song>& songs, std::int64_t source = 0);
        bool active() const;
        bool input(size_t index, float x, float y, float w, float h, bool blocked) const;
        void mark(size_t index, float cx, float cy, float size) const;

    private:
        void bind() const;
    };

    bool active(Surface surface = Surface::Page);
    bool modified();
    void entry(const std::string& id, float x, float y, bool blocked, float h = 28.0f);
    void queueEntry(float right, float y, float h, bool blocked);
    void toggle(Surface surface);
    void toolbar(Surface surface, float x, float bottom, float width, bool blocked);
    bool escape();
    bool loading(bool more, bool failed);
}
