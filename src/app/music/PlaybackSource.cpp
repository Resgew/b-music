#include "app/music/PlaybackSource.h"
#include "app/music/SongRights.h"

#include <core/unblock/unblock.hpp>

namespace PlaybackSource {

    namespace {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::PlayUrlInfo;

        bool usable(const MusicApi::Result<PlayUrlInfo>& result, bool allowTrial) {
            return result && !result->url.empty() && (allowTrial || !result->free_trial);
        }
    }

    b_music_base_ncm::MusicDetail detail(const MusicSearch::Song& song) {
        b_music_base_ncm::MusicDetail out;
        out.song_id = song.id;
        out.name = song.name;
        out.singers = song.artistNames;
        if (out.singers.empty() && !song.artists.empty()) {
            out.singers.push_back(song.artists);
        }
        out.album = song.album;
        out.duration = song.durationMs;
        return out;
    }

    MusicApi::Result<PlayUrlInfo> resolve(MusicApi::Client& client, const b_music_base_ncm::MusicDetail& song,
                                          AudioLevel level, Options options) {
        std::int64_t ids[] = {song.song_id};
        auto songs = client.get_songs_play_url(ids, level, level < AudioLevel::Lossless ? "mp3" : "flac");
        MusicApi::Result<PlayUrlInfo> official = songs && !songs->empty()
                ? MusicApi::Result<PlayUrlInfo>(songs->front())
                : MusicApi::Result<PlayUrlInfo>(songs ? b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound,
                                                                                     "No official audio URL")
                                                      : songs.error());
        if (usable(official, false)) {
            return official;
        }
        if (options.alternate && SongRights::unblock()) {
            auto found = b_music_base_ncm::unblock::unblock_play_url(client.http(), song,
                                                                     b_music_base_ncm::audio_level_to_string(level));
            if (usable(found, false)) {
                return found;
            }
        }
        if (usable(official, options.allowTrial)) {
            return official;
        }
        return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound, "No permitted audio URL");
    }
}
