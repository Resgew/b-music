#pragma once

#include "app/system/Pixels.h"

#include <stop_token>

namespace CoverCache {

    struct Image {
        std::string bytes;
        std::shared_ptr<const Pixels> pixels;
        std::string fileUri;
    };

    std::string canonical(const std::string& source);
    std::shared_ptr<const Image> load(const std::string& source, std::stop_token stop = {}, int pixels = 0,
                                      int tall = 0);
}
