#pragma once

#include <array>
#include <cstdint>

struct Pixels;

namespace CoverPalette {

    constexpr int COUNT = 6;

    using Colors = std::array<uint32_t, COUNT>;

    Colors extract(const Pixels& image);
}
