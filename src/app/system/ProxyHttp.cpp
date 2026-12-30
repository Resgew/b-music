#include "app/system/ProxyHttp.h"
#include "app/system/Config.h"
#include "app/system/Platform.h"

#include <core/network/ca_bundle.hpp>
#include <core/network/http.hpp>
#include <curl/curl.h>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace ProxyHttp {

    namespace {
        constexpr const char* CONFIG_KEY = "systemProxy";
        constexpr long CONNECT_SECONDS = 10;
        constexpr long TOTAL_SECONDS = 30;

        std::atomic<bool> routed{true};
        std::mutex overrideMutex;
        OverrideMode proxyOverrideMode = OverrideMode::None;
        std::string proxyOverrideUrl;

        size_t collect(char* data, size_t size, size_t count, void* user) {
            static_cast<std::string*>(user)->append(data, size * count);
            return size * count;
        }

        int report(void* user, curl_off_t total, curl_off_t done, curl_off_t, curl_off_t) {
            const auto& progress = *static_cast<const std::function<bool(std::uint64_t, std::uint64_t)>*>(user);
            std::uint64_t got = (std::uint64_t) std::max<curl_off_t>(0, done);
            std::uint64_t whole = (std::uint64_t) std::max<curl_off_t>(0, total);
            return progress(got, whole) ? 0 : 1;
        }
    }

    void setOverride(OverrideMode mode, std::string url) {
        std::string savedUrl = mode == OverrideMode::Custom ? url : std::string();
        {
            std::lock_guard<std::mutex> guard(overrideMutex);
            proxyOverrideMode = mode;
            proxyOverrideUrl = savedUrl;
        }
        if (mode == OverrideMode::Direct) {
            b_music_base_ncm::set_global_proxy_override(b_music_base_ncm::GlobalProxyMode::Direct);
        } else if (mode == OverrideMode::Custom) {
            b_music_base_ncm::set_global_proxy_override(b_music_base_ncm::GlobalProxyMode::Custom, std::move(savedUrl));
        } else {
            b_music_base_ncm::set_global_proxy_override(b_music_base_ncm::GlobalProxyMode::None);
        }
    }

    OverrideMode overrideMode() {
        std::lock_guard<std::mutex> guard(overrideMutex);
        return proxyOverrideMode;
    }

    std::string overrideUrl() {
        std::lock_guard<std::mutex> guard(overrideMutex);
        return proxyOverrideUrl;
    }

    void applyCurl(void* curl, bool allowSystemFallback) {
        if (curl == nullptr) {
            return;
        }
        auto* easy = static_cast<CURL*>(curl);
        OverrideMode mode = OverrideMode::None;
        std::string customUrl;
        {
            std::lock_guard<std::mutex> guard(overrideMutex);
            mode = proxyOverrideMode;
            customUrl = proxyOverrideUrl;
        }
        if (mode == OverrideMode::Direct) {
            curl_easy_setopt(easy, CURLOPT_PROXY, "");
            curl_easy_setopt(easy, CURLOPT_NOPROXY, "*");
        } else if (mode == OverrideMode::Custom) {
            curl_easy_setopt(easy, CURLOPT_PROXY, customUrl.c_str());
        } else if (allowSystemFallback) {
            std::string proxy = routed ? Platform::systemProxy() : std::string();
            curl_easy_setopt(easy, CURLOPT_PROXY, proxy.c_str());
        }
    }

    void start() {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        routed = Config::data().value(CONFIG_KEY, true);
    }

    bool enabled() {
        return routed;
    }

    void setEnabled(bool on) {
        routed = on;
        Config::data()[CONFIG_KEY] = on;
        Config::save();
    }

    Response get(const std::string& url, long connectSeconds, long totalSeconds) {
        Response out;
        CURL* curl = curl_easy_init();
        if (curl == nullptr) {
            return out;
        }
        OverrideMode mode = overrideMode();
        bool usedProxy = mode == OverrideMode::Custom || (mode == OverrideMode::None && routed && !Platform::systemProxy().empty());
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        b_music_base_ncm::apply_system_ca(curl);
        applyCurl(curl, true);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, std::max<long>(1, connectSeconds));
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, std::max<long>(1, totalSeconds));
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &collect);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out.body);
        CURLcode code = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.status);
        curl_easy_cleanup(curl);
        out.reached = code == CURLE_OK;
        out.fault = (int) code;
        out.proxied = usedProxy;
        if (!out.reached) {
            out.body.clear();
        }
        return out;
    }

    Response download(const std::string& url, const std::function<bool(std::uint64_t, std::uint64_t)>& progress) {
        Response out;
        CURL* curl = curl_easy_init();
        if (curl == nullptr) {
            return out;
        }
        OverrideMode mode = overrideMode();
        bool usedProxy = mode == OverrideMode::Custom || (mode == OverrideMode::None && routed && !Platform::systemProxy().empty());
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        b_music_base_ncm::apply_system_ca(curl);
        applyCurl(curl, true);
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, CONNECT_SECONDS);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, TOTAL_SECONDS);
        curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &collect);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out.body);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &report);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &progress);
        CURLcode code = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &out.status);
        curl_easy_cleanup(curl);
        out.reached = code == CURLE_OK;
        out.fault = (int) code;
        out.proxied = usedProxy;
        if (!out.reached) {
            out.body.clear();
        }
        return out;
    }

    std::string describe(const Response& response) {
        if (response.reached) {
            return response.status == 200 ? std::string() : "服务器返回 " + std::to_string(response.status);
        }
        switch (response.fault) {
            case CURLE_COULDNT_RESOLVE_HOST: return "域名解析失败";
            case CURLE_COULDNT_RESOLVE_PROXY:
            case CURLE_PROXY: return "无法连接代理";
            case CURLE_COULDNT_CONNECT: return response.proxied ? "无法连接代理" : "无法连接服务器";
            case CURLE_OPERATION_TIMEDOUT: return "连接超时";
            case CURLE_ABORTED_BY_CALLBACK: return "已取消";
            case CURLE_SSL_CONNECT_ERROR: return response.proxied ? "安全连接失败" : "连接被重置，可以开启系统代理后重试";
            case CURLE_PEER_FAILED_VERIFICATION: return "安全连接失败";
            case CURLE_SEND_ERROR:
            case CURLE_RECV_ERROR:
            case CURLE_GOT_NOTHING:
            case CURLE_PARTIAL_FILE: return "连接中断";
            default: break;
        }
        return response.fault > 0 ? "网络错误（代码 " + std::to_string(response.fault) + "）" : "网络不可用";
    }
}
