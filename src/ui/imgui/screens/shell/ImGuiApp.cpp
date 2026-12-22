#include "ui/imgui/screens/shell/ImGuiApp.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricFonts.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "ui/imgui/screens/lyrics/LyricsExport.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/BorderlessWindow.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/LaunchActions.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MiniAnchor.h"
#include "ui/imgui/screens/shell/MusicDrop.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/shell/TaskbarControls.h"
#include "ui/imgui/screens/player/MiniBar.h"
#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/theme/ThemeCatalog.h"
#include "ui/imgui/screens/theme/ThemeEffects.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/screens/theme/ThemeImport.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "app/player/MediaControls.h"
#include "app/player/Player.h"
#include "app/music/Checkin.h"
#include "app/music/Together.h"
#include "app/system/AppInfo.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/LaunchArgs.h"
#include "app/system/Services.h"
#include "app/system/Text.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/menu/MenuItem.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiHttp.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiIme.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"

#include <GL/gl.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

    constexpr double BACKGROUND_FRAME_MS = 1000.0 / 30.0;
    constexpr double IDLE_FRAME_MS = 100.0;
    constexpr double INPUT_GRACE_MS = 600.0;
    constexpr double SIGHT_CHECK_MS = 250.0;
    constexpr UINT TRAY_MESSAGE = WM_APP + 71;
    constexpr UINT TRAY_ID = 1;
    constexpr UINT_PTR TRAY_TIMER = 0x7A01;
    constexpr UINT TRAY_POLL_MS = 50;
    constexpr double TRAY_RETRY_MS = 2000.0;
    constexpr UINT TRAY_SHOW = 1;
    constexpr UINT TRAY_TOGGLE = 2;
    constexpr UINT TRAY_PREVIOUS = 3;
    constexpr UINT TRAY_NEXT = 4;
    constexpr UINT TRAY_EXIT = 5;

    bool trayShown = false;

    NOTIFYICONDATAW trayEntry(HWND hwnd) {
        NOTIFYICONDATAW entry = {};
        entry.cbSize = sizeof(entry);
        entry.hWnd = hwnd;
        entry.uID = TRAY_ID;
        return entry;
    }

    void showTray(HWND hwnd, HICON icon) {
        NOTIFYICONDATAW entry = trayEntry(hwnd);
        entry.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        entry.uCallbackMessage = TRAY_MESSAGE;
        entry.hIcon = icon != nullptr ? icon : LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
        lstrcpynW(entry.szTip, Text::widen(AppInfo::NAME).c_str(), ARRAYSIZE(entry.szTip));
        trayShown = Shell_NotifyIconW(NIM_ADD, &entry) != FALSE;
    }

    void recolorTray(HWND hwnd, HICON icon) {
        if (!trayShown) {
            return;
        }
        NOTIFYICONDATAW entry = trayEntry(hwnd);
        entry.uFlags = NIF_ICON;
        entry.hIcon = icon;
        Shell_NotifyIconW(NIM_MODIFY, &entry);
    }

    void hideTray(HWND hwnd) {
        if (!trayShown) {
            return;
        }
        NOTIFYICONDATAW entry = trayEntry(hwnd);
        Shell_NotifyIconW(NIM_DELETE, &entry);
        trayShown = false;
    }

    HICON iconOf(int size) {
        std::vector<unsigned char> rgba = Logo::pixels(size);
        if (rgba.empty()) {
            return nullptr;
        }
        BITMAPV5HEADER header = {};
        header.bV5Size = sizeof(header);
        header.bV5Width = size;
        header.bV5Height = -size;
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
            return nullptr;
        }
        auto* out = (unsigned char*) bits;
        for (size_t i = 0; i < rgba.size(); i += 4) {
            out[i] = rgba[i + 2];
            out[i + 1] = rgba[i + 1];
            out[i + 2] = rgba[i];
            out[i + 3] = rgba[i + 3];
        }
        std::vector<unsigned char> zeros((size_t) ((size + 15) / 16) * 2 * size, 0);
        HBITMAP mask = CreateBitmap(size, size, 1, 1, zeros.data());
        ICONINFO info = {TRUE, 0, 0, mask, color};
        HICON icon = CreateIconIndirect(&info);
        DeleteObject(color);
        DeleteObject(mask);
        return icon;
    }

    struct WindowIcons {
        uint32_t accent = 0;
        HICON big = nullptr;
        HICON compact = nullptr;

        void follow(BorderlessWindow& window) {
            uint32_t current = UiTheme::accent() | 0xFF000000u;
            if (current == accent || (accent != 0 && NewUi::mouseDown)) {
                return;
            }
            accent = current;
            HICON nextBig = iconOf(GetSystemMetrics(SM_CXICON));
            HICON nextCompact = iconOf(GetSystemMetrics(SM_CXSMICON));
            if (nextBig == nullptr || nextCompact == nullptr) {
                destroy(nextBig);
                destroy(nextCompact);
                return;
            }
            window.setIcons(nextBig, nextCompact);
            recolorTray(window.hwnd, nextCompact);
            release();
            big = nextBig;
            compact = nextCompact;
        }

        void release() {
            destroy(big);
            destroy(compact);
            big = nullptr;
            compact = nullptr;
        }

        static void destroy(HICON icon) {
            if (icon != nullptr) {
                DestroyIcon(icon);
            }
        }
    };

    void reveal(HWND hwnd) {
        if (!IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_SHOW);
        }
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        SetForegroundWindow(hwnd);
    }

    UINT trayMenu(HWND hwnd) {
        HMENU menu = CreatePopupMenu();
        if (menu == nullptr) {
            return 0;
        }
        bool loaded = Player::current() != nullptr;
        bool playing = Player::state() == Player::State::Playing || Player::state() == Player::State::Loading;
        UINT songItem = MF_STRING | (loaded ? MF_ENABLED : MF_GRAYED);
        AppendMenuW(menu, MF_STRING, TRAY_SHOW, Text::widen("显示主窗口").c_str());
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, songItem, TRAY_TOGGLE, Text::widen(playing ? "暂停" : "播放").c_str());
        AppendMenuW(menu, songItem, TRAY_PREVIOUS, Text::widen("上一首").c_str());
        AppendMenuW(menu, songItem, TRAY_NEXT, Text::widen("下一首").c_str());
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, TRAY_EXIT, Text::widen("退出").c_str());
        POINT at = {};
        GetCursorPos(&at);
        SetForegroundWindow(hwnd);
        SetTimer(hwnd, TRAY_TIMER, TRAY_POLL_MS, nullptr);
        UINT chosen = (UINT) TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, at.x, at.y, 0, hwnd,
                                            nullptr);
        KillTimer(hwnd, TRAY_TIMER);
        PostMessageW(hwnd, WM_NULL, 0, 0);
        DestroyMenu(menu);
        return chosen;
    }

    void syncNativeMenuTheme(bool dark) {
        using SetPreferredAppModeFn = int(WINAPI*)(int);
        using FlushMenuThemesFn = void(WINAPI*)();
        static HMODULE uxtheme = []() -> HMODULE {
            HMODULE mod = GetModuleHandleW(L"uxtheme.dll");
            return mod != nullptr ? mod : LoadLibraryW(L"uxtheme.dll");
        }();
        static auto setPreferredAppMode = uxtheme != nullptr
                ? reinterpret_cast<SetPreferredAppModeFn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)))
                : nullptr;
        static auto flushMenuThemes = uxtheme != nullptr
                ? reinterpret_cast<FlushMenuThemesFn>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)))
                : nullptr;
        if (setPreferredAppMode != nullptr) {
            setPreferredAppMode(dark ? 2 : 3);
        }
        if (flushMenuThemes != nullptr) {
            flushMenuThemes();
        }
    }

    std::string escapeMenuText(const std::string& text) {
        std::string out;
        out.reserve(text.size());
        for (char ch : text) {
            if (ch == '&') {
                out += "&&";
            } else {
                out += ch;
            }
        }
        return out;
    }

    void populateMenu(HMENU menu, const MenuItems& items, std::vector<std::shared_ptr<MenuItem>>& actions) {
        for (const std::shared_ptr<MenuItem>& item : items) {
            if (item == nullptr) {
                continue;
            }
            if (item->itemSeparator()) {
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                continue;
            }
            std::wstring label = Text::widen(escapeMenuText(item->itemText()));
            UINT state = item->itemEnabled() ? MF_ENABLED : MF_GRAYED;
            std::vector<std::shared_ptr<MenuItem>> children = item->itemChildren();
            if (!children.empty()) {
                HMENU sub = CreatePopupMenu();
                if (sub != nullptr) {
                    populateMenu(sub, children, actions);
                    AppendMenuW(menu, MF_POPUP | state, (UINT_PTR) sub, label.c_str());
                }
                continue;
            }
            actions.push_back(item);
            UINT id = (UINT) actions.size();
            AppendMenuW(menu, MF_STRING | state, id, label.c_str());
        }
    }

    void runNativeMenu(HWND hwnd, const std::function<MenuItems()>& builder, bool dark) {
        if (!builder) {
            return;
        }
        POINT at = {};
        GetCursorPos(&at);
        while (true) {
            MenuItems items = builder();
            if (items.empty()) {
                ActionMenuItem::resetConfirmation();
                break;
            }
            HMENU menu = CreatePopupMenu();
            if (menu == nullptr) {
                ActionMenuItem::resetConfirmation();
                break;
            }
            syncNativeMenuTheme(dark);
            std::vector<std::shared_ptr<MenuItem>> actions;
            populateMenu(menu, items, actions);
            if (actions.empty()) {
                DestroyMenu(menu);
                ActionMenuItem::resetConfirmation();
                break;
            }
            SetForegroundWindow(hwnd);
            SetTimer(hwnd, TRAY_TIMER, TRAY_POLL_MS, nullptr);
            UINT chosen = (UINT) TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTBUTTON, at.x, at.y, 0, hwnd,
                                                nullptr);
            KillTimer(hwnd, TRAY_TIMER);
            PostMessageW(hwnd, WM_NULL, 0, 0);
            DestroyMenu(menu);
            if (chosen == 0 || chosen > actions.size()) {
                ActionMenuItem::resetConfirmation();
                break;
            }
            std::shared_ptr<MenuItem> picked = actions[chosen - 1];
            auto* actionItem = dynamic_cast<ActionMenuItem*>(picked.get());
            bool needsConfirm = actionItem != nullptr && actionItem->confirm && !actionItem->armed();
            picked->itemRun();
            if (needsConfirm && actionItem->armed()) {
                continue;
            }
            ActionMenuItem::resetConfirmation();
            break;
        }
    }

    bool cloaked(HWND hwnd) {
        DWORD value = 0;
        return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &value, sizeof(value))) && value != 0;
    }

    bool frameOf(HWND hwnd, RECT& rect) {
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) {
            return true;
        }
        return GetWindowRect(hwnd, &rect) != FALSE;
    }

    BOOL CALLBACK addMonitor(HMONITOR, HDC, LPRECT bounds, LPARAM data) {
        HRGN screens = reinterpret_cast<HRGN>(data);
        HRGN one = CreateRectRgnIndirect(bounds);
        CombineRgn(screens, screens, one, RGN_OR);
        DeleteObject(one);
        return TRUE;
    }

    bool covered(HWND hwnd) {
        RECT own;
        if (!frameOf(hwnd, own)) {
            return false;
        }
        HRGN left = CreateRectRgnIndirect(&own);
        HRGN screens = CreateRectRgn(0, 0, 0, 0);
        EnumDisplayMonitors(nullptr, nullptr, addMonitor, reinterpret_cast<LPARAM>(screens));
        int result = CombineRgn(left, left, screens, RGN_AND);
        DeleteObject(screens);
        for (HWND above = GetWindow(hwnd, GW_HWNDPREV); above != nullptr && result != NULLREGION;
             above = GetWindow(above, GW_HWNDPREV)) {
            if (!IsWindowVisible(above) || IsIconic(above) || cloaked(above)) {
                continue;
            }
            LONG_PTR style = GetWindowLongPtrW(above, GWL_EXSTYLE);
            if ((style & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) != 0) {
                continue;
            }
            RECT rect;
            if (!frameOf(above, rect)) {
                continue;
            }
            HRGN cut = CreateRectRgnIndirect(&rect);
            result = CombineRgn(left, left, cut, RGN_DIFF);
            DeleteObject(cut);
        }
        DeleteObject(left);
        return result == NULLREGION;
    }

    bool inSight(HWND hwnd) {
        return IsWindowVisible(hwnd) != FALSE && !cloaked(hwnd) && !covered(hwnd);
    }

    bool foreground() {
        HWND active = GetForegroundWindow();
        DWORD process = 0;
        GetWindowThreadProcessId(active, &process);
        return active != nullptr && process == GetCurrentProcessId();
    }

    double sinceMs(std::chrono::steady_clock::time_point started) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    }

    bool pageAnimating() {
        return UiState::animating() || Notifications::active();
    }

    bool needsLyricsFrame() {
        return DesktopLyrics::busy() || LyricsExport::running();
    }

    void idleUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - sinceMs(started);
        if (wait >= 1.0) {
            MsgWaitForMultipleObjectsEx(0, nullptr, (DWORD) wait,
                                        QS_INPUT | QS_POSTMESSAGE | QS_SENDMESSAGE | QS_HOTKEY, MWMO_INPUTAVAILABLE);
        }
    }

    void sleepUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - sinceMs(started);
        if (wait < 0.5) {
            return;
        }
        static HANDLE timer =
                CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (timer != nullptr) {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG) (wait * 10000.0);
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
                WaitForSingleObject(timer, (DWORD) wait + 5);
                return;
            }
        }
        Sleep((DWORD) wait);
    }

    void holdUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        if (sinceMs(started) < frameMs * 0.75) {
            sleepUntil(started, frameMs - 0.3);
        }
    }

    double refreshMs(HWND hwnd) {
        HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        DEVMODEW mode = {};
        mode.dmSize = sizeof(mode);
        if (GetMonitorInfoW(monitor, &info) && EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
            mode.dmDisplayFrequency > 1) {
            return 1000.0 / mode.dmDisplayFrequency;
        }
        return 1000.0 / 60.0;
    }

    void releaseMemory() {
        HANDLE heaps[64];
        DWORD count = std::min<DWORD>(GetProcessHeaps(64, heaps), 64);
        for (DWORD i = 0; i < count; i++) {
            HeapCompact(heaps[i], 0);
        }
        SetProcessWorkingSetSizeEx(GetCurrentProcess(), (SIZE_T) -1, (SIZE_T) -1, 0);
    }

    void beginPlatformFrame(bool& lyricsCursor) {
        ImGui_ImplOpenGL3_NewFrame();
        lyricsCursor = lyricsCursor || DesktopLyrics::claimCursor();
        if (!lyricsCursor) {
            ImGui_ImplWin32_NewFrame();
            return;
        }
        ImGuiIO& io = ImGui::GetIO();
        ImGuiConfigFlags flags = io.ConfigFlags;
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        ImGui_ImplWin32_NewFrame();
        io.ConfigFlags = flags;
    }

    bool routeLyricsPointer(bool previous) {
        bool claimed = DesktopLyrics::claimCursor();
        if (previous || claimed) {
            ImGuiIO& io = ImGui::GetIO();
            io.MousePos = ImVec2(-FLT_MAX, -FLT_MAX);
            io.MouseDelta = ImVec2(0.0f, 0.0f);
        }
        return claimed;
    }

    bool restoreMainPointer(HWND hwnd) {
        POINT cursor;
        HWND capture = GetCapture();
        if (!GetCursorPos(&cursor) || (capture ? capture : WindowFromPoint(cursor)) != hwnd) {
            return false;
        }
        LRESULT hit = capture ? HTCLIENT : SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(cursor.x, cursor.y));
        if (hit != HTCLIENT) {
            SendMessageW(hwnd, WM_SETCURSOR, (WPARAM) hwnd, MAKELPARAM(hit, WM_MOUSEMOVE));
            return false;
        }
        if (!ScreenToClient(hwnd, &cursor)) {
            return false;
        }
        ImGuiIO& io = ImGui::GetIO();
        io.MousePos = ImVec2((float) cursor.x, (float) cursor.y);
        return !(io.ConfigFlags & ImGuiConfigFlags_NoMouseCursorChange);
    }

    void restoreMainCursor() {
        auto id = IDC_ARROW;
        switch (ImGui::GetMouseCursor()) {
            case ImGuiMouseCursor_Hand: id = IDC_HAND; break;
            case ImGuiMouseCursor_TextInput: id = IDC_IBEAM; break;
            case ImGuiMouseCursor_ResizeEW: id = IDC_SIZEWE; break;
            case ImGuiMouseCursor_ResizeNS: id = IDC_SIZENS; break;
            case ImGuiMouseCursor_ResizeNESW: id = IDC_SIZENESW; break;
            case ImGuiMouseCursor_ResizeNWSE: id = IDC_SIZENWSE; break;
            default: break;
        }
        HCURSOR shape = LoadCursor(nullptr, id);
        if (GetCursor() != shape) {
            SetCursor(shape);
        }
    }

    bool interacted() {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f ||
            io.InputQueueCharacters.Size > 0) {
            return true;
        }
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; key++) {
            if (ImGui::IsKeyDown((ImGuiKey) key)) {
                return true;
            }
        }
        return false;
    }

    int pixels(float layout, float scale) {
        return (int) (layout * scale + 0.5f);
    }

    float storedSize(const char* key, float fallback) {
        const nlohmann::json& doc = Config::data();
        if (auto it = doc.find(key); it != doc.end() && it->is_number()) {
            float size = it->get<float>();
            if (std::isfinite(size)) return std::max(fallback, size);
        }
        return fallback;
    }

    bool storeWindow(const BorderlessWindow& window, float scale) {
        WINDOWPLACEMENT placement = {sizeof(placement)};
        if (!GetWindowPlacement(window.hwnd, &placement)) {
            return false;
        }
        const RECT& normal = placement.rcNormalPosition;
        SIZE extra = window.frameSize();
        float w = std::round(std::max(MainWindow::MIN_WIDTH, (normal.right - normal.left - extra.cx) / scale));
        float h = std::round(std::max(MainWindow::MIN_HEIGHT, (normal.bottom - normal.top - extra.cy) / scale));
        bool maximized =
                IsZoomed(window.hwnd) || (IsIconic(window.hwnd) && (placement.flags & WPF_RESTORETOMAXIMIZED) != 0);
        nlohmann::json& doc = Config::data();
        auto matches = [&](const char* key, const auto& value) {
            auto found = doc.find(key);
            return found != doc.end() && *found == value;
        };
        if (matches("windowWidth", w) && matches("windowHeight", h) && matches("windowMaximized", maximized)) {
            return false;
        }
        doc["windowWidth"] = w;
        doc["windowHeight"] = h;
        doc["windowMaximized"] = maximized;
        return true;
    }
}

namespace ImGuiApp {

    int run() {
        const LaunchArgs::Options& launch = LaunchArgs::current();
        UiHttp::setProxyOverride(launch.proxyMode == LaunchArgs::ProxyMode::Direct, launch.proxyUrl);
        SetProcessDPIAware();
        HDC screen = GetDC(nullptr);
        float dpiScale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0f;
        ReleaseDC(nullptr, screen);

        float scale = dpiScale * Appearance::zoomFactor(false);
        BorderlessWindow window;
        window.resizable = true;
        window.framed = Appearance::systemFrameRunning();
        window.isDragArea = [&scale](int x, int y) { return MainWindow::isDragArea(x / scale, y / scale); };
        bool remember = Appearance::rememberWindow();
        float startW = std::min(remember ? storedSize("windowWidth", MainWindow::MIN_WIDTH) : MainWindow::MIN_WIDTH,
                                std::max(MainWindow::MIN_WIDTH, GetSystemMetrics(SM_CXVIRTUALSCREEN) / scale));
        float startH = std::min(remember ? storedSize("windowHeight", MainWindow::MIN_HEIGHT) : MainWindow::MIN_HEIGHT,
                                std::max(MainWindow::MIN_HEIGHT, GetSystemMetrics(SM_CYVIRTUALSCREEN) / scale));
        bool startMaximized = remember && Json::boolean(Config::data(), "windowMaximized");
        std::string windowTitle;
        Appearance::updateWindowTitle(windowTitle);
        if (!window.create(Text::widen(windowTitle), pixels(startW, scale), pixels(startH, scale))) {
            return 1;
        }
        window.setVsync(true);
        window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        ImGui_ImplWin32_InitForOpenGL(window.hwnd);
        ImGui_ImplOpenGL3_Init("#version 130");
        UiGL::load();
        UiFont::init();
        Appearance::load();
        ThemeShaders::startup();
        MainWindow::init();
        std::function<MenuItems()> pendingNativeMenu;
        NewUi::hooks.openMenu = [&](const std::string&, std::function<MenuItems()> items, float, float) {
            if (!MiniPlayer::active()) {
                return false;
            }
            pendingNativeMenu = std::move(items);
            return true;
        };
        Services::start();
        window.imguiContext = ImGui::GetCurrentContext();
        DesktopLyrics::setHost(window.hwnd);
        Hotkeys::setHost(window.hwnd);
        MediaControls::start(window.hwnd);
        TaskbarControls::attach(window.hwnd);
        LaunchActions::apply();
        bool shown = false;
        bool trayForced = launch.startInTray;
        bool startMinimized = launch.startMinimized;
        bool windowLight = false;
        auto lastInput = std::chrono::steady_clock::now();
        auto lastCompact = std::chrono::steady_clock::now();
        bool released = false;
        double frameMs = refreshMs(window.hwnd);
        int framesSinceRefresh = 0;
        bool sighted = true;
        auto lastSight = std::chrono::steady_clock::now();
        WindowIcons icons;
        icons.follow(window);
        UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        auto lastTray = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        auto stowed = [&]() { return trayShown && Appearance::closeToTray(); };
        auto stow = [&]() {
            if (Appearance::rememberWindow() && IsWindowVisible(window.hwnd) && !MiniPlayer::active() &&
                storeWindow(window, scale)) {
                Config::save();
            }
            ShowWindow(window.hwnd, SW_HIDE);
        };
        bool livePreviewRequested = false;
        auto sendLivePreview = [&](bool frameReady) {
            if (livePreviewRequested) {
                livePreviewRequested = false;
                TaskbarControls::livePreview(window.width, window.height, window.framed, frameReady);
            }
        };
        MusicDrop::attach(window.hwnd);
        window.onMessage = [&](UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result) {
            if (msg == WM_DROPFILES) {
                MusicDrop::dropFiles(reinterpret_cast<HDROP>(wParam));
                result = 0;
                return true;
            }
            if (msg == TRAY_MESSAGE) {
                UINT event = LOWORD(lParam);
                if (event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK) {
                    reveal(window.hwnd);
                } else if (event == WM_RBUTTONUP) {
                    switch (trayMenu(window.hwnd)) {
                        case TRAY_SHOW: reveal(window.hwnd); break;
                        case TRAY_TOGGLE: Player::toggle(); break;
                        case TRAY_PREVIOUS: Player::previous(); break;
                        case TRAY_NEXT: Player::next(); break;
                        case TRAY_EXIT: window.close(); break;
                        default: break;
                    }
                }
                result = 0;
                return true;
            }
            if (msg == WM_HOTKEY) {
                Hotkeys::message((int) wParam);
                result = 0;
                return true;
            }
            if (msg == WM_TIMER && wParam == TRAY_TIMER) {
                Hotkeys::poll();
                Services::poll();
                result = 0;
                return true;
            }
            if (msg == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_CLOSE && stowed()) {
                stow();
                result = 0;
                return true;
            }
            if (taskbarCreated != 0 && msg == taskbarCreated) {
                trayShown = false;
                TaskbarControls::restart();
            }
            if (msg == WM_DWMSENDICONICTHUMBNAIL && TaskbarControls::thumbnail(lParam)) {
                result = 0;
                return true;
            }
            if (msg == WM_DWMSENDICONICLIVEPREVIEWBITMAP) {
                // Capture a complete frame without re-entering ImGui from the window procedure.
                livePreviewRequested = true;
                result = 0;
                return true;
            }
            if (msg == WM_NCLBUTTONDBLCLK && wParam == HTCAPTION && MiniPlayer::active()) {
                POINT pt = {(short) LOWORD(lParam), (short) HIWORD(lParam)};
                ScreenToClient(window.hwnd, &pt);
                if (MiniPlayer::doubleClick(pt.x / scale, pt.y / scale)) {
                    result = 0;
                    return true;
                }
            }
            if (msg == WM_COMMAND && TaskbarControls::message(wParam)) {
                result = 0;
                return true;
            }
            return false;
        };

        bool miniShown = false;
        MiniAnchor miniAnchor;
        MiniPlayer::setWindowFollows(true);
        bool fullFramed = false;
        WINDOWPLACEMENT fullPlacement = {sizeof(fullPlacement)};
        auto setTaskbarHidden = [&](bool hide) {
            bool wasHidden = window.skipTaskbar();
            window.setSkipTaskbar(hide);
            if (window.skipTaskbar() != wasHidden) {
                TaskbarControls::restart();
            }
        };
        auto refreshTaskbar = [&]() {
            if (!window.skipTaskbar()) {
                TaskbarControls::refresh();
            }
        };
        auto miniSpot = [&](int x, int w, int h, bool up) {
            MONITORINFO monitor = {sizeof(monitor)};
            POINT inside = {x + w / 2, miniAnchor.inside(up)};
            GetMonitorInfoW(MonitorFromPoint(inside, MONITOR_DEFAULTTONEAREST), &monitor);
            const RECT& area = monitor.rcWork;
            POINT at;
            at.x = std::clamp(x, (int) area.left, std::max((int) area.left, (int) area.right - w));
            at.y = std::clamp(miniAnchor.place(h, up), (int) area.top, std::max((int) area.top, (int) area.bottom - h));
            return at;
        };
        auto applyMini = [&]() {
            float miniScale = dpiScale * Appearance::zoomFactor(true);
            int miniW = pixels(MiniPlayer::width(), miniScale);
            int miniH = pixels(MiniPlayer::height(), miniScale);
            int restingH = pixels(MiniPlayer::restingHeight(), miniScale);
            bool up = MiniPlayer::growsUp();
            RECT bounds = {};
            GetWindowRect(window.hwnd, &bounds);
            if (miniShown) {
                miniAnchor.follow(bounds.left, bounds.top, bounds.bottom - bounds.top, up);
            }
            if (MiniPlayer::active()) {
                if (miniShown && MiniPlayer::moving()) {
                    return;
                }
                int x = bounds.left;
                if (!miniShown) {
                    miniShown = true;
                    MusicDrop::setEnabled(false);
                    if (Appearance::rememberWindow() && IsWindowVisible(window.hwnd) && storeWindow(window, scale)) {
                        Config::save();
                    }
                    fullPlacement.length = sizeof(fullPlacement);
                    GetWindowPlacement(window.hwnd, &fullPlacement);
                    fullFramed = window.framed;
                    scale = miniScale;
                    if (IsZoomed(window.hwnd) || IsIconic(window.hwnd)) {
                        ShowWindow(window.hwnd, SW_RESTORE);
                    }
                    window.resizable = false;
                    window.setFramed(false);
                    MONITORINFO monitor = {sizeof(monitor)};
                    GetMonitorInfoW(MonitorFromWindow(window.hwnd, MONITOR_DEFAULTTONEAREST), &monitor);
                    const nlohmann::json& doc = Config::data();
                    int margin = pixels(24.0f, miniScale);
                    x = Json::integer(doc, "miniX", monitor.rcWork.right - miniW - margin);
                    int barH = pixels(MiniBar::restingHeight(), miniScale);
                    int fallback = Json::integer(doc, "miniY", monitor.rcWork.bottom - margin - barH) + barH;
                    int bottom = Json::integer(doc, "miniBottom", fallback);
                    miniAnchor.start(up ? bottom : bottom - restingH);
                }
                POINT at = miniSpot(x, miniW, miniH, up);
                setTaskbarHidden(MiniPlayer::hideFromTaskbar());
                window.setMinimumSize(miniW, miniH);
                window.place(at.x, at.y, miniW, miniH);
                miniAnchor.settle(at.x, at.y);
                SetWindowPos(window.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                return;
            }
            if (!miniShown) {
                return;
            }
            miniShown = false;
            MusicDrop::setEnabled(true);
            Config::data()["miniX"] = (int) bounds.left;
            Config::data()["miniBottom"] = miniAnchor.bottom(restingH, up);
            Config::save();
            scale = dpiScale * Appearance::zoomFactor(false);
            SetWindowPos(window.hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            setTaskbarHidden(false);
            window.resizable = true;
            window.setFramed(fullFramed);
            window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
            fullPlacement.length = sizeof(fullPlacement);
            if (fullPlacement.showCmd != SW_SHOWMAXIMIZED) {
                fullPlacement.showCmd = SW_SHOWNORMAL;
            }
            SetWindowPlacement(window.hwnd, &fullPlacement);
        };

        auto glideMini = [&]() {
            bool visible = IsWindowVisible(window.hwnd) && !window.minimized();
            bool moving = miniShown && visible && MiniPlayer::active() && MiniPlayer::moving();
            if (!moving && !window.gliding()) {
                return false;
            }
            if (visible && MiniPlayer::active()) {
                bool up = MiniPlayer::growsUp();
                RECT bounds = {};
                GetWindowRect(window.hwnd, &bounds);
                if (!window.gliding()) {
                    miniAnchor.follow(bounds.left, bounds.top, bounds.bottom - bounds.top, up);
                }
                int w = pixels(MiniPlayer::width(), scale);
                int h = pixels(MiniPlayer::shownHeight(), scale);
                POINT at = miniSpot(bounds.left, w, h, up);
                window.glide(at.x, at.y, w, h);
                miniAnchor.settle(at.x, at.y);
            }
            if (moving) {
                DwmFlush();
                return true;
            }
            window.land();
            if (visible && MiniPlayer::takeChange()) {
                applyMini();
            }
            return true;
        };

        auto minimizeWindow = [&]() {
            if (window.skipTaskbar()) {
                setTaskbarHidden(false);
                MiniPlayer::refresh();
            }
            window.minimize();
        };

        bool lyricsCursor = false;
        auto frame = [&]() {
            ThemeRuntime::commit();
            LyricFonts::sync();
            ThemeFonts::sync();
            ThemeSounds::sync();
            window.setCornerRadius((int) std::lround(ThemeStyle::current().windowRadius));
            float next = dpiScale * Appearance::zoomFactor(miniShown);
            if (!window.preparingResize() && next != scale) {
                float layoutW = window.width / scale;
                float layoutH = window.height / scale;
                scale = next;
                if (MiniPlayer::active()) {
                    MiniPlayer::refresh();
                } else {
                    window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
                }
                if (!MiniPlayer::active() && !window.maximized()) {
                    window.resize(pixels(std::max(MainWindow::MIN_WIDTH, layoutW), scale),
                                  pixels(std::max(MainWindow::MIN_HEIGHT, layoutH), scale));
                }
            }
            MainWindow::setSize(window.width / scale, window.height / scale, window.maximized(),
                                window.sizing() && !window.gliding());

            beginPlatformFrame(lyricsCursor);
            if (window.preparingResize()) {
                ImGui::GetIO().DisplaySize = ImVec2((float) window.width, (float) window.height);
            }
            ImGui::NewFrame();
            UiState::beginFrame();
            if (interacted() || MusicDrop::active()) {
                lastInput = std::chrono::steady_clock::now();
            }
            Services::poll();
            ThemeAssets::poll();
            Background::poll();
            ThemeImport::poll();
            ThemeCatalog::poll();
            Checkin::poll();
            Covers::poll();
            ThemeShaders::frame();
            ThemeEffects::frame();
            DesktopLyrics::frame(dpiScale);
            bool claimed = routeLyricsPointer(lyricsCursor);
            bool restoreCursor = lyricsCursor && !claimed && restoreMainPointer(window.hwnd);
            lyricsCursor = claimed;
            LyricsExport::frame(false);
            UiRender::uiScale = scale / (float) UiRender::guiScale();
            UiRender::begin(ImGui::GetForegroundDrawList());
            NewUi::render(MainWindow::draw);
            if (restoreCursor) {
                restoreMainCursor();
            }
            Page::forgetHidden();
            MusicDrop::draw(window.framed || MainWindow::maximized() ? 0.0f : window.cornerRadius() / scale);
            UiRender::end();
            if (NewUi::caretFrame == NewUi::frameCounter) {
                window.setTextArea(NewUi::caretScreenX, NewUi::caretScreenY, NewUi::caretScreenH, UiIme::wanted());
            } else {
                window.clearTextArea();
            }

            ImGui::Render();
            glViewport(0, 0, window.width, window.height);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            sendLivePreview(true);
            window.swap();
            if (window.preparingResize()) {
                return;
            }
            icons.follow(window);
            if (!shown) {
                shown = true;
                if (startMinimized) {
                    window.showMinimized();
                } else {
                    window.show(startMaximized && !MiniPlayer::active());
                }
            }
            refreshTaskbar();
            if (UiTheme::isLight() != windowLight) {
                windowLight = UiTheme::isLight();
                window.setDarkMode(!windowLight);
            }
            if (MainWindow::minimizeRequested) {
                MainWindow::minimizeRequested = false;
                minimizeWindow();
            }
            if (MainWindow::maximizeRequested) {
                MainWindow::maximizeRequested = false;
                window.toggleMaximize();
            }
            if (MainWindow::closeRequested) {
                MainWindow::closeRequested = false;
                if (stowed()) {
                    stow();
                } else {
                    window.close();
                }
            }
            if (!MiniPlayer::active()) {
                pendingNativeMenu = nullptr;
            }
            if (pendingNativeMenu && !ImGui::GetIO().MouseDown[ImGuiMouseButton_Right]) {
                auto builder = std::move(pendingNativeMenu);
                pendingNativeMenu = nullptr;
                runNativeMenu(window.hwnd, builder, !UiTheme::isLight());
                ImGuiIO& io = ImGui::GetIO();
                io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
                io.AddMouseButtonEvent(ImGuiMouseButton_Right, false);
                io.AddMouseButtonEvent(ImGuiMouseButton_Middle, false);
                NewUi::mouseDown = false;
                NewUi::pendingClick = false;
                NewUi::pendingRelease = false;
                NewUi::rightClick = false;
                NewUi::middleClick = false;
            }
            if (!window.minimized() && MiniPlayer::takeChange()) {
                applyMini();
            }
            if (Appearance::rememberWindow() && IsWindowVisible(window.hwnd) && !window.sizing() &&
                !MiniPlayer::active() && storeWindow(window, scale)) {
                Config::save();
            }
        };
        HMONITOR modalMonitor = nullptr;
        window.onModalFrame = [&]() {
            HMONITOR monitor = MonitorFromWindow(window.hwnd, MONITOR_DEFAULTTONEAREST);
            if (monitor != modalMonitor) {
                modalMonitor = monitor;
                frameMs = refreshMs(window.hwnd);
            }
            Hotkeys::poll();
            frame();
            double themeMs = ThemeRuntime::frameInterval(foreground(), true, frameMs);
            if (pageAnimating() || needsLyricsFrame()) {
                return frameMs;
            }
            return themeMs > 0.0 ? themeMs : IDLE_FRAME_MS;
        };
        window.onClose = [&]() {
            if (Appearance::rememberWindow() && IsWindowVisible(window.hwnd) && !MiniPlayer::active()) {
                storeWindow(window, scale);
            }
            hideTray(window.hwnd);
            Hotkeys::setHost(nullptr);
            MediaControls::stop();
            MusicDrop::detach();
            DestroyWindow(window.hwnd);
        };

        auto lightFrame = [&]() {
            bool previous = lyricsCursor;
            ImGuiMouseCursor cursor = ImGui::GetMouseCursor();
            beginPlatformFrame(lyricsCursor);
            ImGui::NewFrame();
            Services::poll();
            DesktopLyrics::frame(dpiScale);
            bool claimed = routeLyricsPointer(lyricsCursor);
            if (!claimed && !lyricsCursor) {
                ImGui::SetMouseCursor(cursor);
            }
            LyricsExport::frame(true);
            ImGui::EndFrame();
            return previous != lyricsCursor || claimed != lyricsCursor;
        };
        auto nextMain = std::chrono::steady_clock::now();
        auto lastOverlay = std::chrono::steady_clock::now();

        if (launch.startMini) {
            MiniPlayer::enter();
            applyMini();
            MiniPlayer::takeChange();
        }
        if (trayForced) {
            showTray(window.hwnd, icons.compact);
            if (trayShown) {
                shown = true;
            } else {
                trayForced = false;
                startMinimized = true;
            }
        }

        while (window.pumpMessages()) {
            if (Appearance::updateWindowTitle(windowTitle)) {
                window.setTitle(Text::widen(windowTitle));
            }
            auto started = std::chrono::steady_clock::now();
            Hotkeys::poll();
            if (Hotkeys::takeWindowRequest()) {
                bool front =
                        IsWindowVisible(window.hwnd) && !window.minimized() && GetForegroundWindow() == window.hwnd;
                if (!front) {
                    reveal(window.hwnd);
                } else if (stowed()) {
                    stow();
                } else {
                    minimizeWindow();
                }
            }
            if (trayForced && IsWindowVisible(window.hwnd)) {
                trayForced = false;
            }
            bool wantTray = Appearance::closeToTray() || trayForced;
            if (wantTray != trayShown) {
                if (trayShown) {
                    hideTray(window.hwnd);
                    if (!IsWindowVisible(window.hwnd)) {
                        reveal(window.hwnd);
                    }
                } else if (sinceMs(lastTray) >= TRAY_RETRY_MS) {
                    lastTray = started;
                    showTray(window.hwnd, icons.compact);
                }
            }
            if (glideMini()) {
                nextMain = std::chrono::steady_clock::now();
                continue;
            }
            if (window.minimized() || (shown && !IsWindowVisible(window.hwnd))) {
                if (!released) {
                    released = true;
                    releaseMemory();
                }
                refreshTaskbar();
                if (livePreviewRequested) {
                    // The minimized drawable is empty. Render once at the last non-minimized client size.
                    window.renderOffscreen();
                    sendLivePreview(false);
                }
                bool exporting = LyricsExport::running();
                if (exporting ||
                    (DesktopLyrics::enabled() && (DesktopLyrics::busy() || sinceMs(lastOverlay) >= IDLE_FRAME_MS))) {
                    lastOverlay = started;
                    lightFrame();
                    if (exporting || DesktopLyrics::busy()) {
                        holdUntil(started, frameMs);
                        continue;
                    }
                } else {
                    Services::poll();
                }
                Sleep(10);
                continue;
            }
            bool waiting = GImGui != nullptr && GImGui->InputEventsQueue.Size > 0;
            if (!livePreviewRequested && !waiting && started < nextMain && needsLyricsFrame()) {
                if (!lightFrame()) {
                    holdUntil(started, frameMs);
                    continue;
                }
            }
            frame();
            if (sinceMs(lastInput) > 20000.0 && sinceMs(lastCompact) > 180000.0) {
                lastCompact = std::chrono::steady_clock::now();
                UiFont::compact();
            }
            if (foreground()) {
                released = false;
            } else if (!released && sinceMs(lastInput) > 30000.0) {
                released = true;
                releaseMemory();
            }
            if (++framesSinceRefresh >= 120) {
                framesSinceRefresh = 0;
                frameMs = refreshMs(window.hwnd);
                modalMonitor = nullptr;
            }
            bool focused = foreground();
            if (focused) {
                sighted = true;
            } else if (sinceMs(lastSight) >= SIGHT_CHECK_MS) {
                lastSight = std::chrono::steady_clock::now();
                sighted = inSight(window.hwnd);
            }
            bool lively = pageAnimating() || sinceMs(lastInput) < INPUT_GRACE_MS;
            bool watched = UiState::live() && sighted;
            double themeMs = ThemeRuntime::frameInterval(focused, sighted, frameMs);
            bool full = MusicDrop::active() || watched || (lively && focused);
            double mainGap = full ? 0.0 : themeMs > 0.0 ? themeMs : lively ? BACKGROUND_FRAME_MS : IDLE_FRAME_MS;
            nextMain = started +
                    std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                               std::chrono::duration<double, std::milli>(mainGap));
            if (full || needsLyricsFrame()) {
                holdUntil(started, frameMs);
            } else if (themeMs > 0.0) {
                sleepUntil(started, themeMs);
            } else {
                sleepUntil(started, BACKGROUND_FRAME_MS);
                if (!lively) {
                    idleUntil(started, IDLE_FRAME_MS);
                }
            }
        }

        NewUi::hooks.openMenu = nullptr;
        window.onModalFrame = nullptr;
        window.onClose = nullptr;
        MusicDrop::detach();
        window.onMessage = nullptr;
        Config::save();

        LyricsExport::shutdown();
        DesktopLyrics::shutdown();
        UiImages::shutdown();
        Covers::shutdown();
        Logo::shutdown();
        SvgIcon::shutdown();
        ThemeImport::shutdown();
        ThemeCatalog::shutdown();
        Background::shutdown();
        ThemeAssets::shutdown();
        ThemeShaders::shutdown();
        MediaControls::stop();
        TaskbarControls::detach();
        Together::shutdown();
        Services::stop();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        window.destroy();
        icons.release();
        return 0;
    }
}
