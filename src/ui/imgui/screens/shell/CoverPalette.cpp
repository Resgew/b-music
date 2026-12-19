#include "ui/imgui/screens/shell/CoverPalette.h"
#include "app/system/Pixels.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <vector>

namespace CoverPalette {

    namespace {
        constexpr int ROUNDS = 10;
        constexpr float TINY_SHARE = 0.03f;
        constexpr float DARKEST = 0.3f;
        constexpr float LIGHTEST = 0.68f;
        constexpr float MIN_SPAN = 0.24f;
        constexpr float GRAY = 0.012f;
        constexpr float VIVID = 0.135f;
        constexpr float MAX_GAIN = 2.1f;
        constexpr float MAX_CHROMA = 0.19f;
        constexpr float YELLOW = 105.0f;
        constexpr float YELLOW_WIDTH = 22.0f;
        constexpr float YELLOW_TURN = 34.0f;
        constexpr float DEGREES = 57.2957795f;
        constexpr std::array<int, COUNT> PLACES = {4, 0, 2, 1, 5, 3};

        struct Tone {
            float l = 0.0f;
            float a = 0.0f;
            float b = 0.0f;

            float chroma() const {
                return std::hypot(a, b);
            }
        };

        struct Sample {
            Tone tone;
            float weight = 0.0f;
        };

        float linear(float value) {
            return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        }

        uint32_t channel(float value) {
            value = std::clamp(value, 0.0f, 1.0f);
            value = value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
            return (uint32_t) std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f);
        }

        Tone toneOf(const unsigned char* pixel) {
            float r = linear((float) pixel[0] / 255.0f);
            float g = linear((float) pixel[1] / 255.0f);
            float b = linear((float) pixel[2] / 255.0f);
            float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
            float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
            float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
            return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
                    1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
                    0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
        }

        uint32_t colorOf(const Tone& tone) {
            float l = tone.l + 0.3963377774f * tone.a + 0.2158037573f * tone.b;
            float m = tone.l - 0.1055613458f * tone.a - 0.0638541728f * tone.b;
            float s = tone.l - 0.0894841775f * tone.a - 1.2914855480f * tone.b;
            l = l * l * l;
            m = m * m * m;
            s = s * s * s;
            uint32_t r = channel(4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s);
            uint32_t g = channel(-1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s);
            uint32_t b = channel(-0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s);
            return 0xFF000000u | (r << 16) | (g << 8) | b;
        }

        float distance(const Tone& one, const Tone& two) {
            float l = one.l - two.l;
            float a = one.a - two.a;
            float b = one.b - two.b;
            return 0.6f * l * l + 1.6f * (a * a + b * b);
        }

        std::vector<Sample> collect(const Pixels& image) {
            std::vector<Sample> out;
            size_t count = (size_t) std::max(0, image.width) * (size_t) std::max(0, image.height);
            if (image.rgba.size() < count * 4) {
                return out;
            }
            out.reserve(count);
            for (size_t i = 0; i < count; i++) {
                const unsigned char* pixel = image.rgba.data() + i * 4;
                if (pixel[3] < 128) {
                    continue;
                }
                Tone tone = toneOf(pixel);
                float weight = 0.08f + std::pow(std::min(tone.chroma() / 0.14f, 1.0f), 1.3f);
                if (tone.l < 0.12f || tone.l > 0.97f) {
                    weight *= 0.35f;
                }
                out.push_back({tone, weight});
            }
            return out;
        }

        std::array<Tone, COUNT> seeds(const std::vector<Sample>& samples) {
            std::array<Tone, COUNT> out{};
            float best = -1.0f;
            for (const Sample& sample : samples) {
                float score = sample.weight * (0.1f + sample.tone.chroma());
                if (score > best) {
                    best = score;
                    out[0] = sample.tone;
                }
            }
            std::vector<float> nearest(samples.size(), 1.0e9f);
            for (int k = 1; k < COUNT; k++) {
                best = -1.0f;
                for (size_t i = 0; i < samples.size(); i++) {
                    nearest[i] = std::min(nearest[i], distance(samples[i].tone, out[(size_t) k - 1]));
                    float score = nearest[i] * samples[i].weight;
                    if (score > best) {
                        best = score;
                        out[(size_t) k] = samples[i].tone;
                    }
                }
            }
            return out;
        }

        std::vector<Tone> clusters(const std::vector<Sample>& samples) {
            std::array<Tone, COUNT> centers = seeds(samples);
            std::array<float, COUNT> shares{};
            for (int round = 0; round < ROUNDS; round++) {
                std::array<Tone, COUNT> sums{};
                shares.fill(0.0f);
                for (const Sample& sample : samples) {
                    size_t pick = 0;
                    float best = 1.0e9f;
                    for (size_t k = 0; k < COUNT; k++) {
                        float away = distance(sample.tone, centers[k]);
                        if (away < best) {
                            best = away;
                            pick = k;
                        }
                    }
                    sums[pick].l += sample.tone.l * sample.weight;
                    sums[pick].a += sample.tone.a * sample.weight;
                    sums[pick].b += sample.tone.b * sample.weight;
                    shares[pick] += sample.weight;
                }
                for (size_t k = 0; k < COUNT; k++) {
                    if (shares[k] > 0.0f) {
                        centers[k] = {sums[k].l / shares[k], sums[k].a / shares[k], sums[k].b / shares[k]};
                    }
                }
            }
            float total = std::accumulate(shares.begin(), shares.end(), 0.0f);
            std::array<size_t, COUNT> order{};
            std::iota(order.begin(), order.end(), (size_t) 0);
            std::stable_sort(order.begin(), order.end(),
                             [&shares](size_t one, size_t two) { return shares[one] > shares[two]; });
            std::vector<Tone> out;
            for (size_t k : order) {
                if (out.empty() || shares[k] > total * TINY_SHARE) {
                    out.push_back(centers[k]);
                }
            }
            return out;
        }

        void complete(std::vector<Tone>& tones) {
            size_t known = tones.size();
            for (size_t i = 0; tones.size() < (size_t) COUNT; i++) {
                Tone tone = tones[i % known];
                float step = 0.13f + 0.07f * (float) (i / 2);
                tone.l += i % 2 == 0 ? step : -step;
                tones.push_back(tone);
            }
        }

        void balance(std::vector<Tone>& tones) {
            auto [low, high] = std::minmax_element(tones.begin(), tones.end(),
                                                   [](const Tone& one, const Tone& two) { return one.l < two.l; });
            float span = std::max(high->l - low->l, 1.0e-4f);
            float middle = (low->l + high->l) * 0.5f;
            float wanted = std::clamp(span * 0.75f, MIN_SPAN, LIGHTEST - DARKEST);
            float center = std::clamp(middle * 0.8f + 0.08f, DARKEST + wanted * 0.5f, LIGHTEST - wanted * 0.5f);
            float first = 0.0f;
            float second = 0.0f;
            for (Tone& tone : tones) {
                tone.l = center + (tone.l - middle) * wanted / span;
                float chroma = tone.chroma();
                if (chroma > first) {
                    second = first;
                    first = chroma;
                } else {
                    second = std::max(second, chroma);
                }
            }
            float top = (first + second) * 0.5f;
            float gain = top > GRAY ? std::clamp(VIVID / top, 1.0f, MAX_GAIN) : 1.0f;
            for (Tone& tone : tones) {
                float chroma = tone.chroma();
                float raised = std::min(chroma * gain, std::max(chroma, MAX_CHROMA));
                float hue = std::atan2(tone.b, tone.a) * DEGREES;
                float off = (hue - YELLOW) / YELLOW_WIDTH;
                float dark = std::clamp((0.78f - tone.l) / 0.3f, 0.0f, 1.0f);
                hue = (hue - YELLOW_TURN * dark * std::exp(-off * off)) / DEGREES;
                tone.a = raised * std::cos(hue);
                tone.b = raised * std::sin(hue);
            }
        }
    }

    Colors extract(const Pixels& image) {
        Colors out{};
        std::vector<Sample> samples = collect(image);
        if (samples.empty()) {
            return out;
        }
        std::vector<Tone> tones = clusters(samples);
        complete(tones);
        balance(tones);
        std::stable_sort(tones.begin(), tones.end(), [](const Tone& one, const Tone& two) { return one.l < two.l; });
        for (size_t i = 0; i < (size_t) COUNT; i++) {
            out[(size_t) PLACES[i]] = colorOf(tones[i]);
        }
        return out;
    }
}
