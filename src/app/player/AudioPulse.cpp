#include "app/player/AudioPulse.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace AudioPulse {

    namespace {
        constexpr int SIZE = 1024;
        constexpr int HOP = 512;
        constexpr int HISTORY = 128;
        constexpr int FLUX_BANDS = 24;
        constexpr float PI = 3.14159265358979f;
        constexpr float EDGES[BANDS + 1] = {40.0f, 130.0f, 400.0f, 1300.0f, 4000.0f, 12000.0f};
        constexpr float FLUX_LOW = 30.0f;
        constexpr float FLUX_HIGH = 8000.0f;
        constexpr float FLUX_BASS = 200.0f;
        constexpr float FLUX_BASS_WEIGHT = 1.6f;
        constexpr float FLUX_GAIN = 100.0f;
        constexpr float SENSITIVITY = 1.5f;
        constexpr float MARGIN = 0.3f;
        constexpr float BEAT_GAP = 0.23f;
        constexpr float PEAK_SECONDS = 5.0f;
        constexpr float PEAK_FLOOR = 0.0015f;
        constexpr float CURVE = 1.0f;
        constexpr int TRACK = 512;
        constexpr float TEMPO_FAST = 0.3f;
        constexpr float TEMPO_SLOW = 1.0f;
        constexpr float TEMPO_LIKELY = 0.46f;
        constexpr float TEMPO_WIDTH = 0.9f;
        constexpr float TEMPO_EVERY = 0.35f;
        constexpr float TEMPO_HOLD = 0.06f;
        constexpr int TEMPO_DOUBTS = 4;
        constexpr float TEMPO_STICK = 0.4f;
        constexpr float CONFIDENT = 0.1f;
    }

    struct Core {
        bool prepared = false;
        float window[SIZE];
        float cosines[SIZE / 2];
        float sines[SIZE / 2];
        int reversed[SIZE];
        float buffer[SIZE];
        int filled = 0;
        float real[SIZE];
        float imag[SIZE];
        float power[SIZE / 2];
        int activeRate = 0;
        int stride = 1;
        int strideCount = 0;
        float strideSum = 0.0f;
        float earlier[FLUX_BANDS];
        float history[HISTORY];
        int historyAt = 0;
        int historyCount = 0;
        float peaks[BANDS];
        float levelPeak = 0.0f;
        float fluxBefore = 0.0f;
        float fluxLast = 0.0f;
        float gateLast = 0.0f;
        float spreadLast = 0.0f;
        int sinceBeat = 0;
        float track[TRACK];
        float flat[TRACK];
        float matched[TRACK];
        int trackAt = 0;
        int trackCount = 0;
        long long frameCount = 0;
        int sinceTempo = 0;
        float period = 0.0f;
        float confidence = 0.0f;
        double nextBeat = 0.0;
        bool locked = false;
        int doubts = 0;

        std::atomic<float> outTempo{0.0f};
        std::atomic<bool> clearWanted{false};
        std::atomic<float> outLevel{0.0f};
        std::atomic<float> outLoudness{0.0f};
        std::atomic<float> outBands[BANDS];
        std::atomic<float> outStrength{0.0f};
        std::atomic<std::uint32_t> outBeats{0};

        void prepare() {
            for (int i = 0; i < SIZE; i++) {
                window[i] = 0.5f - 0.5f * std::cos(2.0f * PI * (float) i / (float) SIZE);
                int value = i;
                int mirrored = 0;
                for (int bit = 1; bit < SIZE; bit <<= 1) {
                    mirrored = (mirrored << 1) | (value & 1);
                    value >>= 1;
                }
                reversed[i] = mirrored;
            }
            for (int i = 0; i < SIZE / 2; i++) {
                cosines[i] = std::cos(2.0f * PI * (float) i / (float) SIZE);
                sines[i] = std::sin(2.0f * PI * (float) i / (float) SIZE);
            }
            prepared = true;
        }

        void restart(int rate) {
            activeRate = rate;
            stride = rate > 120000 ? 4 : rate > 60000 ? 2 : 1;
            strideCount = 0;
            strideSum = 0.0f;
            filled = 0;
            historyAt = 0;
            historyCount = 0;
            levelPeak = 0.0f;
            fluxBefore = 0.0f;
            fluxLast = 0.0f;
            gateLast = 0.0f;
            spreadLast = 0.0f;
            sinceBeat = 0;
            trackAt = 0;
            trackCount = 0;
            frameCount = 0;
            sinceTempo = 0;
            period = 0.0f;
            confidence = 0.0f;
            nextBeat = 0.0;
            locked = false;
            doubts = 0;
            std::fill(std::begin(earlier), std::end(earlier), 0.0f);
            std::fill(std::begin(peaks), std::end(peaks), 0.0f);
            std::fill(std::begin(buffer), std::end(buffer), 0.0f);
        }

        void transform() {
            for (int i = 0; i < SIZE; i++) {
                int j = reversed[i];
                if (j > i) {
                    std::swap(real[i], real[j]);
                    std::swap(imag[i], imag[j]);
                }
            }
            for (int span = 2; span <= SIZE; span <<= 1) {
                int half = span >> 1;
                int step = SIZE / span;
                for (int start = 0; start < SIZE; start += span) {
                    for (int k = 0; k < half; k++) {
                        float c = cosines[k * step];
                        float s = sines[k * step];
                        int a = start + k;
                        int b = a + half;
                        float xr = real[b] * c + imag[b] * s;
                        float xi = imag[b] * c - real[b] * s;
                        real[b] = real[a] - xr;
                        imag[b] = imag[a] - xi;
                        real[a] += xr;
                        imag[a] += xi;
                    }
                }
            }
        }

        float bandAmp(float low, float high, float binHz) {
            int from = std::clamp((int) std::floor(low / binHz), 1, SIZE / 2 - 1);
            int to = std::clamp((int) std::ceil(high / binHz), from + 1, SIZE / 2);
            float sum = 0.0f;
            for (int k = from; k < to; k++) {
                sum += power[k];
            }
            return std::sqrt(sum / (float) (to - from));
        }

        void estimate(float seconds) {
            int n = trackCount;
            float mean = 0.0f;
            for (int i = 0; i < n; i++) {
                flat[i] = track[(trackAt - n + i + TRACK) % TRACK];
                mean += flat[i];
            }
            mean /= (float) n;
            float zero = 0.0f;
            for (int i = 0; i < n; i++) {
                flat[i] = std::max(0.0f, flat[i] - mean);
                zero += flat[i] * flat[i];
            }
            zero /= (float) n;
            if (zero <= 1e-6f) {
                confidence = 0.0f;
                return;
            }
            int fast = std::max(2, (int) std::lround(TEMPO_FAST / seconds));
            int slow = std::min((int) std::lround(TEMPO_SLOW / seconds), n / 2 - 2);
            if (slow <= fast) {
                confidence = 0.0f;
                return;
            }
            int reach = std::min(n - 1, slow * 2 + 1);
            for (int lag = fast - 1; lag <= reach; lag++) {
                float sum = 0.0f;
                for (int i = lag; i < n; i++) {
                    sum += flat[i] * flat[i - lag];
                }
                matched[lag] = sum / (float) (n - lag);
            }
            int best = fast;
            float top = -1.0f;
            for (int lag = fast; lag <= slow; lag++) {
                float octave = std::log2((float) lag * seconds / TEMPO_LIKELY) / TEMPO_WIDTH;
                float score = (matched[lag] + (lag * 2 <= reach ? 0.5f * matched[lag * 2] : 0.0f)) *
                        std::exp(-0.5f * octave * octave);
                if (period > 0.0f) {
                    float away = ((float) lag - period) / (TEMPO_HOLD * period);
                    score *= 1.0f + TEMPO_STICK * std::exp(-0.5f * away * away);
                }
                if (score > top) {
                    top = score;
                    best = lag;
                }
            }
            float left = matched[best - 1];
            float right = matched[best + 1];
            float bend = left - 2.0f * matched[best] + right;
            float found = (float) best + (bend < 0.0f ? std::clamp(0.5f * (left - right) / bend, -0.5f, 0.5f) : 0.0f);
            confidence = matched[best] / zero;
            if (period <= 0.0f) {
                period = found;
                locked = false;
            } else if (std::fabs(found - period) <= period * TEMPO_HOLD) {
                period += (found - period) * 0.2f;
                doubts = 0;
            } else if (++doubts >= TEMPO_DOUBTS) {
                period = found;
                locked = false;
                doubts = 0;
            }
            int span = (int) std::ceil(period);
            int phase = 0;
            float strongest = -1.0f;
            for (int shift = 0; shift < span; shift++) {
                float sum = 0.0f;
                for (int k = 0;; k++) {
                    int at = n - 1 - shift - (int) std::lround((float) k * period);
                    if (at < 1) {
                        break;
                    }
                    float weight = 1.0f - 0.6f * (float) (n - 1 - at) / (float) n;
                    sum += weight * (flat[at] + 0.5f * (flat[at - 1] + (at + 1 < n ? flat[at + 1] : 0.0f)));
                }
                if (sum > strongest) {
                    strongest = sum;
                    phase = shift;
                }
            }
            double predicted = (double) (frameCount - 1 - phase) + (double) period;
            while (predicted <= (double) frameCount) {
                predicted += (double) period;
            }
            if (!locked) {
                nextBeat = predicted;
                locked = true;
            } else {
                double error = predicted - nextBeat;
                error -= (double) period * std::round(error / (double) period);
                nextBeat += 0.5 * error;
            }
            outTempo = 60.0f / (period * seconds);
        }

        void analyse() {
            float rate = (float) activeRate / (float) stride;
            float seconds = (float) HOP / rate;
            float binHz = rate / (float) SIZE;
            float square = 0.0f;
            for (int i = 0; i < SIZE; i++) {
                square += buffer[i] * buffer[i];
                real[i] = buffer[i] * window[i];
                imag[i] = 0.0f;
            }
            transform();
            float scale = 4.0f / (float) SIZE;
            for (int k = 0; k < SIZE / 2; k++) {
                float re = real[k] * scale;
                float im = imag[k] * scale;
                power[k] = re * re + im * im;
            }
            float decay = std::exp(-seconds / PEAK_SECONDS);
            for (int i = 0; i < BANDS; i++) {
                float amp = bandAmp(EDGES[i], EDGES[i + 1], binHz);
                peaks[i] = std::max(amp, peaks[i] * decay);
                float value = amp < PEAK_FLOOR * 0.2f ? 0.0f : amp / std::max(peaks[i], PEAK_FLOOR);
                outBands[i] = std::pow(std::clamp(value, 0.0f, 1.0f), CURVE);
            }
            float loud = std::sqrt(square / (float) SIZE);
            levelPeak = std::max(loud, levelPeak * decay);
            outLoudness = loud;
            outLevel = loud < PEAK_FLOOR * 0.2f
                    ? 0.0f
                    : std::pow(std::clamp(loud / std::max(levelPeak, PEAK_FLOOR), 0.0f, 1.0f), CURVE);

            float flux = 0.0f;
            float ratio = std::pow(FLUX_HIGH / FLUX_LOW, 1.0f / (float) FLUX_BANDS);
            float low = FLUX_LOW;
            for (int j = 0; j < FLUX_BANDS; j++) {
                float high = low * ratio;
                float now = std::log(1.0f + FLUX_GAIN * bandAmp(low, high, binHz));
                float rise = now - earlier[j];
                if (rise > 0.0f) {
                    flux += rise * (high <= FLUX_BASS ? FLUX_BASS_WEIGHT : 1.0f);
                }
                earlier[j] = now;
                low = high;
            }
            float mean = 0.0f;
            float spread = 0.0f;
            if (historyCount > 0) {
                for (int i = 0; i < historyCount; i++) {
                    mean += history[i];
                }
                mean /= (float) historyCount;
                for (int i = 0; i < historyCount; i++) {
                    spread += (history[i] - mean) * (history[i] - mean);
                }
                spread = std::sqrt(spread / (float) historyCount);
            }
            track[trackAt] = flux;
            trackAt = (trackAt + 1) % TRACK;
            trackCount = std::min(trackCount + 1, TRACK);
            frameCount++;
            if (++sinceTempo >= (int) std::lround(TEMPO_EVERY / seconds) && trackCount >= TRACK / 3) {
                sinceTempo = 0;
                estimate(seconds);
            }
            sinceBeat++;
            bool steady = locked && period > 0.0f && confidence >= CONFIDENT;
            if (loud < PEAK_FLOOR * 0.2f) {
                sinceBeat = 0;
            } else if (steady) {
                if ((double) frameCount + 1.0 >= nextBeat) {
                    nextBeat += (double) period;
                    if ((float) sinceBeat > period * 0.6f) {
                        float over = (std::max(flux, fluxLast) - mean) / std::max(0.2f, 4.0f * spread);
                        outStrength = std::clamp(0.5f + 0.5f * over, 0.5f, 1.0f);
                        outBeats.fetch_add(1);
                        sinceBeat = 0;
                    }
                }
            } else {
                int gap = std::max(1, (int) std::lround(BEAT_GAP / seconds));
                bool crest = fluxLast > fluxBefore && fluxLast >= flux && fluxLast > gateLast;
                if (crest && sinceBeat > gap && historyCount >= HISTORY / 4) {
                    float over = (fluxLast - (gateLast - MARGIN)) / std::max(0.2f, 4.0f * spreadLast);
                    outStrength = std::clamp(0.35f + 0.65f * over, 0.35f, 1.0f);
                    outBeats.fetch_add(1);
                    sinceBeat = 0;
                }
            }
            history[historyAt] = flux;
            historyAt = (historyAt + 1) % HISTORY;
            historyCount = std::min(historyCount + 1, HISTORY);
            fluxBefore = fluxLast;
            fluxLast = flux;
            gateLast = mean + SENSITIVITY * spread + MARGIN;
            spreadLast = spread;
        }

        void feed(const float* stereo, int frames, int rate) {
            if (rate <= 0 || frames <= 0) {
                return;
            }
            if (!prepared) {
                prepare();
            }
            if (rate != activeRate || clearWanted.exchange(false)) {
                restart(rate);
            }
            for (int i = 0; i < frames; i++) {
                strideSum += (stereo[i * 2] + stereo[i * 2 + 1]) * 0.5f;
                if (++strideCount < stride) {
                    continue;
                }
                float sample = strideSum / (float) stride;
                strideSum = 0.0f;
                strideCount = 0;
                buffer[filled++] = sample;
                if (filled == SIZE) {
                    analyse();
                    std::copy(buffer + HOP, buffer + SIZE, buffer);
                    filled = SIZE - HOP;
                }
            }
        }

        void clear() {
            clearWanted = true;
            outLevel = 0.0f;
            outLoudness = 0.0f;
            outStrength = 0.0f;
            outTempo = 0.0f;
            for (std::atomic<float>& band : outBands) {
                band = 0.0f;
            }
        }

        Frame read() {
            Frame frame;
            frame.level = outLevel;
            for (int i = 0; i < BANDS; i++) {
                frame.bands[i] = outBands[i];
            }
            frame.strength = outStrength;
            frame.beats = outBeats;
            frame.tempo = outTempo;
            frame.loudness = outLoudness;
            return frame;
        }
    };

    Meter::Meter() : core(std::make_unique<Core>()) {
    }

    Meter::~Meter() = default;

    void Meter::feed(const float* stereo, int frames, int rate) {
        core->feed(stereo, frames, rate);
    }

    void Meter::clear() {
        core->clear();
    }

    Frame Meter::read() const {
        return core->read();
    }

    namespace {
        Meter live;
    }

    void feed(const float* stereo, int frames, int rate) {
        live.feed(stereo, frames, rate);
    }

    void clear() {
        live.clear();
    }

    Frame read() {
        return live.read();
    }
}
