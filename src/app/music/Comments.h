#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Comments {

    enum class Kind { Song, Playlist, Album, Event, Mv };
    enum class Sort { Recommended, Hot, Latest };

    constexpr int MAX_LENGTH = 140;

    struct Comment {
        std::int64_t id = 0;
        std::int64_t userId = 0;
        std::string nickname;
        std::string avatar;
        std::string content;
        std::string when;
        std::int64_t time = 0;
        std::string location;
        std::int64_t likes = 0;
        bool liked = false;
        int replies = 0;
        std::string replyTo;
        std::int64_t target = 0;
        std::string thread;
    };

    struct Floor {
        std::vector<Comment> items;
        int total = 0;
        std::int64_t cursor = -1;
        bool open = false;
        bool more = true;
        bool loading = false;
        std::string problem;
    };

    struct Thread {
        std::vector<Comment> items;
        int total = 0;
        int page = 0;
        int revision = 0;
        Sort sort = Sort::Recommended;
        std::string cursor;
        bool more = true;
        bool loading = false;
        bool posting = false;
        std::string problem;
        std::unordered_map<std::int64_t, Floor> floors;
    };

    const Thread& thread(Kind kind, std::int64_t id);
    void more(Kind kind, std::int64_t id);
    void setSort(Kind kind, std::int64_t id, Sort sort);
    void toggleFloor(Kind kind, std::int64_t id, std::int64_t parent);
    void moreFloor(Kind kind, std::int64_t id, std::int64_t parent);
    void like(Kind kind, std::int64_t id, std::int64_t comment, bool on);
    void remove(Kind kind, std::int64_t id, std::int64_t comment, std::int64_t parent);
    void post(Kind kind, std::int64_t id, const std::string& content, std::int64_t replyTo, std::int64_t parent,
              std::function<void(bool)> done);
    std::string emoticons(const std::string& text);
    const std::vector<std::pair<std::string, std::string>>& emoticonCodes();
    std::string countLabel(Kind kind, std::int64_t id);
    void bind(Kind kind, std::int64_t id, const std::string& thread);
    void reset(Kind kind, std::int64_t id);
    void clear();
}
