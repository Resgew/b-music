#pragma once

#include <core/base/types.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace SoundEffects {

    using Item = b_music_base_ncm::SoundEffectInfo;

    struct List {
        std::vector<Item> items;
        bool loading = false;
        std::string problem;
    };

    const List& list();
    void load();
    bool available();
    bool enabled();
    bool busy();
    std::int64_t selected();
    std::string selectedName();
    void choose(std::int64_t id);
    void setEnabled(bool on);
    void restore();
    void poll();
}
