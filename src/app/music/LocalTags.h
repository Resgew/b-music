#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace LocalTags {

    struct ProbeResult {
        MusicSearch::Song song;
        bool has163Key = false;
        std::int64_t embeddedSongId = 0;
        int metaBitrateKbps = 0;
        std::string metaFormat;
        int sampleRate = 0;
        int bitDepth = 0;
        int channels = 0;
        int streamBitrateKbps = 0;
    };

    ProbeResult probe(const std::filesystem::path& path);
    MusicSearch::Song read(const std::filesystem::path& path);
}
