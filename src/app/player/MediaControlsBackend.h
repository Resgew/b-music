#pragma once

#include "app/music/CoverCache.h"

#include <cstdint>
#include <string>
#include <vector>

namespace MediaControls {

    enum class Command { Play, Pause, Toggle, Stop, Next, Previous, Seek, Rate, Volume };
    enum class Status { Stopped, Playing, Paused, Changing };

    struct Track {
        std::int64_t id = 0;
        std::string title;
        std::string artist;
        std::vector<std::string> artists;
        std::string album;
        std::shared_ptr<const CoverCache::Image> cover;
        double duration = 0.0;
    };

    struct Timeline {
        Status status = Status::Stopped;
        double position = 0.0;
        double duration = 0.0;
        double rate = 1.0;
    };

    void post(Command command, double value = 0.0);
    double position();
    double volume();
    const Track& shownTrack();
    const Timeline& shownTimeline();

    namespace Backend {
        bool open(void* window);
        void track(const Track& track);
        void timeline(const Timeline& timeline, bool seeked);
        void progress(const Timeline& timeline);
        void pump();
        void close();
    }
}
