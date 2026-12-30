#include "app/music/Shelf.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <unordered_set>
#include <span>
#include <utility>

namespace Shelf {

    namespace {
        constexpr int RECENT_LIMIT = 300;
        constexpr int CLOUD_PAGE = 100;

        constexpr int COLLECTION_PAGE = 30;

        Recent recentState;
        Cloud cloudState;
        Paged<MusicSearch::Album> albumState;
        Paged<MusicSearch::Artist> artistState;
        Paged<MusicSearch::Mv> mvState;

        template <class T>
        bool begin(Paged<T>& state) {
            if (state.loading || !state.more || !MusicApi::ready() || !Account::signedIn()) {
                return false;
            }
            state.loading = true;
            state.problem.clear();
            return true;
        }
        int generation = 0;

        MusicSearch::Song songOf(const b_music_base_ncm::CloudDiskSong& item) {
            MusicSearch::Song song;
            if (item.simple_song.song_id > 0) {
                song = MusicSearch::songFrom(item.simple_song);
            }
            song.copyright = MusicSearch::Copyright::Exempt;
            song.copyrightSession = 0;
            if (song.id <= 0) {
                song.id = item.song_id;
            }
            if (song.name.empty()) {
                song.name = item.song_name.empty() ? item.file_name : item.song_name;
            }
            if (song.artists.empty()) {
                song.artists = item.artist;
            }
            if (song.album.empty()) {
                song.album = item.album;
            }
            return song;
        }
    }

    const Paged<MusicSearch::Album>& albums() {
        if (albumState.items.empty() && albumState.more && !albumState.loading && albumState.problem.empty()) {
            moreAlbums();
        }
        return albumState;
    }

    void moreAlbums() {
        if (!begin(albumState)) {
            return;
        }
        int offset = albumState.offset;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::AlbumListResult>(
                [offset](MusicApi::Client& client) { return client.get_subscribed_albums(COLLECTION_PAGE, offset); },
                [offset, serial](MusicApi::Result<b_music_base_ncm::AlbumListResult> result) {
                    if (serial != generation || albumState.offset != offset) {
                        return;
                    }
                    albumState.loading = false;
                    if (!result || result->code != 200) {
                        albumState.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("收藏加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::AlbumBrief& album : result->albums) {
                        albumState.items.push_back(MusicSearch::albumFrom(album));
                    }
                    albumState.total = std::max(result->total, (int) albumState.items.size());
                    albumState.offset = offset + (int) result->albums.size();
                    albumState.more = result->has_more && !result->albums.empty();
                });
    }

    const Paged<MusicSearch::Artist>& artists() {
        if (artistState.items.empty() && artistState.more && !artistState.loading && artistState.problem.empty()) {
            moreArtists();
        }
        return artistState;
    }

    void moreArtists() {
        if (!begin(artistState)) {
            return;
        }
        int offset = artistState.offset;
        int serial = generation;
        MusicApi::request<std::vector<b_music_base_ncm::ArtistBrief>>(
                [offset](MusicApi::Client& client) { return client.get_subscribed_artists(COLLECTION_PAGE, offset); },
                [offset, serial](MusicApi::Result<std::vector<b_music_base_ncm::ArtistBrief>> result) {
                    if (serial != generation || artistState.offset != offset) {
                        return;
                    }
                    artistState.loading = false;
                    if (!result) {
                        artistState.problem = MusicApi::describe(result.error());
                        return;
                    }
                    for (const b_music_base_ncm::ArtistBrief& artist : *result) {
                        artistState.items.push_back(MusicSearch::artistFrom(artist));
                    }
                    artistState.total = (int) artistState.items.size();
                    artistState.offset = offset + (int) result->size();
                    artistState.more = (int) result->size() >= COLLECTION_PAGE;
                });
    }

    const Paged<MusicSearch::Mv>& mvs() {
        if (mvState.items.empty() && mvState.more && !mvState.loading && mvState.problem.empty()) {
            moreMvs();
        }
        return mvState;
    }

    void moreMvs() {
        if (!begin(mvState)) {
            return;
        }
        int offset = mvState.offset;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::MvListResult>(
                [offset](MusicApi::Client& client) { return client.get_subscribed_mvs(COLLECTION_PAGE, offset); },
                [offset, serial](MusicApi::Result<b_music_base_ncm::MvListResult> result) {
                    if (serial != generation || mvState.offset != offset) {
                        return;
                    }
                    mvState.loading = false;
                    if (!result || result->code != 200) {
                        mvState.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("收藏加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::MvBrief& mv : result->mvs) {
                        mvState.items.push_back({mv.id, mv.name, mv.artist_name, mv.artist_id, mv.cover_url,
                                                 mv.play_count, mv.duration_ms, mv.publish_time});
                    }
                    mvState.total = (int) mvState.items.size();
                    mvState.offset = offset + COLLECTION_PAGE;
                    mvState.more = result->has_more;
                });
    }

    void refreshCollection() {
        ++generation;
        albumState = Paged<MusicSearch::Album>();
        artistState = Paged<MusicSearch::Artist>();
        mvState = Paged<MusicSearch::Mv>();
    }

    const Recent& recent() {
        if (!recentState.loaded && !recentState.loading && recentState.problem.empty()) {
            refreshRecent();
        }
        return recentState;
    }

    void refreshRecent() {
        if (recentState.loading || !MusicApi::ready() || !Account::signedIn()) {
            return;
        }
        recentState.loading = true;
        recentState.problem.clear();
        int serial = generation;
        MusicApi::request<std::vector<b_music_base_ncm::RecentSongItem>>(
                [](MusicApi::Client& client) { return client.get_recent_played_songs(RECENT_LIMIT); },
                [serial](MusicApi::Result<std::vector<b_music_base_ncm::RecentSongItem>> result) {
                    if (serial != generation) {
                        return;
                    }
                    recentState.loading = false;
                    if (!result) {
                        recentState.problem = MusicApi::describe(result.error());
                        return;
                    }
                    recentState.items.clear();
                    for (const b_music_base_ncm::RecentSongItem& item : *result) {
                        if (item.song.song_id > 0) {
                            MusicSearch::Song track = MusicSearch::songFrom(item.song);
                            track.sourceType = "history";
                            recentState.items.push_back({std::move(track), item.play_time});
                        }
                    }
                    recentState.loaded = true;
                });
    }

    const Cloud& cloud() {
        if (cloudState.items.empty() && cloudState.more && !cloudState.loading && cloudState.problem.empty()) {
            moreCloud();
        }
        return cloudState;
    }

    void moreCloud() {
        if (cloudState.loading || !cloudState.more || !MusicApi::ready() || !Account::signedIn()) {
            return;
        }
        cloudState.loading = true;
        cloudState.problem.clear();
        int offset = cloudState.offset;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::CloudDiskListResult>(
                [offset](MusicApi::Client& client) { return client.get_cloud_disk_songs(CLOUD_PAGE, offset); },
                [offset, serial](MusicApi::Result<b_music_base_ncm::CloudDiskListResult> result) {
                    if (serial != generation || cloudState.offset != offset) {
                        return;
                    }
                    cloudState.loading = false;
                    if (!result || result->code != 200) {
                        cloudState.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("网盘加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::CloudDiskSong& item : result->songs) {
                        cloudState.items.push_back({songOf(item), item.file_name, item.file_size, item.bitrate,
                                                    item.add_time, item.song_id});
                    }
                    cloudState.count = std::max(result->count, (int) cloudState.items.size());
                    cloudState.used = result->size;
                    cloudState.capacity = result->max_size;
                    cloudState.offset = offset + (int) result->songs.size();
                    cloudState.more = result->has_more && !result->songs.empty();
                });
    }

    void refreshCloud() {
        ++generation;
        int uploading = cloudState.uploading;
        cloudState = Cloud();
        cloudState.uploading = uploading;
    }

    void upload(const std::vector<std::filesystem::path>& files) {
        if (!MusicApi::ready() || !Account::signedIn()) {
            return;
        }
        for (const std::filesystem::path& path : files) {
            cloudState.uploading++;
            std::u8string stem = path.stem().u8string();
            std::string name(stem.begin(), stem.end());
            MusicApi::request<b_music_base_ncm::CloudUploadResult>(
                    [path, name](MusicApi::Client& client) { return client.upload_cloud_disk_song(path, name); },
                    [name](MusicApi::Result<b_music_base_ncm::CloudUploadResult> result) {
                        cloudState.uploading = std::max(0, cloudState.uploading - 1);
                        if (!result || !result->is_success) {
                            Notices::add(Notices::Kind::Failed,
                                         "上传失败：" + name +
                                                 (!result ? "，" + MusicApi::describe(result.error()) : std::string()),
                                         4000);
                            return;
                        }
                        Notices::add(Notices::Kind::Done, "已上传到网盘：" + name, 2500);
                        if (cloudState.uploading == 0) {
                            refreshCloud();
                        }
                    });
        }
    }

    void match(std::int64_t cloudId, std::int64_t target, std::function<void(bool)> done) {
        std::int64_t uid = Account::profile().userId;
        if (cloudId <= 0 || target <= 0 || uid <= 0 || !MusicApi::ready()) {
            if (done) {
                done(false);
            }
            return;
        }
        MusicApi::request<bool>(
                [uid, cloudId, target](MusicApi::Client& client) {
                    return client.match_cloud_disk_song(uid, cloudId, target);
                },
                [done](MusicApi::Result<bool> result) {
                    bool ok = result && *result;
                    if (ok) {
                        Notices::add(Notices::Kind::Done, "已更新歌曲信息", 2000);
                        refreshCloud();
                    } else {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("匹配失败，请稍后重试"),
                                     3000);
                    }
                    if (done) {
                        done(ok);
                    }
                });
    }

    void remove(std::int64_t song) {
        removeMany({song});
    }

    void removeMany(const std::vector<std::int64_t>& ids) {
        if (ids.empty() || !MusicApi::ready() || std::any_of(ids.begin(), ids.end(), [](auto id) { return id <= 0; })) {
            return;
        }
        int serial = generation;
        MusicApi::request<bool>(
                [ids](MusicApi::Client& client) { return client.delete_cloud_disk_songs(ids); },
                [ids, serial](MusicApi::Result<bool> result) {
                    if (!result || !*result) {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("删除失败，请稍后重试"),
                                     3000);
                        return;
                    }
                    if (serial == generation) {
                        std::unordered_set<std::int64_t> gone(ids.begin(), ids.end());
                        std::erase_if(cloudState.items, [&](const Stored& item) {
                            if (!gone.contains(item.cloudId)) {
                                return false;
                            }
                            cloudState.used = std::max<std::int64_t>(0, cloudState.used - item.size);
                            cloudState.count = std::max(0, cloudState.count - 1);
                            cloudState.offset = std::max(0, cloudState.offset - 1);
                            return true;
                        });
                    }
                    Notices::add(Notices::Kind::Done, "已从网盘删除", 2000);
                });
    }

    void clear() {
        ++generation;
        recentState = Recent();
        cloudState = Cloud();
        albumState = Paged<MusicSearch::Album>();
        artistState = Paged<MusicSearch::Artist>();
        mvState = Paged<MusicSearch::Mv>();
    }
}
