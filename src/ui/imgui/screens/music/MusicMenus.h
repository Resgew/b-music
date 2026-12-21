#pragma once

#include "app/music/MusicSearch.h"
#include "app/music/Share.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

class ActionMenuItem;

namespace MusicMenus {

    constexpr std::int64_t CLOUD = -2;
    constexpr std::int64_t LOCAL = -3;

    void song(const MusicSearch::Song& song, std::int64_t playlist, float x, float y);
    void playlist(std::int64_t id, const std::string& name, const std::string& creator, float x, float y);
    void shareSong(const MusicSearch::Song& song, float x, float y);
    void share(Share::Kind kind, std::int64_t id, const std::string& name, const std::string& detail,
               const std::string& cover, float x, float y);
    std::shared_ptr<ActionMenuItem> coverItem(const std::string& text, const std::string& cover, int fallback,
                                              std::function<void()> action);
    std::function<void(float x, float y)> playlistOpener(std::int64_t id, const std::string& name,
                                                         const std::string& creator);
}
