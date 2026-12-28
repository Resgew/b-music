#pragma once

#include <memory>

namespace LyricsScroll {

    constexpr float PAD_X = 16.0f;
    constexpr float ANCHOR = 0.34f;
    constexpr float SPRING_ANCHOR = 0.26f;

    struct Metrics {
        float size = 32.0f;
        float rowH = 40.0f;
        float gap = 24.0f;
        float extraSize = 18.0f;
        float extraRowH = 26.0f;
        float extraGap = 6.0f;
        float creditSize = 13.0f;
        float creditRowH = 21.0f;
        float creditGap = 3.0f;
        float dotsH = 34.0f;
        float padY = 10.0f;
        float backSize = 23.0f;
        float backRowH = 31.0f;
        float backGap = 22.0f;
        float backPadY = 8.0f;
        float noteSize = 14.0f;
        float noteRowH = 21.0f;
        float noteGap = 2.0f;
    };

    struct Frame {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        float alpha = 1.0f;
        float anchor = 0.0f;
        float delta = 0.0f;
        bool blocked = false;
        bool covered = false;
        bool compact = false;
        bool suppressShortcuts = false;
    };

    struct Result {
        bool drawn = false;
        bool moving = false;
        bool menu = false;
    };

    Metrics metricsFor(float width);
    float anchorShare();
    bool translationOn();
    void setTranslation(bool on);
    bool romanizationOn();
    void setRomanization(bool on);
    bool rubyOn();
    void setRuby(bool on);
    void waiting(float left, float cy, float alpha, float clock, const Metrics& m);

    class View {
    public:
        View();
        ~View();
        Result draw(const Frame& frame, const Metrics& metrics);
        bool hasSelection() const;
        void clearSelection();
        void release();
        void clear();

    private:
        struct State;
        std::unique_ptr<State> state;
    };
}
