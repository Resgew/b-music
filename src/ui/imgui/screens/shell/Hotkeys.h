#pragma once

#include "ui/imgui/value/Values.h"

#include <memory>

namespace Hotkeys {

    enum class Action { Toggle, Previous, Next, VolumeUp, VolumeDown, Window, Like, Lyrics, Translate, Romanize };
    enum class Scope { Window, Global };

    constexpr int ACTION_COUNT = 10;

    bool globalSupported();
    bool hasGlobal(Action action);
    const char* name(Action action);
    std::shared_ptr<ShortcutValue> value(Action action, Scope scope);
    void restoreDefaults();

    bool globalEnabled();
    void setGlobalEnabled(bool on);
    bool mediaEnabled();
    void setMediaEnabled(bool on);
    bool taken(Action action);
    bool mediaTaken();

    void setHost(void* handle);
    void message(int id);
    void poll();
    void frame();
    bool takeWindowRequest();
}
