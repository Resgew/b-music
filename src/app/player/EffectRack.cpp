#include "app/player/EffectRack.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace {
    constexpr int BLOCK = 512;
    constexpr double SWITCH_SECONDS = 0.03;
    constexpr double RECOVER_SECONDS = 0.08;
    constexpr float RELEASED = 0.999f;
}

EffectRack::EffectRack() : scratch((size_t) BLOCK * 2) {}

void EffectRack::queue(std::unique_ptr<Chain> chain, int rate, std::vector<std::unique_ptr<Chain>>& retired) {
    retired.push_back(std::move(waiting));
    retired.push_back(std::move(spent));
    waiting = std::move(chain);
    waitingRate = rate;
    queued = true;
}

void EffectRack::reset(std::vector<std::unique_ptr<Chain>>& retired) {
    retired.push_back(std::move(current));
    retired.push_back(std::move(previous));
    retired.push_back(std::move(waiting));
    retired.push_back(std::move(spent));
    queued = false;
    remaining = 0;
    held = 1.0f;
}

bool EffectRack::active() const {
    return current || remaining > 0 || queued || held < RELEASED;
}

int EffectRack::latency() const {
    return current ? (int) current->latency() : 0;
}

void EffectRack::begin(int rate) {
    previous = std::move(current);
    previousRate = currentRate;
    current = std::move(waiting);
    currentRate = waitingRate;
    queued = false;
    length = std::max(1, (int) (rate * SWITCH_SECONDS));
    remaining = current || previous ? length : 0;
}

void EffectRack::process(float* stereo, int frames, int rate) {
    while (frames > 0) {
        if (queued && remaining == 0) {
            begin(rate);
        }
        int count = std::min(frames, BLOCK);
        if (remaining > 0) {
            count = std::min(count, remaining);
            std::copy_n(stereo, (size_t) count * 2, scratch.data());
            if (previous && previousRate == rate) {
                previous->process(std::span<float>(scratch.data(), (size_t) count * 2));
            }
        }
        if (current && currentRate == rate) {
            current->process(std::span<float>(stereo, (size_t) count * 2));
        }
        if (remaining > 0) {
            for (int i = 0; i < count; i++) {
                float mix = 1.0f - (float) (remaining - i - 1) / (float) length;
                stereo[i * 2] = std::lerp(scratch[(size_t) i * 2], stereo[i * 2], mix);
                stereo[i * 2 + 1] = std::lerp(scratch[(size_t) i * 2 + 1], stereo[i * 2 + 1], mix);
            }
            remaining -= count;
            if (remaining == 0) {
                spent = std::move(previous);
            }
        }
        stereo += (size_t) count * 2;
        frames -= count;
    }
}

void EffectRack::guard(float* stereo, int frames, int rate) {
    float recovery = 1.0f - (float) std::exp(-1.0 / (std::max(rate, 1) * RECOVER_SECONDS));
    for (int i = 0; i < frames; i++, stereo += 2) {
        float peak = std::max(std::fabs(stereo[0]), std::fabs(stereo[1]));
        held = std::min(held + (1.0f - held) * recovery, 1.0f / std::max(1.0f, peak));
        stereo[0] *= held;
        stereo[1] *= held;
    }
}
