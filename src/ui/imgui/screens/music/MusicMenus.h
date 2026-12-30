#pragma once

#include "app/music/MusicSearch.h"
#include "app/music/Share.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class ActionMenuItem;

namespace MusicMenus {

    constexpr std::int64_t CLOUD = -2;
    constexpr std::int64_t LOCAL = -3;

    struct Batch {
        std::vector<MusicSearch::Song> songs;
        std::vector<std::int64_t> ids;
        std::vector<size_t> slots;
        std::vector<std::int64_t> cloudIds;
        std::vector<std::uint64_t> tasks;
        std::int64_t source = 0;
        std::uint64_t revision = 0;
    };

    enum class Operation { Play, Next, Collect, Download, More, Context };
    void batch(std::shared_ptr<const Batch> batch, Operation action, float x, float y, float width);
    void song(const MusicSearch::Song& song, std::int64_t playlist, float x, float y);
    void collect(std::int64_t song, float x, float y);
    void collectAbove(std::int64_t song, float right, float bottom);
    void playlist(std::int64_t id, const std::string& name, const std::string& creator, float x, float y);
    void shareSong(const MusicSearch::Song& song, float x, float y);
    void share(Share::Kind kind, std::int64_t id, const std::string& name, const std::string& detail,
               const std::string& cover, float x, float y);
    std::shared_ptr<ActionMenuItem> coverItem(const std::string& text, const std::string& cover, int fallback,
                                              std::function<void()> action);
    std::function<void(float x, float y)> playlistOpener(std::int64_t id, const std::string& name,
                                                         const std::string& creator);
}
