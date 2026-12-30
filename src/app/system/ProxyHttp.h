#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace ProxyHttp {

    struct Response {
        bool reached = false;
        long status = 0;
        std::string body;
        int fault = 0;
        bool proxied = false;
    };

    enum class OverrideMode { None, Direct, Custom };

    void setOverride(OverrideMode mode, std::string url = {});
    OverrideMode overrideMode();
    std::string overrideUrl();
    void applyCurl(void* curl, bool allowSystemFallback = false);
    void start();
    bool enabled();
    void setEnabled(bool on);
    Response get(const std::string& url, long connectSeconds = 10, long totalSeconds = 30);
    Response download(const std::string& url, const std::function<bool(std::uint64_t, std::uint64_t)>& progress);
    std::string describe(const Response& response);
}
