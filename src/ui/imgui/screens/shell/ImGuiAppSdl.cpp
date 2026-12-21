#include "ui/imgui/screens/shell/ImGuiApp.h"
#include "ui/imgui/screens/lyrics/LyricFonts.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "ui/imgui/screens/shell/Appearance.h"
#include "ui/imgui/screens/shell/Background.h"
#include "ui/imgui/screens/shell/Covers.h"
#include "ui/imgui/screens/shell/Hotkeys.h"
#include "ui/imgui/screens/shell/LaunchActions.h"
#include "ui/imgui/screens/shell/Logo.h"
#include "ui/imgui/screens/shell/MiniAnchor.h"
#include "ui/imgui/screens/shell/SvgIcon.h"
#include "ui/imgui/screens/player/MiniPlayer.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/MusicDrop.h"
#include "ui/imgui/screens/shell/Page.h"
#include "ui/imgui/screens/shell/SdlWindow.h"
#include "ui/imgui/screens/theme/ThemeAssets.h"
#include "ui/imgui/screens/theme/ThemeCatalog.h"
#include "ui/imgui/screens/theme/ThemeEffects.h"
#include "ui/imgui/screens/theme/ThemeFonts.h"
#include "ui/imgui/screens/theme/ThemeImport.h"
#include "ui/imgui/screens/theme/ThemeRuntime.h"
#include "ui/imgui/screens/theme/ThemeShaders.h"
#include "ui/imgui/screens/theme/ThemeSounds.h"
#include "ui/imgui/theme/ThemeStyle.h"
#include "app/music/Checkin.h"
#include "app/music/LocalMusic.h"
#include "app/player/MediaControls.h"
#include "app/music/Together.h"
#include "app/system/AppInfo.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/LaunchArgs.h"
#include "app/system/Services.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/menu/MenuItem.h"
#include "ui/imgui/menu/MenuItems.h"
#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/Notifications.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiHttp.h"
#include "ui/imgui/panel/UiImages.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"

#include "imgui.h"
#include "imgui_impl_opengl3.h"

#include <SDL3/SDL.h>

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

    constexpr int ICON_SIZE = 64;
    constexpr double BACKGROUND_FRAME_MS = 1000.0 / 30.0;
    constexpr double IDLE_FRAME_MS = 100.0;
    constexpr double INPUT_GRACE_MS = 600.0;

    double sinceMs(std::chrono::steady_clock::time_point started) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    }

    void idleUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - sinceMs(started);
        if (wait >= 1.0) {
            SDL_WaitEventTimeout(nullptr, (Sint32) wait);
        }
    }

    void sleepUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        double wait = frameMs - sinceMs(started);
        if (wait >= 0.5) {
            SDL_DelayPrecise((Uint64) (wait * 1000000.0));
        }
    }

    void holdUntil(std::chrono::steady_clock::time_point started, double frameMs) {
        if (sinceMs(started) < frameMs * 0.75) {
            sleepUntil(started, frameMs - 0.3);
        }
    }

    void releaseMemory() {
#if defined(__GLIBC__)
        malloc_trim(0);
#endif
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

    bool storeWindow(const SdlWindow& window, float scale) {
        bool maximized = window.maximized();
        nlohmann::json& doc = Config::data();
        auto matches = [&](const char* key, const auto& value) {
            auto found = doc.find(key);
            return found != doc.end() && *found == value;
        };
        if (maximized || window.minimized()) {
            if (matches("windowMaximized", maximized) || !maximized) {
                return false;
            }
            doc["windowMaximized"] = true;
            return true;
        }
        float w = std::round(std::max(MainWindow::MIN_WIDTH, window.width / scale));
        float h = std::round(std::max(MainWindow::MIN_HEIGHT, window.height / scale));
        if (matches("windowWidth", w) && matches("windowHeight", h) && matches("windowMaximized", false)) {
            return false;
        }
        doc["windowWidth"] = w;
        doc["windowHeight"] = h;
        doc["windowMaximized"] = false;
        return true;
    }

    float displayScale() {
        float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
        return scale > 0.0f ? scale : 1.0f;
    }

    SDL_Rect usableArea() {
        SDL_Rect area{0, 0, 1280, 800};
        SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area);
        return area;
    }
}

#if defined(__APPLE__)
#include "ui/imgui/screens/shell/SdlWindowMac.h"

namespace {
    void buildMacEntries(const MenuItems& items, std::vector<SdlWindowMac::NativeMenuEntry>& out,
                         std::vector<std::shared_ptr<MenuItem>>& actions) {
        for (const std::shared_ptr<MenuItem>& item : items) {
            if (item == nullptr) {
                continue;
            }
            SdlWindowMac::NativeMenuEntry entry;
            if (item->itemSeparator()) {
                entry.separator = true;
                out.push_back(std::move(entry));
                continue;
            }
            entry.text = item->itemText();
            entry.enabled = item->itemEnabled();
            MenuItems children = item->itemChildren();
            if (!children.empty()) {
                buildMacEntries(children, entry.children, actions);
            } else {
                actions.push_back(item);
                entry.actionId = (int) actions.size();
            }
            out.push_back(std::move(entry));
        }
    }

    void runNativeMenu(const std::function<MenuItems()>& builder) {
        if (!builder) {
            return;
        }
        bool hasAnchor = false;
        double anchorX = 0.0;
        double anchorY = 0.0;
        while (true) {
            MenuItems items = builder();
            if (items.empty()) {
                ActionMenuItem::resetConfirmation();
                break;
            }
            std::vector<SdlWindowMac::NativeMenuEntry> entries;
            std::vector<std::shared_ptr<MenuItem>> actions;
            buildMacEntries(items, entries, actions);
            if (actions.empty()) {
                ActionMenuItem::resetConfirmation();
                break;
            }
            int chosen = SdlWindowMac::popupMenu(entries, hasAnchor, &anchorX, &anchorY);
            hasAnchor = true;
            if (chosen <= 0 || (size_t) chosen > actions.size()) {
                ActionMenuItem::resetConfirmation();
                break;
            }
            std::shared_ptr<MenuItem> picked = actions[(size_t) (chosen - 1)];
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
}
#endif

namespace ImGuiApp {

    int run() {
        const LaunchArgs::Options& launch = LaunchArgs::current();
        UiHttp::setProxyOverride(launch.proxyMode == LaunchArgs::ProxyMode::Direct, launch.proxyUrl);
        SDL_SetHint(SDL_HINT_APP_ID, AppInfo::ID);
        SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            return 1;
        }
        float dpiScale = displayScale();
        float scale = dpiScale * Appearance::zoomFactor(false);
        SdlWindow window;
        window.resizable = true;
        window.framed = Appearance::systemFrameRunning();
        window.isDragArea = [&scale](int x, int y) { return MainWindow::isDragArea(x / scale, y / scale); };
        bool remember = Appearance::rememberWindow();
        SDL_Rect area = usableArea();
        float startW = std::min(remember ? storedSize("windowWidth", MainWindow::MIN_WIDTH) : MainWindow::MIN_WIDTH,
                                std::max(MainWindow::MIN_WIDTH, area.w * dpiScale / scale));
        float startH = std::min(remember ? storedSize("windowHeight", MainWindow::MIN_HEIGHT) : MainWindow::MIN_HEIGHT,
                                std::max(MainWindow::MIN_HEIGHT, area.h * dpiScale / scale));
        bool startMaximized = remember && Json::boolean(Config::data(), "windowMaximized");
        std::string windowTitle;
        Appearance::updateWindowTitle(windowTitle);
        if (!window.create(windowTitle, pixels(startW, scale), pixels(startH, scale))) {
            SDL_Quit();
            return 1;
        }
        if (window.displayScale() != dpiScale) {
            dpiScale = window.displayScale();
            scale = dpiScale * Appearance::zoomFactor(false);
            window.resize(pixels(startW, scale), pixels(startH, scale));
        }
        window.setIcon(Logo::pixels(ICON_SIZE), ICON_SIZE);
        window.makeCurrent();
        window.setVsync(true);
        window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
        MiniPlayer::setCanHideFromTaskbar(window.canSkipTaskbar());
        const char* driver = SDL_GetCurrentVideoDriver();
        MiniPlayer::setCanRise(driver == nullptr || std::string(driver) != "wayland");

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        window.initImGui();
        UiGL::load();
        UiFont::init();
        Appearance::load();
        ThemeShaders::startup();
        MainWindow::init();
#if defined(__APPLE__)
        std::function<MenuItems()> pendingNativeMenu;
        NewUi::hooks.openMenu = [&](const std::string&, std::function<MenuItems()> items, float, float) {
            if (!MiniPlayer::active()) {
                return false;
            }
            pendingNativeMenu = std::move(items);
            return true;
        };
#endif
        Services::start();
        window.onDragOver = MusicDrop::onDragOver;
        window.onDrop = [](std::vector<std::filesystem::path> files, int, int) {
            if (!MiniPlayer::active()) {
                LocalMusic::dropFiles(std::move(files));
            }
        };
        LaunchActions::apply();
        MediaControls::start(nullptr);
        window.imguiContext = ImGui::GetCurrentContext();
        uint32_t iconAccent = 0;
        bool shown = false;
        bool startMinimized = launch.startMinimized || launch.startInTray;
        auto lastInput = std::chrono::steady_clock::now();
        auto lastCompact = std::chrono::steady_clock::now();
        bool released = false;
        double frameMs = window.refreshMs();
        int framesSinceRefresh = 0;

        bool miniShown = false;
        MiniAnchor miniAnchor;
        bool taskbarLent = false;
        bool lentMinimized = false;
        bool fullFramed = false;
        bool fullMaximized = false;
        int fullX = 0;
        int fullY = 0;
        int fullW = 0;
        int fullH = 0;
        auto applyMini = [&]() {
            float miniScale = window.displayScale() * Appearance::zoomFactor(true);
            int miniW = pixels(MiniPlayer::width(), miniScale);
            int miniH = pixels(MiniPlayer::windowHeight(), miniScale);
            if (MiniPlayer::active()) {
                bool up = MiniPlayer::growsUp();
                bool entering = !miniShown;
                if (entering) {
                    miniShown = true;
                    MusicDrop::setEnabled(false);
                    if (Appearance::rememberWindow() && window.visible() && storeWindow(window, scale)) {
                        Config::save();
                    }
                    scale = miniScale;
                    fullMaximized = window.maximized();
                    if (fullMaximized) {
                        SDL_RestoreWindow(window.window);
                    }
                    SDL_GetWindowPosition(window.window, &fullX, &fullY);
                    fullW = window.width;
                    fullH = window.height;
                    fullFramed = window.framed;
                    window.framed = false;
                    window.resizable = false;
                    SDL_SetWindowBordered(window.window, false);
                    SDL_SetWindowResizable(window.window, false);
                }
                float ratio = window.density();
                int pointW = (int) std::lround(miniW / ratio);
                int pointH = (int) std::lround(miniH / ratio);
                int winX = 0;
                int winY = 0;
                int winW = 0;
                int winH = 0;
                SDL_GetWindowPosition(window.window, &winX, &winY);
                SDL_GetWindowSize(window.window, &winW, &winH);
                if (entering) {
                    int resting = (int) std::lround(pixels(MiniPlayer::restingHeight(), miniScale) / ratio);
                    miniAnchor.start(up ? winY + resting : winY);
                } else {
                    miniAnchor.follow(winX, winY, winH, up);
                }
                int x = winX;
                int y = miniAnchor.place(pointH, up);
                SDL_Point inside = {winX + pointW / 2, miniAnchor.inside(up)};
                SDL_Rect area = {};
                if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForPoint(&inside), &area)) {
                    x = std::clamp(x, area.x, std::max(area.x, area.x + area.w - pointW));
                    y = std::clamp(y, area.y, std::max(area.y, area.y + area.h - pointH));
                }
                if (x != winX || y != winY) {
                    SDL_SetWindowPosition(window.window, x, y);
                }
                miniAnchor.settle(x, y);
                window.setSkipTaskbar(MiniPlayer::canHideFromTaskbar() && MiniPlayer::hideFromTaskbar());
                SDL_SetWindowAlwaysOnTop(window.window, true);
                window.setMinimumSize(miniW, miniH);
                window.resize(miniW, miniH);
                return;
            }
            if (!miniShown) {
                return;
            }
            miniShown = false;
            MusicDrop::setEnabled(true);
            scale = window.displayScale() * Appearance::zoomFactor(false);
            SDL_SetWindowAlwaysOnTop(window.window, false);
            window.setSkipTaskbar(false);
            window.resizable = true;
            window.framed = fullFramed;
            SDL_SetWindowResizable(window.window, true);
            SDL_SetWindowBordered(window.window, fullFramed);
            window.setMinimumSize(pixels(MainWindow::MIN_WIDTH, scale), pixels(MainWindow::MIN_HEIGHT, scale));
            window.resize(std::max(fullW, pixels(MainWindow::MIN_WIDTH, scale)),
                          std::max(fullH, pixels(MainWindow::MIN_HEIGHT, scale)));
            SDL_SetWindowPosition(window.window, fullX, fullY);
            if (fullMaximized) {
                window.toggleMaximize();
            }
        };

        auto frame = [&]() {
            ThemeRuntime::commit();
            LyricFonts::sync();
            ThemeFonts::sync();
            ThemeSounds::sync();
            float next = window.displayScale() * Appearance::zoomFactor(miniShown);
            if (next != scale) {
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
            MainWindow::setSize(window.width / scale, window.height / scale, window.maximized());
            bool opaque = window.framed || window.maximized();
            MainWindow::cornerRadius = opaque ? 0.0f : ThemeStyle::current().windowRadius;

            window.makeCurrent();
            window.newFrame();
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
            UiRender::uiScale = scale / (float) UiRender::guiScale();
            UiRender::begin(ImGui::GetForegroundDrawList());
            NewUi::render(MainWindow::draw);
            Page::forgetHidden();
            MusicDrop::draw(MainWindow::cornerRadius);
            UiRender::end();

            ImGui::Render();
            window.setTyping(!NewUi::textEditing.empty() || !UiInput::focused.empty());
            if (NewUi::caretFrame == NewUi::frameCounter) {
                window.setTextArea(NewUi::caretScreenX, NewUi::caretScreenY, NewUi::caretScreenH);
            } else {
                window.clearTextArea();
            }
            UiGL::Viewport(0, 0, window.width, window.height);
            UiGL::ClearColor(0.0f, 0.0f, 0.0f, opaque ? 1.0f : 0.0f);
            UiGL::Clear(UGL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            window.swap();
            uint32_t accent = UiTheme::accent() | 0xFF000000u;
            if (accent != iconAccent && (iconAccent == 0 || !NewUi::mouseDown)) {
                iconAccent = accent;
                window.setIcon(Logo::pixels(ICON_SIZE), ICON_SIZE);
            }
            if (!shown) {
                shown = true;
                if (startMinimized) {
                    window.show(false);
                    window.minimize();
                } else {
                    window.show(startMaximized && !MiniPlayer::active());
                }
            }
            if (Hotkeys::takeWindowRequest()) {
                MainWindow::minimizeRequested = true;
            }
            if (MainWindow::minimizeRequested) {
                MainWindow::minimizeRequested = false;
                if (window.skipTaskbar()) {
                    window.setSkipTaskbar(false);
                    taskbarLent = true;
                    lentMinimized = false;
                }
                window.minimize();
            }
            if (MainWindow::maximizeRequested) {
                MainWindow::maximizeRequested = false;
                window.toggleMaximize();
            }
            if (MainWindow::closeRequested) {
                MainWindow::closeRequested = false;
                window.close();
            }
#if defined(__APPLE__)
            if (!MiniPlayer::active()) {
                pendingNativeMenu = nullptr;
            }
            if (pendingNativeMenu && !ImGui::GetIO().MouseDown[ImGuiMouseButton_Right]) {
                auto builder = std::move(pendingNativeMenu);
                pendingNativeMenu = nullptr;
                runNativeMenu(builder);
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
#endif
            if (!window.minimized() && MiniPlayer::takeChange()) {
                applyMini();
            }
            if (Appearance::rememberWindow() && window.visible() && !MiniPlayer::active() &&
                storeWindow(window, scale)) {
                Config::save();
            }
        };
        bool exiting = false;
        window.onClose = [&]() {
            if (Appearance::rememberWindow() && window.visible() && !MiniPlayer::active()) {
                storeWindow(window, scale);
            }
            if (window.skipTaskbar()) {
                window.setSkipTaskbar(false);
            }
            window.hide();
            exiting = true;
        };

        if (launch.startMini) {
            MiniPlayer::enter();
            applyMini();
            MiniPlayer::takeChange();
        }

        while (window.pumpMessages() && !exiting) {
            if (Appearance::updateWindowTitle(windowTitle)) {
                window.setTitle(windowTitle);
            }
            if (window.minimized() || (shown && !window.visible())) {
                if (!released) {
                    released = true;
                    releaseMemory();
                }
                lentMinimized = taskbarLent;
                Services::poll();
                SDL_Delay(10);
                continue;
            }
            if (lentMinimized) {
                taskbarLent = false;
                lentMinimized = false;
                MiniPlayer::refresh();
            }
            auto started = std::chrono::steady_clock::now();
            frame();
            if (sinceMs(lastInput) > 20000.0 && sinceMs(lastCompact) > 180000.0) {
                lastCompact = std::chrono::steady_clock::now();
                UiFont::compact();
            }
            bool foreground = window.focused();
            if (foreground) {
                released = false;
            } else if (!released && sinceMs(lastInput) > 30000.0) {
                released = true;
                releaseMemory();
            }
            if (++framesSinceRefresh >= 120) {
                framesSinceRefresh = 0;
                frameMs = window.refreshMs();
            }
            bool sighted = window.visible() && !window.occluded();
            bool lively = UiState::animating() || Notifications::active() || sinceMs(lastInput) < INPUT_GRACE_MS;
            bool watched = UiState::live() && sighted;
            double themeMs = ThemeRuntime::frameInterval(foreground, sighted, frameMs);
            if (MusicDrop::active() || watched || (lively && foreground)) {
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
        window.onDrop = nullptr;
        window.onClose = nullptr;
        Config::save();

        window.makeCurrent();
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
        Together::shutdown();
        Services::stop();
        window.shutdownImGui();
        ImGui::DestroyContext();
        if (window.skipTaskbar()) {
            window.setSkipTaskbar(false);
        }
        window.destroy();
        SDL_Quit();
        return 0;
    }
}
