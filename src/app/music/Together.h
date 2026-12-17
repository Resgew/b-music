#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Together {

    enum class Stage { Idle, Starting, Joining, Waiting, Live };

    struct Member {
        std::int64_t id = 0;
        std::string nickname;
        std::string avatar;
    };

    struct Friend {
        Member user;
        bool online = false;
        std::string reason;
        bool inviting = false;
        bool invited = false;
    };

    struct Friends {
        std::vector<Friend> items;
        bool loading = false;
        bool loaded = false;
        std::string problem;
    };

    struct Room {
        Stage stage = Stage::Idle;
        bool host = false;
        std::string id;
        Member partner;
        std::string problem;
        bool linked = false;
    };

    const Room& room();
    bool active();
    void syncLocalPause();
    std::string link();
    void create();
    void join(const std::string& text);
    bool recognizes(const std::string& text);
    void leave();
    const Friends& friends();
    void loadFriends();
    void invite(std::int64_t user);
    void tick();
    void clear();
    void shutdown();
}
