#pragma once

#include <cstdint>
#include <string>

namespace PlayerBar {

    constexpr float HEIGHT = 64.0f;
    constexpr float MARGIN = 12.0f;
    constexpr float DOCK_HEIGHT = 64.0f;

    struct ModeArea {
        float left = 0.0f;
        float right = 0.0f;
        float top = 0.0f;
        float belowWidth = 0.0f;
    };

    bool visible();
    bool docked();
    void setDocked(bool value);
    bool coverTint();
    void setCoverTint(bool value);
    float reserved();
    float top();
    void draw();
    void shield(bool active);
    void closeOverflow();

    bool track(const std::string& id, float x, float y, float w, double position, double duration, float buffered,
               double& target, bool blocked);
    void volume(const std::string& id, float right, float centerY, bool blocked);
    std::string clock(double seconds);
    void controls(const std::string& scope, float cx, float cy, bool blocked, uint32_t rest, uint32_t hover,
                  ModeArea modeArea = {});
    std::string qualityHint();
    std::string equalizerHint();
    bool qualityMenuOpen(const std::string& owner);
    void openQualityMenu(const std::string& owner, float right, float bottom);
}
