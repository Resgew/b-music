#pragma once

#include "ui/imgui/screens/shell/CoverPalette.h"

#include <array>
#include <cstdint>
#include <string>

namespace Covers {

    constexpr int BLOB_COUNT = 3;

    struct Ambient {
        uint32_t base = 0;
        uint32_t blobs[BLOB_COUNT] = {};
        std::array<uint32_t, 4> colors{};
        CoverPalette::Colors palette{};
    };

    uint32_t texture(const std::string& url, int pixels);
    uint32_t texture(const std::string& url, int width, int height);
    uint32_t original(const std::string& url, int width, int height);
    bool ready(const std::string& url, int pixels);
    uint32_t tint(const std::string& url, int pixels);
    Ambient ambient(const std::string& url);
    void poll();
    void shutdown();
}
