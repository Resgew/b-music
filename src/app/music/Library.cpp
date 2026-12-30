#include "app/music/Library.h"
#include "app/music/Account.h"
#include "app/music/Albums.h"
#include "app/music/Artists.h"
#include "app/music/Home.h"
#include "app/music/Messages.h"
#include "app/music/Together.h"
#include "app/music/Events.h"
#include "app/music/Shelf.h"
#include "app/music/Users.h"
#include "app/music/MusicApi.h"
#include "app/music/Playlists.h"
#include "app/music/Podcasts.h"
#include "app/music/Share.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace Library {

    namespace {
        constexpr int PAGE_SIZE = 100;
        constexpr int MAX_PLAYLISTS = 2000;
        constexpr int LIKED_TYPE = 5;
        constexpr size_t NAME_LIMIT = 18;
        constexpr long long UNDO_MS = 6000;

        std::vector<Playlist> createdList;
        std::vector<Playlist> subscribedList;
        std::int64_t likedId = 0;
        std::unordered_set<std::int64_t> likedSongs;
        int generation = 0;

        std::string reason(const b_music_base_ncm::Error& error) {
            bool readable = !error.message.empty() && (unsigned char) error.message[0] >= 0x80;
            return error.code == b_music_base_ncm::Errc::ApiError && readable ? error.message
                                                                              : MusicApi::describe(error);
        }

        std::string brief(const std::string& name) {
            size_t count = 0;
            size_t at = 0;
            while (at < name.size() && count < NAME_LIMIT) {
                at++;
                while (at < name.size() && ((unsigned char) name[at] & 0xC0) == 0x80) {
                    at++;
                }
                count++;
            }
            return at < name.size() ? name.substr(0, at) + "\xE2\x80\xA6" : name;
        }
    }

    const std::vector<Playlist>& created() {
        return createdList;
    }

    const std::vector<Playlist>& subscribed() {
        return subscribedList;
    }

    std::int64_t liked() {
        return likedId;
    }

    std::int64_t sample() {
        return likedSongs.empty() ? 0 : *likedSongs.begin();
    }

    void refresh() {
        std::int64_t uid = Account::profile().userId;
        if (uid <= 0) {
            clear();
            return;
        }
        int serial = ++generation;
        MusicApi::post(
                [uid, serial](MusicApi::Client& client, std::stop_token stop) -> AsyncTasks::Continuation {
                    std::vector<Playlist> mine;
                    std::vector<Playlist> others;
                    std::int64_t likedPlaylist = 0;
                    bool loaded = false;
                    for (int offset = 0; offset < MAX_PLAYLISTS && !stop.stop_requested();) {
                        auto page = client.get_user_playlists(uid, PAGE_SIZE, offset);
                        if (!page || !page->is_success) {
                            break;
                        }
                        loaded = true;
                        for (const b_music_base_ncm::PlaylistSummary& summary : page->playlists) {
                            if (summary.creator.user_id == uid && summary.special_type == LIKED_TYPE) {
                                likedPlaylist = summary.id;
                                continue;
                            }
                            Playlist entry{summary.id, summary.name, summary.cover_img_url};
                            (summary.creator.user_id == uid ? mine : others).push_back(std::move(entry));
                        }
                        if (!page->more || page->playlists.empty()) {
                            break;
                        }
                        offset += (int) page->playlists.size();
                    }
                    if (stop.stop_requested()) {
                        return nullptr;
                    }
                    auto likedResult = client.get_like_list(uid, likedPlaylist);
                    bool likedLoaded = likedResult.has_value();
                    std::unordered_set<std::int64_t> likedSet;
                    if (likedLoaded) {
                        likedSet.insert(likedResult->begin(), likedResult->end());
                    }
                    if (!loaded && !likedLoaded) {
                        return nullptr;
                    }
                    return [serial, loaded, mine = std::move(mine), others = std::move(others), likedPlaylist,
                            likedLoaded, likedSet = std::move(likedSet)]() mutable {
                        if (serial != generation) {
                            return;
                        }
                        if (loaded) {
                            createdList = std::move(mine);
                            subscribedList = std::move(others);
                            likedId = likedPlaylist;
                        }
                        if (likedLoaded) {
                            likedSongs = std::move(likedSet);
                        }
                    };
                },
                nullptr);
    }

    void clear() {
        ++generation;
        Playlists::clear();
        Albums::clear();
        Artists::clear();
        Users::clear();
        Home::clear();
        Events::clear();
        Shelf::clear();
        Podcasts::clear();
        Messages::clear();
        Share::clear();
        Together::clear();
        createdList.clear();
        subscribedList.clear();
        likedId = 0;
        likedSongs.clear();
    }

    void create(const std::string& name, bool secret, std::function<void(std::int64_t, const std::string&)> done) {
        if (!MusicApi::ready()) {
            if (done) {
                done(0, "暂时无法创建，请稍后重试");
            }
            return;
        }
        int serial = generation;
        MusicApi::request<b_music_base_ncm::PlaylistSummary>(
                [name, secret](MusicApi::Client& client) { return client.create_playlist(name, secret); },
                [serial, done](MusicApi::Result<b_music_base_ncm::PlaylistSummary> result) {
                    if (!result || result->id <= 0) {
                        if (done) {
                            done(0, !result ? reason(result.error()) : std::string("创建失败，请稍后重试"));
                        }
                        return;
                    }
                    if (serial == generation) {
                        createdList.insert(createdList.begin(),
                                           Playlist{result->id, result->name, result->cover_img_url});
                    }
                    if (done) {
                        done(result->id, std::string());
                    }
                });
    }

    void move(size_t from, size_t to) {
        if (from >= createdList.size() || to >= createdList.size() || from == to || !MusicApi::ready()) {
            return;
        }
        std::vector<Playlist> before = createdList;
        Playlist moved = createdList[from];
        createdList.erase(createdList.begin() + (std::ptrdiff_t) from);
        createdList.insert(createdList.begin() + (std::ptrdiff_t) to, std::move(moved));
        std::vector<std::int64_t> ids;
        if (likedId > 0) {
            ids.push_back(likedId);
        }
        for (const Playlist& playlist : createdList) {
            ids.push_back(playlist.id);
        }
        int serial = generation;
        MusicApi::request<bool>([ids](MusicApi::Client& client) { return client.update_playlist_order(ids); },
                                [serial, before = std::move(before)](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        return;
                                    }
                                    Notices::add(Notices::Kind::Failed,
                                                 !result ? MusicApi::describe(result.error())
                                                         : std::string("调整顺序失败，请稍后重试"),
                                                 3000);
                                    if (serial == generation) {
                                        createdList = before;
                                    }
                                });
    }

    bool likes(std::int64_t song) {
        return likedSongs.count(song) != 0;
    }

    void likeMany(const std::vector<std::int64_t>& songs, bool on) {
        if (!MusicApi::ready() || likedId <= 0) {
            Notices::add(Notices::Kind::Failed, "暂时无法访问我喜欢的音乐", 2000);
            return;
        }
        std::vector<std::int64_t> changes;
        for (auto id : songs) {
            if (id > 0 && (!on || !likes(id))) {
                changes.push_back(id);
            }
        }
        if (changes.empty()) {
            Notices::add(Notices::Kind::Info, "所选歌曲已在我喜欢的音乐中", 2000);
            return;
        }
        auto id = likedId;
        MusicApi::request<bool>(
                [id, changes, on](MusicApi::Client& client) {
                    return client.manipulate_playlist_tracks(id, changes, on);
                },
                [id, changes, on, serial = generation](MusicApi::Result<bool> result) {
                    if (serial != generation || id != likedId) {
                        return;
                    }
                    if (!result || !*result) {
                        Notices::add(Notices::Kind::Failed, result ? "更新喜欢的歌曲失败" : reason(result.error()), 3000);
                        return;
                    }
                    for (auto song : changes) {
                        if (on) {
                            likedSongs.insert(song);
                        } else {
                            likedSongs.erase(song);
                        }
                    }
                    Playlists::open(id);
                    std::string text = on ? "已喜欢 " : "已取消喜欢 ";
                    Notices::add(Notices::Kind::Done, text + std::to_string(changes.size()) + " 首歌曲", 2000);
                });
    }

    void like(std::int64_t song, bool on, const std::string& name) {
        if (on) {
            likedSongs.insert(song);
        } else if (likedSongs.erase(song) > 0) {
            std::string title = brief(name);
            Notices::offer(
                    Notices::Kind::Info,
                    title.empty() ? std::string("已取消喜欢") : "已取消喜欢《" + title + "》", "撤销",
                    "已恢复喜欢", [song] { like(song, true); }, UNDO_MS);
        }
        int serial = generation;
        std::int64_t uid = Account::profile().userId;
        MusicApi::request<bool>([song, on, uid](MusicApi::Client& client) { return client.like_song(song, on, uid); },
                                [song, on, serial](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        return;
                                    }
                                    if (serial == generation) {
                                        if (on) {
                                            likedSongs.erase(song);
                                        } else {
                                            likedSongs.insert(song);
                                        }
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }

    bool owns(std::int64_t playlist) {
        if (playlist == likedId) {
            return true;
        }
        return std::any_of(createdList.begin(), createdList.end(),
                           [playlist](const Playlist& entry) { return entry.id == playlist; });
    }

    bool subscribes(std::int64_t playlist) {
        return std::any_of(subscribedList.begin(), subscribedList.end(),
                           [playlist](const Playlist& entry) { return entry.id == playlist; });
    }

    void subscribe(const Playlist& playlist, bool on) {
        auto place = [](const Playlist& entry, bool add) {
            subscribedList.erase(std::remove_if(subscribedList.begin(), subscribedList.end(),
                                                [&entry](const Playlist& other) { return other.id == entry.id; }),
                                 subscribedList.end());
            if (add) {
                subscribedList.insert(subscribedList.begin(), entry);
            }
        };
        place(playlist, on);
        int serial = generation;
        std::int64_t id = playlist.id;
        MusicApi::request<bool>([id, on](MusicApi::Client& client) { return client.subscribe_playlist(id, on); },
                                [playlist, on, serial, place](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        return;
                                    }
                                    if (serial == generation) {
                                        place(playlist, !on);
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }
}
