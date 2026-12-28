#include "app/player/MediaControls.h"

#include "app/music/CoverCache.h"
#include "app/system/AsyncTasks.h"
#include "app/player/MediaControlsBackend.h"
#include "app/player/MvPlayer.h"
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

        void pollCover(std::string_view cover) {
            if (source != cover) {
                source = cover;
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

        Track describe(const Playback& current) {
            Track track;
            if (!current.loaded()) {
                return track;
            }
            track.video = current.video;
            track.title = current.title;
            if (current.video) {
                track.id = MvPlayer::id();
                track.artist = MvPlayer::artist();
                track.duration = MvPlayer::duration();
            } else {
                track.id = current.song->id;
                track.artist = current.song->artists;
                track.artists = current.song->artistNames;
                track.album = current.song->album;
                track.duration = (double) current.song->durationMs / 1000.0;
            }
            if (track.artists.empty() && !track.artist.empty()) {
                track.artists.push_back(track.artist);
            }
            if (image && current.cover == source) {
                track.cover = image;
            }
            return track;
        }

        bool same(const Track& a, const Track& b) {
            return a.video == b.video && a.id == b.id && a.title == b.title && a.artist == b.artist &&
                    a.album == b.album && a.cover == b.cover;
        }

        Status status(const Playback& current) {
            if (current.video) {
                switch (MvPlayer::state()) {
                    case MvPlayer::State::Playing: return Status::Playing;
                    case MvPlayer::State::Paused: return Status::Paused;
                    case MvPlayer::State::Loading: return current.playing ? Status::Changing : Status::Paused;
                    default: return Status::Stopped;
                }
            }
            if (!current.song) {
                return Status::Stopped;
            }
            switch (Player::state()) {
                case Player::State::Playing: return Status::Playing;
                case Player::State::Paused: return Status::Paused;
                case Player::State::Loading: return current.playing ? Status::Changing : Status::Paused;
                default: return Status::Stopped;
            }
        }

        void pump() {
            Backend::pump();
            std::vector<Request> ready;
            {
                std::lock_guard<std::mutex> guard(requestLock);
                ready.swap(requests);
            }
            if (trackSent && (shown.video != MvPlayer::active() || (shown.video && shown.id != MvPlayer::id()))) {
                // These commands belong to the media still displayed by the system.
                keyAt = {};
                return;
            }
            for (const Request& request : ready) {
                bool button = request.command != Command::Seek && request.command != Command::Rate &&
                        request.command != Command::Volume;
                if (!button || since(keyAt) >= KEY_GUARD_SECONDS) {
                    dispatch(request.command, request.value);
                }
            }
        }
    }

    Playback playback() {
        Playback current;
        if (MvPlayer::active()) {
            current.video = true;
            current.playing = MvPlayer::willPause();
            current.title = MvPlayer::title().empty() ? std::string_view("MV") : MvPlayer::title();
            current.cover = MvPlayer::info().cover;
        } else if (const auto* song = Player::current()) {
            current.song = song;
            current.playing = Player::willPause();
            current.title = song->name;
            current.cover = song->cover;
        }
        return current;
    }

    void dispatch(Command command, double value) {
        const Playback current = playback();
        switch (command) {
            case Command::Play:
            case Command::Pause:
            case Command::Stop:
            case Command::Toggle: {
                bool play = command == Command::Toggle ? !current.playing : command == Command::Play;
                if (current.loaded() && play != current.playing) {
                    if (current.video) {
                        MvPlayer::toggle();
                    } else {
                        Player::toggle();
                    }
                }
                break;
            }
            case Command::Next:
                if (current.song) Player::next();
                break;
            case Command::Previous:
                if (current.song) Player::previous();
                break;
            case Command::Seek:
                if (current.video) {
                    MvPlayer::seek(value);
                } else if (current.song) {
                    Player::seek(std::max(0.0, value));
                }
                break;
            case Command::Rate:
                if (value > 0.0) {
                    if (current.video) {
                        MvPlayer::setSpeed(value);
                    } else {
                        Player::setSpeed(value);
                    }
                }
                break;
            case Command::Volume:
                Player::setVolume((float) std::clamp(value, 0.0, 1.0));
                if (Player::muted()) {
                    Player::setMuted(false);
                }
                Player::remember();
                break;
        }
    }

    void post(Command command, double value) {
        std::lock_guard<std::mutex> guard(requestLock);
        requests.push_back({command, value});
    }

    double position() {
        return MvPlayer::active() ? MvPlayer::position() : Player::position();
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
        return image && source == playback().cover ? image->pixels : nullptr;
    }

    bool artworkPending() {
        auto cover = playback().cover;
        return !cover.empty() && (source != cover || (!image && Clock::now() >= retry));
    }

    void poll() {
        if (started) {
            pump();
        }
        const Playback current = playback();
        pollCover(current.cover);
        if (!started) {
            return;
        }
        Track track = describe(current);
        if (!trackSent || !same(track, shown)) {
            shown = track;
            trackSent = true;
            timelineSent = false;
            Backend::track(shown);
        }
        Timeline now;
        now.status = status(current);
        now.position = position();
        now.duration = current.video ? track.duration : Player::duration();
        now.rate = current.video ? MvPlayer::speed() : Player::speed();
        std::uint64_t seeks = current.video ? MvPlayer::seeks() : Player::seeks();
        bool seeked = seeks != seekMark;
        seekMark = seeks;
        if (since(progressAt) >= 1.0 || !timelineSent || now.status != sent.status || seeked) {
            Backend::progress(Json::boolean(Config::data(), "desktopIconProgress", true) ? now : Timeline{});
            progressAt = Clock::now();
        }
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
