#include "app/system/Platform.h"

#include <cstdlib>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <winrt/base.h>
#else
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace Platform {

    namespace {
#ifndef _WIN32
        void spawn(const char* program, const std::string& argument, const char* flag) {
            std::string programText = program;
            std::string flagText = flag != nullptr ? flag : "";
            std::string argumentText = argument;
            char* argv[4] = {programText.data(), nullptr, nullptr, nullptr};
            if (flag != nullptr) {
                argv[1] = flagText.data();
                argv[2] = argumentText.data();
            } else {
                argv[1] = argumentText.data();
            }
            pid_t pid = 0;
            if (posix_spawnp(&pid, program, nullptr, nullptr, argv, environ) == 0) {
                int status = 0;
                waitpid(pid, &status, WNOHANG);
            }
        }
#endif
    }

#ifdef _WIN32
    namespace {
        constexpr wchar_t APP_ID[] = L"BMusic.Desktop";

        void registerShortcut(const wchar_t* executable) {
            PWSTR programs = nullptr;
            if (FAILED(SHGetKnownFolderPath(FOLDERID_Programs, KF_FLAG_CREATE, nullptr, &programs))) {
                return;
            }
            auto path = std::filesystem::path(programs) / L"B Music.lnk";
            CoTaskMemFree(programs);
            winrt::com_ptr<IShellLinkW> link;
            if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(link.put())))) {
                return;
            }
            auto file = link.try_as<IPersistFile>();
            auto properties = link.try_as<IPropertyStore>();
            if (!file || !properties) {
                return;
            }
            if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
                if (FAILED(file->Load(path.c_str(), STGM_READWRITE))) {
                    return;
                }
                PROPVARIANT value{};
                properties->GetValue(PKEY_AppUserModel_ID, &value);
                bool ours = value.vt == VT_LPWSTR && value.pwszVal && wcscmp(value.pwszVal, APP_ID) == 0;
                PropVariantClear(&value);
                wchar_t target[MAX_PATH]{};
                if (FAILED(link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH))) {
                    return;
                }
                bool same = _wcsicmp(target, executable) == 0;
                if ((ours && same) || (!ours && !same)) {
                    return;
                }
            }
            PROPVARIANT id{};
            id.vt = VT_LPWSTR;
            id.pwszVal = const_cast<wchar_t*>(APP_ID);
            if (SUCCEEDED(link->SetPath(executable)) && SUCCEEDED(properties->SetValue(PKEY_AppUserModel_ID, id)) &&
                SUCCEEDED(properties->Commit()) && SUCCEEDED(file->Save(path.c_str(), TRUE))) {
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str(), nullptr);
            }
        }
    }

    void registerAppIdentity() {
        SetCurrentProcessExplicitAppUserModelID(APP_ID);
        wchar_t executable[MAX_PATH]{};
        DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
        if (length && length < MAX_PATH && SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
            registerShortcut(executable);
            CoUninitialize();
        }
    }
#endif

    std::filesystem::path musicFolder() {
#ifdef _WIN32
        PWSTR raw = nullptr;
        std::filesystem::path out;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Music, 0, nullptr, &raw)) && raw != nullptr) {
            out = std::filesystem::path(raw);
        }
        if (raw != nullptr) {
            CoTaskMemFree(raw);
        }
        if (out.empty()) {
            const wchar_t* profile = _wgetenv(L"USERPROFILE");
            out = profile != nullptr ? std::filesystem::path(profile) / L"Music" : std::filesystem::current_path();
        }
        return out;
#else
        const char* home = std::getenv("HOME");
        return home != nullptr ? std::filesystem::path(home) / "Music" : std::filesystem::current_path();
#endif
    }

    std::filesystem::path videosFolder() {
#ifdef _WIN32
        PWSTR raw = nullptr;
        std::filesystem::path out;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &raw)) && raw != nullptr) {
            out = std::filesystem::path(raw);
        }
        if (raw != nullptr) {
            CoTaskMemFree(raw);
        }
        if (out.empty()) {
            const wchar_t* profile = _wgetenv(L"USERPROFILE");
            out = profile != nullptr ? std::filesystem::path(profile) / L"Videos" : std::filesystem::current_path();
        }
        return out;
#else
        const char* home = std::getenv("HOME");
#ifdef __APPLE__
        return home != nullptr ? std::filesystem::path(home) / "Movies" : std::filesystem::current_path();
#else
        return home != nullptr ? std::filesystem::path(home) / "Videos" : std::filesystem::current_path();
#endif
#endif
    }

    std::filesystem::path downloadsFolder() {
#ifdef _WIN32
        PWSTR raw = nullptr;
        std::filesystem::path out;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &raw)) && raw != nullptr) {
            out = std::filesystem::path(raw);
        }
        if (raw != nullptr) {
            CoTaskMemFree(raw);
        }
        if (out.empty()) {
            const wchar_t* profile = _wgetenv(L"USERPROFILE");
            out = profile != nullptr ? std::filesystem::path(profile) / L"Downloads" : std::filesystem::path();
        }
        return out;
#else
        const char* home = std::getenv("HOME");
        return home != nullptr ? std::filesystem::path(home) / "Downloads" : std::filesystem::path();
#endif
    }

    std::vector<std::filesystem::path> musicLibrary() {
        std::vector<std::filesystem::path> out;
#ifdef _WIN32
        HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IShellLibrary* library = nullptr;
        if (SUCCEEDED(SHLoadLibraryFromKnownFolder(FOLDERID_MusicLibrary, STGM_READ, IID_PPV_ARGS(&library)))) {
            IShellItemArray* items = nullptr;
            if (SUCCEEDED(library->GetFolders(LFF_FORCEFILESYSTEM, IID_PPV_ARGS(&items)))) {
                DWORD count = 0;
                items->GetCount(&count);
                for (DWORD i = 0; i < count; i++) {
                    IShellItem* item = nullptr;
                    if (FAILED(items->GetItemAt(i, &item)) || item == nullptr) {
                        continue;
                    }
                    PWSTR raw = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) && raw != nullptr) {
                        out.emplace_back(raw);
                    }
                    if (raw != nullptr) {
                        CoTaskMemFree(raw);
                    }
                    item->Release();
                }
                items->Release();
            }
            library->Release();
        }
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
#endif
        return out;
    }

    std::vector<Drive> fixedDrives() {
        std::vector<Drive> out;
#ifdef _WIN32
        DWORD mask = GetLogicalDrives();
        for (int i = 0; i < 26; i++) {
            if ((mask & (1u << i)) == 0) {
                continue;
            }
            wchar_t root[4] = {(wchar_t) (L'A' + i), L':', L'\\', 0};
            if (GetDriveTypeW(root) != DRIVE_FIXED) {
                continue;
            }
            ULARGE_INTEGER available{};
            Drive drive;
            drive.root = root;
            if (GetDiskFreeSpaceExW(root, &available, nullptr, nullptr)) {
                drive.free = available.QuadPart;
            }
            out.push_back(drive);
        }
#endif
        return out;
    }

    std::string systemProxy() {
        std::string server;
#ifdef _WIN32
        const wchar_t* key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings";
        DWORD enabled = 0;
        DWORD size = sizeof(enabled);
        if (RegGetValueW(HKEY_CURRENT_USER, key, L"ProxyEnable", RRF_RT_REG_DWORD, nullptr, &enabled, &size) !=
                    ERROR_SUCCESS ||
            enabled == 0) {
            return std::string();
        }
        wchar_t value[512] = {};
        size = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, key, L"ProxyServer", RRF_RT_REG_SZ, nullptr, value, &size) !=
            ERROR_SUCCESS) {
            return std::string();
        }
        for (const wchar_t* c = value; *c != 0; c++) {
            server += *c < 0x80 ? (char) *c : '?';
        }
        if (server.find('=') != std::string::npos) {
            std::string chosen;
            std::string scheme = "http://";
            for (const char* wanted : {"https=", "http=", "socks="}) {
                size_t at = server.find(wanted);
                if (at == std::string::npos) {
                    continue;
                }
                size_t start = at + std::char_traits<char>::length(wanted);
                size_t end = server.find(';', start);
                chosen = server.substr(start, end == std::string::npos ? std::string::npos : end - start);
                if (std::string(wanted) == "socks=") {
                    scheme = "socks5://";
                }
                break;
            }
            server = chosen.empty() ? std::string() : scheme + chosen;
        }
#else
        for (const char* name : {"https_proxy", "HTTPS_PROXY", "http_proxy", "HTTP_PROXY", "all_proxy", "ALL_PROXY"}) {
            const char* value = std::getenv(name);
            if (value != nullptr && *value != 0) {
                server = value;
                break;
            }
        }
#endif
        while (!server.empty() && (server.back() == ' ' || server.back() == ';')) {
            server.pop_back();
        }
        if (!server.empty() && server.find("://") == std::string::npos) {
            server = "http://" + server;
        }
        return server;
    }

    void open(const std::filesystem::path& path) {
#ifdef _WIN32
        ShellExecuteW(nullptr, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
        spawn("/usr/bin/open", path.string(), nullptr);
#else
        spawn("xdg-open", path.string(), nullptr);
#endif
    }

    void openUrl(const std::string& url) {
        if (!url.starts_with("https://") && !url.starts_with("http://")) {
            return;
        }
#ifdef _WIN32
        ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
        spawn("/usr/bin/open", url, nullptr);
#else
        spawn("xdg-open", url, nullptr);
#endif
    }

    void reveal(const std::filesystem::path& path) {
#ifdef _WIN32
        HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        PIDLIST_ABSOLUTE item = ILCreateFromPathW(path.wstring().c_str());
        if (item != nullptr) {
            SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
            ILFree(item);
        } else {
            open(path.parent_path());
        }
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
#elif defined(__APPLE__)
        spawn("/usr/bin/open", path.string(), "-R");
#else
        open(path.parent_path());
#endif
    }
}
