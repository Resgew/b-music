#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace LocalMusic {

    enum class DropStatus { Playable, Unplayable, Unknown };

    struct Folder {
        std::string key;
        std::string label;
        bool checked = true;
        bool custom = false;
    };

    void poll();
    void stop();
    bool hasAudioExtension(const std::filesystem::path& path);
    const char* dropRestriction();
    DropStatus checkDrop(const std::filesystem::path& path);
    void dropFiles(std::vector<std::filesystem::path> files);
    bool dropping();
    void cancelDrops();
    void refresh();
    bool scanning();
    bool scanned();
    int found();
    int revision();
    const std::vector<MusicSearch::Song>& songs();
    const std::vector<std::int64_t>& sizes();
    std::vector<Folder> folders();
    void apply(const std::vector<Folder>& folders);
    Folder custom(const std::string& path);
}
