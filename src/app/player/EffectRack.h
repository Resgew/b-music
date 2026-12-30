#pragma once

#include <core/audio/effects.hpp>

#include <memory>
#include <vector>

class EffectRack {
public:
    using Chain = b_music_base_ncm::audio::EffectChain;

    EffectRack();
    void queue(std::unique_ptr<Chain> chain, int rate, std::vector<std::unique_ptr<Chain>>& retired);
    void reset(std::vector<std::unique_ptr<Chain>>& retired);
    bool active() const;
    int latency() const;
    void process(float* stereo, int frames, int rate);
    void guard(float* stereo, int frames, int rate);

private:
    void begin(int rate);

    std::unique_ptr<Chain> current;
    std::unique_ptr<Chain> previous;
    std::unique_ptr<Chain> waiting;
    std::unique_ptr<Chain> spent;
    int currentRate = 0;
    int previousRate = 0;
    int waitingRate = 0;
    bool queued = false;
    int remaining = 0;
    int length = 1;
    float held = 1.0f;
    std::vector<float> scratch;
};
