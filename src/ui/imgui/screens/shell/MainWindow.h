#pragma once

#include <cstdint>
#include <string>

namespace MusicSearch {
    struct Song;
}

namespace MainWindow {

    constexpr float MIN_WIDTH = 820.0f;
    constexpr float MIN_HEIGHT = 510.0f;
    constexpr float TITLE_HEIGHT = 44.0f;
    constexpr float SIDEBAR_WIDTH = 188.0f;

    extern bool closeRequested;
    extern bool minimizeRequested;
    extern bool maximizeRequested;
    extern float cornerRadius;

    struct Rect {
        float x;
        float y;
        float w;
        float h;
    };

    void init();
    void setSize(float width, float height, bool maximized, bool inSizeMove = false);
    bool resizing();
    float width();
    float height();
    bool maximized();
    float sidebarWidth();
    float contentTop();
    float contentBottom();
    float contentInset();
    float backdrop();
    void showSearch(const std::string& query);
    void showPlaylist(std::int64_t id);
    void showMv(std::int64_t id);
    void showSong(const MusicSearch::Song& song, bool details = false);
    void showDaily();
    void showSettings();
    void showEvent(std::int64_t id);
    void showAlbum(std::int64_t id);
    void showArtist(std::int64_t id);
    void showUser(std::int64_t id);
    void showRecord(std::int64_t id);
    void showRadio(std::int64_t id);
    void showMessages(std::int64_t user);
    void togglePlayback();
    void pausePlayback();
    void skip(bool forward);
    bool canGoBack();
    void goBack();
    Rect panel();
    std::string pageName();
    bool isDragArea(float x, float y);
    void claimTitle(float x, float y, float w, float h);
    float miniatureRadius(float w, float h);
    void miniature(float x, float y, float w, float h);
    void draw();
}
