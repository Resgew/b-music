#pragma once

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace MusicDrop {

#if defined(_WIN32)
    void attach(HWND hwnd);
    void detach();
    void dropFiles(HDROP drop);
#else
    void onDragOver(bool inside, int x, int y);
#endif
    void setEnabled(bool on);
    bool active();
    void draw(float radius);
}
