#pragma once

#include <memory>
#include <string_view>

struct Pixels;
namespace MusicSearch {
    struct Song;
}

namespace MediaControls {

    enum class Command { Play, Pause, Toggle, Stop, Next, Previous, Seek, Rate, Volume };

    struct Playback {
        const MusicSearch::Song* song = nullptr;
        bool video = false;
        bool playing = false;
        std::string_view title;
        std::string_view cover;

        bool loaded() const { return video || song != nullptr; }
    };

    Playback playback();
    void dispatch(Command command, double value = 0.0);
    std::shared_ptr<const Pixels> artwork();
    bool artworkPending();

    void start(void* window);
    void poll();
    void stop();
    void noteKey();
}
