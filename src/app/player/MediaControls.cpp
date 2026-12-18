#include "app/player/MediaControls.h"

#include "app/music/CoverCache.h"
#include "app/system/AsyncTasks.h"
#include "app/player/MediaControlsBackend.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <vector>

namespace MediaControls {

    namespace {
        constexpr double REFRESH_SECONDS = 5.0;
        constexpr double KEY_GUARD_SECONDS = 0.4;

        using Clock = std::chrono::steady_clock;

        struct Request {
            Command command;
            double value;
        };

        std::mutex requestLock;
        std::vector<Request> requests;
        bool started = false;
        Track shown;
        bool trackSent = false;
        Timeline sent;
        bool timelineSent = false;
        std::uint64_t seekMark = 0;
        Clock::time_point sentAt;
        Clock::time_point keyAt;
        Clock::time_point progressAt;

        double since(Clock::time_point at) {
            return std::chrono::duration<double>(Clock::now() - at).count();
        }

        AsyncTasks covers;
        std::string source;
        std::shared_ptr<const CoverCache::Image> image;
        Clock::time_point retry;
        std::vector<std::string> loading;

        void pollCover() {
            auto song = Player::current();
            if (song ? source != song->cover : !source.empty()) {
                source = song ? song->cover : std::string();
                image.reset();
                retry = {};
            }
            covers.poll();
            if (source.empty() || image || Clock::now() < retry || loading.size() >= 3 ||
                std::find(loading.begin(), loading.end(), source) != loading.end()) {
                return;
            }
            loading.push_back(source);
            covers.run([url = source](std::stop_token stop) {
                auto result = CoverCache::load(url, stop);
                return [url, result] {
                    std::erase(loading, url);
                    if (url == source) {
                        image = result;
                        retry = Clock::now() + std::chrono::seconds(30);
                    }
                };
            }, [url = source](const std::string&) {
                return [url] {
                    std::erase(loading, url);
                    if (source == url) {
                        retry = Clock::now() + std::chrono::seconds(30);
                    }
                };
            });
        }

        Track describe() {
            Track track;
            const MusicSearch::Song* song = Player::current();
            if (song == nullptr) {
                return track;
            }
            track.id = song->id;
            track.title = song->name;
            track.artist = song->artists;
            track.artists = song->artistNames;
            if (track.artists.empty() && !song->artists.empty()) {
                track.artists.push_back(song->artists);
            }
            track.album = song->album;
            if (image && song->cover == source) {
                track.cover = image;
            }
            track.duration = (double) song->durationMs / 1000.0;
            return track;
        }

        bool same(const Track& a, const Track& b) {
            return a.id == b.id && a.title == b.title && a.artist == b.artist && a.album == b.album &&
                    a.cover == b.cover;
        }

        Status status() {
            if (Player::current() == nullptr) {
                return Status::Stopped;
            }
            switch (Player::state()) {
                case Player::State::Playing: return Status::Playing;
                case Player::State::Paused: return Status::Paused;
                case Player::State::Loading: return Status::Changing;
                default: return Status::Stopped;
            }
        }

        void run(const Request& request) {
            bool button = request.command != Command::Seek && request.command != Command::Rate &&
                    request.command != Command::Volume;
            if (button && since(keyAt) < KEY_GUARD_SECONDS) {
                return;
            }
            switch (request.command) {
                case Command::Play:
                    if (Player::state() != Player::State::Playing) {
                        Player::resume();
                    }
                    break;
                case Command::Pause:
                case Command::Stop: Player::pause(); break;
                case Command::Toggle: Player::toggle(); break;
                case Command::Next: Player::next(); break;
                case Command::Previous: Player::previous(); break;
                case Command::Seek:
                    if (Player::current() != nullptr) {
                        Player::seek(std::max(0.0, request.value));
                    }
                    break;
                case Command::Rate:
                    if (request.value > 0.0) {
                        Player::setSpeed(request.value);
                    }
                    break;
                case Command::Volume:
                    Player::setVolume((float) std::clamp(request.value, 0.0, 1.0));
                    if (Player::muted()) {
                        Player::setMuted(false);
                    }
                    Player::remember();
                    break;
            }
        }
    }

    void post(Command command, double value) {
        std::lock_guard<std::mutex> guard(requestLock);
        requests.push_back({command, value});
    }

    double position() {
        return Player::position();
    }

    double volume() {
        return Player::muted() ? 0.0 : (double) Player::volume();
    }

    const Track& shownTrack() {
        return shown;
    }

    const Timeline& shownTimeline() {
        return sent;
    }

    void start(void* window) {
        if (started) {
            return;
        }
        started = Backend::open(window);
        trackSent = false;
        timelineSent = false;
    }

    std::shared_ptr<const Pixels> artwork() {
        auto song = Player::current();
        return song && image && source == song->cover ? image->pixels : nullptr;
    }

    bool artworkPending() {
        auto song = Player::current();
        return song && !song->cover.empty() &&
                (source != song->cover || (!image && Clock::now() >= retry));
    }

    void poll() {
        pollCover();
        if (!started) {
            return;
        }
        Backend::pump();
        std::vector<Request> ready;
        {
            std::lock_guard<std::mutex> guard(requestLock);
            ready.swap(requests);
        }
        for (const Request& request : ready) {
            run(request);
        }
        Track track = describe();
        if (!trackSent || !same(track, shown)) {
            shown = track;
            trackSent = true;
            timelineSent = false;
            Backend::track(shown);
        }
        Timeline now;
        now.status = status();
        now.position = Player::position();
        now.duration = Player::duration();
        now.rate = Player::speed();
        if (since(progressAt) >= 1.0 || !timelineSent || now.status != sent.status) {
            Backend::progress(Json::boolean(Config::data(), "desktopIconProgress", true) ? now : Timeline{});
            progressAt = Clock::now();
        }
        bool seeked = Player::seeks() != seekMark;
        seekMark = Player::seeks();
        bool changed = !timelineSent || now.status != sent.status || std::fabs(now.duration - sent.duration) > 0.5 ||
                std::fabs(now.rate - sent.rate) > 1e-6;
        bool drifted = now.status == Status::Playing && since(sentAt) >= REFRESH_SECONDS;
        if (changed || seeked || drifted) {
            sent = now;
            timelineSent = true;
            sentAt = Clock::now();
            Backend::timeline(sent, seeked);
        }
    }

    void noteKey() {
        keyAt = Clock::now();
    }

    void stop() {
        covers.stop();
        image.reset();
        if (!started) {
            return;
        }
        Backend::close();
        started = false;
        std::lock_guard<std::mutex> guard(requestLock);
        requests.clear();
    }
}
