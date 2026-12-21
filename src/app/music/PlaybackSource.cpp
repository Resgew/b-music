#include "app/music/PlaybackSource.h"
#include "app/music/SongRights.h"
#include "app/system/Config.h"

#include <algorithm>
#include <vector>

namespace PlaybackSource {

    namespace {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::PlayUrlInfo;

        bool usable(const MusicApi::Result<PlayUrlInfo>& result, bool allowTrial) {
            return result && !result->url.empty() && (allowTrial || !result->free_trial);
        }

        MusicApi::Result<PlayUrlInfo> resolveWithFallback(MusicApi::Client& client,
                                                          const b_music_base_ncm::MusicDetail& song, AudioLevel level,
                                                          const Options& options) {
            std::int64_t ids[] = {song.song_id};
            auto songs = client.get_songs_play_url(ids, level, level < AudioLevel::Lossless ? "mp3" : "flac");
            const PlayUrlInfo* official = songs && !songs->empty() ? &songs->front() : nullptr;
            if (official && !official->url.empty() && !official->free_trial) {
                return *official;
            }
            if (options.alternate && SongRights::unblock()) {
                std::vector<Provider> order;
                for (const Source& source : options.sources) {
                    if (source.enabled) {
                        order.push_back(source.provider);
                    }
                }
                if (!order.empty()) {
                    auto found = b_music_base_ncm::unblock::unblock_play_url(
                            client.http(), song, b_music_base_ncm::audio_level_to_string(level), order);
                    if (usable(found, false)) {
                        return found;
                    }
                }
            }
            if (!songs) {
                return songs.error();
            }
            if (!official || official->url.empty()) {
                return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound, "No audio URL");
            }
            return *official;
        }
    }

    void Options::load() {
        const auto& data = Config::data();
        alternate = data.value("unblock", true);
        allowTrial = data.value("allowTrial", true);
        sources = DEFAULT_SOURCES;
        auto saved = data.find("unblockSources");
        if (saved == data.end() || !saved->is_array()) {
            return;
        }
        auto next = sources.begin();
        for (const auto& item : *saved) {
            auto id = item.find("id");
            auto enabled = item.find("enabled");
            if (id == item.end() || !id->is_string() || enabled == item.end() || !enabled->is_boolean()) {
                continue;
            }
            auto found = std::find_if(next, sources.end(), [&](const auto& source) { return *id == source.id; });
            if (found != sources.end()) {
                std::rotate(next, found, found + 1);
                next->enabled = enabled->get<bool>();
                ++next;
            }
        }
    }

    void Options::save() const {
        auto& data = Config::data();
        data["unblock"] = alternate;
        data["allowTrial"] = allowTrial;
        auto saved = nlohmann::json::array();
        for (const auto& source : sources) {
            saved.push_back({{"id", source.id}, {"enabled", source.enabled}});
        }
        data["unblockSources"] = std::move(saved);
        Config::save();
    }

    bool Options::canUnblock() const {
        return alternate &&
                std::any_of(sources.begin(), sources.end(), [](const Source& source) { return source.enabled; });
    }

    const Source* Options::find(std::string_view id) const {
        auto it = std::find_if(sources.begin(), sources.end(), [id](const Source& source) { return source.id == id; });
        return it != sources.end() ? &*it : nullptr;
    }

    bool Options::allows(std::string_view id) const {
        if (id.empty() || id == "ncm") {
            return true;
        }
        const Source* source = find(id);
        return alternate && source && source->enabled;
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

    MusicApi::Result<PlayUrlInfo> resolveDownload(MusicApi::Client& client, const b_music_base_ncm::MusicDetail& song,
                                                  AudioLevel level, const Options& options) {
        auto direct = client.get_song_download_url(song.song_id, level, level < AudioLevel::Lossless ? "mp3" : "flac");
        if (usable(direct, false)) {
            return direct;
        }
        auto found = resolveWithFallback(client, song, level, options);
        if (usable(found, false)) {
            return found;
        }
        if (usable(found, true) || usable(direct, true)) {
            return b_music_base_ncm::make_error(b_music_base_ncm::Errc::Unsupported, "Trial audio only");
        }
        if (!direct) {
            return direct.error();
        }
        return found;
    }

    MusicApi::Result<PlayUrlInfo> resolve(MusicApi::Client& client, const b_music_base_ncm::MusicDetail& song,
                                          AudioLevel level, const Options& options) {
        auto result = resolveWithFallback(client, song, level, options);
        if (usable(result, options.allowTrial)) {
            return result;
        }
        return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound, "No permitted audio URL");
    }
}
