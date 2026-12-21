#include "app/system/Paths.h"
#include "app/system/AppInfo.h"
#include "app/system/Text.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#else
#include <pwd.h>
#include <unistd.h>

#include <cstdlib>
#endif

namespace Paths {

    namespace {
        std::filesystem::path customDataDir;

        std::filesystem::path findDataDirectory() {
#if defined(_WIN32)
            PWSTR raw = nullptr;
            std::filesystem::path base;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &raw)) &&
                raw != nullptr) {
                base = std::filesystem::path(raw);
            }
            CoTaskMemFree(raw);
            if (base.empty()) {
                if (const wchar_t* appData = _wgetenv(L"APPDATA")) {
                    base = std::filesystem::path(appData);
                }
            }
            return base / AppInfo::ID;
#else
            if (const char* xdg = std::getenv("XDG_DATA_HOME")) {
                std::filesystem::path root = Text::toPath(xdg);
                if (root.is_absolute()) {
                    return root / AppInfo::ID;
                }
            }
            std::filesystem::path home;
            if (const char* value = std::getenv("HOME"); value != nullptr && *value != '\0') {
                home = Text::toPath(value);
            } else if (const passwd* entry = getpwuid(getuid()); entry != nullptr && entry->pw_dir != nullptr) {
                home = Text::toPath(entry->pw_dir);
            }
            return home / ".local" / "share" / AppInfo::ID;
#endif
        }
    }

    void setDataDirectory(std::filesystem::path path) {
        customDataDir = std::move(path);
    }

    bool hasCustomDataDirectory() {
        return !customDataDir.empty();
    }

    std::filesystem::path dataDirectory() {
        if (!customDataDir.empty()) {
            return customDataDir;
        }
        static const std::filesystem::path found = findDataDirectory();
        return found;
    }

    std::filesystem::path cacheDirectory() {
        return dataDirectory() / "cache";
    }

    std::filesystem::path themesDirectory() {
        return dataDirectory() / "themes";
    }

}
