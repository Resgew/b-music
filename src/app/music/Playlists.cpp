#include "app/music/Playlists.h"
#include "app/music/Comments.h"
#include "app/music/Library.h"
#include "app/music/MusicApi.h"
#include "app/system/Files.h"
#include "app/system/Notices.h"
#include "app/system/Pixels.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Playlists {

    namespace {
        constexpr size_t BATCH = 500;
        constexpr int SUBSCRIBER_PAGE = 30;

        std::unordered_map<std::int64_t, Detail> details;
        std::unordered_map<std::int64_t, Subscribers> subscriberLists;
        std::unordered_set<std::int64_t> savingIds;
        Catalogue tagCatalogue;
        int generation = 0;

        Detail* find(std::int64_t id) {
            auto found = details.find(id);
            return found == details.end() ? nullptr : &found->second;
        }

        void fill(Detail& entry, const b_music_base_ncm::PlaylistDetail& detail) {
            entry.name = detail.name;
            entry.cover = detail.cover_img_url;
            entry.description = detail.description;
            entry.tags = detail.tags;
            entry.secret = detail.privacy == 10;
            entry.creator = detail.creator.nickname;
            entry.creatorAvatar = detail.creator.avatar_url;
            entry.creatorId = detail.creator.user_id;
            entry.plays = detail.play_count;
            entry.created = detail.create_time;
            entry.trackCount = detail.track_count;
            entry.commentCount = detail.comment_count;
            entry.subscribedCount = detail.subscribed_count;
            entry.trackIds = detail.track_ids;
            entry.tracks.clear();
            entry.resolved = 0;
            if (entry.trackIds.empty()) {
                for (const b_music_base_ncm::MusicDetail& track : detail.tracks) {
                    MusicSearch::Song song = MusicSearch::songFrom(track);
                    song.sourceId = entry.id;
                    song.sourceType = "list";
                    entry.tracks.push_back(std::move(song));
                }
                return;
            }
            std::unordered_map<std::int64_t, const b_music_base_ncm::MusicDetail*> byId;
            for (const b_music_base_ncm::MusicDetail& track : detail.tracks) {
                byId.emplace(track.song_id, &track);
            }
            while (entry.resolved < entry.trackIds.size()) {
                auto found = byId.find(entry.trackIds[entry.resolved]);
                if (found == byId.end()) {
                    break;
                }
                MusicSearch::Song song = MusicSearch::songFrom(*found->second);
                song.sourceId = entry.id;
                song.sourceType = "list";
                entry.tracks.push_back(std::move(song));
                entry.resolved++;
            }
        }

        void load(std::int64_t id) {
            Detail* entry = find(id);
            if (entry == nullptr || entry->loading || !MusicApi::ready()) {
                return;
            }
            entry->loading = true;
            if (!entry->loaded) {
                entry->problem.clear();
            }
            int serial = generation;
            MusicApi::request<b_music_base_ncm::PlaylistDetail>(
                    [id](MusicApi::Client& client) { return client.get_playlist_detail(id); },
                    [id, serial](MusicApi::Result<b_music_base_ncm::PlaylistDetail> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr) {
                            return;
                        }
                        entry->loading = false;
                        if (!result || !result->is_success) {
                            if (!entry->loaded) {
                                entry->problem = !result ? MusicApi::describe(result.error())
                                                         : std::string("歌单加载失败，请稍后重试");
                            }
                            return;
                        }
                        entry->fetching = false;
                        entry->problem.clear();
                        fill(*entry, *result);
                        entry->loaded = true;
                    });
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
        Detail* entry = find(id);
        if (entry == nullptr) {
            get(id);
            return;
        }
        if (!entry->loaded) {
            entry->problem.clear();
        }
        Comments::reset(Comments::Kind::Playlist, id);
        subscriberLists.erase(id);
        load(id);
    }

    void more(std::int64_t id) {
        Detail* entry = find(id);
        if (entry == nullptr || !entry->more() || entry->fetching || entry->loading) {
            return;
        }
        size_t from = entry->resolved;
        size_t to = std::min(entry->trackIds.size(), from + BATCH);
        std::vector<std::int64_t> ids(entry->trackIds.begin() + (std::ptrdiff_t) from,
                                      entry->trackIds.begin() + (std::ptrdiff_t) to);
        entry->fetching = true;
        int serial = generation;
        MusicApi::request<std::vector<b_music_base_ncm::MusicDetail>>(
                [ids](MusicApi::Client& client) { return client.get_songs_detail(ids); },
                [id, serial, from, ids](MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result) {
                    Detail* entry = serial == generation ? find(id) : nullptr;
                    if (entry == nullptr || !entry->fetching || entry->resolved != from) {
                        return;
                    }
                    entry->fetching = false;
                    if (!result) {
                        entry->problem = MusicApi::describe(result.error());
                        return;
                    }
                    std::unordered_map<std::int64_t, const b_music_base_ncm::MusicDetail*> byId;
                    for (const b_music_base_ncm::MusicDetail& track : *result) {
                        byId.emplace(track.song_id, &track);
                    }
                    for (std::int64_t track : ids) {
                        auto found = byId.find(track);
                        if (found != byId.end()) {
                            MusicSearch::Song song = MusicSearch::songFrom(*found->second);
                            song.sourceId = id;
                            song.sourceType = "list";
                            entry->tracks.push_back(std::move(song));
                        }
                    }
                    entry->resolved = from + ids.size();
                    entry->problem.clear();
                });
    }

    const Subscribers& subscribers(std::int64_t id) {
        static const Subscribers empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = subscriberLists.try_emplace(id);
        if (inserted) {
            moreSubscribers(id);
        }
        return found->second;
    }

    void moreSubscribers(std::int64_t id) {
        auto found = subscriberLists.find(id);
        if (found == subscriberLists.end() || found->second.loading || !found->second.more || !MusicApi::ready()) {
            return;
        }
        Subscribers& list = found->second;
        list.loading = true;
        list.problem.clear();
        int offset = list.offset;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::PlaylistSubscribersResult>(
                [id, offset](MusicApi::Client& client) {
                    return client.get_playlist_subscribers(id, SUBSCRIBER_PAGE, offset);
                },
                [id, serial, offset](MusicApi::Result<b_music_base_ncm::PlaylistSubscribersResult> result) {
                    auto found = serial == generation ? subscriberLists.find(id) : subscriberLists.end();
                    if (found == subscriberLists.end() || found->second.offset != offset) {
                        return;
                    }
                    Subscribers& list = found->second;
                    list.loading = false;
                    if (!result || !result->is_success) {
                        list.problem = !result ? MusicApi::describe(result.error())
                                               : std::string("收藏者加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::UserInfo& user : result->subscribers) {
                        list.items.push_back({user.user_id, user.nickname, user.avatar_url, user.signature});
                    }
                    list.offset = offset + (int) result->subscribers.size();
                    list.more = result->more && !result->subscribers.empty();
                });
    }

    const Catalogue& catalogue() {
        if (tagCatalogue.loaded || tagCatalogue.loading || !tagCatalogue.problem.empty() || !MusicApi::ready()) {
            return tagCatalogue;
        }
        tagCatalogue.loading = true;
        MusicApi::request<b_music_base_ncm::PlaylistCatalogueResult>(
                [](MusicApi::Client& client) { return client.get_playlist_categories(); },
                [](MusicApi::Result<b_music_base_ncm::PlaylistCatalogueResult> result) {
                    tagCatalogue.loading = false;
                    if (!result || result->code != 200) {
                        tagCatalogue.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("标签加载失败，请稍后重试");
                        return;
                    }
                    tagCatalogue.groups = result->category_groups;
                    tagCatalogue.tags.clear();
                    for (const b_music_base_ncm::PlaylistCategory& category : result->categories) {
                        tagCatalogue.tags.push_back({category.name, category.category, category.hot});
                    }
                    tagCatalogue.loaded = true;
                });
        return tagCatalogue;
    }

    bool saving(std::int64_t id) {
        return savingIds.count(id) > 0;
    }

    void update(std::int64_t id, const std::string& name, const std::string& description,
                const std::vector<std::string>& tags, std::function<void(bool)> done) {
        if (savingIds.count(id) > 0 || !MusicApi::ready()) {
            return;
        }
        savingIds.insert(id);
        int serial = generation;
        MusicApi::request<bool>(
                [id, name, description, tags](MusicApi::Client& client) {
                    return client.update_playlist(id, name, description, tags);
                },
                [id, name, description, tags, serial, done = std::move(done)](MusicApi::Result<bool> result) {
                    savingIds.erase(id);
                    bool ok = result && *result;
                    if (ok) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry != nullptr) {
                            entry->name = name;
                            entry->description = description;
                            entry->tags = tags;
                        }
                        Library::refresh();
                        Notices::add(Notices::Kind::Done, "歌单信息已保存", 2000);
                    } else {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("保存失败，请稍后重试"),
                                     3000);
                    }
                    if (done) {
                        done(ok);
                    }
                });
    }

    void publish(std::int64_t id) {
        if (savingIds.count(id) > 0 || !MusicApi::ready()) {
            return;
        }
        savingIds.insert(id);
        int serial = generation;
        MusicApi::request<bool>([id](MusicApi::Client& client) { return client.make_playlist_public(id); },
                                [id, serial](MusicApi::Result<bool> result) {
                                    savingIds.erase(id);
                                    if (!result || !*result) {
                                        Notices::add(Notices::Kind::Failed,
                                                     !result ? MusicApi::describe(result.error())
                                                             : std::string("操作失败，请稍后重试"),
                                                     3000);
                                        return;
                                    }
                                    Detail* entry = serial == generation ? find(id) : nullptr;
                                    if (entry != nullptr) {
                                        entry->secret = false;
                                    }
                                    Notices::add(Notices::Kind::Done, "歌单已公开", 2000);
                                });
    }

    void changeCover(std::int64_t id, const std::filesystem::path& image) {
        if (savingIds.count(id) > 0 || !MusicApi::ready()) {
            return;
        }
        savingIds.insert(id);
        int serial = generation;
        MusicApi::request<std::string>(
                [id, image](MusicApi::Client& client) -> MusicApi::Result<std::string> {
                    std::optional<std::string> data = Files::read(image);
                    if (!data || data->empty()) {
                        return b_music_base_ncm::make_error(b_music_base_ncm::Errc::NotFound, "读不到这张图片");
                    }
                    std::shared_ptr<const Pixels> decoded = Pixels::decode(data->data(), data->size());
                    if (!decoded || decoded->width <= 0 || decoded->height <= 0) {
                        return b_music_base_ncm::make_error(b_music_base_ncm::Errc::InvalidArgument,
                                                            "这个文件不是可用的图片");
                    }
                    int side = std::min(decoded->width, decoded->height);
                    return client.update_playlist_cover(id, image, side, (decoded->width - side) / 2,
                                                        (decoded->height - side) / 2);
                },
                [id, serial](MusicApi::Result<std::string> result) {
                    savingIds.erase(id);
                    if (!result) {
                        Notices::add(Notices::Kind::Failed, MusicApi::describe(result.error()), 3000);
                        return;
                    }
                    Detail* entry = serial == generation ? find(id) : nullptr;
                    if (entry != nullptr && !result->empty()) {
                        entry->cover = *result;
                    }
                    Library::refresh();
                    Notices::add(Notices::Kind::Done, "封面已更换", 2000);
                });
    }

    void tracks(std::int64_t id, std::function<void(const std::vector<MusicSearch::Song>&)> done) {
        if (id <= 0 || !MusicApi::ready()) {
            return;
        }
        MusicApi::request<std::vector<MusicSearch::Song>>(
                [id](MusicApi::Client& client) -> MusicApi::Result<std::vector<MusicSearch::Song>> {
                    auto detail = client.get_playlist_detail(id);
                    if (!detail) {
                        return detail.error();
                    }
                    std::vector<MusicSearch::Song> out;
                    if (detail->track_ids.empty()) {
                        for (const b_music_base_ncm::MusicDetail& track : detail->tracks) {
                            MusicSearch::Song song = MusicSearch::songFrom(track);
                            song.sourceId = id;
                            song.sourceType = "list";
                            out.push_back(std::move(song));
                        }
                        return out;
                    }
                    for (size_t from = 0; from < detail->track_ids.size(); from += BATCH) {
                        size_t to = std::min(detail->track_ids.size(), from + BATCH);
                        std::vector<std::int64_t> ids(detail->track_ids.begin() + (std::ptrdiff_t) from,
                                                      detail->track_ids.begin() + (std::ptrdiff_t) to);
                        auto batch = client.get_songs_detail(ids);
                        if (!batch) {
                            return batch.error();
                        }
                        std::unordered_map<std::int64_t, const b_music_base_ncm::MusicDetail*> byId;
                        for (const b_music_base_ncm::MusicDetail& track : *batch) {
                            byId.emplace(track.song_id, &track);
                        }
                        for (std::int64_t track : ids) {
                            auto found = byId.find(track);
                            if (found != byId.end()) {
                                MusicSearch::Song song = MusicSearch::songFrom(*found->second);
                                song.sourceId = id;
                                song.sourceType = "list";
                                out.push_back(std::move(song));
                            }
                        }
                    }
                    return out;
                },
                [done = std::move(done)](MusicApi::Result<std::vector<MusicSearch::Song>> result) {
                    if (!result) {
                        Notices::add(Notices::Kind::Failed, MusicApi::describe(result.error()), 3000);
                        return;
                    }
                    if (result->empty()) {
                        Notices::add(Notices::Kind::Info, "歌单里还没有歌曲", 2000);
                        return;
                    }
                    done(*result);
                });
    }

    void addTracks(std::int64_t id, const std::vector<std::int64_t>& songs) {
        if (id <= 0 || songs.empty() || !MusicApi::ready()) {
            return;
        }
        MusicApi::request<bool>(
                [id, songs](MusicApi::Client& client) { return client.manipulate_playlist_tracks(id, songs, true); },
                [id](MusicApi::Result<bool> result) {
                    if (result && *result) {
                        Notices::add(Notices::Kind::Done, "已收藏到歌单", 2000);
                        if (find(id) != nullptr) {
                            open(id);
                        }
                        return;
                    }
                    Notices::add(Notices::Kind::Failed,
                                 !result ? MusicApi::describe(result.error())
                                         : std::string("收藏失败，歌曲可能已在歌单里"),
                                 3000);
                });
    }

    void removeTracks(std::int64_t id, const std::vector<std::int64_t>& songs) {
        if (id <= 0 || songs.empty() || !MusicApi::ready()) {
            return;
        }
        MusicApi::request<bool>(
                [id, songs](MusicApi::Client& client) { return client.manipulate_playlist_tracks(id, songs, false); },
                [id, songs](MusicApi::Result<bool> result) {
                    if (!result || !*result) {
                        Notices::add(Notices::Kind::Failed,
                                     !result ? MusicApi::describe(result.error()) : std::string("删除失败，请稍后重试"),
                                     3000);
                        return;
                    }
                    Notices::add(Notices::Kind::Done, "已从歌单中删除", 2000);
                    Detail* entry = find(id);
                    if (entry == nullptr) {
                        return;
                    }
                    auto gone = [&songs](std::int64_t song) {
                        return std::find(songs.begin(), songs.end(), song) != songs.end();
                    };
                    size_t before = entry->tracks.size();
                    entry->tracks.erase(
                            std::remove_if(entry->tracks.begin(), entry->tracks.end(),
                                           [&gone](const MusicSearch::Song& song) { return gone(song.id); }),
                            entry->tracks.end());
                    size_t removedResolved = 0;
                    for (size_t i = 0; i < entry->resolved && i < entry->trackIds.size(); i++) {
                        if (gone(entry->trackIds[i])) {
                            removedResolved++;
                        }
                    }
                    entry->trackIds.erase(std::remove_if(entry->trackIds.begin(), entry->trackIds.end(), gone),
                                          entry->trackIds.end());
                    entry->resolved -= std::min(entry->resolved, removedResolved);
                    entry->trackCount = std::max(0, entry->trackCount - (int) (before - entry->tracks.size()));
                });
    }

    void moveTrack(std::int64_t id, size_t from, size_t to) {
        Detail* entry = find(id);
        if (entry == nullptr || from >= entry->tracks.size() || to >= entry->tracks.size() || from == to ||
            !MusicApi::ready()) {
            return;
        }
        std::vector<MusicSearch::Song> oldTracks = entry->tracks;
        std::vector<std::int64_t> oldIds = entry->trackIds;
        MusicSearch::Song moved = entry->tracks[from];
        entry->tracks.erase(entry->tracks.begin() + (std::ptrdiff_t) from);
        entry->tracks.insert(entry->tracks.begin() + (std::ptrdiff_t) to, moved);
        std::vector<std::int64_t>& ids = entry->trackIds;
        auto current = std::find(ids.begin(), ids.end(), moved.id);
        if (current == ids.end()) {
            entry->tracks = oldTracks;
            return;
        }
        ids.erase(current);
        size_t at = ids.size();
        if (to + 1 < entry->tracks.size()) {
            auto next = std::find(ids.begin(), ids.end(), entry->tracks[to + 1].id);
            at = (size_t) (next - ids.begin());
        } else if (to > 0) {
            auto previous = std::find(ids.begin(), ids.end(), entry->tracks[to - 1].id);
            at = previous == ids.end() ? ids.size() : (size_t) (previous - ids.begin()) + 1;
        }
        ids.insert(ids.begin() + (std::ptrdiff_t) at, moved.id);
        std::vector<std::int64_t> order = ids;
        int serial = generation;
        MusicApi::request<bool>(
                [id, order](MusicApi::Client& client) { return client.update_playlist_track_order(id, order); },
                [id, serial, oldTracks = std::move(oldTracks),
                 oldIds = std::move(oldIds)](MusicApi::Result<bool> result) {
                    if (result && *result) {
                        return;
                    }
                    Notices::add(Notices::Kind::Failed,
                                 !result ? MusicApi::describe(result.error()) : std::string("调整顺序失败，请稍后重试"),
                                 3000);
                    Detail* entry = serial == generation ? find(id) : nullptr;
                    if (entry != nullptr) {
                        entry->tracks = oldTracks;
                        entry->trackIds = oldIds;
                    }
                });
    }

    void remove(std::int64_t id) {
        if (id <= 0 || !MusicApi::ready()) {
            return;
        }
        MusicApi::request<bool>(
                [id](MusicApi::Client& client) {
                    std::int64_t ids[] = {id};
                    return client.delete_playlists(ids);
                },
                [](MusicApi::Result<bool> result) {
                    if (result && *result) {
                        Notices::add(Notices::Kind::Done, "歌单已删除", 2000);
                        Library::refresh();
                        return;
                    }
                    Notices::add(Notices::Kind::Failed,
                                 !result ? MusicApi::describe(result.error()) : std::string("删除失败，请稍后重试"),
                                 3000);
                });
    }

    void clear() {
        ++generation;
        savingIds.clear();
        details.clear();
        Comments::clear();
        subscriberLists.clear();
    }
}
