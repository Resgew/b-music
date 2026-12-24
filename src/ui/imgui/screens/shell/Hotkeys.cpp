#include "ui/imgui/screens/shell/Hotkeys.h"
#include "app/music/Account.h"
#include "app/music/Library.h"
#include "app/player/MediaControls.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Json.h"
#include "app/system/Notices.h"
#include "ui/imgui/screens/account/LoginDialog.h"
#include "ui/imgui/screens/lyrics/DesktopLyrics.h"
#include "ui/imgui/screens/lyrics/LyricsPage.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/MainWindow.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiKeys.h"

#include "imgui.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace Hotkeys {

    namespace {
        constexpr int CTRL = 1 << 16;
        constexpr int SHIFT = 1 << 17;
        constexpr int ALT = 1 << 18;
        constexpr int KEY_MASK = 0xFFFF;
        constexpr int SCOPES = 2;
        constexpr float VOLUME_STEP = 0.05f;
        constexpr const char* STORE = "hotkeys";

        struct Entry {
            const char* key;
            int defaults[SCOPES];
        };

        constexpr Entry ENTRIES[ACTION_COUNT] = {
                {"toggle", {CTRL | ImGuiKey_P, CTRL | ALT | ImGuiKey_P}},
                {"previous", {CTRL | ImGuiKey_LeftArrow, CTRL | ALT | ImGuiKey_LeftArrow}},
                {"next", {CTRL | ImGuiKey_RightArrow, CTRL | ALT | ImGuiKey_RightArrow}},
                {"volumeUp", {CTRL | ImGuiKey_UpArrow, CTRL | ALT | ImGuiKey_UpArrow}},
                {"volumeDown", {CTRL | ImGuiKey_DownArrow, CTRL | ALT | ImGuiKey_DownArrow}},
                {"window", {CTRL | ImGuiKey_M, CTRL | ALT | ImGuiKey_M}},
                {"like", {CTRL | ImGuiKey_L, CTRL | ALT | ImGuiKey_L}},
                {"lyrics", {CTRL | ImGuiKey_D, CTRL | ALT | ImGuiKey_D}},
                {"translate", {CTRL | ImGuiKey_T, 0}},
                {"romanize", {0, 0}},
        };

        int combos[ACTION_COUNT][SCOPES] = {};
        bool loaded = false;
        bool windowWanted = false;
        bool settling = false;

        std::string storeKey(int action, int scope) {
            return std::string(ENTRIES[action].key) + (scope == (int) Scope::Global ? "Global" : "");
        }

        void load() {
            if (loaded) {
                return;
            }
            loaded = true;
            nlohmann::json saved = Config::data().value(STORE, nlohmann::json::object());
            for (int action = 0; action < ACTION_COUNT; action++) {
                for (int scope = 0; scope < SCOPES; scope++) {
                    int& combo = combos[action][scope];
                    combo = ENTRIES[action].defaults[scope];
                    std::string key = storeKey(action, scope);
                    if (!saved.is_object() || !saved.contains(key) || !saved[key].is_string()) {
                        continue;
                    }
                    std::string label = saved[key].get<std::string>();
                    int parsed = UiKeys::comboOf(label);
                    if (label.empty() || parsed != 0) {
                        combo = parsed;
                    }
                }
            }
        }

        void store() {
            nlohmann::json saved = nlohmann::json::object();
            for (int action = 0; action < ACTION_COUNT; action++) {
                for (int scope = 0; scope < SCOPES; scope++) {
                    if (combos[action][scope] != ENTRIES[action].defaults[scope]) {
                        saved[storeKey(action, scope)] = UiKeys::comboLabel(combos[action][scope]);
                    }
                }
            }
            if (saved.empty()) {
                Config::data().erase(STORE);
            } else {
                Config::data()[STORE] = std::move(saved);
            }
            Config::save();
        }

        std::string refusal(int action, int combo) {
            int key = combo & KEY_MASK;
            if (!UiKeys::namedKey(key)) {
                return "这个按键不能用作快捷键";
            }
            bool function = key >= ImGuiKey_F1 && key <= ImGuiKey_F24;
            if ((combo & (CTRL | ALT)) == 0 && !function) {
                return std::string("快捷键需要包含 ") + UiKeys::ctrlName() + " 或 Alt";
            }
            if (combo == (CTRL | ImGuiKey_F)) {
                return UiKeys::comboLabel(combo) + " 已用于搜索";
            }
            if (combo == (ALT | ImGuiKey_F4)) {
                return UiKeys::comboLabel(combo) + " 已用于关闭窗口";
            }
            for (int other = 0; other < ACTION_COUNT; other++) {
                for (int scope = 0; scope < SCOPES; scope++) {
                    bool active = scope == (int) Scope::Window || (globalSupported() && hasGlobal((Action) other));
                    if (other != action && active && combos[other][scope] == combo) {
                        return UiKeys::comboLabel(combo) + " 已用于" + name((Action) other);
                    }
                }
            }
            return std::string();
        }

        void assign(int action, int scope, int combo) {
            load();
            if (combos[action][scope] == combo) {
                return;
            }
            std::string problem = combo == 0 ? std::string() : refusal(action, combo);
            if (!problem.empty()) {
                Notices::add(Notices::Kind::Failed, problem, 3000);
                return;
            }
            combos[action][scope] = combo;
            store();
        }

        struct Binding final : ShortcutValue {
            int action;
            int scope;

            Binding(int action, int scope)
                : ShortcutValue("hotkey#" + storeKey(action, scope)),
                  action(action),
                  scope(scope) {}

            std::vector<int> get() override {
                load();
                int combo = combos[action][scope];
                return combo == 0 ? std::vector<int>() : std::vector<int>{combo};
            }

            void set(const std::vector<int>& next) override {
                assign(action, scope, next.empty() ? 0 : next.front());
            }

            void reset() override {
                assign(action, scope, ENTRIES[action].defaults[scope]);
            }
        };

        void nudgeVolume(float amount) {
            if (Player::muted() && amount < 0.0f) {
                return;
            }
            float base = Player::muted() ? 0.0f : Player::volume();
            Player::setVolume(std::clamp(base + amount, 0.0f, 1.0f));
            Player::remember();
        }

        void like(bool inWindow) {
            const MusicSearch::Song* song = Player::current();
            if (song == nullptr || song->id <= 0) {
                return;
            }
            if (!Account::signedIn()) {
                if (inWindow) {
                    LoginDialog::open();
                }
                return;
            }
            Library::like(song->id, !Library::likes(song->id), song->name);
        }

        void toggleLyrics() {
            if (DesktopLyrics::supported()) {
                DesktopLyrics::setEnabled(!DesktopLyrics::enabled());
            } else if (LyricsPage::isOpen() || Player::current() != nullptr) {
                LyricsPage::toggle();
            }
        }

        void toggleTranslation() {
            bool on = !Json::boolean(Config::data(), "lyricTranslation", true);
            Config::data()["lyricTranslation"] = on;
            Config::save();
            Notices::add(Notices::Kind::Done, on ? "已显示歌词翻译" : "已隐藏歌词翻译", 1500);
        }

        void toggleRomanization() {
            bool on = !Json::boolean(Config::data(), "lyricRomanization", false);
            Config::data()["lyricRomanization"] = on;
            Config::save();
            Notices::add(Notices::Kind::Done, on ? "已显示罗马音" : "已隐藏罗马音", 1500);
        }

        void run(Action action, bool inWindow) {
            switch (action) {
                case Action::Toggle: MainWindow::togglePlayback(); break;
                case Action::Previous: MainWindow::skip(false); break;
                case Action::Next: MainWindow::skip(true); break;
                case Action::VolumeUp: nudgeVolume(VOLUME_STEP); break;
                case Action::VolumeDown: nudgeVolume(-VOLUME_STEP); break;
                case Action::Window: windowWanted = true; break;
                case Action::Like: like(inWindow); break;
                case Action::Lyrics: toggleLyrics(); break;
                case Action::Translate: toggleTranslation(); break;
                case Action::Romanize: toggleRomanization(); break;
            }
        }

        bool repeats(Action action) {
            return action == Action::VolumeUp || action == Action::VolumeDown;
        }

        bool pressed(int combo, bool repeat) {
            ImGuiIO& io = ImGui::GetIO();
            return combo != 0 && io.KeyCtrl == ((combo & CTRL) != 0) && io.KeyShift == ((combo & SHIFT) != 0) &&
                    io.KeyAlt == ((combo & ALT) != 0) && !io.KeySuper &&
                    ImGui::IsKeyPressed((ImGuiKey) (combo & KEY_MASK), repeat);
        }
    }

    bool hasGlobal(Action action) {
        return action != Action::Translate && action != Action::Romanize;
    }

    const char* name(Action action) {
        switch (action) {
            case Action::Toggle: return "播放/暂停";
            case Action::Previous: return "上一首";
            case Action::Next: return "下一首";
            case Action::VolumeUp: return "音量加";
            case Action::VolumeDown: return "音量减";
            case Action::Window: return globalSupported() ? "显示/隐藏主窗口" : "最小化窗口";
            case Action::Like: return "喜欢歌曲";
            case Action::Lyrics: return DesktopLyrics::supported() ? "打开/关闭桌面歌词" : "打开/关闭歌词";
            case Action::Translate: return "显示/隐藏歌词翻译";
            case Action::Romanize: return "显示/隐藏罗马音";
        }
        return "";
    }

    std::shared_ptr<ShortcutValue> value(Action action, Scope scope) {
        return std::make_shared<Binding>((int) action, (int) scope);
    }

    void restoreDefaults() {
        load();
        for (int action = 0; action < ACTION_COUNT; action++) {
            for (int scope = 0; scope < SCOPES; scope++) {
                combos[action][scope] = ENTRIES[action].defaults[scope];
            }
        }
        store();
    }

    bool globalEnabled() {
        return Json::boolean(Config::data(), "globalHotkeys", true);
    }

    void setGlobalEnabled(bool on) {
        Config::data()["globalHotkeys"] = on;
        Config::save();
    }

    bool mediaEnabled() {
        return Json::boolean(Config::data(), "mediaHotkeys", true);
    }

    void setMediaEnabled(bool on) {
        Config::data()["mediaHotkeys"] = on;
        Config::save();
    }

    void frame() {
        ImGuiIO& io = ImGui::GetIO();
        if (NewUi::capturingShortcut()) {
            settling = true;
            return;
        }
        if (settling) {
            if (io.KeyCtrl || io.KeyAlt || io.KeyShift) {
                return;
            }
            settling = false;
        }
        if (!UiInput::focused.empty() || NewUi::popupOpen || Dialog::active()) {
            return;
        }
        load();
        for (int i = 0; i < ACTION_COUNT; i++) {
            Action action = (Action) i;
            if (pressed(combos[i][(int) Scope::Window], repeats(action))) {
                run(action, true);
                return;
            }
        }
    }

    bool takeWindowRequest() {
        return std::exchange(windowWanted, false);
    }

#ifdef _WIN32
    namespace {
        constexpr int MEDIA_COUNT = 4;
        constexpr int SLOT_COUNT = ACTION_COUNT + MEDIA_COUNT;
        constexpr int FIRST_ID = 1;
        constexpr UINT MEDIA_KEYS[MEDIA_COUNT] = {VK_MEDIA_PLAY_PAUSE, VK_MEDIA_PREV_TRACK, VK_MEDIA_NEXT_TRACK,
                                                  VK_MEDIA_STOP};
        constexpr auto RETRY = std::chrono::seconds(3);

        struct Slot {
            UINT key = 0;
            UINT mods = 0;
            bool held = false;
            bool refused = false;
            std::chrono::steady_clock::time_point retryAt;
        };

        HWND host = nullptr;
        Slot slots[SLOT_COUNT];
        std::vector<int> waiting;
        bool captured = false;

        bool modifierHeld() {
            return GetAsyncKeyState(VK_CONTROL) < 0 || GetAsyncKeyState(VK_MENU) < 0 || GetAsyncKeyState(VK_SHIFT) < 0;
        }

        UINT virtualKey(int key) {
            if (key >= ImGuiKey_A && key <= ImGuiKey_Z) {
                return 'A' + (UINT) (key - ImGuiKey_A);
            }
            if (key >= ImGuiKey_0 && key <= ImGuiKey_9) {
                return '0' + (UINT) (key - ImGuiKey_0);
            }
            if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24) {
                return VK_F1 + (UINT) (key - ImGuiKey_F1);
            }
            if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9) {
                return VK_NUMPAD0 + (UINT) (key - ImGuiKey_Keypad0);
            }
            switch (key) {
                case ImGuiKey_Space: return VK_SPACE;
                case ImGuiKey_Enter:
                case ImGuiKey_KeypadEnter: return VK_RETURN;
                case ImGuiKey_Tab: return VK_TAB;
                case ImGuiKey_Backspace: return VK_BACK;
                case ImGuiKey_Delete: return VK_DELETE;
                case ImGuiKey_Insert: return VK_INSERT;
                case ImGuiKey_Home: return VK_HOME;
                case ImGuiKey_End: return VK_END;
                case ImGuiKey_PageUp: return VK_PRIOR;
                case ImGuiKey_PageDown: return VK_NEXT;
                case ImGuiKey_UpArrow: return VK_UP;
                case ImGuiKey_DownArrow: return VK_DOWN;
                case ImGuiKey_LeftArrow: return VK_LEFT;
                case ImGuiKey_RightArrow: return VK_RIGHT;
                case ImGuiKey_Escape: return VK_ESCAPE;
                case ImGuiKey_KeypadDecimal: return VK_DECIMAL;
                case ImGuiKey_KeypadDivide: return VK_DIVIDE;
                case ImGuiKey_KeypadMultiply: return VK_MULTIPLY;
                case ImGuiKey_KeypadSubtract: return VK_SUBTRACT;
                case ImGuiKey_KeypadAdd: return VK_ADD;
                case ImGuiKey_Slash: return VK_OEM_2;
                case ImGuiKey_Backslash: return VK_OEM_5;
                case ImGuiKey_Comma: return VK_OEM_COMMA;
                case ImGuiKey_Period: return VK_OEM_PERIOD;
                case ImGuiKey_Semicolon: return VK_OEM_1;
                case ImGuiKey_Apostrophe: return VK_OEM_7;
                case ImGuiKey_Minus: return VK_OEM_MINUS;
                case ImGuiKey_Equal: return VK_OEM_PLUS;
                case ImGuiKey_LeftBracket: return VK_OEM_4;
                case ImGuiKey_RightBracket: return VK_OEM_6;
                case ImGuiKey_GraveAccent: return VK_OEM_3;
                default: return 0;
            }
        }

        void release(int index) {
            if (slots[index].held) {
                UnregisterHotKey(host, FIRST_ID + index);
            }
            slots[index].held = false;
        }

        Slot wanted(int index) {
            Slot slot;
            if (index >= ACTION_COUNT) {
                if (mediaEnabled()) {
                    slot.key = MEDIA_KEYS[index - ACTION_COUNT];
                    slot.mods = MOD_NOREPEAT;
                }
                return slot;
            }
            Action action = (Action) index;
            int combo = combos[index][(int) Scope::Global];
            if (combo == 0 || !hasGlobal(action) || !globalEnabled()) {
                return slot;
            }
            slot.key = virtualKey(combo & KEY_MASK);
            slot.mods = ((combo & CTRL) != 0 ? MOD_CONTROL : 0) | ((combo & SHIFT) != 0 ? MOD_SHIFT : 0) |
                    ((combo & ALT) != 0 ? MOD_ALT : 0) | (repeats(action) ? 0 : MOD_NOREPEAT);
            return slot;
        }

        void media(int index) {
            MediaControls::noteKey();
            switch (MEDIA_KEYS[index]) {
                case VK_MEDIA_PLAY_PAUSE: MainWindow::togglePlayback(); break;
                case VK_MEDIA_PREV_TRACK: MainWindow::skip(false); break;
                case VK_MEDIA_NEXT_TRACK: MainWindow::skip(true); break;
                default: MainWindow::pausePlayback(); break;
            }
        }
    }

    bool globalSupported() {
        return true;
    }

    bool taken(Action action) {
        return globalEnabled() && slots[(int) action].refused;
    }

    bool mediaTaken() {
        return mediaEnabled() &&
                std::any_of(slots + ACTION_COUNT, slots + SLOT_COUNT, [](const Slot& slot) { return slot.refused; });
    }

    void setHost(void* handle) {
        if (host != nullptr) {
            for (int i = 0; i < SLOT_COUNT; i++) {
                release(i);
                slots[i] = Slot();
            }
            waiting.clear();
        }
        host = static_cast<HWND>(handle);
    }

    void message(int id) {
        int index = id - FIRST_ID;
        if (index >= 0 && index < SLOT_COUNT && slots[index].held) {
            waiting.push_back(index);
        }
    }

    void poll() {
        if (host == nullptr) {
            return;
        }
        load();
        for (int index : std::exchange(waiting, {})) {
            if (index < ACTION_COUNT) {
                run((Action) index, false);
            } else {
                media(index - ACTION_COUNT);
            }
        }
        if (NewUi::recordingShortcut != nullptr) {
            if (GetForegroundWindow() == host) {
                for (int i = 0; i < SLOT_COUNT; i++) {
                    release(i);
                    slots[i].retryAt = {};
                }
                captured = true;
                return;
            }
            NewUi::recordingShortcut = nullptr;
        }
        if (captured) {
            if (modifierHeld()) {
                return;
            }
            captured = false;
        }
        Slot next[SLOT_COUNT];
        for (int i = 0; i < SLOT_COUNT; i++) {
            next[i] = wanted(i);
            if (next[i].key != slots[i].key || next[i].mods != slots[i].mods) {
                release(i);
                slots[i] = next[i];
            }
        }
        auto now = std::chrono::steady_clock::now();
        for (int i = 0; i < SLOT_COUNT; i++) {
            Slot& slot = slots[i];
            if (slot.key == 0 || slot.held || now < slot.retryAt) {
                continue;
            }
            slot.held = RegisterHotKey(host, FIRST_ID + i, slot.mods, slot.key) != FALSE;
            slot.refused = !slot.held;
            slot.retryAt = now + RETRY;
        }
    }
#else
    bool globalSupported() {
        return false;
    }

    bool taken(Action) {
        return false;
    }

    bool mediaTaken() {
        return false;
    }

    void setHost(void*) {}

    void message(int) {}

    void poll() {}
#endif
}
