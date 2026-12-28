#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace SvgIcon {

    enum class Shape {
        Heart,
        Play,
        Pause,
        Previous,
        Next,
        Repeat,
        RepeatOne,
        Shuffle,
        ListOrdered,
        ListMusic,
        Search,
        Minus,
        Square,
        Restore,
        Close,
        VolumeHigh,
        VolumeLow,
        VolumeMute,
        Equalizer,
        Quality,
        ChevronDown,
        ChevronUp,
        Languages,
        Romanization,
        Ruby,
        Ellipsis,
        Comment,
        ChevronLeft,
        Calendar,
        Settings,
        Lock,
        LockOpen,
        TextSmaller,
        TextLarger,
        Captions,
        AlignLeft,
        AlignCenter,
        AlignRight,
        Rows1,
        Rows2,
        Rows3,
        Rows5,
        Clapperboard,
        Video,
        HeartPulse,
        Orbit,
        ThumbsDown,
        AudioLines,
        Mail,
        Headphones,
        PictureInPicture,
        Gauge,
        Crown,
        Sparkle,
        Download,
        Check,
        Sort,
        Refresh
    };

    constexpr float STROKE = 1.6f;

    struct Badge {
        std::string text;
        int family;
        float size;
        float left;
        float middle;
        float cutX;
        float cutY;
        float cutRadius;
    };

    struct Cell {
        float x;
        float y;
        float box;
        float icon;
        float cx;
        float cy;
    };

    Cell cell(float x, float y, float box, float icon);
    void draw(Shape shape, float cx, float cy, float size, uint32_t color, bool filled = false, float stroke = STROKE);
    void draw(Shape shape, float cx, float cy, float size, uint32_t color, bool filled, const Badge& badge,
              uint32_t textColor);
    std::vector<unsigned char> pixels(Shape shape, int size, bool filled, float stroke = STROKE);
    void morph(float t, float cx, float cy, float size, uint32_t color);
    void lock(float open, float cx, float cy, float size, uint32_t color);
    void chevron(float open, float cx, float cy, float size, uint32_t color, float stroke = STROKE);
    void chevronFlip(float open, float cx, float cy, float size, uint32_t color, float stroke = STROKE);
    void shutdown();
}
