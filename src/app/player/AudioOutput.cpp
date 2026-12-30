#include "app/player/AudioOutput.h"
#include "app/player/AudioPulse.h"
#include "app/player/EffectRack.h"
#include "app/player/Equalizer.h"
#include "app/player/MediaSession.h"

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

namespace AudioOutput {

    namespace {
        constexpr float FADE_SECONDS = 0.015f;
        constexpr float MUSIC_FADE_SECONDS = 0.9f;
        constexpr float TAIL_SECONDS = 0.45f;
        constexpr float AUDIBLE = 0.001f;
        constexpr float SILENCE = 1e-7f;
        constexpr float BALANCE_TARGET = 0.15f;
        constexpr float BALANCE_MIN = 0.2f;
        constexpr float BALANCE_MAX = 2.0f;
        constexpr float BALANCE_CEILING = 0.98f;
        constexpr float BALANCE_WINDOW = 3.0f;
        constexpr float BALANCE_RISE = 2.0f;
        constexpr float BALANCE_DROP = 0.4f;
        constexpr float BALANCE_REST = 0.15f;
        constexpr float PEAK_RELEASE = 3.0f;
        constexpr std::chrono::seconds DEVICE_IDLE{2};
        constexpr std::chrono::seconds REVIVE_GAP{2};
        constexpr double STRETCH_FRAME_SECONDS = 0.04;
        constexpr double STRETCH_REACH_SECONDS = 0.012;
        constexpr double TEMPO_EPSILON = 1e-4;
        constexpr double FILTER_Q = 0.7071067811865476;
        constexpr double SILENT_LEVEL = 1e-4;
        constexpr int SHAPE_BLOCK = 32;
        constexpr double PI = 3.14159265358979323846;

        double envelopeAt(const Envelope& envelope, double at, bool geometric) {
            size_t count = std::min(envelope.times.size(), envelope.values.size());
            if (count == 0) {
                return 1.0;
            }
            if (at <= envelope.times[0]) {
                return envelope.values[0];
            }
            if (at >= envelope.times[count - 1]) {
                return envelope.values[count - 1];
            }
            auto end = envelope.times.begin() + (std::ptrdiff_t) count;
            size_t upper = (size_t) (std::upper_bound(envelope.times.begin(), end, at) - envelope.times.begin());
            size_t lower = upper - 1;
            double span = envelope.times[upper] - envelope.times[lower];
            double ratio = span > 0.0 ? (at - envelope.times[lower]) / span : 1.0;
            double from = envelope.values[lower];
            double to = envelope.values[upper];
            if (geometric && from > 0.0 && to > 0.0) {
                return from * std::pow(to / from, ratio);
            }
            return from + (to - from) * ratio;
        }

        bool covers(const Envelope& envelope, double at) {
            size_t count = std::min(envelope.times.size(), envelope.values.size());
            return count > 0 && at >= envelope.times[0] && at <= envelope.times[count - 1];
        }

        double tempoAt(const Envelope& envelope, double at) {
            size_t count = std::min(envelope.times.size(), envelope.values.size());
            if (count == 0 || at < envelope.times[0]) {
                return 1.0;
            }
            double value = envelopeAt(envelope, at, false);
            return std::isfinite(value) ? std::clamp(value, 0.5, 2.0) : 1.0;
        }

        class Stretch {
        public:
            void prepare(int rate) {
                if (rate == configured || rate <= 0) {
                    return;
                }
                configured = rate;
                size = std::max(256, (int) std::lround(STRETCH_FRAME_SECONDS * rate)) & ~1;
                hop = size / 2;
                reach = std::max(16, (int) std::lround(STRETCH_REACH_SECONDS * rate));
                window.resize((size_t) size);
                for (int i = 0; i < size; i++) {
                    window[(size_t) i] = (float) (0.5 - 0.5 * std::cos(2.0 * PI * i / size));
                }
                overlap.assign((size_t) hop * 2, 0.0f);
                ready.assign((size_t) hop * 2, 0.0f);
                input.reserve((size_t) (size * 3 + reach * 4) * 2);
                reset();
            }

            void reset() {
                input.clear();
                readPos = 0.0;
                previous = 0;
                readyAt = 0;
                readyFrames = 0;
                primed = false;
                running = false;
            }

            bool active() const {
                return running;
            }

            double backlog() const {
                if (!running) {
                    return 0.0;
                }
                return (double) ((std::ptrdiff_t) (input.size() / 2) - previous - (std::ptrdiff_t) readyAt);
            }

            int render(MediaSession& session, float* out, int frames, double tempo, int rate) {
                prepare(rate);
                if (configured <= 0) {
                    return session.pull(out, frames);
                }
                running = true;
                int produced = 0;
                while (produced < frames) {
                    if (readyAt < readyFrames) {
                        size_t take = std::min(readyFrames - readyAt, (size_t) (frames - produced));
                        std::memcpy(out + (size_t) produced * 2, ready.data() + readyAt * 2, take * 2 * sizeof(float));
                        readyAt += take;
                        produced += (int) take;
                        continue;
                    }
                    if (!step(session, tempo)) {
                        break;
                    }
                }
                return produced;
            }

        private:
            bool fill(MediaSession& session, size_t need) {
                size_t have = input.size() / 2;
                while (have < need) {
                    input.resize(need * 2);
                    int got = session.pull(input.data() + have * 2, (int) (need - have));
                    have += (size_t) std::max(got, 0);
                    input.resize(have * 2);
                    if (got <= 0) {
                        return false;
                    }
                }
                return true;
            }

            double score(std::ptrdiff_t candidate, std::ptrdiff_t natural, int stride) const {
                double cross = 0.0;
                double energy = 0.0;
                for (int i = 0; i < hop; i += stride) {
                    size_t a = (size_t) (candidate + i) * 2;
                    size_t b = (size_t) (natural + i) * 2;
                    float left = input[a] + input[a + 1];
                    float right = input[b] + input[b + 1];
                    cross += (double) left * right;
                    energy += (double) left * left;
                }
                return cross / std::sqrt(energy + 1e-9);
            }

            std::ptrdiff_t search(std::ptrdiff_t base) const {
                std::ptrdiff_t natural = previous + hop;
                std::ptrdiff_t low = std::max<std::ptrdiff_t>(0, base - reach);
                std::ptrdiff_t high = base + reach;
                std::ptrdiff_t best = std::clamp(natural, low, high);
                double top = -std::numeric_limits<double>::infinity();
                for (std::ptrdiff_t candidate = low; candidate <= high; candidate += 4) {
                    double value = score(candidate, natural, 4);
                    if (value > top) {
                        top = value;
                        best = candidate;
                    }
                }
                std::ptrdiff_t from = std::max(low, best - 3);
                std::ptrdiff_t to = std::min(high, best + 3);
                top = -std::numeric_limits<double>::infinity();
                for (std::ptrdiff_t candidate = from; candidate <= to; candidate++) {
                    double value = score(candidate, natural, 2);
                    if (value > top) {
                        top = value;
                        best = candidate;
                    }
                }
                return best;
            }

            bool step(MediaSession& session, double tempo) {
                std::ptrdiff_t base = (std::ptrdiff_t) readPos;
                size_t need = (size_t) size;
                if (primed) {
                    need = (size_t) std::max(base + reach + size, previous + size);
                }
                if (!fill(session, need)) {
                    return false;
                }
                std::ptrdiff_t chosen = 0;
                if (!primed) {
                    for (int i = 0; i < hop; i++) {
                        overlap[(size_t) i * 2] = input[(size_t) i * 2] * window[(size_t) (i + hop)];
                        overlap[(size_t) i * 2 + 1] = input[(size_t) i * 2 + 1] * window[(size_t) (i + hop)];
                    }
                    primed = true;
                } else {
                    chosen = search(base);
                }
                for (int i = 0; i < hop; i++) {
                    size_t now = (size_t) (chosen + i) * 2;
                    size_t later = (size_t) (chosen + hop + i) * 2;
                    float rise = window[(size_t) i];
                    float fall = window[(size_t) (i + hop)];
                    ready[(size_t) i * 2] = overlap[(size_t) i * 2] + input[now] * rise;
                    ready[(size_t) i * 2 + 1] = overlap[(size_t) i * 2 + 1] + input[now + 1] * rise;
                    overlap[(size_t) i * 2] = input[later] * fall;
                    overlap[(size_t) i * 2 + 1] = input[later + 1] * fall;
                }
                readyAt = 0;
                readyFrames = (size_t) hop;
                previous = chosen;
                readPos += hop * tempo;
                std::ptrdiff_t floor = (std::ptrdiff_t) readPos;
                std::ptrdiff_t keep = std::min(std::max<std::ptrdiff_t>(0, floor - reach), previous + hop);
                if (keep > 0) {
                    input.erase(input.begin(), input.begin() + keep * 2);
                    readPos -= (double) keep;
                    previous -= keep;
                }
                return true;
            }

            int configured = 0;
            int size = 0;
            int hop = 0;
            int reach = 0;
            std::vector<float> window;
            std::vector<float> input;
            std::vector<float> overlap;
            std::vector<float> ready;
            double readPos = 0.0;
            std::ptrdiff_t previous = 0;
            size_t readyAt = 0;
            size_t readyFrames = 0;
            bool primed = false;
            bool running = false;
        };

        struct Biquad {
            float b0 = 1.0f;
            float b1 = 0.0f;
            float b2 = 0.0f;
            float a1 = 0.0f;
            float a2 = 0.0f;
            float state[2][2] = {};
            bool on = false;

            void reset() {
                std::memset(state, 0, sizeof(state));
                on = false;
            }

            void tune(Filter type, double cutoff, double rate) {
                double frequency = std::clamp(cutoff, 10.0, rate * 0.49);
                double omega = 2.0 * PI * frequency / rate;
                double cosine = std::cos(omega);
                double alpha = std::sin(omega) / (2.0 * FILTER_Q);
                double norm = 1.0 + alpha;
                double edge = type == Filter::HighPass ? (1.0 + cosine) : (1.0 - cosine);
                b0 = (float) (edge * 0.5 / norm);
                b1 = (float) ((type == Filter::HighPass ? -edge : edge) / norm);
                b2 = b0;
                a1 = (float) (-2.0 * cosine / norm);
                a2 = (float) ((1.0 - alpha) / norm);
                on = true;
            }

            void run(float* samples, int frames) {
                for (int i = 0; i < frames; i++) {
                    for (int channel = 0; channel < 2; channel++) {
                        float x = samples[i * 2 + channel];
                        float y = b0 * x + state[channel][0];
                        state[channel][0] = b1 * x - a1 * y + state[channel][1];
                        state[channel][1] = b2 * x - a2 * y;
                        samples[i * 2 + channel] = y;
                    }
                }
            }
        };

        struct Lane {
            Shape shape;
            bool shaped = false;
            Stretch stretch;
            Biquad filter;

            void reset() {
                shape = {};
                shaped = false;
                stretch.reset();
                filter.reset();
            }

            void assign(Shape value, int rate) {
                reset();
                shape = std::move(value);
                shaped = true;
                stretch.prepare(rate);
            }
        };

        struct DeviceEntry {
            std::string name;
            ma_device_id id;
        };

        ma_context context;
        bool contextReady = false;
        ma_device audioDevice;
        bool ready = false;
        bool opened = false;
        int pinnedRate = 0;
        std::mutex sourceLock;
        std::shared_ptr<MediaSession> source;
        std::atomic<float> volume{1.0f};
        Equalizer::Processor equalizer;
        Equalizer::Settings eqSettings;
        EffectRack effects;
        std::shared_ptr<const b_music_base_ncm::audio::EffectPreset> effectPreset;
        std::atomic<double> effectLag{0.0};
        std::atomic<bool> fade{false};
        std::atomic<bool> balance{false};
        std::atomic<double> speed{1.0};
        std::atomic<double> mainLag{0.0};
        Stretch mainStretch;
        const MediaSession* stretchOwner = nullptr;
        std::uint64_t stretchSeeks = 0;
        std::string preferredDevice;
        std::vector<DeviceEntry> deviceEntries;
        bool deviceCacheValid = false;
        std::chrono::steady_clock::time_point deviceAskedAt;
        std::chrono::steady_clock::time_point revivedAt;

        float gain = 0.0f;
        float balanceGain = 1.0f;
        float balancePower = 0.0f;
        float balancePeak = 0.0f;
        bool balancePrimed = false;
        bool balanceWasOn = false;
        std::vector<float> tail;
        size_t tailFrames = 0;
        size_t tailAt = 0;
        Lane leadLane;
        std::shared_ptr<MediaSession> incoming;
        Lane incomingLane;
        double incomingAt = 0.0;
        bool incomingLive = false;
        std::shared_ptr<MediaSession> outgoing;
        Lane outgoingLane;
        bool outgoingDone = false;
        std::vector<float> spare;

        void render(ma_device* target, void* output, const void* input, ma_uint32 frameCount);

        double lanePosition(const MediaSession& session, const Lane& lane, double rate) {
            return session.position() * 1000.0 - lane.stretch.backlog() * 1000.0 / rate;
        }

        void applyShape(Lane& lane, float* samples, int frames, double before, double after, double rate) {
            double span = after - before;
            bool volume = !lane.shape.volume.times.empty();
            for (int start = 0; start < frames; start += SHAPE_BLOCK) {
                int count = std::min(SHAPE_BLOCK, frames - start);
                double from = before + span * start / frames;
                double to = before + span * (start + count) / frames;
                float* block = samples + (size_t) start * 2;
                if (lane.shape.filter != Filter::None && covers(lane.shape.cutoff, from)) {
                    lane.filter.tune(lane.shape.filter, envelopeAt(lane.shape.cutoff, from, true), rate);
                    lane.filter.run(block, count);
                } else if (lane.filter.on) {
                    lane.filter.reset();
                }
                if (!volume) {
                    continue;
                }
                float first = (float) envelopeAt(lane.shape.volume, from, false);
                float last = (float) envelopeAt(lane.shape.volume, to, false);
                for (int i = 0; i < count; i++) {
                    float level = first + (last - first) * (float) i / (float) count;
                    block[i * 2] *= level;
                    block[i * 2 + 1] *= level;
                }
            }
        }

        int renderLane(MediaSession& session, Lane& lane, float* target, int frames, double rate) {
            double before = lanePosition(session, lane, rate);
            double tempo = (lane.shaped ? tempoAt(lane.shape.tempo, before) : 1.0) * speed.load();
            int got = 0;
            if (lane.stretch.active() || std::fabs(tempo - 1.0) > TEMPO_EPSILON) {
                got = lane.stretch.render(session, target, frames, tempo, (int) rate);
            } else {
                got = session.pull(target, frames);
            }
            if (got <= 0) {
                return 0;
            }
            if (lane.shaped) {
                applyShape(lane, target, got, before, lanePosition(session, lane, rate), rate);
            }
            return got;
        }

        bool silenced(const Lane& lane, double at) {
            const Envelope& volume = lane.shape.volume;
            size_t count = std::min(volume.times.size(), volume.values.size());
            return lane.shaped && count > 0 && at >= volume.times[count - 1] &&
                    volume.values[count - 1] <= SILENT_LEVEL;
        }

        bool layered() {
            return leadLane.shaped || incoming || outgoing;
        }

        int mix(MediaSession& lead, float* out, int frames, double rate) {
            if (spare.size() < (size_t) frames * 2) {
                spare.resize((size_t) frames * 2);
            }
            double before = lanePosition(lead, leadLane, rate);
            int produced = renderLane(lead, leadLane, out, frames, rate);
            double after = lanePosition(lead, leadLane, rate);
            if (incoming) {
                int offset = incomingLive ? 0 : -1;
                if (!incomingLive && after >= incomingAt) {
                    incomingLive = true;
                    double span = after - before;
                    double share = span > 0.0 ? (incomingAt - before) / span : 0.0;
                    offset = std::clamp((int) std::lround(share * produced), 0, frames);
                }
                if (offset >= 0 && offset < frames) {
                    int extra = renderLane(*incoming, incomingLane, spare.data(), frames - offset, rate);
                    for (int i = 0; i < extra * 2; i++) {
                        out[(size_t) offset * 2 + (size_t) i] += spare[(size_t) i];
                    }
                    produced = std::max(produced, offset + extra);
                }
            }
            if (outgoing && !outgoingDone) {
                int extra = renderLane(*outgoing, outgoingLane, spare.data(), frames, rate);
                for (int i = 0; i < extra * 2; i++) {
                    out[i] += spare[(size_t) i];
                }
                produced = std::max(produced, extra);
                bool drained = extra < frames && (outgoing->ended() || outgoing->failed());
                if (drained || silenced(outgoingLane, lanePosition(*outgoing, outgoingLane, rate))) {
                    outgoingDone = true;
                }
            }
            return produced;
        }

        int takeTail(MediaSession& session, Lane& lane, float* target, int frames, double rate) {
            float level = 1.0f;
            if (lane.shaped && !lane.shape.volume.times.empty()) {
                level = (float) envelopeAt(lane.shape.volume, lanePosition(session, lane, rate), false);
            }
            int got = std::max(session.pull(target, frames), 0);
            for (int i = 0; i < got * 2; i++) {
                target[i] *= level;
            }
            return got;
        }

        void clearBlend(std::shared_ptr<MediaSession>& next, std::shared_ptr<MediaSession>& previous) {
            next = std::move(incoming);
            previous = std::move(outgoing);
            incoming.reset();
            outgoing.reset();
            incomingLive = false;
            outgoingDone = false;
            leadLane.reset();
            incomingLane.reset();
            outgoingLane.reset();
        }

        bool ensureContext() {
            if (contextReady) {
                return true;
            }
            ma_context_config config = ma_context_config_init();
            if (ma_context_init(nullptr, 0, &config, &context) != MA_SUCCESS) {
                return false;
            }
            contextReady = true;
            return true;
        }

        void refreshDevices() {
            deviceEntries.clear();
            deviceCacheValid = true;
            if (!ensureContext()) {
                return;
            }
            ma_device_info* playback = nullptr;
            ma_uint32 count = 0;
            if (ma_context_get_devices(&context, &playback, &count, nullptr, nullptr) != MA_SUCCESS) {
                return;
            }
            for (ma_uint32 i = 0; i < count; i++) {
                if (playback[i].name[0] == '\0') {
                    continue;
                }
                bool duplicate = false;
                for (const DeviceEntry& entry : deviceEntries) {
                    if (entry.name == playback[i].name) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    deviceEntries.push_back({playback[i].name, playback[i].id});
                }
            }
        }

        const ma_device_id* findDevice(const std::string& name) {
            if (name.empty()) {
                return nullptr;
            }
            for (const DeviceEntry& entry : deviceEntries) {
                if (entry.name == name) {
                    return &entry.id;
                }
            }
            refreshDevices();
            for (const DeviceEntry& entry : deviceEntries) {
                if (entry.name == name) {
                    return &entry.id;
                }
            }
            return nullptr;
        }

        bool startDevice() {
            ma_device_config config = ma_device_config_init(ma_device_type_playback);
            config.playback.format = ma_format_f32;
            config.playback.channels = 2;
            config.sampleRate = (ma_uint32) pinnedRate;
            config.dataCallback = render;
            const ma_device_id* selected = findDevice(preferredDevice);
            config.playback.pDeviceID = selected;
            ma_result result = MA_ERROR;
            if (ensureContext()) {
                result = ma_device_init(&context, &config, &audioDevice);
                if (result != MA_SUCCESS && selected != nullptr) {
                    config.playback.pDeviceID = nullptr;
                    result = ma_device_init(&context, &config, &audioDevice);
                }
            }
            if (result != MA_SUCCESS) {
                config.playback.pDeviceID = nullptr;
                result = ma_device_init(nullptr, &config, &audioDevice);
            }
            if (result != MA_SUCCESS) {
                return false;
            }
            if (ma_device_start(&audioDevice) != MA_SUCCESS) {
                ma_device_uninit(&audioDevice);
                return false;
            }
            ready = true;
            pinnedRate = (int) audioDevice.sampleRate;
            return true;
        }

        std::unique_ptr<EffectRack::Chain> buildEffect() {
            if (!effectPreset || pinnedRate <= 0) {
                return nullptr;
            }
            auto chain = std::make_unique<EffectRack::Chain>();
            chain->configure(*effectPreset, pinnedRate);
            return chain->active() ? std::move(chain) : nullptr;
        }

        void rebuildEffect() {
            std::unique_ptr<EffectRack::Chain> chain = buildEffect();
            std::vector<std::unique_ptr<EffectRack::Chain>> retired;
            std::lock_guard<std::mutex> guard(sourceLock);
            effects.reset(retired);
            if (chain) {
                effects.queue(std::move(chain), pinnedRate, retired);
            }
        }

        void resetLevels() {
            gain = 0.0f;
            balanceGain = 1.0f;
            balancePower = 0.0f;
            balancePeak = 0.0f;
            balancePrimed = false;
        }

        void restart() {
            {
                std::lock_guard<std::mutex> guard(sourceLock);
                resetLevels();
                equalizer.reset();
                tailFrames = 0;
                tailAt = 0;
            }
            if (ready) {
                ma_device_uninit(&audioDevice);
                ready = false;
            }
            deviceCacheValid = false;
            revivedAt = std::chrono::steady_clock::now();
            if (startDevice()) {
                rebuildEffect();
            }
        }

        void keepTail(MediaSession* session) {
            tailFrames = 0;
            tailAt = 0;
            if (!ready || session == nullptr || !fade.load() || gain <= AUDIBLE) {
                return;
            }
            int frames = (int) (TAIL_SECONDS * (float) audioDevice.sampleRate);
            if (frames <= 0) {
                return;
            }
            tail.assign((size_t) frames * 2, 0.0f);
            double rate = (double) audioDevice.sampleRate;
            int got = takeTail(*session, leadLane, tail.data(), frames, rate);
            if (spare.size() < (size_t) frames * 2) {
                spare.resize((size_t) frames * 2);
            }
            MediaSession* layers[2] = {incomingLive ? incoming.get() : nullptr,
                                       outgoingDone ? nullptr : outgoing.get()};
            Lane* lanes[2] = {&incomingLane, &outgoingLane};
            for (int layer = 0; layer < 2; layer++) {
                if (layers[layer] == nullptr) {
                    continue;
                }
                int extra = takeTail(*layers[layer], *lanes[layer], spare.data(), frames, rate);
                for (int i = 0; i < extra * 2; i++) {
                    tail[(size_t) i] += spare[(size_t) i];
                }
                got = std::max(got, extra);
            }
            if (got <= 0) {
                return;
            }
            float scale = gain * balanceGain;
            for (int i = 0; i < got; i++) {
                float fall = scale * (1.0f - (float) (i + 1) / (float) got);
                tail[(size_t) i * 2] *= fall;
                tail[(size_t) i * 2 + 1] *= fall;
            }
            tailFrames = (size_t) got;
        }

        void updateBalance(const float* samples, int frames, float rate) {
            double sum = 0.0;
            float top = 0.0f;
            for (int i = 0; i < frames; i++) {
                float left = samples[i * 2];
                float right = samples[i * 2 + 1];
                sum += (double) left * left + (double) right * right;
                top = std::max(top, std::max(std::fabs(left), std::fabs(right)));
            }
            balancePeak = std::max(top, balancePeak * std::exp(-(float) frames / (rate * PEAK_RELEASE)));
            float power = (float) (sum / (2.0 * frames));
            if (power <= SILENCE) {
                return;
            }
            bool first = !balancePrimed;
            if (first) {
                balancePrimed = true;
                balancePower = power;
            } else {
                float window = 1.0f - std::exp(-(float) frames / (rate * BALANCE_WINDOW));
                balancePower += (power - balancePower) * window;
            }
            float rms = std::sqrt(std::max(balancePower, SILENCE));
            float wanted = std::clamp(BALANCE_TARGET / rms, BALANCE_MIN, BALANCE_MAX);
            if (first) {
                balanceGain = std::min(wanted, 1.0f);
                return;
            }
            float seconds = wanted < balanceGain ? BALANCE_DROP : BALANCE_RISE;
            float smooth = 1.0f - std::exp(-(float) frames / (rate * seconds));
            balanceGain += (wanted - balanceGain) * smooth;
        }

        void render(ma_device* target, void* output, const void*, ma_uint32 frameCount) {
            float* samples = (float*) output;
            std::memset(samples, 0, (size_t) frameCount * 2 * sizeof(float));
            std::lock_guard<std::mutex> guard(sourceLock);
            MediaSession* session = source.get();
            float wanted = session != nullptr && !session->paused() ? 1.0f : 0.0f;
            int pulled = 0;
            if (session != nullptr && (wanted > 0.0f || gain > 0.0001f)) {
                double frameRate = target->sampleRate > 0 ? (double) target->sampleRate : 48000.0;
                if (layered()) {
                    pulled = mix(*session, samples, (int) frameCount, frameRate);
                    mainLag = 0.0;
                } else {
                    if (session != stretchOwner || session->seeks() != stretchSeeks) {
                        mainStretch.reset();
                        stretchOwner = session;
                        stretchSeeks = session->seeks();
                    }
                    double pace = speed.load();
                    if (mainStretch.active() || std::fabs(pace - 1.0) > TEMPO_EPSILON) {
                        pulled = mainStretch.render(*session, samples, (int) frameCount, pace, (int) frameRate);
                    } else {
                        pulled = session->pull(samples, (int) frameCount);
                    }
                    mainLag = mainStretch.backlog() / frameRate;
                }
            }
            AudioPulse::feed(samples, (int) frameCount, (int) target->sampleRate);
            float rate = target->sampleRate > 0 ? (float) target->sampleRate : 48000.0f;
            float fadeSeconds = fade.load() ? MUSIC_FADE_SECONDS : FADE_SECONDS;
            float fadeStep = 1.0f / (fadeSeconds * rate);
            float level = volume.load();
            bool useEffects = effects.active();
            float applied = useEffects ? 1.0f : level;
            bool useBalance = balance.load();
            if (useBalance != balanceWasOn) {
                balanceWasOn = useBalance;
                balancePower = 0.0f;
                balancePeak = 0.0f;
                balancePrimed = false;
            }
            float balanceFrom = balanceGain;
            float balanceTo = balanceFrom;
            if (useBalance) {
                if (pulled > 0) {
                    updateBalance(samples, pulled, rate);
                }
                float ceiling = balancePeak > SILENCE ? BALANCE_CEILING / balancePeak : BALANCE_MAX;
                balanceFrom = std::min(balanceFrom, ceiling);
                balanceTo = std::min(balanceGain, ceiling);
            } else if (balanceFrom != 1.0f) {
                float smooth = 1.0f - std::exp(-(float) frameCount / (rate * BALANCE_REST));
                balanceTo = balanceFrom + (1.0f - balanceFrom) * smooth;
            }
            float balanceStep = (balanceTo - balanceFrom) / (float) std::max<ma_uint32>(frameCount, 1);
            for (ma_uint32 i = 0; i < frameCount; i++) {
                gain += std::clamp(wanted - gain, -fadeStep, fadeStep);
                float scale = gain * applied;
                scale *= balanceFrom + balanceStep * (float) (i + 1);
                samples[i * 2] *= scale;
                samples[i * 2 + 1] *= scale;
            }
            balanceGain = balanceTo;
            size_t rest = std::min<size_t>(tailFrames - tailAt, frameCount);
            for (size_t i = 0; i < rest; i++) {
                samples[i * 2] += tail[(tailAt + i) * 2] * applied;
                samples[i * 2 + 1] += tail[(tailAt + i) * 2 + 1] * applied;
            }
            tailAt += rest;
            if (useEffects) {
                effects.process(samples, (int) frameCount, (int) rate);
                for (ma_uint32 i = 0; i < frameCount * 2; i++) {
                    samples[i] *= level;
                }
            }
            effectLag = (double) effects.latency() / rate;
            equalizer.process(samples, (int) frameCount, (int) rate, eqSettings);
            if (useEffects) {
                effects.guard(samples, (int) frameCount, (int) rate);
            }
        }
    }

    bool open() {
        if (ready) {
            return true;
        }
        if (!startDevice()) {
            return false;
        }
        opened = true;
        rebuildEffect();
        return true;
    }

    void close() {
        opened = false;
        if (ready) {
            ma_device_uninit(&audioDevice);
            ready = false;
        }
        if (contextReady) {
            ma_context_uninit(&context);
            contextReady = false;
        }
        deviceEntries.clear();
        deviceCacheValid = false;
        pinnedRate = 0;
        AudioPulse::clear();
        std::shared_ptr<MediaSession> next;
        std::shared_ptr<MediaSession> previous;
        std::lock_guard<std::mutex> guard(sourceLock);
        clearBlend(next, previous);
        source.reset();
        tailFrames = 0;
        tailAt = 0;
    }

    void revive() {
        if (!opened) {
            return;
        }
        if (ready && ma_device_get_state(&audioDevice) != ma_device_state_stopped) {
            return;
        }
        if (std::chrono::steady_clock::now() - revivedAt < REVIVE_GAP) {
            return;
        }
        restart();
    }

    int sampleRate() {
        return ready ? (int) audioDevice.sampleRate : 0;
    }

    void setSpeed(double value) {
        speed = std::clamp(value, 0.5, 2.0);
    }

    double lag() {
        return mainLag.load() + effectLag.load();
    }

    void attach(std::shared_ptr<MediaSession> session) {
        std::shared_ptr<MediaSession> previous;
        std::shared_ptr<MediaSession> next;
        std::shared_ptr<MediaSession> fading;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            if (source == session) {
                return;
            }
            if (source) {
                keepTail(source.get());
            }
            clearBlend(next, fading);
            previous = std::move(source);
            source = std::move(session);
            resetLevels();
        }
    }

    void detach(const MediaSession* session) {
        std::shared_ptr<MediaSession> previous;
        std::shared_ptr<MediaSession> next;
        std::shared_ptr<MediaSession> fading;
        {
            std::lock_guard<std::mutex> guard(sourceLock);
            if (source.get() != session) {
                return;
            }
            keepTail(source.get());
            clearBlend(next, fading);
            previous = std::move(source);
            resetLevels();
        }
    }

    void blend(std::shared_ptr<MediaSession> next, double startMs, Shape outgoingShape, Shape incomingShape) {
        std::shared_ptr<MediaSession> previous;
        int rate = ready ? (int) audioDevice.sampleRate : 48000;
        std::lock_guard<std::mutex> guard(sourceLock);
        if (!source || !next) {
            return;
        }
        previous = std::move(incoming);
        incoming = std::move(next);
        incomingAt = startMs;
        incomingLive = false;
        leadLane.assign(std::move(outgoingShape), rate);
        incomingLane.assign(std::move(incomingShape), rate);
        if (spare.size() < (size_t) rate * 2) {
            spare.resize((size_t) rate * 2);
        }
    }

    bool blending() {
        std::lock_guard<std::mutex> guard(sourceLock);
        return incoming && incomingLive;
    }

    void handover() {
        std::shared_ptr<MediaSession> previous;
        std::lock_guard<std::mutex> guard(sourceLock);
        if (!incoming) {
            return;
        }
        previous = std::move(outgoing);
        outgoing = std::move(source);
        std::swap(outgoingLane, leadLane);
        std::swap(leadLane, incomingLane);
        incomingLane.reset();
        outgoingDone = false;
        source = std::move(incoming);
        incoming.reset();
        incomingLive = false;
    }

    void unblend() {
        std::shared_ptr<MediaSession> next;
        std::shared_ptr<MediaSession> previous;
        std::lock_guard<std::mutex> guard(sourceLock);
        clearBlend(next, previous);
    }

    bool faded() {
        std::shared_ptr<MediaSession> previous;
        std::lock_guard<std::mutex> guard(sourceLock);
        if (outgoing && outgoingDone) {
            previous = std::move(outgoing);
            outgoing.reset();
            outgoingLane.reset();
        }
        return !outgoing;
    }

    void setEffect(std::shared_ptr<const b_music_base_ncm::audio::EffectPreset> preset) {
        if (preset == effectPreset) {
            return;
        }
        effectPreset = std::move(preset);
        if (!ready) {
            return;
        }
        std::unique_ptr<EffectRack::Chain> chain = buildEffect();
        std::vector<std::unique_ptr<EffectRack::Chain>> retired;
        std::lock_guard<std::mutex> guard(sourceLock);
        effects.queue(std::move(chain), pinnedRate, retired);
    }

    void setEqualizer(const Equalizer::Settings& settings) {
        std::lock_guard<std::mutex> guard(sourceLock);
        eqSettings = settings;
    }

    void setVolume(float value) {
        volume = std::clamp(value, 0.0f, 1.0f);
    }

    void setFade(bool enabled) {
        fade = enabled;
    }

    void setBalance(bool enabled) {
        balance = enabled;
    }

    std::vector<std::string> devices() {
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        bool returned = now - deviceAskedAt > DEVICE_IDLE;
        deviceAskedAt = now;
        if (!deviceCacheValid || returned) {
            refreshDevices();
        }
        std::vector<std::string> names;
        names.reserve(deviceEntries.size());
        for (const DeviceEntry& entry : deviceEntries) {
            names.push_back(entry.name);
        }
        return names;
    }

    void setDevice(const std::string& name) {
        if (name == preferredDevice) {
            return;
        }
        preferredDevice = name;
        deviceCacheValid = false;
        if (opened) {
            restart();
        }
    }
}
