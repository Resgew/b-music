#pragma once

#include <filesystem>

namespace Paths {

    void setDataDirectory(std::filesystem::path path);
    bool hasCustomDataDirectory();
    std::filesystem::path dataDirectory();
    std::filesystem::path cacheDirectory();
    std::filesystem::path themesDirectory();
}
