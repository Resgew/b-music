#pragma once

#include "app/music/MusicSearch.h"

#include <cstddef>
#include <functional>
#include <span>

namespace SongRights {

    constexpr std::size_t BATCH = 100;

    void setUnblock(bool enabled);
    bool unblock();
    void poll();
    bool missing(const MusicSearch::Song& song);
    bool pending(const MusicSearch::Song& song);
    bool pending(std::span<const MusicSearch::Song> songs);
    void whenReady(const MusicSearch::Song& song, std::function<void()> action);
    void whenReady(std::span<const MusicSearch::Song> songs, std::function<void()> action);
}
