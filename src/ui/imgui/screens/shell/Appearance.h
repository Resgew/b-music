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
    int miniZoom();
    void setMiniZoom(int percent);
    float zoomFactor(bool mini);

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
    bool backgroundImage();
    void setBackgroundImage(bool on);
    bool hideCommunity();
    void setHideCommunity(bool on);
    struct SidebarItem {
        const char* key;
        const char* label;
        int glyph;
    };
    const std::vector<SidebarItem>& sidebarItems();
    bool sidebarVisible(const std::string& key);
    void setSidebarVisible(const std::string& key, bool visible);

    bool updateWindowTitle(std::string& title);
}
