#include "app/system/LaunchArgs.h"
#include "app/music/Links.h"
#include "app/system/About.h"
#include "app/system/AppInfo.h"
#include "app/system/Text.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <string_view>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>
#endif

namespace LaunchArgs {

    namespace {
        Options activeOptions;

        std::string trimAscii(std::string_view input) {
            size_t begin = 0;
            size_t end = input.size();
            while (begin < end && std::isspace(static_cast<unsigned char>(input[begin])) != 0) {
                ++begin;
            }
            while (end > begin && std::isspace(static_cast<unsigned char>(input[end - 1])) != 0) {
                --end;
            }
            return std::string(input.substr(begin, end - begin));
        }

        std::string toLowerAscii(std::string_view input) {
            std::string out(input);
            std::transform(out.begin(), out.end(), out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        bool normalizeProxyUrl(std::string_view raw, std::string& normalized, std::string& error) {
            std::string value = trimAscii(raw);
            if (value.empty()) {
                error = "选项 --proxy 的代理地址不能为空";
                return false;
            }
            for (unsigned char c : value) {
                if (c < 0x20 || c == 0x7F || std::isspace(c) != 0) {
                    error = "代理地址包含无效字符: " + value;
                    return false;
                }
            }

            constexpr std::array<std::string_view, 6> ALLOWED_SCHEMES = {
                    "http", "https", "socks4", "socks4a", "socks5", "socks5h",
            };

            size_t schemeEnd = value.find("://");
            if (schemeEnd != std::string::npos) {
                std::string scheme = toLowerAscii(std::string_view(value).substr(0, schemeEnd));
                bool allowed = std::find(ALLOWED_SCHEMES.begin(), ALLOWED_SCHEMES.end(), scheme) !=
                        ALLOWED_SCHEMES.end();
                if (!allowed) {
                    error = "不支持的代理协议: " + value;
                    return false;
                }
                std::string_view rest = std::string_view(value).substr(schemeEnd + 3);
                if (rest.empty() || rest.front() == '/' || rest.front() == ':') {
                    error = "代理地址缺少主机名: " + value;
                    return false;
                }
                normalized = scheme + "://" + std::string(rest);
                return true;
            }

            if (value.front() == '/' || value.front() == ':') {
                error = "代理地址格式无效: " + value;
                return false;
            }
            normalized = "http://" + value;
            return true;
        }

        bool consumeOptionValue(const std::vector<std::string>& args, size_t& index, std::string_view name,
                                std::string& outValue, bool& matched, std::string& error) {
            const std::string& arg = args[index];
            if (arg == name) {
                matched = true;
                if (index + 1 >= args.size()) {
                    error = std::string("选项 ") + std::string(name) + " 缺少参数值";
                    return false;
                }
                const std::string& next = args[index + 1];
                if (next.size() > 1 && next.front() == '-') {
                    error = std::string("选项 ") + std::string(name) + " 缺少参数值";
                    return false;
                }
                outValue = args[++index];
                return true;
            }
            if (arg.size() > name.size() && arg.compare(0, name.size(), name) == 0 && arg[name.size()] == '=') {
                matched = true;
                outValue = arg.substr(name.size() + 1);
                return true;
            }
            matched = false;
            return true;
        }

#if defined(_WIN32)
        bool writeToHandle(HANDLE handle, const std::string& text) {
            if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
                return false;
            }
            DWORD fileType = GetFileType(handle);
            if (fileType == FILE_TYPE_UNKNOWN) {
                return false;
            }
            if (fileType == FILE_TYPE_CHAR) {
                std::wstring wide = Text::widen(text);
                DWORD written = 0;
                return WriteConsoleW(handle, wide.data(), static_cast<DWORD>(wide.size()), &written, nullptr) != FALSE;
            }
            DWORD written = 0;
            return WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != FALSE;
        }
#endif
    }

    std::vector<std::string> collect(int argc, char** argv) {
        std::vector<std::string> out;
#if defined(_WIN32)
        int wargc = 0;
        LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
        if (wargv != nullptr) {
            for (int i = 1; i < wargc; ++i) {
                out.push_back(Text::narrow(wargv[i]));
            }
            LocalFree(wargv);
            return out;
        }
#endif
        for (int i = 1; i < argc; ++i) {
            if (argv[i] != nullptr) {
                out.emplace_back(argv[i]);
            }
        }
        return out;
    }

    ParseResult parse(const std::vector<std::string>& args) {
        ParseResult result;
        bool stopOptions = false;
        bool sawProxy = false;
        bool sawNoProxy = false;

        for (size_t i = 0; i < args.size(); ++i) {
            const std::string& arg = args[i];
            if (!stopOptions && arg == "--") {
                stopOptions = true;
                continue;
            }
            if (!stopOptions && arg.starts_with("-") && arg != "-") {
                if (arg == "-h" || arg == "--help") {
                    result.ok = true;
                    result.options = Options{};
                    result.options.showHelp = true;
                    return result;
                }
                if (arg == "-v" || arg == "--version") {
                    result.ok = true;
                    result.options = Options{};
                    result.options.showVersion = true;
                    return result;
                }
                if (arg == "--minimized") {
                    result.options.startMinimized = true;
                    continue;
                }
                if (arg == "--tray") {
                    result.options.startInTray = true;
                    continue;
                }
                if (arg == "--mini") {
                    result.options.startMini = true;
                    continue;
                }
                if (arg == "--play") {
                    result.options.autoPlay = true;
                    continue;
                }
                if (arg == "--no-proxy") {
                    sawNoProxy = true;
                    continue;
                }

                std::string value;
                bool matched = false;
                if (!consumeOptionValue(args, i, "--data-dir", value, matched, result.error)) {
                    result.ok = false;
                    if (result.error == "选项 --data-dir 缺少参数值") {
                        result.error = "选项 --data-dir 缺少目录路径";
                    }
                    return result;
                }
                if (matched) {
                    if (value.empty()) {
                        result.ok = false;
                        result.error = "选项 --data-dir 缺少目录路径";
                        return result;
                    }
                    std::error_code ec;
                    std::filesystem::path dir = std::filesystem::absolute(Text::toPath(value), ec);
                    if (ec) {
                        result.ok = false;
                        result.error = "--data-dir 路径无效: " + value;
                        return result;
                    }
                    if (std::filesystem::exists(dir, ec) && !ec && !std::filesystem::is_directory(dir, ec)) {
                        result.ok = false;
                        result.error = "--data-dir 指向的路径不是目录: " + value;
                        return result;
                    }
                    result.options.dataDir = std::move(dir);
                    continue;
                }

                if (!consumeOptionValue(args, i, "--proxy", value, matched, result.error)) {
                    result.ok = false;
                    if (result.error == "选项 --proxy 缺少参数值") {
                        result.error = "选项 --proxy 缺少代理地址";
                    }
                    return result;
                }
                if (matched) {
                    if (value.empty()) {
                        result.ok = false;
                        result.error = "选项 --proxy 缺少代理地址";
                        return result;
                    }
                    std::string normalized;
                    if (!normalizeProxyUrl(value, normalized, result.error)) {
                        result.ok = false;
                        return result;
                    }
                    result.options.proxyUrl = std::move(normalized);
                    sawProxy = true;
                    continue;
                }

                result.ok = false;
                result.error = "未知启动参数: " + arg;
                return result;
            }

            if (Links::parse(arg).kind != Links::Kind::None || Links::shortened(arg)) {
                result.options.links.push_back(arg);
                continue;
            }

            std::error_code ec;
            std::filesystem::path file = Text::toPath(arg);
            if (std::filesystem::is_regular_file(file, ec) && !ec) {
                std::filesystem::path abs = std::filesystem::absolute(file, ec);
                result.options.files.push_back(ec ? std::move(file) : std::move(abs));
                continue;
            }

            result.ok = false;
            result.error = "找不到本地文件或无法识别的链接: " + arg;
            return result;
        }

        if (sawProxy && sawNoProxy) {
            result.ok = false;
            result.error = "--proxy 与 --no-proxy 不能同时使用";
            return result;
        }
        if (result.options.startMinimized && result.options.startInTray) {
            result.ok = false;
            result.error = "--minimized 与 --tray 不能同时使用";
            return result;
        }

        if (sawProxy) {
            result.options.proxyMode = ProxyMode::Custom;
        } else if (sawNoProxy) {
            result.options.proxyMode = ProxyMode::Direct;
        } else {
            result.options.proxyMode = ProxyMode::Default;
        }
        return result;
    }

    std::string versionText() {
        std::string out = std::string(AppInfo::NAME) + " " + About::versionLabel() + "\n";
        out += "an open-source music player\n";

        auto appendSection = [&out](const char* title, const auto& links, bool parenthesizeValue) {
            out += "\n";
            out += title;
            out += ":\n";
            for (const About::Link& link : links) {
                out += "  ";
                if (link.name != nullptr) {
                    out += link.name;
                }
                if (link.value != nullptr && *link.value != '\0') {
                    if (parenthesizeValue) {
                        out += " (";
                        out += link.value;
                        out += ")";
                    } else {
                        out += ": ";
                        out += link.value;
                    }
                }
                if (link.url != nullptr && *link.url != '\0') {
                    out += " - ";
                    out += link.url;
                }
                out += "\n";
            }
        };

        appendSection("项目", About::PROJECT, false);
        appendSection("鸣谢", About::THANKS, false);
        appendSection("开源组件", About::CREDITS, true);
        return out;
    }

    std::string usageText() {
        return std::string(AppInfo::NAME) +
                " 启动参数说明\n"
                "\n"
                "用法:\n"
                "  b-music [选项] [--] [文件或网易云链接...]\n"
                "\n"
                "选项:\n"
                "  -h, --help          显示此帮助信息并退出\n"
                "  -v, --version       显示应用版本与关于信息并退出\n"
                "  --minimized         以最小化状态启动窗口\n"
                "  --tray              启动到系统托盘\n"
                "  --mini              以迷你播放器模式启动\n"
                "  --play              启动后自动播放\n"
                "  --data-dir <path>   指定运行时数据目录\n"
                "  --proxy <url>       本次启动覆盖网络代理\n"
                "  --no-proxy          本次启动强制直连，禁用系统及环境变量代理\n"
                "  --                  停止选项解析，后续参数按位置参数处理\n"
                "\n"
                "位置参数:\n"
                "  <file|url>...       本地音频文件路径或网易云音乐链接\n"
                "\n"
                "示例:\n"
                "  b-music --mini --play\n"
                "  b-music --data-dir D:\\b-music-dev --no-proxy\n"
                "  b-music --proxy http://127.0.0.1:7890 https://music.163.com/song?id=186016\n"
                "  b-music \"D:\\Music\\example.flac\"\n";
    }

    void writeMessage(const std::string& text, bool isError) {
#if defined(_WIN32)
        DWORD stdId = isError ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE;
        if (writeToHandle(GetStdHandle(stdId), text)) {
            return;
        }
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            bool wrote = writeToHandle(GetStdHandle(stdId), text);
            FreeConsole();
            if (wrote) {
                return;
            }
        }
        MessageBoxW(nullptr, Text::widen(text).c_str(), Text::widen(AppInfo::NAME).c_str(),
                    MB_OK | (isError ? MB_ICONERROR : MB_ICONINFORMATION));
#else
        FILE* out = isError ? stderr : stdout;
        std::fwrite(text.data(), 1, text.size(), out);
        std::fflush(out);
#endif
    }

    void set(Options options) {
        activeOptions = std::move(options);
    }

    const Options& current() {
        return activeOptions;
    }
}
