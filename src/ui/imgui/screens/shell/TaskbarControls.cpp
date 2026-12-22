#include "ui/imgui/screens/shell/TaskbarControls.h"

#if defined(_WIN32)

#include "ui/imgui/screens/shell/SvgIcon.h"
#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/player/MediaControls.h"
#include "app/player/Player.h"
#include "app/system/Pixels.h"
#include "app/system/SystemColors.h"
#include "app/system/Text.h"

#include <GL/gl.h>
#include <dwmapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace TaskbarControls {

    namespace {
        constexpr UINT BUTTON_COUNT = 4;
        constexpr UINT ID_PREVIOUS = 1;
        constexpr UINT ID_TOGGLE = 2;
        constexpr UINT ID_NEXT = 3;
        constexpr UINT ID_LIKE = 4;
        constexpr double THEME_POLL_MS = 1000.0;
        constexpr double ADD_RETRY_MS = 250.0;
        constexpr double PEEK_REFRESH_MS = 1000.0;
        constexpr unsigned char INK_DARK = 0x20;
        constexpr unsigned char INK_LIGHT = 0xFF;

        using Clock = std::chrono::steady_clock;

        struct Snapshot {
            bool loaded = false;
            bool playing = false;
            bool liked = false;
            bool canLike = false;
            bool dark = false;

            bool operator==(const Snapshot& other) const = default;
        };

        HWND host = nullptr;
        std::shared_ptr<const Pixels> cover;
        int thumbnailLimit = 0;
        bool peekSent = false;
        Clock::time_point peekAt;

        int queryThumbnailLimit() {
            HWND target = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", nullptr, WS_POPUP, 0, 0, 1, 1,
                                          nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!target) {
                return 0;
            }
            HTHUMBNAIL handle = nullptr;
            SIZE size{};
            HRESULT result = DwmRegisterThumbnail(target, host, &handle);
            if (SUCCEEDED(result)) {
                result = DwmQueryThumbnailSourceSize(handle, &size);
                DwmUnregisterThumbnail(handle);
            }
            DestroyWindow(target);
            return SUCCEEDED(result) ? (int) std::min(size.cx, size.cy) : 0;
        }

        HBITMAP createDib(int width, int height, void** bits) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            return CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, bits, nullptr, 0);
        }

        HBITMAP coverBitmap(int limit) {
            auto image = cover;
            if (!image || limit <= 0) {
                return nullptr;
            }
            int crop = std::min(image->width, image->height);
            int side = std::min(limit, crop);
            Pixels scaled = Pixels::resized(*image, (image->width - crop) / 2, (image->height - crop) / 2, crop, crop,
                                            side, side);
            if (scaled.rgba.empty()) {
                return nullptr;
            }
            void* bits = nullptr;
            HBITMAP bitmap = createDib(side, -side, &bits);
            if (!bitmap) {
                return nullptr;
            }
            auto* out = static_cast<unsigned char*>(bits);
            for (size_t i = 0; i < scaled.rgba.size(); i += 4) {
                unsigned alpha = scaled.rgba[i + 3];
                out[i] = scaled.rgba[i + 2] * alpha / 255;
                out[i + 1] = scaled.rgba[i + 1] * alpha / 255;
                out[i + 2] = scaled.rgba[i] * alpha / 255;
                out[i + 3] = alpha;
            }
            return bitmap;
        }

        bool publishThumbnail() {
            HBITMAP bitmap = coverBitmap(thumbnailLimit);
            if (!bitmap) {
                return false;
            }
            HRESULT result = DwmSetIconicThumbnail(host, bitmap, 0);
            DeleteObject(bitmap);
            return SUCCEEDED(result);
        }

        void invalidate() {
            peekSent = false;
            DwmInvalidateIconicBitmaps(host);
            if (cover) {
                publishThumbnail();
            }
        }

        void setCover(std::shared_ptr<const Pixels> next) {
            if (cover == next) {
                return;
            }
            BOOL enabled = next != nullptr;
            bool toggle = !cover || !next;
            cover = std::move(next);
            if (toggle) {
                DwmSetWindowAttribute(host, DWMWA_FORCE_ICONIC_REPRESENTATION, &enabled, sizeof(enabled));
                DwmSetWindowAttribute(host, DWMWA_HAS_ICONIC_BITMAP, &enabled, sizeof(enabled));
                thumbnailLimit = enabled ? queryThumbnailLimit() : 0;
            }
            invalidate();
        }

        ITaskbarList3* taskbar = nullptr;
        bool comReady = false;
        bool added = false;
        bool sentValid = false;
        bool dark = false;
        int iconSize = 16;
        Snapshot sent;
        Clock::time_point themeAt;
        Clock::time_point addAt;
        std::map<std::tuple<int, bool, bool>, HICON> icons;

        double sinceMs(Clock::time_point at) {
            return std::chrono::duration<double, std::milli>(Clock::now() - at).count();
        }

        bool systemDark() {
            DWORD light = 0;
            DWORD size = sizeof(light);
            if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                             L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS) {
                return light == 0;
            }
            SystemColors::State state = SystemColors::read();
            return state.darkKnown && state.dark;
        }

        HICON makeIcon(SvgIcon::Shape shape, bool filled, bool darkTheme) {
            std::vector<unsigned char> rgba = SvgIcon::pixels(shape, iconSize, filled);
            if (rgba.size() != (size_t) iconSize * (size_t) iconSize * 4) {
                return nullptr;
            }
            unsigned char ink = darkTheme ? INK_LIGHT : INK_DARK;
            BITMAPV5HEADER header = {};
            header.bV5Size = sizeof(header);
            header.bV5Width = iconSize;
            header.bV5Height = -iconSize;
            header.bV5Planes = 1;
            header.bV5BitCount = 32;
            header.bV5Compression = BI_BITFIELDS;
            header.bV5RedMask = 0x00FF0000u;
            header.bV5GreenMask = 0x0000FF00u;
            header.bV5BlueMask = 0x000000FFu;
            header.bV5AlphaMask = 0xFF000000u;
            void* bits = nullptr;
            HDC screen = GetDC(nullptr);
            HBITMAP color = CreateDIBSection(screen, (BITMAPINFO*) &header, DIB_RGB_COLORS, &bits, nullptr, 0);
            ReleaseDC(nullptr, screen);
            if (color == nullptr || bits == nullptr) {
                if (color != nullptr) {
                    DeleteObject(color);
                }
                return nullptr;
            }
            auto* out = (unsigned char*) bits;
            for (size_t i = 0; i < rgba.size(); i += 4) {
                unsigned int alpha = rgba[i + 3];
                out[i] = (unsigned char) (ink * alpha / 255);
                out[i + 1] = (unsigned char) (ink * alpha / 255);
                out[i + 2] = (unsigned char) (ink * alpha / 255);
                out[i + 3] = (unsigned char) alpha;
            }
            std::vector<unsigned char> zeros((size_t) ((iconSize + 15) / 16) * 2 * iconSize, 0);
            HBITMAP mask = CreateBitmap(iconSize, iconSize, 1, 1, zeros.data());
            ICONINFO info = {TRUE, 0, 0, mask, color};
            HICON icon = CreateIconIndirect(&info);
            DeleteObject(color);
            DeleteObject(mask);
            return icon;
        }

        HICON iconOf(SvgIcon::Shape shape, bool filled) {
            std::tuple<int, bool, bool> key{(int) shape, filled, dark};
            auto found = icons.find(key);
            if (found != icons.end()) {
                return found->second;
            }
            HICON icon = makeIcon(shape, filled, dark);
            icons[key] = icon;
            return icon;
        }

        Snapshot snapshot() {
            Snapshot now;
            now.dark = dark;
            const MusicSearch::Song* song = Player::current();
            if (song != nullptr) {
                now.loaded = true;
                now.canLike = song->id > 0 && Account::signedIn();
                now.liked = now.canLike && Library::likes(song->id);
            }
            now.playing = Player::state() == Player::State::Playing || Player::state() == Player::State::Loading;
            return now;
        }

        void fill(THUMBBUTTON& button, UINT id, HICON icon, const char* tip, bool enabled) {
            button = {};
            button.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
            button.iId = id;
            button.hIcon = icon;
            button.dwFlags = enabled ? THBF_ENABLED : THBF_DISABLED;
            std::wstring wide = Text::widen(tip);
            lstrcpynW(button.szTip, wide.c_str(), ARRAYSIZE(button.szTip));
        }

        void build(const Snapshot& now, THUMBBUTTON* buttons) {
            fill(buttons[0], ID_PREVIOUS, iconOf(SvgIcon::Shape::Previous, false), "上一首", now.loaded);
            fill(buttons[1], ID_TOGGLE, iconOf(now.playing ? SvgIcon::Shape::Pause : SvgIcon::Shape::Play, false),
                 now.playing ? "暂停" : "播放", now.loaded);
            fill(buttons[2], ID_NEXT, iconOf(SvgIcon::Shape::Next, false), "下一首", now.loaded);
            fill(buttons[3], ID_LIKE, iconOf(SvgIcon::Shape::Heart, now.liked), now.liked ? "取消喜欢" : "喜欢",
                 now.canLike);
        }
    }

    void attach(HWND hwnd) {
        if (taskbar != nullptr || hwnd == nullptr) {
            return;
        }
        host = hwnd;
        iconSize = std::max(16, (int) GetSystemMetrics(SM_CXSMICON));
        comReady = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        ITaskbarList3* made = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&made))) &&
            made != nullptr && SUCCEEDED(made->HrInit())) {
            taskbar = made;
            return;
        }
        if (made != nullptr) {
            made->Release();
        }
        detach();
    }

    void detach() {
        setCover(nullptr);
        for (auto& [key, icon] : icons) {
            if (icon != nullptr) {
                DestroyIcon(icon);
            }
        }
        icons.clear();
        if (taskbar != nullptr) {
            taskbar->Release();
            taskbar = nullptr;
        }
        if (comReady) {
            CoUninitialize();
            comReady = false;
        }
        host = nullptr;
        added = false;
        sentValid = false;
    }

    void restart() {
        setCover(nullptr);
        added = false;
        sentValid = false;
    }

    void refresh() {
        if (taskbar == nullptr || host == nullptr) {
            return;
        }
        if (!IsWindowVisible(host)) {
            added = false;
            sentValid = false;
            return;
        }
        if (!MediaControls::artworkPending()) {
            setCover(MediaControls::artwork());
        }
        if (peekSent && sinceMs(peekAt) >= PEEK_REFRESH_MS) {
            invalidate();
        }
        if (sinceMs(themeAt) >= THEME_POLL_MS) {
            themeAt = Clock::now();
            dark = systemDark();
        }
        Snapshot now = snapshot();
        if (added && sentValid && now == sent) {
            return;
        }
        THUMBBUTTON buttons[BUTTON_COUNT];
        build(now, buttons);
        if (!added) {
            if (sinceMs(addAt) < ADD_RETRY_MS) {
                return;
            }
            addAt = Clock::now();
            if (FAILED(taskbar->ThumbBarAddButtons(host, BUTTON_COUNT, buttons))) {
                return;
            }
            added = true;
            sent = now;
            sentValid = true;
            return;
        }
        if (SUCCEEDED(taskbar->ThumbBarUpdateButtons(host, BUTTON_COUNT, buttons))) {
            sent = now;
            sentValid = true;
        } else {
            added = false;
        }
    }

    bool thumbnail(LPARAM size) {
        thumbnailLimit = std::min(HIWORD(size), LOWORD(size));
        return publishThumbnail();
    }

    void livePreview(int width, int height, bool framed, bool frameReady) {
        if (!host || !cover || width <= 0 || height <= 0) {
            return;
        }
        if (frameReady && wglGetCurrentContext()) {
            void* bits = nullptr;
            if (HBITMAP bitmap = createDib(width, height, &bits)) {
                glGetError();
                glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
                glPixelStorei(GL_PACK_ALIGNMENT, 4);
                glPixelStorei(GL_PACK_ROW_LENGTH, 0);
                glPixelStorei(GL_PACK_SKIP_ROWS, 0);
                glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
                glReadPixels(0, 0, width, height, GL_BGRA_EXT, GL_UNSIGNED_BYTE, bits);
                glPopClientAttrib();
                DWORD flags = framed ? DWM_SIT_DISPLAYFRAME : 0;
                bool sent = glGetError() == GL_NO_ERROR &&
                        SUCCEEDED(DwmSetIconicLivePreviewBitmap(host, bitmap, nullptr, flags));
                DeleteObject(bitmap);
                if (sent) {
                    peekSent = true;
                    peekAt = Clock::now();
                    return;
                }
            }
        }
        if (HBITMAP bitmap = coverBitmap(std::min(width, height))) {
            if (SUCCEEDED(DwmSetIconicLivePreviewBitmap(host, bitmap, nullptr, 0))) {
                peekSent = true;
                peekAt = Clock::now();
            }
            DeleteObject(bitmap);
        }
    }

    bool message(WPARAM wParam) {
        if (HIWORD(wParam) != THBN_CLICKED) {
            return false;
        }
        const MusicSearch::Song* song = Player::current();
        switch (LOWORD(wParam)) {
            case ID_PREVIOUS:
                if (song != nullptr) {
                    Player::previous();
                }
                break;
            case ID_TOGGLE:
                if (song != nullptr) {
                    Player::toggle();
                }
                break;
            case ID_NEXT:
                if (song != nullptr) {
                    Player::next();
                }
                break;
            case ID_LIKE:
                if (song != nullptr && song->id > 0 && Account::signedIn()) {
                    Library::like(song->id, !Library::likes(song->id), song->name);
                }
                break;
            default: return false;
        }
        return true;
    }
}

#endif
