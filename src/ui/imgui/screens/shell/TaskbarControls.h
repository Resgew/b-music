#pragma once

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace TaskbarControls {

    void attach(HWND hwnd);
    void detach();
    void restart();
    void refresh();
    bool thumbnail(LPARAM size);
    void livePreview(int width, int height, bool framed, bool frameReady);
    bool message(WPARAM wParam);
}

#endif
