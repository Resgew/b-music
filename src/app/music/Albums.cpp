#include "app/music/Albums.h"
#include "app/music/Comments.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <utility>

namespace Albums {

    namespace {
        std::unordered_map<std::int64_t, Detail> details;
        int generation = 0;

        Detail* find(std::int64_t id) {
            auto found = details.find(id);
            return found == details.end() ? nullptr : &found->second;
        }

        std::string joined(const std::vector<std::string>& names) {
            std::string out;
            for (const std::string& name : names) {
                if (!out.empty()) {
                    out += " / ";
                }
                out += name;
            }
            return out;
        }

        void dynamic(std::int64_t id) {
            int serial = generation;
            MusicApi::request<b_music_base_ncm::AlbumDynamicResult>(
                    [id](MusicApi::Client& client) { return client.get_album_dynamic(id); },
                    [id, serial](MusicApi::Result<b_music_base_ncm::AlbumDynamicResult> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr || !result || result->code != 200) {
                            return;
                        }
                        entry->subscribed = result->subscribed;
                        entry->subscribers = result->sub_count;
                        entry->comments = std::max(entry->comments, result->comment_count);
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
            MusicApi::request<b_music_base_ncm::AlbumDetailResult>(
                    [id](MusicApi::Client& client) { return client.get_album_detail(id); },
                    [id, serial](MusicApi::Result<b_music_base_ncm::AlbumDetailResult> result) {
                        Detail* entry = serial == generation ? find(id) : nullptr;
                        if (entry == nullptr) {
                            return;
                        }
                        entry->loading = false;
                        if (!result || !result->is_success) {
                            entry->problem = !result ? MusicApi::describe(result.error())
                                                     : std::string("专辑加载失败，请稍后重试");
                            return;
                        }
                        entry->name = result->name;
                        entry->cover = result->pic_url;
                        entry->description = result->description;
                        entry->company = result->company;
                        entry->kind = result->sub_type;
                        entry->artistNames = result->artists;
                        entry->artistIds = result->artist_ids;
                        entry->artistIds.resize(entry->artistNames.size(), 0);
                        entry->artists = joined(result->artists);
                        entry->published = result->publish_time;
                        entry->size = result->size;
                        entry->comments = std::max(entry->comments, result->comment_count);
                        entry->tracks.clear();
                        for (const b_music_base_ncm::MusicDetail& song : result->songs) {
                            MusicSearch::Song track = MusicSearch::songFrom(song);
                            if (track.cover.empty()) {
                                track.cover = entry->cover;
                            }
                            track.sourceId = id;
                            track.sourceType = "album";
                            entry->tracks.push_back(std::move(track));
                        }
                        entry->loaded = true;
                    });
            dynamic(id);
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
        entry->problem.clear();
        Comments::reset(Comments::Kind::Album, id);
        load(id);
    }

    void subscribe(std::int64_t id, bool on) {
        Detail* entry = find(id);
        if (entry == nullptr) {
            return;
        }
        auto apply = [](std::int64_t album, bool state) {
            Detail* entry = find(album);
            if (entry != nullptr && entry->subscribed != state) {
                entry->subscribed = state;
                entry->subscribers = std::max<std::int64_t>(0, entry->subscribers + (state ? 1 : -1));
            }
        };
        apply(id, on);
        int serial = generation;
        MusicApi::request<bool>([id, on](MusicApi::Client& client) { return client.subscribe_album(id, on); },
                                [id, on, serial, apply](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        Notices::add(Notices::Kind::Done, on ? "已收藏专辑" : "已取消收藏", 2000);
                                        return;
                                    }
                                    if (serial == generation) {
                                        apply(id, !on);
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }

    void clear() {
        ++generation;
        details.clear();
    }
}
