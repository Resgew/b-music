#include "FontCatalog.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreText/CoreText.h>
#elif defined(BLB_FONTCONFIG_LINKED)
#include <fontconfig/fontconfig.h>
#else
#include <dlfcn.h>
#endif

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_MULTIPLE_MASTERS_H
#include FT_SFNT_NAMES_H
#include FT_TRUETYPE_IDS_H
#include FT_TRUETYPE_TABLES_H

namespace FontCatalog {

    namespace {
        constexpr int NAME_FAMILY = 1;
        constexpr int NAME_STYLE = 2;
        constexpr int NAME_WIDE_FAMILY = 16;
        constexpr int NAME_WIDE_STYLE = 17;
        constexpr long FACE_LIMIT = 64;
        constexpr int WALK_DEPTH_LIMIT = 8;

        std::vector<Family> listed;
        std::vector<Family> scanned;
        std::mutex lock;
        std::thread worker;
        std::atomic<bool> finished{false};
        std::atomic<bool> stopping{false};
        bool started = false;
        bool taken = false;

        struct Joiner {
            ~Joiner() {
                stopping = true;
                if (worker.joinable()) {
                    worker.join();
                }
            }
        } joiner;

        std::string lowered(std::string_view text) {
            std::string out(text);
            for (char& c : out) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return out;
        }

        std::string trim(std::string_view text) {
            size_t start = 0;
            while (start < text.size() && (unsigned char) text[start] <= 0x20) {
                start++;
            }
            size_t end = text.size();
            while (end > start && (unsigned char) text[end - 1] <= 0x20) {
                end--;
            }
            return std::string(text.substr(start, end - start));
        }

#if defined(_WIN32)
        std::wstring winEnv(const wchar_t* name) {
            DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
            if (needed <= 1) {
                return {};
            }
            std::wstring out((size_t) needed, L'\0');
            DWORD got = GetEnvironmentVariableW(name, out.data(), needed);
            if (got == 0 || got >= needed) {
                return {};
            }
            out.resize((size_t) got);
            return out;
        }

        std::filesystem::path windowsFontsFolder() {
            wchar_t buffer[MAX_PATH];
            UINT length = GetWindowsDirectoryW(buffer, MAX_PATH);
            if (length > 0 && length < MAX_PATH) {
                return std::filesystem::path(std::wstring(buffer, length)) / L"Fonts";
            }
            return std::filesystem::path(L"C:\\Windows\\Fonts");
        }

        std::wstring expandWinEnv(const std::wstring& input) {
            DWORD needed = ExpandEnvironmentStringsW(input.c_str(), nullptr, 0);
            if (needed <= 1) {
                return input;
            }
            std::wstring out((size_t) needed, L'\0');
            DWORD got = ExpandEnvironmentStringsW(input.c_str(), out.data(), needed);
            if (got == 0 || got > needed) {
                return input;
            }
            while (!out.empty() && out.back() == L'\0') {
                out.pop_back();
            }
            return out;
        }

        void collectRegistryFonts(HKEY root, const std::filesystem::path& winFonts,
                                  std::vector<std::filesystem::path>& out) {
            HKEY key = nullptr;
            if (RegOpenKeyExW(root, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Fonts", 0, KEY_READ, &key) !=
                ERROR_SUCCESS) {
                return;
            }
            DWORD maxName = 256;
            DWORD maxData = 1024;
            RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &maxName, &maxData,
                             nullptr, nullptr);
            std::vector<wchar_t> nameBuf((size_t) maxName + 2, L'\0');
            std::vector<unsigned char> dataBuf((size_t) maxData + sizeof(wchar_t) * 2, 0);
            for (DWORD index = 0; !stopping; index++) {
                DWORD nameLen = (DWORD) nameBuf.size();
                DWORD dataBytes = (DWORD) dataBuf.size();
                DWORD type = 0;
                LSTATUS status =
                        RegEnumValueW(key, index, nameBuf.data(), &nameLen, nullptr, &type, dataBuf.data(), &dataBytes);
                if (status == ERROR_NO_MORE_ITEMS) {
                    break;
                }
                if (status == ERROR_MORE_DATA) {
                    if (nameLen + 2 > nameBuf.size()) {
                        nameBuf.resize((size_t) nameLen + 2);
                    }
                    if (dataBytes + sizeof(wchar_t) * 2 > dataBuf.size()) {
                        dataBuf.resize((size_t) dataBytes + sizeof(wchar_t) * 2);
                    }
                    index--;
                    continue;
                }
                if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) ||
                    dataBytes < sizeof(wchar_t)) {
                    continue;
                }
                std::wstring raw(reinterpret_cast<const wchar_t*>(dataBuf.data()), dataBytes / sizeof(wchar_t));
                while (!raw.empty() && raw.back() == L'\0') {
                    raw.pop_back();
                }
                if (raw.empty()) {
                    continue;
                }
                if (type == REG_EXPAND_SZ) {
                    raw = expandWinEnv(raw);
                }
                std::filesystem::path candidate(raw);
                if (!candidate.is_absolute() && !candidate.has_root_name() && !candidate.has_root_directory()) {
                    candidate = winFonts / candidate;
                }
                out.push_back(std::move(candidate));
            }
            RegCloseKey(key);
        }
#elif !defined(__APPLE__)
        void appendColonPaths(const char* raw, const char* suffix, std::vector<std::filesystem::path>& out) {
            if (raw == nullptr || raw[0] == '\0') {
                return;
            }
            std::string_view rest(raw);
            while (!rest.empty()) {
                size_t sep = rest.find(':');
                std::string_view part = sep == std::string_view::npos ? rest : rest.substr(0, sep);
                if (!part.empty()) {
                    std::filesystem::path base(part);
                    out.push_back(suffix != nullptr ? base / suffix : base);
                }
                if (sep == std::string_view::npos) {
                    break;
                }
                rest.remove_prefix(sep + 1);
            }
        }

        void collectFontconfigDirs(std::vector<std::filesystem::path>& out) {
#if defined(BLB_FONTCONFIG_LINKED)
            FcConfig* config = FcInitLoadConfig();
            if (config == nullptr) {
                return;
            }
            if (FcStrList* list = FcConfigGetFontDirs(config)) {
                while (const FcChar8* dir = FcStrListNext(list)) {
                    out.emplace_back(reinterpret_cast<const char*>(dir));
                }
                FcStrListDone(list);
            }
            FcConfigDestroy(config);
#else
            void* lib = dlopen("libfontconfig.so.1", RTLD_LAZY | RTLD_LOCAL);
            if (lib == nullptr) {
                return;
            }
            auto initConfig = (void* (*) ()) dlsym(lib, "FcInitLoadConfig");
            auto getFontDirs = (void* (*) (void*) ) dlsym(lib, "FcConfigGetFontDirs");
            auto listNext = (const unsigned char* (*) (void*) ) dlsym(lib, "FcStrListNext");
            auto listDone = (void (*)(void*)) dlsym(lib, "FcStrListDone");
            auto destroyConfig = (void (*)(void*)) dlsym(lib, "FcConfigDestroy");
            if (initConfig && getFontDirs && listNext && listDone && destroyConfig) {
                if (void* config = initConfig()) {
                    if (void* list = getFontDirs(config)) {
                        while (const unsigned char* dir = listNext(list)) {
                            out.emplace_back(reinterpret_cast<const char*>(dir));
                        }
                        listDone(list);
                    }
                    destroyConfig(config);
                }
            }
            dlclose(lib);
#endif
        }
#endif

        std::vector<std::filesystem::path> folders() {
            std::vector<std::filesystem::path> out;
#if defined(_WIN32)
            out.push_back(windowsFontsFolder());
            std::wstring local = winEnv(L"LOCALAPPDATA");
            if (!local.empty()) {
                std::filesystem::path localPath(local);
                out.push_back(localPath / L"Microsoft" / L"Windows" / L"Fonts");
                out.push_back(localPath / L"Microsoft" / L"FontCache" / L"4" / L"CloudFonts");
            }
#else
            const char* home = std::getenv("HOME");
#if defined(__APPLE__)
            out.emplace_back("/System/Library/Fonts");
            out.emplace_back("/Library/Fonts");
            if (home != nullptr && home[0] != '\0') {
                out.push_back(std::filesystem::path(home) / "Library" / "Fonts");
            }
#else
            out.emplace_back("/usr/share/fonts");
            out.emplace_back("/usr/local/share/fonts");
            const char* xdgDataHome = std::getenv("XDG_DATA_HOME");
            if (xdgDataHome != nullptr && xdgDataHome[0] != '\0') {
                out.push_back(std::filesystem::path(xdgDataHome) / "fonts");
            } else if (home != nullptr && home[0] != '\0') {
                out.push_back(std::filesystem::path(home) / ".local" / "share" / "fonts");
            }
            if (home != nullptr && home[0] != '\0') {
                out.push_back(std::filesystem::path(home) / ".fonts");
            }
            appendColonPaths(std::getenv("XDG_DATA_DIRS"), "fonts", out);
            out.emplace_back("/run/host/fonts");
            out.emplace_back("/run/host/user-fonts");
            collectFontconfigDirs(out);
#endif
#endif
            return out;
        }

        std::vector<std::filesystem::path> directFiles() {
            std::vector<std::filesystem::path> out;
#if defined(_WIN32)
            std::filesystem::path winFonts = windowsFontsFolder();
            collectRegistryFonts(HKEY_LOCAL_MACHINE, winFonts, out);
            collectRegistryFonts(HKEY_CURRENT_USER, winFonts, out);
#elif defined(__APPLE__)
            CFArrayRef urls = CTFontManagerCopyAvailableFontURLs();
            if (urls != nullptr) {
                CFIndex count = CFArrayGetCount(urls);
                for (CFIndex i = 0; i < count; i++) {
                    CFURLRef url = (CFURLRef) CFArrayGetValueAtIndex(urls, i);
                    char buffer[4096];
                    if (url != nullptr &&
                        CFURLGetFileSystemRepresentation(url, true, (UInt8*) buffer, sizeof(buffer))) {
                        out.emplace_back(buffer);
                    }
                }
                CFRelease(urls);
            }
#endif
            return out;
        }

        bool fontFile(const std::filesystem::path& path) {
            std::string extension;
            const std::filesystem::path suffix = path.extension();
            for (auto c : suffix.native()) {
                auto code = static_cast<std::make_unsigned_t<decltype(c)>>(c);
                if (code >= 0x80) {
                    return false;
                }
                extension.push_back((char) code);
            }
            extension = lowered(extension);
            return extension == ".ttf" || extension == ".otf" || extension == ".ttc" || extension == ".otc";
        }

        std::string canonicalKey(const std::filesystem::path& path) {
            std::error_code ec;
            std::filesystem::path resolved = std::filesystem::weakly_canonical(path, ec);
            if (ec || resolved.empty()) {
                resolved = path.lexically_normal();
            }
            std::u8string u8 = resolved.u8string();
            std::string key(u8.begin(), u8.end());
#if defined(_WIN32) || defined(__APPLE__)
            for (char& c : key) {
                if (c == '\\') {
                    c = '/';
                } else if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
#endif
            return key;
        }

#if defined(_WIN32)
        struct FileStream {
            HANDLE handle = INVALID_HANDLE_VALUE;
            unsigned long length = 0;

            explicit FileStream(const std::filesystem::path& path) {
                handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                     nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (handle == INVALID_HANDLE_VALUE) {
                    return;
                }
                LARGE_INTEGER size = {};
                if (!GetFileSizeEx(handle, &size) || size.QuadPart < 100 || size.QuadPart > 0x7FFFFFFF) {
                    CloseHandle(handle);
                    handle = INVALID_HANDLE_VALUE;
                    return;
                }
                length = (unsigned long) size.QuadPart;
            }

            ~FileStream() {
                if (handle != INVALID_HANDLE_VALUE) {
                    CloseHandle(handle);
                }
            }

            FileStream(const FileStream&) = delete;
            FileStream& operator=(const FileStream&) = delete;

            bool valid() const {
                return handle != INVALID_HANDLE_VALUE;
            }

            void* descriptor() {
                return handle;
            }

            static unsigned long read(FT_Stream stream, unsigned long offset, unsigned char* buffer,
                                      unsigned long count) {
                HANDLE file = static_cast<HANDLE>(stream->descriptor.pointer);
                LARGE_INTEGER target = {};
                target.QuadPart = (LONGLONG) offset;
                if (!SetFilePointerEx(file, target, nullptr, FILE_BEGIN)) {
                    return count == 0 ? 1UL : 0UL;
                }
                if (count == 0) {
                    return 0UL;
                }
                DWORD got = 0;
                if (!ReadFile(file, buffer, (DWORD) count, &got, nullptr)) {
                    return 0UL;
                }
                return (unsigned long) got;
            }
        };
#else
        struct FileStream {
            std::ifstream in;
            unsigned long length = 0;

            explicit FileStream(const std::filesystem::path& path) : in(path, std::ios::binary) {
                if (!in) {
                    return;
                }
                in.seekg(0, std::ios::end);
                std::streamoff size = in.tellg();
                if (size < 100 || size > 0x7FFFFFFF) {
                    in.close();
                    return;
                }
                length = (unsigned long) size;
            }

            bool valid() const {
                return length >= 100;
            }

            void* descriptor() {
                return &in;
            }

            static unsigned long read(FT_Stream stream, unsigned long offset, unsigned char* buffer,
                                      unsigned long count) {
                std::ifstream* file = static_cast<std::ifstream*>(stream->descriptor.pointer);
                file->clear();
                file->seekg((std::streamoff) offset);
                if (count == 0) {
                    return file->fail() ? 1UL : 0UL;
                }
                file->read((char*) buffer, (std::streamsize) count);
                return (unsigned long) file->gcount();
            }
        };
#endif

        void appendUtf8(std::string& out, char32_t c) {
            if (c < 0x80) {
                out.push_back((char) c);
            } else if (c < 0x800) {
                out.push_back((char) (0xC0 | (c >> 6)));
                out.push_back((char) (0x80 | (c & 0x3F)));
            } else if (c < 0x10000) {
                out.push_back((char) (0xE0 | (c >> 12)));
                out.push_back((char) (0x80 | ((c >> 6) & 0x3F)));
                out.push_back((char) (0x80 | (c & 0x3F)));
            } else {
                out.push_back((char) (0xF0 | (c >> 18)));
                out.push_back((char) (0x80 | ((c >> 12) & 0x3F)));
                out.push_back((char) (0x80 | ((c >> 6) & 0x3F)));
                out.push_back((char) (0x80 | (c & 0x3F)));
            }
        }

        std::string wideText(const FT_SfntName& name) {
            std::string out;
            for (FT_UInt i = 0; i + 1 < name.string_len; i += 2) {
                char32_t c = ((char32_t) name.string[i] << 8) | name.string[i + 1];
                if (c >= 0xD800 && c <= 0xDBFF && i + 3 < name.string_len) {
                    char32_t low = ((char32_t) name.string[i + 2] << 8) | name.string[i + 3];
                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                        i += 2;
                    }
                }
                if (c != 0) {
                    appendUtf8(out, c);
                }
            }
            return trim(out);
        }

        std::string plainText(const FT_SfntName& name) {
            std::string out;
            for (FT_UInt i = 0; i < name.string_len; i++) {
                unsigned char c = name.string[i];
                if (c >= 0x20 && c < 0x7F) {
                    out.push_back((char) c);
                }
            }
            return trim(out);
        }

#if defined(_WIN32)
        std::string mbcsText(const FT_SfntName& name, UINT codepage) {
            std::string packed;
            packed.reserve(name.string_len);
            for (FT_UInt i = 0; i < name.string_len; i++) {
                if (name.string[i] != 0) {
                    packed.push_back((char) name.string[i]);
                }
            }
            if (packed.empty()) {
                return {};
            }
            int chars =
                    MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, packed.data(), (int) packed.size(), nullptr, 0);
            if (chars <= 0) {
                return {};
            }
            std::wstring wide((size_t) chars, L'\0');
            if (MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, packed.data(), (int) packed.size(), wide.data(),
                                    chars) <= 0) {
                return {};
            }
            std::string out;
            for (size_t i = 0; i < wide.size(); i++) {
                char32_t c = wide[i];
                if (c >= 0xD800 && c <= 0xDBFF && i + 1 < wide.size()) {
                    char32_t low = wide[i + 1];
                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
                        i++;
                    }
                }
                if (c != 0) {
                    appendUtf8(out, c);
                }
            }
            return trim(out);
        }
#endif

        int microsoftLanguageRank(FT_UShort languageId) {
            switch (languageId) {
                case 0x0804:
                case 0x1004: return 9;
                case 0x0404:
                case 0x0C04:
                case 0x1404: return 8;
                case 0x0411: return 7;
                case 0x0412: return 6;
                default: return (languageId & 0x03FF) == 0x0009 ? 5 : 3;
            }
        }

        std::string decodeSfntName(const FT_SfntName& name, int& rank) {
            rank = 0;
            if (name.platform_id == TT_PLATFORM_MICROSOFT) {
                if (name.encoding_id == TT_MS_ID_UNICODE_CS || name.encoding_id == TT_MS_ID_UCS_4) {
                    rank = microsoftLanguageRank(name.language_id);
                    return wideText(name);
                }
#if defined(_WIN32)
                UINT cp = 0;
                if (name.encoding_id == TT_MS_ID_PRC) {
                    cp = 936;
                } else if (name.encoding_id == TT_MS_ID_BIG_5) {
                    cp = 950;
                } else if (name.encoding_id == TT_MS_ID_SJIS) {
                    cp = 932;
                } else if (name.encoding_id == TT_MS_ID_WANSUNG) {
                    cp = 949;
                }
                if (cp != 0) {
                    rank = 2;
                    return mbcsText(name, cp);
                }
#endif
            } else if (name.platform_id == TT_PLATFORM_APPLE_UNICODE || name.platform_id == TT_PLATFORM_ISO) {
                rank = 4;
                return wideText(name);
            } else if (name.platform_id == TT_PLATFORM_MACINTOSH) {
                if (name.encoding_id == TT_MAC_ID_ROMAN) {
                    rank = 1;
                    return plainText(name);
                }
#if defined(_WIN32)
                UINT cp = 0;
                if (name.encoding_id == TT_MAC_ID_SIMPLIFIED_CHINESE) {
                    cp = 936;
                } else if (name.encoding_id == TT_MAC_ID_TRADITIONAL_CHINESE) {
                    cp = 950;
                } else if (name.encoding_id == TT_MAC_ID_JAPANESE) {
                    cp = 932;
                } else if (name.encoding_id == TT_MAC_ID_KOREAN) {
                    cp = 949;
                }
                if (cp != 0) {
                    rank = 2;
                    return mbcsText(name, cp);
                }
#endif
            }
            return {};
        }

        struct Named {
            std::string text;
            int rank = 0;
        };

        std::string consider(Named& best, const FT_SfntName& name) {
            int rank = 0;
            std::string text = decodeSfntName(name, rank);
            if (rank > best.rank && !text.empty()) {
                best.rank = rank;
                best.text = text;
            }
            return text;
        }

        struct Names {
            Named family;
            Named style;
            Named wideFamily;
            Named wideStyle;
            std::vector<std::string> aliases;
            std::map<FT_UInt, Named> other;
        };

        Names namesOf(FT_Face face) {
            Names names;
            FT_UInt count = FT_Get_Sfnt_Name_Count(face);
            for (FT_UInt i = 0; i < count; i++) {
                FT_SfntName name;
                if (FT_Get_Sfnt_Name(face, i, &name) != 0 || name.string == nullptr || name.string_len == 0) {
                    continue;
                }
                switch (name.name_id) {
                    case NAME_FAMILY: {
                        std::string decoded = consider(names.family, name);
                        if (!decoded.empty()) {
                            names.aliases.push_back(std::move(decoded));
                        }
                        break;
                    }
                    case NAME_STYLE: consider(names.style, name); break;
                    case NAME_WIDE_FAMILY: {
                        std::string decoded = consider(names.wideFamily, name);
                        if (!decoded.empty()) {
                            names.aliases.push_back(std::move(decoded));
                        }
                        break;
                    }
                    case NAME_WIDE_STYLE: consider(names.wideStyle, name); break;
                    default:
                        if (name.name_id >= 256) {
                            consider(names.other[name.name_id], name);
                        }
                        break;
                }
            }
            return names;
        }

        bool hasTextGlyphs(FT_Face face) {
            if (FT_Get_Char_Index(face, 'a') != 0) {
                return true;
            }
            if (FT_Get_Char_Index(face, 'A') != 0 && FT_Get_Char_Index(face, 'E') != 0) {
                return true;
            }
            for (FT_ULong code : {0x4E00UL, 0x4E2DUL, 0x7684UL, 0x3042UL, 0x30A2UL, 0xAC00UL, 0x0410UL}) {
                if (FT_Get_Char_Index(face, code) != 0) {
                    return true;
                }
            }
            return false;
        }

        bool isGenericRegular(std::string_view style) {
            std::string low = lowered(style);
            return low == "regular" || low == "normal" || low == "roman" || low == "book" || low == "常规" ||
                    low == "标准";
        }

        std::string stripFamilyPrefix(std::string_view full, std::string_view prefix) {
            if (full.size() <= prefix.size()) {
                return {};
            }
            if (lowered(full.substr(0, prefix.size())) != lowered(prefix)) {
                return {};
            }
            size_t pos = prefix.size();
            while (pos < full.size() &&
                   (full[pos] == ' ' || full[pos] == '-' || full[pos] == '_' || (unsigned char) full[pos] <= 0x20)) {
                pos++;
            }
            return trim(full.substr(pos));
        }

        std::string weightLabel(int heft, bool italic) {
            const char* base = "Regular";
            if (heft < 150) {
                base = "Thin";
            } else if (heft < 250) {
                base = "ExtraLight";
            } else if (heft < 350) {
                base = "Light";
            } else if (heft < 450) {
                base = "Regular";
            } else if (heft < 550) {
                base = "Medium";
            } else if (heft < 650) {
                base = "SemiBold";
            } else if (heft < 750) {
                base = "Bold";
            } else if (heft < 850) {
                base = "ExtraBold";
            } else {
                base = "Black";
            }
            if (!italic) {
                return base;
            }
            return heft >= 350 && heft < 450 ? std::string("Italic") : std::string(base) + " Italic";
        }

        void addAlias(Family& entry, std::string_view candidate) {
            std::string cleaned = trim(candidate);
            if (cleaned.empty() || cleaned[0] == '.' || cleaned[0] == '@') {
                return;
            }
            std::string low = lowered(cleaned);
            if (low == lowered(entry.name)) {
                return;
            }
            std::string_view rest(entry.alias);
            while (!rest.empty()) {
                size_t sep = rest.find('\n');
                std::string_view item = sep == std::string_view::npos ? rest : rest.substr(0, sep);
                if (lowered(item) == low) {
                    return;
                }
                if (sep == std::string_view::npos) {
                    break;
                }
                rest.remove_prefix(sep + 1);
            }
            if (!entry.alias.empty()) {
                entry.alias.push_back('\n');
            }
            entry.alias.append(cleaned);
        }

        void describe(FT_Library library, FT_Face face, const std::string& file, int index,
                      std::map<std::string, Family>& found) {
            if (!FT_IS_SCALABLE(face) || FT_Select_Charmap(face, FT_ENCODING_UNICODE) != 0 || !hasTextGlyphs(face)) {
                return;
            }
            Names names = namesOf(face);
            bool usedWideFamily = !names.wideFamily.text.empty();
            std::string family = usedWideFamily ? names.wideFamily.text : names.family.text;
            std::string style = !names.wideStyle.text.empty() ? names.wideStyle.text : names.style.text;
            if (family.empty() && face->family_name != nullptr) {
                family = trim(face->family_name);
            }
            if (style.empty() && face->style_name != nullptr) {
                style = trim(face->style_name);
            }
            if (family.empty() || family[0] == '.' || family[0] == '@') {
                return;
            }
            bool italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
            int heft = (face->style_flags & FT_STYLE_FLAG_BOLD) != 0 ? 700 : 400;
            if (TT_OS2* table = static_cast<TT_OS2*>(FT_Get_Sfnt_Table(face, FT_SFNT_OS2))) {
                if (table->usWeightClass >= 1 && table->usWeightClass <= 1000) {
                    heft = table->usWeightClass;
                }
                if ((table->fsSelection & 0x0201U) != 0) {
                    italic = true;
                }
            }
            if (usedWideFamily && names.wideStyle.text.empty() && !names.family.text.empty()) {
                std::string sub = stripFamilyPrefix(names.family.text, names.wideFamily.text);
                if (!sub.empty()) {
                    if (style.empty() || isGenericRegular(style)) {
                        style = sub;
                        std::string lowStyle = lowered(style);
                        if (italic && lowStyle.find("italic") == std::string::npos &&
                            lowStyle.find("oblique") == std::string::npos) {
                            style += " Italic";
                        }
                    } else if (lowered(style).find(lowered(sub)) == std::string::npos) {
                        style = sub + " " + style;
                    }
                }
            }
            if (style.empty()) {
                style = weightLabel(heft, italic);
            }
            Family& entry = found[lowered(family)];
            if (entry.name.empty()) {
                entry.name = family;
            }
            for (const std::string& alias : names.aliases) {
                addAlias(entry, alias);
            }
            if (face->family_name != nullptr) {
                addAlias(entry, face->family_name);
            }

            auto add = [&](const std::string& label, int faceIndex, int weight, int weighs, bool itemItalic) {
                std::string finalLabel = label.empty() ? weightLabel(weighs, itemItalic) : label;
                auto findCollision = [&](std::string_view candidate) -> const Style* {
                    std::string low = lowered(candidate);
                    for (const Style& known : entry.styles) {
                        if (lowered(known.name) == low) {
                            return &known;
                        }
                    }
                    return nullptr;
                };
                if (const Style* hit = findCollision(finalLabel)) {
                    if (hit->italic == itemItalic && std::abs(hit->heft - weighs) < 15) {
                        return;
                    }
                    std::string synthesized = weightLabel(weighs, itemItalic);
                    const Style* secondHit = findCollision(synthesized);
                    if (secondHit == nullptr) {
                        finalLabel = std::move(synthesized);
                    } else if (secondHit->italic == itemItalic && std::abs(secondHit->heft - weighs) < 15) {
                        return;
                    } else {
                        finalLabel = label + " " + std::to_string(weighs);
                        if (findCollision(finalLabel) != nullptr) {
                            return;
                        }
                    }
                }
                Style item;
                item.name = std::move(finalLabel);
                item.file = file;
                item.face = faceIndex;
                item.weight = weight;
                item.heft = weighs;
                item.italic = itemItalic;
                entry.styles.push_back(std::move(item));
            };

            FT_MM_Var* axes = nullptr;
            bool listedStyles = false;
            if (FT_HAS_MULTIPLE_MASTERS(face) && FT_Get_MM_Var(face, &axes) == 0 && axes != nullptr) {
                int wghtAxis = -1;
                int italAxis = -1;
                int slntAxis = -1;
                for (FT_UInt axis = 0; axis < axes->num_axis; axis++) {
                    FT_Tag tag = axes->axis[axis].tag;
                    if (tag == FT_MAKE_TAG('w', 'g', 'h', 't')) {
                        wghtAxis = (int) axis;
                    } else if (tag == FT_MAKE_TAG('i', 't', 'a', 'l')) {
                        italAxis = (int) axis;
                    } else if (tag == FT_MAKE_TAG('s', 'l', 'n', 't')) {
                        slntAxis = (int) axis;
                    }
                }
                if (axes->num_namedstyles > 0) {
                    for (int pass = 0; pass < 2; pass++) {
                        for (FT_UInt i = 0; i < axes->num_namedstyles; i++) {
                            bool defaultRest = true;
                            for (FT_UInt rest = 0; rest < axes->num_axis; rest++) {
                                if ((int) rest == wghtAxis || (int) rest == italAxis || (int) rest == slntAxis) {
                                    continue;
                                }
                                if (axes->namedstyle[i].coords[rest] != axes->axis[rest].def) {
                                    defaultRest = false;
                                    break;
                                }
                            }
                            if ((pass == 0) != defaultRest) {
                                continue;
                            }
                            int instWeight = wghtAxis >= 0
                                    ? std::clamp((int) std::lround(axes->namedstyle[i].coords[wghtAxis] / 65536.0), 1,
                                                 1000)
                                    : heft;
                            bool instItalic = italic ||
                                    (italAxis >= 0 && axes->namedstyle[i].coords[italAxis] >= 32768) ||
                                    (slntAxis >= 0 && axes->namedstyle[i].coords[slntAxis] != 0);
                            FT_UInt id = axes->namedstyle[i].strid;
                            std::string text = id == NAME_STYLE ? names.style.text
                                    : id == NAME_WIDE_STYLE     ? names.wideStyle.text
                                                                : std::string();
                            auto label = names.other.find(id);
                            if (text.empty() && label != names.other.end()) {
                                text = label->second.text;
                            }
                            if (text.empty()) {
                                text = weightLabel(instWeight, instItalic);
                            }
                            int instFace = index | ((int) (i + 1) << 16);
                            add(text, instFace, wghtAxis >= 0 ? instWeight : 0, instWeight, instItalic);
                            listedStyles = true;
                        }
                    }
                } else if (wghtAxis >= 0) {
                    int minW = std::clamp((int) std::lround(axes->axis[wghtAxis].minimum / 65536.0), 1, 1000);
                    int maxW = std::clamp((int) std::lround(axes->axis[wghtAxis].maximum / 65536.0), 1, 1000);
                    if (minW < maxW) {
                        for (int stop : {100, 200, 300, 400, 500, 600, 700, 800, 900}) {
                            if (stop >= minW && stop <= maxW) {
                                add(weightLabel(stop, italic), index, stop, stop, italic);
                                listedStyles = true;
                            }
                        }
                    }
                }
                FT_Done_MM_Var(library, axes);
            }
            if (!listedStyles) {
                add(style, index, 0, heft, italic);
            }
        }

        void scanFile(FT_Library library, const std::filesystem::path& path, std::map<std::string, Family>& found) {
            FileStream reader(path);
            if (!reader.valid()) {
                return;
            }
            FT_StreamRec stream = {};
            stream.size = reader.length;
            stream.descriptor.pointer = reader.descriptor();
            stream.read = FileStream::read;
            FT_Open_Args args = {};
            args.flags = FT_OPEN_STREAM;
            args.stream = &stream;
            std::u8string wide = path.u8string();
            std::string file(wide.begin(), wide.end());
            FT_Face face = nullptr;
            if (FT_Open_Face(library, &args, -1, &face) != 0) {
                return;
            }
            long faces = std::min(face->num_faces, FACE_LIMIT);
            FT_Done_Face(face);
            for (long i = 0; i < faces && !stopping; i++) {
                if (FT_Open_Face(library, &args, i, &face) != 0) {
                    continue;
                }
                describe(library, face, file, (int) i, found);
                FT_Done_Face(face);
            }
        }

        bool firstByteWide(const std::string& text) {
            return !text.empty() && ((unsigned char) text[0] & 0x80) != 0;
        }

        void scan() {
            FT_Library library = nullptr;
            std::map<std::string, Family> found;
            if (FT_Init_FreeType(&library) == 0) {
                std::set<std::string> seen;
                auto considerFile = [&](const std::filesystem::path& path) {
                    try {
                        if (seen.insert(canonicalKey(path)).second) {
                            scanFile(library, path, found);
                        }
                    } catch (const std::exception&) {
                    }
                };
                constexpr auto walkOpts = std::filesystem::directory_options::skip_permission_denied |
                        std::filesystem::directory_options::follow_directory_symlink;
                for (const std::filesystem::path& folder : folders()) {
                    std::error_code error;
                    std::filesystem::recursive_directory_iterator walk(folder, walkOpts, error);
                    std::filesystem::recursive_directory_iterator end;
                    while (!error && walk != end && !stopping) {
                        if (walk.depth() >= WALK_DEPTH_LIMIT) {
                            walk.disable_recursion_pending();
                        }
                        const std::filesystem::path& path = walk->path();
                        std::error_code status;
                        if (fontFile(path) && walk->is_regular_file(status)) {
                            considerFile(path);
                        }
                        walk.increment(error);
                    }
                }
                for (const std::filesystem::path& path : directFiles()) {
                    if (stopping) {
                        break;
                    }
                    std::error_code status;
                    if (fontFile(path) && std::filesystem::is_regular_file(path, status)) {
                        considerFile(path);
                    }
                }
                FT_Done_FreeType(library);
            }
            std::vector<Family> out;
            out.reserve(found.size());
            for (auto& [key, family] : found) {
                std::stable_sort(family.styles.begin(), family.styles.end(), [](const Style& a, const Style& b) {
                    return a.italic != b.italic ? !a.italic : a.heft < b.heft;
                });
                out.push_back(std::move(family));
            }
            std::stable_sort(out.begin(), out.end(), [](const Family& a, const Family& b) {
                bool wideA = firstByteWide(a.name);
                bool wideB = firstByteWide(b.name);
                return wideA != wideB ? wideA : lowered(a.name) < lowered(b.name);
            });
            {
                std::lock_guard<std::mutex> guard(lock);
                scanned = std::move(out);
            }
            finished = true;
        }
    }

    void load() {
        if (started) {
            return;
        }
        started = true;
        worker = std::thread(scan);
    }

    bool ready() {
        if (!taken && finished) {
            std::lock_guard<std::mutex> guard(lock);
            listed = std::move(scanned);
            taken = true;
        }
        return taken;
    }

    const std::vector<Family>& families() {
        ready();
        return listed;
    }

    const Style* pick(const Family& family, int heft) {
        const Style* best = nullptr;
        int distance = 0;
        for (const Style& style : family.styles) {
            int away = std::abs(style.heft - heft) + (style.italic ? 2000 : 0);
            if (best == nullptr || away < distance) {
                best = &style;
                distance = away;
            }
        }
        return best;
    }
}
