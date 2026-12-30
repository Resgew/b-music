#include "app/music/Users.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>

namespace Users {

    namespace {
        constexpr int PLAYLIST_PAGE = 50;
        constexpr int PEOPLE_PAGE = 30;

        std::unordered_map<std::int64_t, Detail> details;
        std::unordered_map<std::int64_t, PlaylistList> playlistLists;
        std::unordered_map<std::int64_t, People> followLists;
        std::unordered_map<std::int64_t, People> fanLists;
        int generation = 0;
        std::unordered_map<std::int64_t, Record> weekRecords;
        std::unordered_map<std::int64_t, Record> allRecords;

        void loadRecord(std::int64_t id, bool week) {
            Record& entry = (week ? weekRecords : allRecords)[id];
            if (entry.loading || !MusicApi::ready()) {
                return;
            }
            entry.loading = true;
            entry.problem.clear();
            int serial = generation;
            MusicApi::request<std::vector<b_music_base_ncm::PlayRecordItem>>(
                    [id, week](MusicApi::Client& client) { return client.get_user_play_record(id, week); },
                    [id, week, serial](MusicApi::Result<std::vector<b_music_base_ncm::PlayRecordItem>> result) {
                        if (serial != generation) {
                            return;
                        }
                        Record& entry = (week ? weekRecords : allRecords)[id];
                        entry.loading = false;
                        entry.loaded = true;
                        if (!result) {
                            const b_music_base_ncm::Error& error = result.error();
                            entry.problem = error.code == b_music_base_ncm::Errc::ApiError && !error.message.empty()
                                    ? error.message
                                    : MusicApi::describe(error);
                            return;
                        }
                        entry.songs.clear();
                        entry.counts.clear();
                        for (const b_music_base_ncm::PlayRecordItem& item : *result) {
                            MusicSearch::Song track = MusicSearch::songFrom(item.song);
                            track.sourceId = id;
                            track.sourceType = "user";
                            entry.songs.push_back(std::move(track));
                            entry.counts.push_back(item.play_count);
                        }
                    });
        }

        Detail* find(std::int64_t id) {
            auto found = details.find(id);
            return found == details.end() ? nullptr : &found->second;
        }

        void load(std::int64_t id) {
            Detail* entry = find(id);
            if (entry == nullptr || entry->loading || !MusicApi::ready()) {
                return;
            }
            entry->loading = true;
            entry->problem.clear();
            int serial = generation;
            MusicApi::request<b_music_base_ncm::UserDetailResult>(
                    [id](MusicApi::Client& client) { return client.get_user_detail(id); },
                    [id, serial](MusicApi::Result<b_music_base_ncm::UserDetailResult> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr) {
                            return;
                        }
                        entry->loading = false;
                        if (!result || result->code != 200 || result->profile.nickname.empty()) {
                            entry->problem = !result ? MusicApi::describe(result.error())
                                                     : std::string("主页加载失败，请稍后重试");
                            return;
                        }
                        const b_music_base_ncm::UserInfo& profile = result->profile;
                        entry->nickname = profile.nickname;
                        entry->avatar = profile.avatar_url;
                        entry->background = result->background_url;
                        entry->signature = profile.signature;
                        entry->level = result->level;
                        entry->gender = profile.gender;
                        entry->birthday = profile.birthday;
                        entry->province = profile.province;
                        entry->city = profile.city;
                        entry->follows = result->follow_count;
                        entry->fans = result->fan_count;
                        entry->playlistCount = result->playlist_count;
                        entry->listened = result->listen_songs;
                        entry->artistId = result->artist_id;
                        entry->followed = profile.followed;
                        entry->loaded = true;
                    });
        }

        void people(std::unordered_map<std::int64_t, People>& lists, std::int64_t id, bool fansList) {
            auto found = lists.find(id);
            if (found == lists.end() || found->second.loading || !found->second.more || !MusicApi::ready()) {
                return;
            }
            People& list = found->second;
            list.loading = true;
            list.problem.clear();
            int offset = list.offset;
            int serial = generation;
            using Page = b_music_base_ncm::UserListPage;
            MusicApi::request<Page>(
                    [id, offset, fansList, time = list.lastTime](MusicApi::Client& client) -> MusicApi::Result<Page> {
                        if (fansList) {
                            return client.get_user_followers(id, PEOPLE_PAGE, time);
                        }
                        BMN_TRY_ASSIGN(auto users, client.get_user_follows(id, PEOPLE_PAGE, offset));
                        bool more = users.size() >= PEOPLE_PAGE;
                        return Page{std::move(users), 0, more};
                    },
                    [id, offset, serial, fansList](MusicApi::Result<Page> result) {
                        auto& lists = fansList ? fanLists : followLists;
                        auto found = serial == generation ? lists.find(id) : lists.end();
                        if (found == lists.end() || found->second.offset != offset) {
                            return;
                        }
                        People& list = found->second;
                        list.loading = false;
                        if (!result) {
                            list.problem = MusicApi::describe(result.error());
                            return;
                        }
                        for (const auto& user : result->users) {
                            list.items.push_back({user.user_id, user.nickname, user.avatar_url, user.signature});
                        }
                        list.offset = offset + (int) result->users.size();
                        list.lastTime = result->last_time;
                        list.more = result->more;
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
        playlistLists.erase(id);
        followLists.erase(id);
        fanLists.erase(id);
        Detail* entry = find(id);
        if (entry == nullptr) {
            get(id);
            return;
        }
        entry->problem.clear();
        load(id);
    }

    const PlaylistList& playlists(std::int64_t id) {
        static const PlaylistList empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = playlistLists.try_emplace(id);
        if (inserted) {
            morePlaylists(id);
        }
        return found->second;
    }

    void morePlaylists(std::int64_t id) {
        auto found = playlistLists.find(id);
        if (found == playlistLists.end() || found->second.loading || !found->second.more || !MusicApi::ready()) {
            return;
        }
        PlaylistList& list = found->second;
        list.loading = true;
        list.problem.clear();
        int offset = list.offset;
        int serial = generation;
        MusicApi::request<b_music_base_ncm::UserPlaylistsResult>(
                [id, offset](MusicApi::Client& client) { return client.get_user_playlists(id, PLAYLIST_PAGE, offset); },
                [id, offset, serial](MusicApi::Result<b_music_base_ncm::UserPlaylistsResult> result) {
                    auto found = serial == generation ? playlistLists.find(id) : playlistLists.end();
                    if (found == playlistLists.end() || found->second.offset != offset) {
                        return;
                    }
                    PlaylistList& list = found->second;
                    list.loading = false;
                    if (!result || !result->is_success) {
                        list.problem =
                                !result ? MusicApi::describe(result.error()) : std::string("歌单加载失败，请稍后重试");
                        return;
                    }
                    for (const b_music_base_ncm::PlaylistSummary& summary : result->playlists) {
                        MusicSearch::Playlist playlist = MusicSearch::playlistFrom(summary);
                        if (summary.creator.user_id == id) {
                            list.created.push_back(std::move(playlist));
                        } else {
                            list.collected.push_back(std::move(playlist));
                        }
                    }
                    list.offset = offset + (int) result->playlists.size();
                    list.more = result->more && !result->playlists.empty();
                });
    }

    const People& follows(std::int64_t id) {
        static const People empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = followLists.try_emplace(id);
        if (inserted) {
            people(followLists, id, false);
        }
        return found->second;
    }

    void moreFollows(std::int64_t id) {
        people(followLists, id, false);
    }

    const People& fans(std::int64_t id) {
        static const People empty;
        if (id <= 0) {
            return empty;
        }
        auto [found, inserted] = fanLists.try_emplace(id);
        if (inserted) {
            people(fanLists, id, true);
        }
        return found->second;
    }

    void moreFans(std::int64_t id) {
        people(fanLists, id, true);
    }

    void follow(std::int64_t id, bool on) {
        Detail* entry = find(id);
        if (entry == nullptr) {
            return;
        }
        auto apply = [](std::int64_t user, bool state) {
            Detail* entry = find(user);
            if (entry != nullptr && entry->followed != state) {
                entry->followed = state;
                entry->fans = std::max(0, entry->fans + (state ? 1 : -1));
            }
        };
        apply(id, on);
        int serial = generation;
        MusicApi::request<bool>([id, on](MusicApi::Client& client) { return client.follow_user(id, on); },
                                [id, on, serial, apply](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        Notices::add(Notices::Kind::Done, on ? "已关注" : "已取消关注", 2000);
                                        return;
                                    }
                                    if (serial == generation) {
                                        apply(id, !on);
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }

    const Record& record(std::int64_t id, bool week) {
        static const Record empty;
        if (id <= 0) {
            return empty;
        }
        Record& entry = (week ? weekRecords : allRecords)[id];
        if (!entry.loaded && !entry.loading && entry.problem.empty()) {
            loadRecord(id, week);
        }
        return entry;
    }

    void reloadRecord(std::int64_t id, bool week) {
        if (id > 0) {
            loadRecord(id, week);
        }
    }

    void clear() {
        ++generation;
        weekRecords.clear();
        allRecords.clear();
        details.clear();
        playlistLists.clear();
        followLists.clear();
        fanLists.clear();
    }
}
