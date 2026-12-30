#pragma once

#include <core/audio/effects.hpp>
#include <core/base/types.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace SoundEffects {

    using Item = b_music_base_ncm::SoundEffectInfo;
    using Preference = b_music_base_ncm::audio::MasterPreference;

    constexpr std::int64_t MASTER = 201;
    constexpr std::int64_t EMOTION = 202;
    constexpr const char* MASTER_NAME = "AI调音大师";
    constexpr const char* EMOTION_NAME = "情绪调音师";

    struct Tuning {
        std::int64_t song = 0;
        std::string style;
        std::string brief;
        int emotion = -1;
    };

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
    const Tuning& tuning();
    const std::vector<Preference>& preferences();
    void setPreferences(std::vector<Preference> values);
    void restore();
    void poll();
}
