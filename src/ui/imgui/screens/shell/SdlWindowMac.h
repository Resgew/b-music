#pragma once

#include <string>
#include <vector>

namespace SdlWindowMac {

    struct NativeMenuEntry {
        std::string text;
        bool enabled = true;
        bool separator = false;
        int actionId = 0;
        std::vector<NativeMenuEntry> children;
    };

    bool setDockHidden(bool hide, void* nsWindow);
    int popupMenu(const std::vector<NativeMenuEntry>& entries, bool hasAnchor = false,
                  double* anchorX = nullptr, double* anchorY = nullptr);
}
