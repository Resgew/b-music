#include "app/music/PlaybackSource.h"

#include <core/unblock/unblock.hpp>

namespace PlaybackSource {

    namespace {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::PlayUrlInfo;
        using b_music_base_ncm::unblock::GdStudioNode;

        MusicApi::Result<PlayUrlInfo> alternate(MusicApi::Client& client, const b_music_base_ncm::MusicDetail& song,
                                               AudioLevel level, Mode mode) {
            using namespace b_music_base_ncm::unblock;
            const int rate = level == AudioLevel::Standard ? 128 : level < AudioLevel::Lossless ? 320 : 999;
            switch (mode) {
                case Mode::GdStudio: return gdstudio_play_url(client.http(), song.song_id, rate);
                case Mode::GdOrg: return gdstudio_play_url(client.http(), song.song_id, rate, GdStudioNode::Org);
                case Mode::GdXyz: return gdstudio_play_url(client.http(), song.song_id, rate, GdStudioNode::Xyz);
                case Mode::GdMusicApi: return gdstudio_play_url(client.http(), song.song_id, rate, GdStudioNode::MusicApi);
                case Mode::Kuwo: return kuwo_match(client.http(), song);
                case Mode::Toubiec: return toubiec_play_url(client.http(), song.song_id);
                default: return unblock_play_url(client.http(), song, b_music_base_ncm::audio_level_to_string(level));
            }
        }

        bool usable(const MusicApi::Result<PlayUrlInfo>& result, bool allowTrial) {
            return result && !result->url.empty() && (allowTrial || !result->free_trial);
        }
    }

    b_music_base_ncm::MusicDetail detail(const MusicSearch::Song& song) {
        b_music_base_ncm::MusicDetail out;
        out.song_id = song.id;
        out.name = song.name;
        out.singers = song.artistNames;
        if (out.singers.empty() && !song.artists.empty()) out.singers.push_back(song.artists);
        out.album = song.album;
        out.duration = song.durationMs;
        return out;
    }

    MusicApi::Result<PlayUrlInfo> resolve(MusicApi::Client& client, const b_music_base_ncm::MusicDetail& song,
                                         AudioLevel level, Options options, bool download) {
        const bool useAlternate = options.alternate && options.mode != Mode::Official;
        const bool allowTrial = options.allowTrial && !download;
        const bool alternateFirst = useAlternate && options.mode != Mode::Auto;
        if (alternateFirst) {
            auto found = alternate(client, song, level, options.mode);
            if (usable(found, false)) return found;
        }
        const auto encode = level < AudioLevel::Lossless ? "mp3" : "flac";
        if (download) {
            auto direct = client.get_song_download_url(song.song_id, level, encode);
            if (usable(direct, false)) return direct;
        }
        std::int64_t ids[] = {song.song_id};
        auto songs = client.get_songs_play_url(ids, level, encode);
        MusicApi::Result<PlayUrlInfo> official = songs && !songs->empty()
                ? MusicApi::Result<PlayUrlInfo>(songs->front())
                : MusicApi::Result<PlayUrlInfo>(songs ? b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound,
                                                                                   "No official audio URL")
                                                     : songs.error());
        if (usable(official, false)) return official;
        if (useAlternate && !alternateFirst) {
            auto found = alternate(client, song, level, options.mode);
            if (usable(found, false)) return found;
        }
        if (download && official && !official->url.empty() && official->free_trial) return official;
        if (usable(official, allowTrial)) return official;
        return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound, "No permitted audio URL");
    }
}
