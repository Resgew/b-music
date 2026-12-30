#include "app/music/Artists.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <array>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Artists {

    namespace {
        constexpr int SONG_PAGE = 50;
        constexpr int ALBUM_PAGE = 30;
        constexpr int MV_PAGE = 30;

        std::uint64_t nextRequest = 0;

        struct SongCache {
            SongList list;
            std::unordered_set<std::int64_t> ids;
            std::uint64_t request = 0;
        };

        std::unordered_map<std::int64_t, Detail> details;
        std::unordered_map<std::int64_t, std::array<SongCache, 2>> songLists;
        std::unordered_map<std::int64_t, AlbumList> albumLists;
        std::unordered_map<std::int64_t, MvList> mvLists;
        std::unordered_map<std::int64_t, Similar> similarLists;
        int generation = 0;

        size_t sortIndex(SongSort sort) {
            return sort == SongSort::Time ? 1 : 0;
        }

        const char* sortOrder(SongSort sort) {
            return sort == SongSort::Time ? "time" : "hot";
        }

        Detail* find(std::int64_t id) {
            auto found = details.find(id);
            return found == details.end() ? nullptr : &found->second;
        }

        std::string joined(const std::vector<std::string>& names) {
            std::string out;
            for (const std::string& name : names) {
                if (name.empty()) {
                    continue;
                }
                if (!out.empty()) {
                    out += " / ";
                }
                out += name;
            }
            return out;
        }

        void followState(std::int64_t id) {
            int serial = generation;
            MusicApi::request<bool>([id](MusicApi::Client& client) { return client.get_artist_followed(id); },
                                    [id, serial](MusicApi::Result<bool> result) {
                                        Detail* entry = serial == generation ? find(id) : nullptr;
                                        if (entry != nullptr && result) {
                                            entry->followed = *result;
                                        }
                                    });
        }

        void load(std::int64_t id) {
            Detail* entry = find(id);
            if (entry == nullptr || entry->loading || !MusicApi::ready()) {
                return;
            }
            entry->loading = true;
            entry->problem.clear();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::ArtistDetailResult>(
                    [id](MusicApi::Client& client) { return client.get_artist_detail(id); },
                    [id, serial](MusicApi::Result<b_music_base_ncm::ArtistDetailResult> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr) {
                            return;
                        }
                        if (!result || result->code != 200) {
                            entry->loading = false;
                            entry->problem = !result ? MusicApi::describe(result.error())
                                                     : std::string("歌手加载失败，请稍后重试");
                            return;
                        }
                        const b_music_base_ncm::ArtistBrief& artist = result->artist;
                        entry->name = artist.name;
                        entry->alias = joined(artist.aliases);
                        entry->avatar = artist.avatar_url.empty() ? artist.pic_url : artist.avatar_url;
                        entry->cover = result->cover_url.empty() ? entry->avatar : result->cover_url;
                        entry->brief = result->brief_desc;
                        entry->identity = result->identify_desc;
                        entry->songCount = artist.music_size;
                        entry->albumCount = artist.album_size;
                        entry->mvCount = std::max(artist.mv_size, result->video_count);
                        entry->userId = result->user_id;
                        entry->loading = false;
                        entry->loaded = true;
                    });
            followState(id);
        }
    }

    const Detail& get(std::int64_t id) {
        static const Detail empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = details.try_emplace(id);
        if (inserted) {
            found->second.id = id;
        }
        if (!found->second.loaded && !found->second.loading && found->second.problem.empty()) {
            load(id);
        }
        return found->second;
    }

    void open(std::int64_t id) {
        if (id <= 0) {
            return;
        }
        songLists.erase(id);
        albumLists.erase(id);
        mvLists.erase(id);
        similarLists.erase(id);
        Detail* entry = find(id);
        if (entry == nullptr) {
            get(id);
            return;
        }
        entry->problem.clear();
        load(id);
    }

    const SongList& songs(std::int64_t id, SongSort sort) {
        static const SongList empty;
        if (id <= 0) {
            return empty;
        }
        SongList& list = songLists[id][sortIndex(sort)].list;
        if (list.items.empty() && list.more && !list.loading && list.problem.empty()) {
            moreSongs(id, sort);
        }
        return list;
    }

    void moreSongs(std::int64_t id, SongSort sort) {
        auto found = songLists.find(id);
        if (found == songLists.end()) {
            return;
        }
        SongCache& cache = found->second[sortIndex(sort)];
        SongList& list = cache.list;
        if (list.loading || !list.more || !MusicApi::ready()) {
            return;
        }
        list.loading = true;
        list.problem.clear();
        int offset = list.offset;
        cache.request = ++nextRequest;
        const char* order = sortOrder(sort);
        MusicApi::request<b_music_base_ncm::ArtistSongsResult>(
                [id, order, offset](MusicApi::Client& client) {
                    return client.get_artist_songs(id, order, SONG_PAGE, offset);
                },
                [id, sort, request = cache.request](MusicApi::Result<b_music_base_ncm::ArtistSongsResult> result) {
                    auto found = songLists.find(id);
                    if (found == songLists.end()) {
                        return;
                    }
                    SongCache& cache = found->second[sortIndex(sort)];
                    SongList& list = cache.list;
                    if (!list.loading || cache.request != request) {
                        return;
                    }
                    list.loading = false;
                    if (!result || !result->is_success) {
                        list.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("歌曲加载失败，请稍后重试");
                        return;
                    }
                    if (result->total > 0) {
                        list.total = result->total;
                    }
                    size_t before = list.items.size();
                    for (const b_music_base_ncm::MusicDetail& song : result->songs) {
                        if (song.song_id > 0 && cache.ids.insert(song.song_id).second) {
                            MusicSearch::Song track = MusicSearch::songFrom(song);
                            track.sourceId = id;
                            track.sourceType = "artist";
                            list.items.push_back(std::move(track));
                        }
                    }
                    if (result->more && list.items.size() == before) {
                        list.problem = "歌曲加载失败，请稍后重试";
                        return;
                    }
                    list.offset += (int) result->songs.size();
                    list.more = result->more && (list.total <= 0 || list.offset < list.total);
                });
    }

    const AlbumList& albums(std::int64_t id) {
        static const AlbumList empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = albumLists.try_emplace(id);
        if (inserted) {
            moreAlbums(id);
        }
        return found->second;
    }

    void moreAlbums(std::int64_t id) {
        auto found = albumLists.find(id);
        if (found == albumLists.end() || found->second.loading || !found->second.more || !MusicApi::ready()) {
            return;
        }
        AlbumList& list = found->second;
        list.loading = true;
        list.problem.clear();
        int offset = list.offset;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::ArtistAlbumsResult>(
                [id, offset](MusicApi::Client& client) { return client.get_artist_albums(id, ALBUM_PAGE, offset); },
                [id, offset, serial](MusicApi::Result<b_music_base_ncm::ArtistAlbumsResult> result) {
                    auto found = serial == generation ? albumLists.find(id) : albumLists.end();
                    if (found == albumLists.end() || found->second.offset != offset) {
                        return;
                    }
                    AlbumList& list = found->second;
                    list.loading = false;
                    if (!result || result->code != 200) {
                        list.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("专辑加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::AlbumBrief& album : result->albums) {
                        list.items.push_back(MusicSearch::albumFrom(album));
                    }
                    list.offset = offset + (int) result->albums.size();
                    list.more = result->has_more && !result->albums.empty();
                });
    }

    const MvList& mvs(std::int64_t id) {
        static const MvList empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = mvLists.try_emplace(id);
        if (inserted) {
            moreMvs(id);
        }
        return found->second;
    }

    void moreMvs(std::int64_t id) {
        auto found = mvLists.find(id);
        if (found == mvLists.end() || found->second.loading || !found->second.more || !MusicApi::ready()) {
            return;
        }
        MvList& list = found->second;
        list.loading = true;
        list.problem.clear();
        int offset = list.offset;
        int serial = generation;
        MusicApi::request<std::vector<b_music_base_ncm::MvBrief>>(
                [id, offset](MusicApi::Client& client) { return client.get_artist_mvs(id, MV_PAGE, offset); },
                [id, offset, serial](MusicApi::Result<std::vector<b_music_base_ncm::MvBrief>> result) {
                    auto found = serial == generation ? mvLists.find(id) : mvLists.end();
                    if (found == mvLists.end() || found->second.offset != offset) {
                        return;
                    }
                    MvList& list = found->second;
                    list.loading = false;
                    if (!result) {
                        list.problem = MusicApi::describe(result.error());
                        return;
                    }
                    for (const b_music_base_ncm::MvBrief& mv : *result) {
                        list.items.push_back({mv.id, mv.name, mv.artist_name, mv.artist_id, mv.cover_url, mv.play_count,
                                              mv.duration_ms, mv.publish_time});
                    }
                    list.offset = offset + (int) result->size();
                    list.more = (int) result->size() >= MV_PAGE;
                });
    }

    const Similar& similar(std::int64_t id) {
        static const Similar empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = similarLists.try_emplace(id);
        if (inserted) {
            retrySimilar(id);
        }
        return found->second;
    }

    void retrySimilar(std::int64_t id) {
        auto found = similarLists.find(id);
        if (found == similarLists.end() || found->second.loading || !MusicApi::ready()) {
            return;
        }
        found->second.loading = true;
        found->second.problem.clear();
        int serial = generation;
        MusicApi::request<std::vector<b_music_base_ncm::ArtistBrief>>(
                [id](MusicApi::Client& client) { return client.get_similar_artists(id); },
                [id, serial](MusicApi::Result<std::vector<b_music_base_ncm::ArtistBrief>> result) {
                    auto found = serial == generation ? similarLists.find(id) : similarLists.end();
                    if (found == similarLists.end()) {
                        return;
                    }
                    Similar& list = found->second;
                    list.loading = false;
                    if (!result) {
                        list.problem = MusicApi::describe(result.error());
                        return;
                    }
                    list.items.clear();
                    for (const b_music_base_ncm::ArtistBrief& artist : *result) {
                        list.items.push_back(MusicSearch::artistFrom(artist));
                    }
                    list.loaded = true;
                });
    }

    void follow(std::int64_t id, bool on) {
        Detail* entry = find(id);
        if (entry == nullptr) {
            return;
        }
        entry->followed = on;
        int serial = generation;
        MusicApi::request<bool>([id, on](MusicApi::Client& client) { return client.subscribe_artist(id, on); },
                                [id, on, serial](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        Notices::add(Notices::Kind::Done, on ? "已关注" : "已取消关注", 2000);
                                        return;
                                    }
                                    Detail* entry = serial == generation ? find(id) : nullptr;
                                    if (entry != nullptr) {
                                        entry->followed = !on;
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }

    void clear() {
        ++generation;
        details.clear();
        songLists.clear();
        albumLists.clear();
        mvLists.clear();
        similarLists.clear();
    }
}
