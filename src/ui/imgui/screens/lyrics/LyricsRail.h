#pragma once

#include "ui/imgui/screens/lyrics/LyricsTools.h"

#include <vector>

namespace LyricsRail {

    constexpr float BUTTON_SIZE = 30.0f;
    constexpr float RAIL_GAP = 4.0f;

    struct VerticalSlot {
        LyricsTools::Tool tool = LyricsTools::Tool::Volume;
        float y = 0.0f;
    };

    struct VerticalLayout {
        float x = 0.0f;
        float top = 0.0f;
        float bottom = 0.0f;
        std::vector<VerticalSlot> visible;
        std::vector<LyricsTools::Tool> folded;
        bool hasToggle = false;
        float toggleY = 0.0f;
        bool hasVolumePanel = false;
        bool volumeInline = false;
        float volumeButtonX = 0.0f;
        float volumeButtonY = 0.0f;
        float volumePanelX = 0.0f;
        float volumePanelY = 0.0f;

        bool empty() const {
            return visible.empty() && !hasToggle;
        }

        float reservedWidth() const {
            return empty() ? 0.0f : BUTTON_SIZE + RAIL_GAP;
        }
    };

    VerticalLayout layoutVertical(float x, float top, float bottom);
    bool coversVertical(const VerticalLayout& layout);
    void handleVerticalRightClick(const VerticalLayout& layout, bool blocked);
    void drawVertical(const VerticalLayout& layout, bool blocked, bool allowPopups);
    float drawHorizontal(float minLeft, float right, float cy, float timeX, bool blocked, bool allowPopups);
    bool dragging();
    void closeVolume();
    void closeOverflow();
    void reset();
}
