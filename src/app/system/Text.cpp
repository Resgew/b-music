#include "app/system/Text.h"

#include <cctype>
#include <type_traits>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Text {

#if defined(_WIN32)
    std::wstring widen(std::string_view text) {
        if (text.empty()) {
            return {};
        }
        int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0);
        if (size <= 0) {
            return {};
        }
        std::wstring out((size_t) size, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), (int) text.size(), out.data(), size);
        return out;
    }

    std::string narrow(std::wstring_view text) {
        if (text.empty()) {
            return {};
        }
        int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0, nullptr, nullptr);
        if (size <= 0) {
            return {};
        }
        std::string out((size_t) size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), (int) text.size(), out.data(), size, nullptr, nullptr);
        return out;
    }
#endif

    std::filesystem::path toPath(std::string_view utf8) {
        return std::filesystem::path(std::u8string((const char8_t*) utf8.data(), utf8.size()));
    }

    std::string fromPath(const std::filesystem::path& path) {
        std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    std::string extension(const std::filesystem::path& path) {
        std::string out;
        const std::filesystem::path suffix = path.extension();
        for (auto c : suffix.native()) {
            auto code = static_cast<std::make_unsigned_t<decltype(c)>>(c);
            if (code >= 0x80) {
                return {};
            }
            out.push_back((char) std::tolower((int) code));
        }
        return out;
    }
}
