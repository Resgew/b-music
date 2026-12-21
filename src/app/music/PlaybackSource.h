#pragma once

#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"

#include <core/unblock/unblock.hpp>

#include <array>
#include <string_view>

namespace PlaybackSource {

    using Provider = b_music_base_ncm::unblock::UnblockSource;

    struct Source {
        Provider provider;
        const char* id;
        const char* name;
        bool enabled = true;
    };

    using Sources = std::array<Source, 3>;
    inline constexpr Sources DEFAULT_SOURCES = {{
            {Provider::Kuwo, "kuwo", "酷我"},
            {Provider::GdStudio, "gdstudio", "GDStudio"},
            {Provider::Toubiec, "toubiec", "Toubiec"},
    }};

    struct Options {
        bool alternate = true;
        bool allowTrial = true;
        Sources sources = DEFAULT_SOURCES;

        void load();
        void save() const;
        bool canUnblock() const;
        const Source* find(std::string_view id) const;
        bool allows(std::string_view id) const;
    };

    b_music_base_ncm::MusicDetail detail(const MusicSearch::Song& song);
    MusicApi::Result<b_music_base_ncm::PlayUrlInfo> resolveDownload(MusicApi::Client& client,
                                                                    const b_music_base_ncm::MusicDetail& song,
                                                                    b_music_base_ncm::AudioLevel level,
                                                                    const Options& options);
    MusicApi::Result<b_music_base_ncm::PlayUrlInfo> resolve(MusicApi::Client& client,
                                                            const b_music_base_ncm::MusicDetail& song,
                                                            b_music_base_ncm::AudioLevel level, const Options& options);
}
