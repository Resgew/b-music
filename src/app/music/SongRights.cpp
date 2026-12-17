#include "app/music/SongRights.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SongRights {

    namespace {
        using Clock = std::chrono::steady_clock;
        using MusicSearch::Copyright;
        using Details = std::vector<b_music_base_ncm::MusicDetail>;

        struct Entry {
            Copyright status = Copyright::Unknown;
            bool waiting = true;
            Clock::time_point retryAt;
        };

        struct Action {
            std::vector<std::int64_t> ids;
            std::function<void()> run;
        };

        std::atomic_bool unblockEnabled = true;
        std::unordered_map<std::int64_t, Entry> entries;
        std::deque<std::int64_t> queued;
        std::deque<Action> actions;
        std::uint64_t session = 0;
        bool loading = false;
        bool dispatching = false;

        void syncSession() {
            if (session != MusicApi::sessionId()) {
                session = MusicApi::sessionId();
                entries.clear();
                queued.clear();
                loading = false;
            }
        }

        bool waiting(std::int64_t id) {
            auto it = entries.find(id);
            return it != entries.end() && it->second.waiting;
        }

        Copyright resolve(const MusicSearch::Song& song, bool* pending = nullptr) {
            if (unblock() || song.id <= 0 || !song.file.empty()) {
                return Copyright::Exempt;
            }
            syncSession();
            if (song.copyright != Copyright::Unknown && (!song.copyrightSession || song.copyrightSession == session)) {
                return song.copyright;
            }
            if (!MusicApi::ready()) {
                return Copyright::Unknown;
            }
            auto [it, inserted] = entries.try_emplace(song.id);
            Entry& entry = it->second;
            if (inserted ||
                (!dispatching && actions.empty() && entry.retryAt != Clock::time_point{} &&
                 Clock::now() >= entry.retryAt)) {
                queued.push_back(song.id);
                entry = {};
            }
            if (pending) {
                *pending = entry.waiting;
            }
            return entry.status;
        }
    }

    void setUnblock(bool enabled) {
        unblockEnabled = enabled;
    }

    bool unblock() {
        return unblockEnabled;
    }

    bool missing(const MusicSearch::Song& song) {
        return resolve(song) == Copyright::Missing;
    }

    bool pending(const MusicSearch::Song& song) {
        bool checking = false;
        resolve(song, &checking);
        return checking;
    }

    bool pending(std::span<const MusicSearch::Song> songs) {
        bool checking = false;
        for (const auto& song : songs) {
            checking |= pending(song);
        }
        return checking;
    }

    void whenReady(const MusicSearch::Song& song, std::function<void()> action) {
        auto it = std::find(queued.begin(), queued.end(), song.id);
        if (it != queued.end()) {
            std::iter_swap(queued.begin(), it);
        }
        actions.push_back({{song.id}, std::move(action)});
    }

    void whenReady(std::span<const MusicSearch::Song> songs, std::function<void()> action) {
        Action batch{{}, std::move(action)};
        for (const auto& song : songs) {
            if (waiting(song.id)) {
                batch.ids.push_back(song.id);
            }
        }
        actions.push_back(std::move(batch));
    }

    void poll() {
        syncSession();
        if (!MusicApi::ready() || (!unblock() && (loading || Account::restoring()))) {
            return;
        }
        dispatching = true;
        for (size_t n = actions.size(); n > 0; n--) {
            auto action = std::move(actions.front());
            actions.pop_front();
            if (unblock() || std::none_of(action.ids.begin(), action.ids.end(), waiting)) {
                action.run();
            } else {
                actions.push_back(std::move(action));
            }
        }
        dispatching = false;
        if (loading || queued.empty() || unblock()) {
            return;
        }
        loading = true;
        size_t count = std::min(BATCH, queued.size());
        std::vector<std::int64_t> ids(queued.begin(), queued.begin() + count);
        queued.erase(queued.begin(), queued.begin() + count);
        MusicApi::request<Details>([ids](MusicApi::Client& client) { return client.get_songs_detail(ids); },
                                   [generation = session, ids](MusicApi::Result<Details> result) {
                                       if (generation != MusicApi::sessionId()) {
                                           return;
                                       }
                                       loading = false;
                                       auto retry =
                                               result ? Clock::time_point{} : Clock::now() + std::chrono::seconds(30);
                                       for (auto id : ids) {
                                           entries[id] = {Copyright::Unknown, false, retry};
                                       }
                                       if (result) {
                                           for (const auto& detail : *result) {
                                               if (std::find(ids.begin(), ids.end(), detail.song_id) != ids.end()) {
                                                   entries[detail.song_id].status = MusicSearch::copyrightOf(detail);
                                               }
                                           }
                                       }
                                   });
    }
}
