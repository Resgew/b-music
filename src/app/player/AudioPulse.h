#pragma once

#include <cstdint>
#include <memory>

namespace AudioPulse {

    constexpr int BANDS = 5;

    struct Frame {
        float level = 0.0f;
        float bands[BANDS] = {};
        float strength = 0.0f;
        std::uint32_t beats = 0;
        float tempo = 0.0f;
        float loudness = 0.0f;
    };

    struct Core;

    class Meter {
    public:
        Meter();
        ~Meter();
        Meter(const Meter&) = delete;
        Meter& operator=(const Meter&) = delete;

        void feed(const float* stereo, int frames, int rate);
        void clear();
        Frame read() const;

    private:
        std::unique_ptr<Core> core;
    };

    void feed(const float* stereo, int frames, int rate);
    void clear();
    Frame read();
}
