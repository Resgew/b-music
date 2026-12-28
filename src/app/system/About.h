#pragma once

#include <string>

namespace About {

    inline constexpr const char* AUTHOR = "cubk";
    inline constexpr const char* AUTHOR_URL = "https://cubk.cn/";
    inline constexpr const char* REPOSITORY = "bi-software/b-music";
    inline constexpr const char* REPOSITORY_URL = "https://github.com/bi-software/b-music";

    struct Link {
        const char* name;
        const char* value;
        const char* url;
    };

    inline constexpr Link PROJECT[] = {
            {"作者", AUTHOR, AUTHOR_URL},
            {"GitHub", REPOSITORY, REPOSITORY_URL},
    };
    inline constexpr Link THANKS[] = {
            {"AMLL TTML DB", "提供逐字歌词", "https://github.com/amll-dev/amll-ttml-db"},
            {"chinese-poetry", "提供内置诗词文选", "https://github.com/chinese-poetry/chinese-poetry"},
    };
    inline constexpr Link CREDITS[] = {
            {"Dear ImGui", "MIT", "https://github.com/ocornut/imgui"},
            {"FreeType", "FreeType License", "https://freetype.org"},
            {"FFmpeg", "LGPL-2.1", "https://ffmpeg.org"},
            {"miniaudio", "MIT-0", "https://miniaud.io"},
            {"libcurl", "curl License", "https://curl.se"},
            {"zlib-ng", "zlib License", "https://github.com/zlib-ng/zlib-ng"},
            {"JSON for Modern C++", "MIT", "https://github.com/nlohmann/json"},
            {"SQLite", "Public Domain", "https://sqlite.org"},
#if !defined(_WIN32)
            {"SDL", "zlib License", "https://www.libsdl.org"},
#endif
#if !defined(_WIN32) && !defined(__APPLE__)
            {"Mbed TLS", "Apache-2.0", "https://github.com/Mbed-TLS/mbedtls"},
#endif
            {"stb", "MIT", "https://github.com/nothings/stb"},
            {"nanosvg", "zlib License", "https://github.com/memononen/nanosvg"},
            {"QR Code generator", "MIT", "https://www.nayuki.io/page/qr-code-generator-library"},
            {"OpenCC", "Apache-2.0", "https://github.com/BYVoid/OpenCC"},
            {"Duktape", "MIT", "https://duktape.org"},
            {"Lucide", "ISC", "https://lucide.dev"},
            {"Barlow", "SIL OFL 1.1", "https://github.com/jpt/barlow"},
            {"AMLL-Parser", "MIT", "https://github.com/Resgew/AMLL-Parser"},
    };

    std::string versionLabel();
}
