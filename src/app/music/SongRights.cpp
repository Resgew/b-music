#include "app/music/SongRights.h"
#include "app/music/Account.h"
#include "app/music/MusicApi.h"
#include "app/player/Player.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <unordered_map>
#include <utility>

namespace SongRights {

    namespace {
        using Clock = std::chrono::steady_clock;
        using MusicSearch::Copyright;
        using Details = std::vector<b_music_base_ncm::MusicDetail>;

        struct Entry {
            Copyright status = Copyright::Unknown;
            Clock::time_point retryAt;
        };

        struct Action {
            size_t after;
            std::function<void()> run;
        };

        constexpr size_t BATCH = 100;
        std::unordered_map<std::int64_t, Entry> entries;
        std::deque<std::int64_t> queued;
        std::deque<Action> actions;
        std::uint64_t session = 0;
        size_t completed = 0;
        bool loading = false;

        void syncSession() {
            if (session != MusicApi::sessionId()) {
                session = MusicApi::sessionId();
                entries.clear();
                queued.clear();
                actions.clear();
                completed = 0;
                loading = false;
            }
        }

        Copyright lookup(const MusicSearch::Song& song, bool* waiting = nullptr) {
            if (Player::unblock() || song.id <= 0 || !song.file.empty() || song.copyright == Copyright::Exempt) {
                return Copyright::Exempt;
            }
            if (song.copyright != Copyright::Unknown || !MusicApi::ready()) {
                return song.copyright;
            }
            syncSession();
            Entry& entry = entries[song.id];
            if (entry.status == Copyright::Unknown && Clock::now() >= entry.retryAt) {
                queued.push_back(song.id);
                entry.retryAt = Clock::time_point::max();
            }
            if (waiting) {
                *waiting = entry.retryAt == Clock::time_point::max();
            }
            return entry.status;
        }
    }

    bool pending(const MusicSearch::Song& song) {
        bool waiting = false;
        lookup(song, &waiting);
        return waiting;
    }

    bool pending(std::span<const MusicSearch::Song> songs) {
        bool waiting = false;
        for (const auto& song : songs) {
            waiting |= pending(song);
        }
        return waiting;
    }

    void whenReady(std::function<void()> action) {
        actions.push_back({completed + queued.size(), std::move(action)});
    }

    void poll() {
        syncSession();
        while (!actions.empty() && (Player::unblock() || actions.front().after <= completed)) {
            auto action = std::move(actions.front().run);
            actions.pop_front();
            action();
        }
        if (loading || queued.empty() || Player::unblock() || Account::restoring() || !MusicApi::ready()) {
            return;
        }
        loading = true;
        size_t count = std::min(BATCH, queued.size());
        std::vector<std::int64_t> ids(queued.begin(), queued.begin() + count);
        MusicApi::request<Details>(
                [ids](MusicApi::Client& client) { return client.get_songs_detail(ids); },
                [generation = session, count](MusicApi::Result<Details> result) {
                    if (generation != MusicApi::sessionId()) {
                        return;
                    }
                    loading = false;
                    std::unordered_map<std::int64_t, Copyright> found;
                    if (result) {
                        for (const auto& detail : *result) {
                            found[detail.song_id] = MusicSearch::copyrightOf(detail);
                        }
                    }
                    auto retry = Clock::now() + std::chrono::seconds(30);
                    for (size_t i = 0; i < count; i++) {
                        auto id = queued.front();
                        queued.pop_front();
                        entries[id] = {found[id], retry};
                    }
                    completed += count;
                });
    }
}

namespace Player {

    bool copyrightLocked(const MusicSearch::Song& song) {
        return SongRights::lookup(song) == MusicSearch::Copyright::Missing;
    }
}
