#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Shelf {

    struct Played {
        MusicSearch::Song song;
        std::int64_t playedAt = 0;
    };

    struct Recent {
        std::vector<Played> items;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Stored {
        MusicSearch::Song song;
        std::string fileName;
        std::int64_t size = 0;
        std::int64_t bitrate = 0;
        std::int64_t added = 0;
        std::int64_t cloudId = 0;
    };

    struct Cloud {
        std::vector<Stored> items;
        int count = 0;
        std::int64_t used = 0;
        std::int64_t capacity = 0;
        int offset = 0;
        int uploading = 0;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    template <class T>
    struct Paged {
        std::vector<T> items;
        int total = 0;
        int offset = 0;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    const Paged<MusicSearch::Album>& albums();
    void moreAlbums();
    const Paged<MusicSearch::Artist>& artists();
    void moreArtists();
    const Paged<MusicSearch::Mv>& mvs();
    void moreMvs();
    void refreshCollection();

    const Recent& recent();
    void refreshRecent();
    const Cloud& cloud();
    void moreCloud();
    void refreshCloud();
    void upload(const std::vector<std::filesystem::path>& files);
    void removeMany(const std::vector<std::int64_t>& ids);
    void remove(std::int64_t cloudId);
    void match(std::int64_t cloudId, std::int64_t target, std::function<void(bool)> done);
    void clear();
}
