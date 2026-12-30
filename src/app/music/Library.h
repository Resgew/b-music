#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Library {

    struct Playlist {
        std::int64_t id = 0;
        std::string name;
        std::string cover;
    };

    const std::vector<Playlist>& created();
    const std::vector<Playlist>& subscribed();
    std::int64_t liked();
    bool likes(std::int64_t song);
    std::int64_t sample();
    void likeMany(const std::vector<std::int64_t>& songs, bool on);
    void like(std::int64_t song, bool on, const std::string& name = std::string());
    bool owns(std::int64_t playlist);
    bool subscribes(std::int64_t playlist);
    void subscribe(const Playlist& playlist, bool on);
    void refresh();
    void create(const std::string& name, bool secret, std::function<void(std::int64_t, const std::string&)> done);
    void move(size_t from, size_t to);
    void clear();
}
