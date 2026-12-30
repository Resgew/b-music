#include "app/player/EmotionPresets.h"
#include "app/system/Zip.h"

#include <core/audio/effects.hpp>

#include <filesystem>
#include <mutex>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace EmotionPresets {

    namespace {
        constexpr std::size_t SCRIPT_LIMIT = 32u * 1024u * 1024u;

        std::vector<std::filesystem::path> packages() {
            std::vector<std::filesystem::path> out;
#ifdef _WIN32
            constexpr const wchar_t* KEY =
                    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\cloudmusic.exe";
            const std::pair<HKEY, DWORD> PLACES[] = {{HKEY_LOCAL_MACHINE, RRF_SUBKEY_WOW6464KEY},
                                                         {HKEY_LOCAL_MACHINE, RRF_SUBKEY_WOW6432KEY},
                                                         {HKEY_CURRENT_USER, 0}};
            for (const auto& [root, view] : PLACES) {
                wchar_t value[1024]{};
                DWORD size = sizeof(value);
                if (RegGetValueW(root, KEY, nullptr, RRF_RT_REG_SZ | view, nullptr, value, &size) == ERROR_SUCCESS) {
                    out.push_back(std::filesystem::path(value).parent_path() / "package" / "orpheus.ntpk");
                }
            }
#endif
            return out;
        }

        std::optional<std::string> extract(const std::filesystem::path& path) {
            auto package = ZipReader::open(path);
            if (!package) {
                return std::nullopt;
            }
            auto entries = package->entries();
            if (!entries) {
                return std::nullopt;
            }
            for (bool likely : {true, false}) {
                for (const auto& entry : *entries) {
                    bool vendors = entry.name.find("vendors~app") != std::string::npos;
                    if (vendors != likely || !entry.name.starts_with("pub/hybrid/") || !entry.name.ends_with(".js")) {
                        continue;
                    }
                    auto script = package->read(entry.name, SCRIPT_LIMIT);
                    if (!script) {
                        continue;
                    }
                    if (auto presets = b_music_base_ncm::audio::extract_emotion_presets(*script)) {
                        return std::move(*presets);
                    }
                }
            }
            return std::nullopt;
        }
    }

    bool installed() {
        for (const auto& path : packages()) {
            std::error_code error;
            if (std::filesystem::is_regular_file(path, error)) {
                return true;
            }
        }
        return false;
    }

    std::shared_ptr<const std::string> load() {
        static std::mutex lock;
        static std::shared_ptr<const std::string> cached;
        std::lock_guard guard(lock);
        if (cached) {
            return cached;
        }
        for (const auto& path : packages()) {
            if (auto presets = extract(path)) {
                cached = std::make_shared<const std::string>(std::move(*presets));
                break;
            }
        }
        return cached;
    }
}
