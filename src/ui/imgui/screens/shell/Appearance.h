#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Appearance {

    struct Theme {
        std::string key;
        std::string label;
        bool builtIn = false;
    };

    const std::vector<Theme>& themes();
    void load();
    const Theme& theme();
    void setTheme(const std::string& key);

    uint32_t accent();
    void setAccent(uint32_t argb);
    uint32_t defaultAccent();

    const std::vector<int>& zooms();
    int zoom();
    void setZoom(int percent);

    bool uiSounds();
    void setUiSounds(bool on);
    bool rememberWindow();
    void setRememberWindow(bool on);
    bool systemFrame();
    void setSystemFrame(bool on);
    bool systemFrameRunning();
    bool traySupported();
    bool closeToTray();
    void setCloseToTray(bool on);
    bool hideCommunity();
    void setHideCommunity(bool on);

    bool updateWindowTitle(std::string& title);
}
