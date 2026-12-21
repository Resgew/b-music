#include "UiHttp.h"

#include <chrono>
#include <cwchar>
#include <mutex>
#include <optional>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <core/network/ca_bundle.hpp>
#include <curl/curl.h>
#endif

namespace UiHttp {

    namespace {
        std::mutex proxyLock;
        bool proxyDisabled = false;
        std::string proxyUrl;
    }

    void setProxyOverride(bool disable, const std::string& url) {
        std::lock_guard<std::mutex> guard(proxyLock);
        proxyDisabled = disable;
        proxyUrl = disable ? std::string() : url;
    }

#if defined(_WIN32)
    static std::wstring utf8_to_wide(const std::string& text) {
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

    static HINTERNET sharedSession() {
        static HINTERNET session = [] {
            bool disable = false;
            std::string url;
            {
                std::lock_guard<std::mutex> guard(proxyLock);
                disable = proxyDisabled;
                url = proxyUrl;
            }
            HINTERNET opened = nullptr;
            if (disable) {
                opened = WinHttpOpen(L"Java/17", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
            } else if (!url.empty()) {
                std::string stripped;
                if (url.starts_with("http://")) {
                    stripped = url.substr(7);
                } else if (url.starts_with("https://")) {
                    stripped = url.substr(8);
                }
                while (!stripped.empty() && stripped.back() == '/') {
                    stripped.pop_back();
                }
                if (!stripped.empty()) {
                    std::wstring named = utf8_to_wide(stripped);
                    opened = WinHttpOpen(L"Java/17", WINHTTP_ACCESS_TYPE_NAMED_PROXY, named.c_str(),
                                         WINHTTP_NO_PROXY_BYPASS, 0);
                }
            }
            if (!opened && !disable) {
                opened = WinHttpOpen(L"Java/17", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
            }
            if (!opened && !disable) {
                opened = WinHttpOpen(L"Java/17", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
            }
            if (opened) {
                DWORD connections = 16;
                WinHttpSetOption(opened, WINHTTP_OPTION_MAX_CONNS_PER_SERVER, &connections, sizeof(connections));
            }
            return opened;
        }();
        return session;
    }

    static bool responseLength(HINTERNET request, int status, std::optional<uint64_t>& length) {
        // These responses have no body, and transfer coding overrides Content-Length.
        if (status < 200 || status == 204 || status == 304) return true;
        DWORD size = 0;
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_TRANSFER_ENCODING, WINHTTP_HEADER_NAME_BY_INDEX,
                                nullptr, &size, WINHTTP_NO_HEADER_INDEX) || GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
            return true;
        }
        wchar_t text[32]{};
        size = sizeof(text);
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                 text, &size, WINHTTP_NO_HEADER_INDEX)) {
            return GetLastError() == ERROR_WINHTTP_HEADER_NOT_FOUND;
        }
        if (text[0] < L'0' || text[0] > L'9') return false;
        wchar_t* end = nullptr;
        unsigned long long parsed = std::wcstoull(text, &end, 10);
        if (end == text || *end != L'\0') return false;
        length = (uint64_t) parsed;
        return true;
    }
#endif

    bool get(const std::string& url, const std::vector<std::pair<std::string, std::string>>& headers, int timeoutMs,
             size_t maxBytes, std::vector<unsigned char>& out, int& status, std::stop_token stop) {
        out.clear();
        status = 0;
        if (stop.stop_requested()) return false;
#if defined(_WIN32)
        std::wstring wide = utf8_to_wide(url);
        URL_COMPONENTS parts;
        ZeroMemory(&parts, sizeof(parts));
        parts.dwStructSize = sizeof(parts);
        wchar_t host[256];
        wchar_t path[4096];
        parts.lpszHostName = host;
        parts.dwHostNameLength = 256;
        parts.lpszUrlPath = path;
        parts.dwUrlPathLength = 4096;
        wchar_t extra[4096];
        parts.lpszExtraInfo = extra;
        parts.dwExtraInfoLength = 4096;
        if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) {
            return false;
        }
        std::wstring target = std::wstring(path, parts.dwUrlPathLength) + std::wstring(extra, parts.dwExtraInfoLength);
        HINTERNET session = sharedSession();
        if (!session) {
            return false;
        }
        bool ok = false;
        HINTERNET connection =
                WinHttpConnect(session, std::wstring(host, parts.dwHostNameLength).c_str(), parts.nPort, 0);
        if (connection) {
            HINTERNET request = WinHttpOpenRequest(connection, L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                   parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
            if (request) {
                WinHttpSetTimeouts(request, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
                std::wstring headerBlock;
                for (const auto& header : headers) {
                    headerBlock += utf8_to_wide(header.first) + L": " + utf8_to_wide(header.second) + L"\r\n";
                }
                BOOL sent = !stop.stop_requested() && WinHttpSendRequest(
                        request, headerBlock.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headerBlock.c_str(),
                        headerBlock.empty() ? 0 : (DWORD) -1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
                if (sent && !stop.stop_requested() && WinHttpReceiveResponse(request, nullptr)) {
                    DWORD code = 0;
                    DWORD codeSize = sizeof(code);
                    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &code, &codeSize, WINHTTP_NO_HEADER_INDEX);
                    status = (int) code;
                    std::optional<uint64_t> expected;
                    ok = responseLength(request, status, expected) &&
                            (maxBytes == 0 || !expected || *expected <= maxBytes);
                    unsigned char buffer[8192];
                    while (ok && !stop.stop_requested()) {
                        DWORD read = 0;
                        if (!WinHttpReadData(request, buffer, sizeof(buffer), &read)) {
                            ok = false;
                            break;
                        }
                        if (read == 0) {
                            break;
                        }
                        if (maxBytes > 0 && read > maxBytes - out.size()) {
                            ok = false;
                            break;
                        }
                        out.insert(out.end(), buffer, buffer + read);
                    }
                    if (ok && expected && out.size() != *expected) {
                        ok = false;
                    }
                }
                WinHttpCloseHandle(request);
            }
            WinHttpCloseHandle(connection);
        }
        return ok && !stop.stop_requested();
#else
        struct Sink {
            std::vector<unsigned char>* out;
            size_t maxBytes;
            const std::stop_token* stop;
            bool overflow = false;
        };
        CURL* curl = curl_easy_init();
        if (curl == nullptr) {
            return false;
        }
        Sink sink{&out, maxBytes, &stop};
        curl_slist* list = nullptr;
        for (const auto& header : headers) {
            list = curl_slist_append(list, (header.first + ": " + header.second).c_str());
        }
        curl_write_callback write = [](char* data, size_t size, size_t count, void* user) -> size_t {
            Sink* target = (Sink*) user;
            size_t bytes = size * count;
            if (target->maxBytes > 0 && bytes > target->maxBytes - target->out->size()) {
                target->overflow = true;
                return 0;
            }
            target->out->insert(target->out->end(), (unsigned char*) data, (unsigned char*) data + bytes);
            return bytes;
        };
        curl_xferinfo_callback progress = [](void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
            return ((Sink*) user)->stop->stop_requested() ? 1 : 0;
        };
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        b_music_base_ncm::apply_system_ca(curl);
        {
            std::lock_guard<std::mutex> guard(proxyLock);
            if (proxyDisabled) {
                curl_easy_setopt(curl, CURLOPT_PROXY, "");
            } else if (!proxyUrl.empty()) {
                curl_easy_setopt(curl, CURLOPT_PROXY, proxyUrl.c_str());
            }
        }
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, list);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "Java/17");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long) timeoutMs);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, (long) timeoutMs);
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &sink);
        CURLcode code = curl_easy_perform(curl);
        long response = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response);
        curl_slist_free_all(list);
        curl_easy_cleanup(curl);
        status = (int) response;
        return code == CURLE_OK && !sink.overflow && !stop.stop_requested();
#endif
    }

    std::string urlEncode(const std::string& value) {
        static const char* hex = "0123456789ABCDEF";
        std::string out;
        for (unsigned char c : value) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                c == '*' || c == '_') {
                out += (char) c;
            } else if (c == ' ') {
                out += '+';
            } else {
                out += '%';
                out += hex[c >> 4];
                out += hex[c & 15];
            }
        }
        return out;
    }
}
