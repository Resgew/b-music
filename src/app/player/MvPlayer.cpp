#include "app/player/MvPlayer.h"
#include "app/music/MusicApi.h"
#include "app/player/AudioOutput.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"

#include <algorithm>
#include <memory>

namespace MvPlayer {

    namespace {
        using b_music_base_ncm::MvDetailResult;
        using b_music_base_ncm::MvPlayUrl;

        const std::vector<int> FALLBACK = {240, 480, 720, 1080};

        std::shared_ptr<MediaSession> session;
        State status = State::Idle;
        int ticket = 0;
        std::int64_t current = 0;
        std::string name;
        std::string singer;
        std::vector<int> available;
        int chosen = 0;
        double total = 0.0;
        bool autoplay = true;
        double pendingPosition = 0.0;
        std::uint64_t seekSerial = 0;
        double playbackSpeed = 1.0;
        Info details;
        std::vector<MusicSearch::Mv> similar;

        void loadRelated(std::int64_t id) {
            MusicApi::request<std::vector<b_music_base_ncm::MvBrief>>(
                    [id](MusicApi::Client& client) { return client.get_similar_mvs(id); },
                    [id](MusicApi::Result<std::vector<b_music_base_ncm::MvBrief>> result) {
                        if (current != id || !result) {
                            return;
                        }
                        similar.clear();
                        for (const b_music_base_ncm::MvBrief& mv : *result) {
                            if (mv.id != id) {
                                similar.push_back({mv.id, mv.name, mv.artist_name, mv.artist_id, mv.cover_url,
                                                   mv.play_count, mv.duration_ms, mv.publish_time});
                            }
                        }
                    });
        }

        void release() {
            if (!session) {
                return;
            }
            AudioOutput::detach(session.get());
            MediaSession::retire(std::move(session));
            session.reset();
        }

        int preferredResolution() {
            return Config::data().value("mvResolution", 1080);
        }

        int pick(int wanted) {
            const std::vector<int>& options = available.empty() ? FALLBACK : available;
            int best = options.front();
            for (int option : options) {
                if (option <= wanted) {
                    best = std::max(best, option);
                }
            }
            return best;
        }

        void stream(int resolution) {
            release();
            int serial = ++ticket;
            status = State::Loading;
            chosen = resolution;
            std::int64_t id = current;
            MusicApi::request<MvPlayUrl>(
                    [id, resolution](MusicApi::Client& client) { return client.get_mv_play_url(id, resolution); },
                    [serial](MusicApi::Result<MvPlayUrl> result) {
                        if (serial != ticket) {
                            return;
                        }
                        if (!result || result->url.empty() || !AudioOutput::open()) {
                            status = State::Failed;
                            return;
                        }
                        if (result->resolution > 0) {
                            chosen = result->resolution;
                        }
                        session = std::make_shared<MediaSession>(result->url, result->size, AudioOutput::sampleRate(),
                                                                 true, pendingPosition);
                        session->setPaused(!autoplay);
                        AudioOutput::attach(session);
                        status = autoplay ? State::Playing : State::Paused;
                    });
        }
    }

    void open(std::int64_t id, double startAt) {
        if (id <= 0) {
            return;
        }
        if (current == id && status != State::Idle && status != State::Failed) {
            return;
        }
        close();
        Player::suspend();
        current = id;
        name.clear();
        singer.clear();
        available.clear();
        details = Info();
        similar.clear();
        total = 0.0;
        autoplay = true;
        pendingPosition = std::max(0.0, startAt);
        playbackSpeed = Player::speed();
        int serial = ++ticket;
        status = State::Loading;
        MusicApi::request<MvDetailResult>([id](MusicApi::Client& client) { return client.get_mv_detail(id); },
                                          [serial](MusicApi::Result<MvDetailResult> result) {
                                              if (serial != ticket) {
                                                  return;
                                              }
                                              if (result) {
                                                  name = result->info.name;
                                                  singer = result->info.artist_name;
                                                  details.artistId = result->info.artist_id;
                                                  details.cover = result->info.cover_url;
                                                  details.plays = result->info.play_count;
                                                  details.published = result->info.publish_time;
                                                  details.desc = result->desc;
                                                  details.comments = result->comment_count;
                                                  details.subscribers = result->sub_count;
                                                  details.subscribed = result->subscribed;
                                                  details.loaded = true;
                                                  total = (double) result->info.duration_ms / 1000.0;
                                                  available = result->available_resolutions;
                                                  std::sort(available.begin(), available.end());
                                                  available.erase(std::unique(available.begin(), available.end()),
                                                                  available.end());
                                              }
                                              stream(pick(preferredResolution()));
                                          });
        loadRelated(id);
    }

    void close() {
        if (status == State::Idle && !session) {
            return;
        }
        ++ticket;
        release();
        status = State::Idle;
        current = 0;
        AudioOutput::setSpeed(Player::speed());
        Player::reclaim();
    }

    void poll() {
        if (!session) {
            return;
        }
        if (session->failed()) {
            release();
            status = State::Failed;
            return;
        }
        if (status == State::Playing && session->ended()) {
            session->setPaused(true);
            status = State::Ended;
        }
    }

    bool active() {
        return status != State::Idle;
    }

    bool willPause() {
        return status == State::Playing || (status == State::Loading && autoplay);
    }

    void toggle() {
        if (!session) {
            if (status == State::Loading) {
                autoplay = !autoplay;
            } else if (status == State::Failed && current > 0) {
                pendingPosition = 0.0;
                autoplay = true;
                stream(chosen > 0 ? chosen : pick(preferredResolution()));
            }
            return;
        }
        if (status == State::Ended) {
            session->seek(0.0);
            session->setPaused(false);
            status = State::Playing;
        } else if (status == State::Playing) {
            session->setPaused(true);
            status = State::Paused;
        } else if (status == State::Paused) {
            session->setPaused(false);
            status = State::Playing;
        }
    }

    void seek(double seconds) {
        if (!session && status != State::Loading) {
            return;
        }
        double length = duration();
        seconds = std::max(0.0, seconds);
        ++seekSerial;
        pendingPosition = length > 0.0 ? std::min(seconds, length) : seconds;
        if (!session) {
            return;
        }
        session->seek(pendingPosition);
        if (status == State::Ended) {
            session->setPaused(false);
            status = State::Playing;
        }
    }

    std::uint64_t seeks() {
        return seekSerial;
    }

    double speed() {
        return playbackSpeed;
    }

    void setSpeed(double value) {
        playbackSpeed = std::clamp(value, 0.5, 2.0);
        AudioOutput::setSpeed(playbackSpeed);
    }

    void setResolution(int resolution) {
        if (resolution == chosen || current <= 0) {
            return;
        }
        Config::data()["mvResolution"] = resolution;
        Config::save();
        autoplay = willPause();
        pendingPosition = position();
        stream(resolution);
    }

    State state() {
        return status;
    }

    bool waiting() {
        return status == State::Loading || (status == State::Playing && session && session->buffering());
    }

    double position() {
        return session ? session->position() : (status == State::Loading ? pendingPosition : 0.0);
    }

    double duration() {
        if (session && session->duration() > 0.0) {
            return session->duration();
        }
        return total;
    }

    float buffered() {
        return session ? session->buffered() : 0.0f;
    }

    std::int64_t id() {
        return current;
    }

    const std::string& title() {
        return name;
    }

    const std::string& artist() {
        return singer;
    }

    const std::vector<int>& resolutions() {
        return available.empty() ? FALLBACK : available;
    }

    int resolution() {
        return chosen;
    }

    bool takeFrame(MediaSession::Frame& frame) {
        return session && session->takeFrame(frame);
    }

    const Info& info() {
        return details;
    }

    const std::vector<MusicSearch::Mv>& related() {
        return similar;
    }

    void subscribe(bool on) {
        std::int64_t id = current;
        if (id <= 0) {
            return;
        }
        details.subscribed = on;
        details.subscribers = std::max(0, details.subscribers + (on ? 1 : -1));
        MusicApi::request<bool>([id, on](MusicApi::Client& client) { return client.subscribe_mv(id, on); },
                                [id, on](MusicApi::Result<bool> result) {
                                    if (result && *result) {
                                        Notices::add(Notices::Kind::Done, on ? "已收藏 MV" : "已取消收藏", 2000);
                                        return;
                                    }
                                    if (current == id) {
                                        details.subscribed = !on;
                                        details.subscribers = std::max(0, details.subscribers + (on ? -1 : 1));
                                    }
                                    Notices::add(Notices::Kind::Failed, "操作失败，请稍后重试", 3000);
                                });
    }
}
