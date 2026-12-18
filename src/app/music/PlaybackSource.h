#pragma once

#include "app/music/MusicApi.h"
#include "app/music/MusicSearch.h"

namespace PlaybackSource {

    enum class Mode { Auto, Official, GdStudio, GdOrg, GdXyz, GdMusicApi, Kuwo, Toubiec };

    struct Options {
        Mode mode = Mode::Auto;
        bool alternate = true;
        bool allowTrial = true;
    };

    b_music_base_ncm::MusicDetail detail(const MusicSearch::Song& song);
    MusicApi::Result<b_music_base_ncm::PlayUrlInfo> resolve(
            MusicApi::Client& client, const b_music_base_ncm::MusicDetail& song,
            b_music_base_ncm::AudioLevel level, Options options, bool download = false);
}
