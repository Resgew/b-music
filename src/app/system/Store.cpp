#include "app/system/Store.h"
#include "app/system/Paths.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dpapi.h>

#include "app/system/Text.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#endif

namespace Store {

#if defined(_WIN32)
    namespace {
        const wchar_t* const STORE_KEY = L"Software\\BMUSIC";

        std::filesystem::path fileOf(const std::string& name) {
            if (name.empty() || name.find_first_of("/\\") != std::string::npos || name == "." || name == "..") {
                return {};
            }
            return Paths::dataDirectory() / name;
        }

        std::optional<std::string> crypt(const std::string& input, bool encrypt) {
            DATA_BLOB in = {(DWORD) input.size(), (BYTE*) input.data()};
            DATA_BLOB out = {};
            BOOL done = encrypt
                    ? CryptProtectData(&in, L"b-music", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                    : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out);
            if (!done) {
                return std::nullopt;
            }
            std::string result((const char*) out.pbData, out.cbData);
            LocalFree(out.pbData);
            return result;
        }
    }

    std::optional<std::string> load(const std::string& name) {
        if (Paths::hasCustomDataDirectory()) {
            std::filesystem::path file = fileOf(name);
            if (file.empty()) {
                return std::nullopt;
            }
            std::ifstream in(file, std::ios::binary);
            if (!in) {
                return std::nullopt;
            }
            return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, STORE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
            return std::nullopt;
        }
        std::wstring valueName = Text::widen(name);
        DWORD type = 0;
        DWORD size = 0;
        std::optional<std::string> out;
        if (RegQueryValueExW(key, valueName.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS) {
            std::string bytes(size, '\0');
            if (RegQueryValueExW(key, valueName.c_str(), nullptr, &type, (BYTE*) bytes.data(), &size) ==
                ERROR_SUCCESS) {
                bytes.resize(size);
                if (type == REG_SZ || type == REG_EXPAND_SZ) {
                    std::wstring text((const wchar_t*) bytes.data(), bytes.size() / sizeof(wchar_t));
                    while (!text.empty() && text.back() == L'\0') {
                        text.pop_back();
                    }
                    out = Text::narrow(text);
                } else {
                    out = std::move(bytes);
                }
            }
        }
        RegCloseKey(key);
        return out;
    }

    bool save(const std::string& name, const std::string& data, bool text) {
        if (Paths::hasCustomDataDirectory()) {
            std::filesystem::path file = fileOf(name);
            std::error_code ec;
            if (file.empty() || (std::filesystem::create_directories(file.parent_path(), ec), ec)) {
                return false;
            }
            std::filesystem::path temp = file;
            temp += ".tmp";
            bool wrote = false;
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                if (!out) {
                    return false;
                }
                if (!data.empty()) {
                    out.write(data.data(), static_cast<std::streamsize>(data.size()));
                }
                out.flush();
                wrote = static_cast<bool>(out);
            }
            if (!wrote || !MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::filesystem::remove(temp, ec);
                return false;
            }
            return true;
        }
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, STORE_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
            ERROR_SUCCESS) {
            return false;
        }
        std::wstring valueName = Text::widen(name);
        LSTATUS status;
        if (text) {
            std::wstring value = Text::widen(data);
            status = RegSetValueExW(key, valueName.c_str(), 0, REG_SZ, (const BYTE*) value.c_str(),
                                    (DWORD) ((value.size() + 1) * sizeof(wchar_t)));
        } else {
            status = RegSetValueExW(key, valueName.c_str(), 0, REG_BINARY, (const BYTE*) data.data(),
                                    (DWORD) data.size());
        }
        RegCloseKey(key);
        return status == ERROR_SUCCESS;
    }

    bool remove(const std::string& name) {
        if (Paths::hasCustomDataDirectory()) {
            std::filesystem::path file = fileOf(name);
            if (file.empty()) {
                return false;
            }
            std::error_code ec;
            std::filesystem::remove(file, ec);
            return !ec;
        }
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, STORE_KEY, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
            return true;
        }
        LSTATUS status = RegDeleteValueW(key, Text::widen(name).c_str());
        RegCloseKey(key);
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }

    std::optional<std::string> protect(const std::string& plain) {
        return crypt(plain, true);
    }

    std::optional<std::string> unprotect(const std::string& sealed) {
        return crypt(sealed, false);
    }
#else
    namespace {
        std::filesystem::path fileOf(const std::string& name) {
            if (name.empty() || name.find_first_of("/\\") != std::string::npos || name == "." || name == "..") {
                return {};
            }
            return Paths::dataDirectory() / name;
        }
    }

    std::optional<std::string> load(const std::string& name) {
        std::filesystem::path file = fileOf(name);
        if (file.empty()) {
            return std::nullopt;
        }
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            return std::nullopt;
        }
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }

    bool save(const std::string& name, const std::string& data, bool) {
        std::filesystem::path file = fileOf(name);
        std::error_code ec;
        if (file.empty() || (std::filesystem::create_directories(file.parent_path(), ec), ec)) {
            return false;
        }
        std::filesystem::path temp = file;
        temp += ".tmp";
        int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) {
            return false;
        }
        size_t done = 0;
        while (done < data.size()) {
            ssize_t wrote = ::write(fd, data.data() + done, data.size() - done);
            if (wrote < 0 && errno == EINTR) {
                continue;
            }
            if (wrote <= 0) {
                break;
            }
            done += (size_t) wrote;
        }
        bool ok = done == data.size() && ::fsync(fd) == 0;
        ok = ::close(fd) == 0 && ok;
        if (!ok || std::rename(temp.c_str(), file.c_str()) != 0) {
            ::unlink(temp.c_str());
            return false;
        }
        return true;
    }

    bool remove(const std::string& name) {
        std::filesystem::path file = fileOf(name);
        std::error_code ec;
        return !file.empty() && (std::filesystem::remove(file, ec), !ec);
    }

    std::optional<std::string> protect(const std::string& plain) {
        return plain;
    }

    std::optional<std::string> unprotect(const std::string& sealed) {
        return sealed;
    }
#endif
}
