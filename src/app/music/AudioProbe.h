#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace AudioProbe {

    struct Info {
        bool valid = false;
        std::string format;
        int bitrateKbps = 0;
        int sampleRate = 0;
        int bitDepth = 0;
        int channels = 0;
        std::int64_t durationMs = 0;
        int qualityLevel = 0;
    };

    bool isLosslessFormat(std::string_view format);
    int estimateQuality(std::string_view format, int bitrateKbps, int sampleRate, int bitDepth, int channels);
    Info probe(const std::filesystem::path& path);
}
