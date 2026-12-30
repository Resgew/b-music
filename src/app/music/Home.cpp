#include "app/music/Home.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"

#include <ctime>
#include <string>
#include <utility>

namespace Home {

    namespace {
        constexpr int PERSONALIZED = 12;

        State home;
        Daily dailyState;
        Radar radarState;
        int generation = 0;

        MusicSearch::Playlist playlistOf(const b_music_base_ncm::PersonalizedPlaylist& item) {
            MusicSearch::Playlist out;
            out.id = item.id;
            out.name = item.name;
            out.cover = item.pic_url;
            out.tracks = item.track_count;
            out.plays = item.play_count;
            return out;
        }

        bool wanted(const std::string& code) {
            return code == "HOMEPAGE_BLOCK_PLAYLIST_RCMD" || code == "HOMEPAGE_BLOCK_STYLE_RCMD" ||
                    code == "HOMEPAGE_BLOCK_MGC_PLAYLIST";
        }

        void personalized() {
            int serial = generation;
            MusicApi::request<b_music_base_ncm::PersonalizedPlaylistResult>(
                    [](MusicApi::Client& client) { return client.get_personalized_playlists(PERSONALIZED); },
                    [serial](MusicApi::Result<b_music_base_ncm::PersonalizedPlaylistResult> result) {
                        if (serial != generation) {
                            return;
                        }
                        home.loading = false;
                        if (!result || result->code != 200 || result->playlists.empty()) {
                            if (home.sections.empty()) {
                                home.problem = !result ? MusicApi::describe(result.error())
                                                       : std::string("推荐加载失败，请稍后重试");
                            }
                            return;
                        }
                        Section section;
                        section.code = "HOMEPAGE_BLOCK_PLAYLIST_RCMD";
                        section.title = "推荐歌单";
                        for (const b_music_base_ncm::PersonalizedPlaylist& item : result->playlists) {
                            section.playlists.push_back(playlistOf(item));
                        }
                        home.sections.insert(home.sections.begin(), std::move(section));
                        home.loaded = true;
                    });
        }

        void load() {
            if (home.loading || !MusicApi::ready()) {
                return;
            }
            home.loading = true;
            home.problem.clear();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::HomePageResult>(
                    [](MusicApi::Client& client) { return client.get_homepage_blocks(false); },
                    [serial](MusicApi::Result<b_music_base_ncm::HomePageResult> result) {
                        if (serial != generation) {
                            return;
                        }
                        home.sections.clear();
                        bool playlists = false;
                        if (result && result->code == 200) {
                            for (const b_music_base_ncm::HomeBlock& block : result->blocks) {
                                if (!wanted(block.code) || (block.playlists.empty() && block.songs.empty())) {
                                    continue;
                                }
                                Section section;
                                section.code = block.code;
                                section.title = block.title;
                                for (const b_music_base_ncm::PersonalizedPlaylist& item : block.playlists) {
                                    section.playlists.push_back(playlistOf(item));
                                }
                                for (const b_music_base_ncm::MusicDetail& song : block.songs) {
                                    MusicSearch::Song track = MusicSearch::songFrom(song);
                                    track.sourceType = "newsong";
                                    section.songs.push_back(std::move(track));
                                }
                                if (section.title.empty()) {
                                    section.title =
                                            block.code == "HOMEPAGE_BLOCK_PLAYLIST_RCMD" ? "推荐歌单" : "为你推荐";
                                }
                                playlists = playlists || block.code == "HOMEPAGE_BLOCK_PLAYLIST_RCMD";
                                home.sections.push_back(std::move(section));
                            }
                        }
                        if (!playlists) {
                            personalized();
                            return;
                        }
                        home.loading = false;
                        home.loaded = true;
                    });
        }

        void loadDaily() {
            if (dailyState.loading || !MusicApi::ready() || !Account::signedIn()) {
                return;
            }
            dailyState.loading = true;
            dailyState.problem.clear();
            int serial = generation;
            int day = today();
            MusicApi::request<std::vector<b_music_base_ncm::MusicDetail>>(
                    [](MusicApi::Client& client) { return client.get_daily_recommend_songs(); },
                    [serial, day](MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result) {
                        if (serial != generation) {
                            return;
                        }
                        dailyState.loading = false;
                        dailyState.day = day;
                        if (!result) {
                            dailyState.problem = MusicApi::describe(result.error());
                            return;
                        }
                        dailyState.songs.clear();
                        for (const b_music_base_ncm::MusicDetail& song : *result) {
                            MusicSearch::Song track = MusicSearch::songFrom(song);
                            track.sourceType = "dailySongRecommend";
                            dailyState.songs.push_back(std::move(track));
                        }
                        dailyState.loaded = true;
                    });
        }

        void loadRadar() {
            if (radarState.loading || !MusicApi::ready() || !Account::signedIn()) {
                return;
            }
            radarState.loading = true;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::PlaylistDetail>(
                    [](MusicApi::Client& client) { return client.get_private_radar_playlist(); },
                    [serial](MusicApi::Result<b_music_base_ncm::PlaylistDetail> result) {
                        if (serial != generation) {
                            return;
                        }
                        radarState.loading = false;
                        radarState.loaded = true;
                        if (!result) {
                            return;
                        }
                        radarState.id = result->id > 0 ? result->id : RADAR;
                        radarState.name = result->name;
                        radarState.cover = result->cover_img_url;
                        size_t bar = result->name.find('|');
                        std::string hint = bar == std::string::npos ? std::string() : result->name.substr(0, bar);
                        while (!hint.empty() && hint.back() == ' ') {
                            hint.pop_back();
                        }
                        radarState.hint = hint;
                        radarState.songs.clear();
                        for (const b_music_base_ncm::MusicDetail& song : result->tracks) {
                            MusicSearch::Song track = MusicSearch::songFrom(song);
                            track.sourceId = radarState.id;
                            track.sourceType = "list";
                            radarState.songs.push_back(std::move(track));
                        }
                    });
        }
    }

    int today() {
        std::time_t now = std::time(nullptr);
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        return (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday;
    }

    const State& state() {
        if (!home.loaded && !home.loading && home.problem.empty()) {
            load();
        }
        return home;
    }

    const Daily& daily() {
        bool stale = dailyState.loaded && dailyState.day != today();
        if ((!dailyState.loaded || stale) && !dailyState.loading && dailyState.problem.empty()) {
            loadDaily();
        }
        return dailyState;
    }

    const Radar& radar() {
        if (!radarState.loaded && !radarState.loading) {
            loadRadar();
        }
        return radarState;
    }

    void refresh() {
        ++generation;
        home = State();
        dailyState = Daily();
        radarState = Radar();
    }

    void clear() {
        refresh();
    }
}
