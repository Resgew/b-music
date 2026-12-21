#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Text {

#if defined(_WIN32)
    std::wstring widen(std::string_view text);
    std::string narrow(std::wstring_view text);
#endif
    std::filesystem::path toPath(std::string_view utf8);
    std::string fromPath(const std::filesystem::path& path);
    std::string extension(const std::filesystem::path& path);
}
