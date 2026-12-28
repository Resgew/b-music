#pragma once

#include "app/music/MusicSearch.h"
#include "app/player/MediaSession.h"

#include <cstdint>
#include <string>
#include <vector>

namespace MvPlayer {

    enum class State { Idle, Loading, Playing, Paused, Ended, Failed };

    struct Info {
        std::int64_t artistId = 0;
        std::string cover;
        std::int64_t plays = 0;
        std::string published;
        std::string desc;
        int comments = 0;
        int subscribers = 0;
        bool subscribed = false;
        bool loaded = false;
    };

    void open(std::int64_t id, double startAt = 0.0);
    void close();
    void poll();
    bool active();

    bool willPause();
    void toggle();
    void seek(double seconds);
    std::uint64_t seeks();
    double speed();
    void setSpeed(double value);
    void setResolution(int resolution);

    State state();
    bool waiting();
    double position();
    double duration();
    float buffered();
    std::int64_t id();
    const std::string& title();
    const std::string& artist();
    const std::vector<int>& resolutions();
    int resolution();
    bool takeFrame(MediaSession::Frame& frame);
    const Info& info();
    const std::vector<MusicSearch::Mv>& related();
    void subscribe(bool on);
}
