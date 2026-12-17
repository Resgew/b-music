#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Platform {

#ifdef _WIN32
    void registerAppIdentity();
#endif

    struct Drive {
        std::filesystem::path root;
        std::uint64_t free = 0;
    };

    std::filesystem::path musicFolder();
    std::filesystem::path videosFolder();
    std::filesystem::path downloadsFolder();
    std::vector<std::filesystem::path> musicLibrary();
    std::vector<Drive> fixedDrives();
    std::string systemProxy();
    void reveal(const std::filesystem::path& path);
    void open(const std::filesystem::path& path);
    void openUrl(const std::string& url);
}
