#pragma once

#include <core/base/types.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace TtmlLyrics {

    struct Document {
        bool ok = false;
        std::string error;
        std::vector<std::string> diagnostics;
        std::vector<b_music_base_ncm::LyricLine> lines;
        std::string contributor;
        std::vector<std::string> translationLanguages;
    };

    Document parse(std::string_view xml, std::string_view translationLanguage = "zh-Hans");
}
