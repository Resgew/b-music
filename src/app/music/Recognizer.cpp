#include "app/music/Recognizer.h"
#include "app/music/MusicApi.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"

#include <core/audio/fingerprint.hpp>
#include <core/crypto/crypto.hpp>

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <memory>
#include <mutex>
#include <utility>

namespace Recognizer {

    namespace {
        constexpr int RATE = b_music_base_ncm::audio::kFingerprintSampleRate;
        constexpr int FIRST_SECONDS = 6;
        constexpr int STEP_SECONDS = 3;
        constexpr int LIMIT_SECONDS = 15;
        constexpr size_t LIMIT_SAMPLES = (size_t) RATE * LIMIT_SECONDS;
        constexpr double DEADLINE_SECONDS = LIMIT_SECONDS + 2.0;
        constexpr float SILENT_LEVEL = 0.002f;
        const char* const SOURCE_KEY = "recognizeSource";

        struct Capture {
            ma_device device{};
            bool ready = false;
            std::mutex lock;
            std::vector<float> samples;
            std::atomic<float> level{0.0f};
            std::atomic<float> loudest{0.0f};

            ~Capture() {
                if (ready) {
                    ma_device_uninit(&device);
                }
            }
        };

        std::unique_ptr<Capture> capture;
        Phase current = Phase::Idle;
        std::vector<Match> found;
        std::string failure;
        std::string session;
        std::uint64_t generation = 0;
        int attempts = 0;
        int failedAttempts = 0;
        bool waiting = false;
        int nextSeconds = FIRST_SECONDS;
        size_t recorded = 0;
        size_t submitted = 0;
        float loudest = 0.0f;
        std::chrono::steady_clock::time_point startedAt;

        double elapsed() {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - startedAt).count();
        }

        void receive(ma_device* device, void*, const void* input, ma_uint32 frames) {
            auto* target = static_cast<Capture*>(device->pUserData);
            const auto* data = static_cast<const float*>(input);
            if (target == nullptr || data == nullptr || frames == 0) {
                return;
            }
            double energy = 0.0;
            for (ma_uint32 i = 0; i < frames; i++) {
                energy += (double) data[i] * (double) data[i];
            }
            float rms = (float) std::sqrt(energy / (double) frames);
            target->level.store(rms);
            if (rms > target->loudest.load()) {
                target->loudest.store(rms);
            }
            std::lock_guard<std::mutex> guard(target->lock);
            size_t room = LIMIT_SAMPLES - std::min(target->samples.size(), LIMIT_SAMPLES);
            size_t take = std::min<size_t>(frames, room);
            target->samples.insert(target->samples.end(), data, data + take);
        }

        bool openCapture(Source from) {
            auto next = std::make_unique<Capture>();
            next->samples.reserve(LIMIT_SAMPLES);
            ma_device_type type = ma_device_type_capture;
            if (from == Source::System && systemSupported()) {
                type = ma_device_type_loopback;
            }
            ma_device_config config = ma_device_config_init(type);
            config.capture.format = ma_format_f32;
            config.capture.channels = 1;
            config.sampleRate = (ma_uint32) RATE;
            config.dataCallback = receive;
            config.pUserData = next.get();
            if (ma_device_init(nullptr, &config, &next->device) != MA_SUCCESS) {
                return false;
            }
            next->ready = true;
            if (ma_device_start(&next->device) != MA_SUCCESS) {
                return false;
            }
            capture = std::move(next);
            return true;
        }

        void closeCapture() {
            if (capture) {
                loudest = std::max(loudest, capture->loudest.load());
                capture.reset();
            }
        }

        std::vector<float> snapshot() {
            std::lock_guard<std::mutex> guard(capture->lock);
            return capture->samples;
        }

        size_t captured() {
            std::lock_guard<std::mutex> guard(capture->lock);
            return capture->samples.size();
        }

        void finish() {
            closeCapture();
            if (loudest < SILENT_LEVEL) {
                current = Phase::Silent;
            } else if (failedAttempts == attempts && !failure.empty()) {
                current = Phase::Failed;
            } else {
                current = Phase::Missed;
            }
        }

        void accept(const std::vector<b_music_base_ncm::AudioMatch>& items) {
            found.clear();
            for (const b_music_base_ncm::AudioMatch& item : items) {
                bool seen = std::any_of(found.begin(), found.end(),
                                        [&](const Match& match) { return match.song.id == item.song.song_id; });
                if (!seen && item.song.song_id > 0) {
                    MusicSearch::Song track = MusicSearch::songFrom(item.song);
                    track.sourceType = "search";
                    found.push_back({std::move(track), item.start_time_ms});
                }
            }
            closeCapture();
            current = found.empty() ? Phase::Missed : Phase::Found;
        }

        void submit(std::vector<float> samples, bool last) {
            waiting = true;
            attempts++;
            int times = attempts;
            size_t count = samples.size();
            submitted = count;
            std::uint64_t serial = generation;
            std::string id = session;
            auto shared = std::make_shared<std::vector<float>>(std::move(samples));
            MusicApi::request<std::vector<b_music_base_ncm::AudioMatch>>(
                    [shared, id, times](MusicApi::Client& client) {
                        return client.recognize_audio(*shared, id, times);
                    },
                    [serial, count, last](MusicApi::Result<std::vector<b_music_base_ncm::AudioMatch>> result) {
                        if (serial != generation || current != Phase::Listening) {
                            return;
                        }
                        waiting = false;
                        if (result && !result->empty()) {
                            accept(*result);
                            return;
                        }
                        if (!result && result.error().code != b_music_base_ncm::Errc::InvalidArgument) {
                            failedAttempts++;
                            failure = MusicApi::describe(result.error());
                        }
                        if (last || count >= LIMIT_SAMPLES) {
                            finish();
                            return;
                        }
                        nextSeconds = std::min(LIMIT_SECONDS, (int) (count / RATE) + STEP_SECONDS);
                    });
        }
    }

    bool systemSupported() {
#if defined(_WIN32)
        return true;
#else
        return false;
#endif
    }

    Source source() {
        if (!systemSupported()) {
            return Source::Microphone;
        }
        return Json::text(Config::data(), SOURCE_KEY) == "microphone" ? Source::Microphone : Source::System;
    }

    void setSource(Source value) {
        Config::data()[SOURCE_KEY] = value == Source::Microphone ? "microphone" : "system";
        Config::save();
    }

    void start() {
        stop();
        found.clear();
        failure.clear();
        attempts = 0;
        failedAttempts = 0;
        waiting = false;
        nextSeconds = FIRST_SECONDS;
        recorded = 0;
        submitted = 0;
        loudest = 0.0f;
        startedAt = std::chrono::steady_clock::now();
        session = b_music_base_ncm::crypto::random_string(32, "0123456789ABCDEF");
        Player::State playing = Player::state();
        if (playing == Player::State::Playing || playing == Player::State::Loading) {
            Player::pause();
        }
        Source from = source();
        if (!openCapture(from)) {
            current = Phase::Failed;
            failure = from == Source::System ? "无法录制系统声音" : "无法打开麦克风";
            return;
        }
        current = Phase::Listening;
    }

    void stop() {
        generation++;
        closeCapture();
        waiting = false;
        if (current == Phase::Listening) {
            current = Phase::Idle;
        }
    }

    void poll() {
        if (current != Phase::Listening || !capture) {
            return;
        }
        recorded = captured();
        if (waiting) {
            return;
        }
        if (recorded >= (size_t) nextSeconds * RATE) {
            submit(snapshot(), recorded >= LIMIT_SAMPLES);
        } else if (elapsed() >= DEADLINE_SECONDS) {
            if (recorded > submitted) {
                submit(snapshot(), true);
            } else {
                finish();
            }
        }
    }

    Phase phase() {
        return current;
    }

    float seconds() {
        if (current != Phase::Listening) {
            return (float) recorded / (float) RATE;
        }
        return (float) std::min(elapsed(), (double) LIMIT_SECONDS);
    }

    float level() {
        return capture ? capture->level.load() : 0.0f;
    }

    const std::vector<Match>& matches() {
        return found;
    }

    const std::string& problem() {
        return failure;
    }
}
