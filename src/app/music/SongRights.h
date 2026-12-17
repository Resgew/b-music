#pragma once

#include "app/music/MusicSearch.h"

#include <functional>
#include <span>

namespace SongRights {

    void poll();
    bool pending(const MusicSearch::Song& song);
    bool pending(std::span<const MusicSearch::Song> songs);
    void whenReady(std::function<void()> action);
}
