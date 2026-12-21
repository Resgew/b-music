#include "app/music/Links.h"
#include "app/music/MusicApi.h"
#include "app/system/ProxyHttp.h"

#include <core/network/ca_bundle.hpp>
#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <vector>

namespace Links {

    namespace {
        constexpr const char* HOST = "music.163.com";
        constexpr const char* SHORT_HOST = "163cn.tv/";
        constexpr int MAX_HOPS = 4;
        constexpr const char* SPACES = " \t\r\n";

        std::string token(const std::string& text, const std::string& marker) {
            size_t at = text.find(marker);
            if (at == std::string::npos) {
                return std::string();
            }
            size_t start = text.find_last_of(SPACES, at);
            start = start == std::string::npos ? 0 : start + 1;
            size_t end = text.find_first_of(SPACES, at);
            return text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        }

        bool numeric(const std::string& text) {
            return !text.empty() && text.size() < 19 &&
                    std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
        }

        std::int64_t queryId(const std::string& query) {
            size_t at = 0;
            while ((at = query.find("id=", at)) != std::string::npos) {
                bool boundary = at == 0 || query[at - 1] == '?' || query[at - 1] == '&';
                at += 3;
                if (!boundary) {
                    continue;
                }
                size_t end = at;
                while (end < query.size() && std::isdigit((unsigned char) query[end]) != 0) {
                    end++;
                }
                std::string digits = query.substr(at, end - at);
                if (numeric(digits)) {
                    return std::stoll(digits);
                }
            }
            return 0;
        }

        Kind kindOf(const std::string& part, const std::string& previous) {
            if (part == "song") {
                return Kind::Song;
            }
            if (part == "playlist") {
                return Kind::Playlist;
            }
            if (part == "album") {
                return Kind::Album;
            }
            if (part == "artist") {
                return Kind::Artist;
            }
            if (part == "mv") {
                return Kind::Mv;
            }
            if (part == "user" || (part == "home" && previous == "user")) {
                return Kind::User;
            }
            return Kind::None;
        }

        std::string follow(const std::string& start) {
            std::string url = start.find("://") == std::string::npos ? "https://" + start : start;
            for (int hop = 0; hop < MAX_HOPS; hop++) {
                CURL* curl = curl_easy_init();
                if (curl == nullptr) {
                    break;
                }
                curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
                b_music_base_ncm::apply_system_ca(curl);
                ProxyHttp::applyCurl(curl, false);
                curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
                curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
                curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
                curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
                curl_easy_setopt(curl, CURLOPT_USERAGENT,
                                 "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
                CURLcode code = curl_easy_perform(curl);
                char* next = nullptr;
                std::string location;
                if (code == CURLE_OK && curl_easy_getinfo(curl, CURLINFO_REDIRECT_URL, &next) == CURLE_OK &&
                    next != nullptr) {
                    location = next;
                }
                curl_easy_cleanup(curl);
                if (location.empty()) {
                    break;
                }
                url = location;
                if (url.find(HOST) != std::string::npos) {
                    break;
                }
            }
            return url;
        }
    }

    Target parse(const std::string& text) {
        std::string url = token(text, HOST);
        if (url.empty()) {
            return Target();
        }
        size_t mark = url.find('?');
        std::string path = url.substr(0, mark);
        std::int64_t id = mark == std::string::npos ? 0 : queryId(url.substr(mark + 1));
        std::vector<std::string> parts;
        size_t start = 0;
        while (start <= path.size()) {
            size_t end = path.find('/', start);
            std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!part.empty() && part != "#") {
                parts.push_back(part);
            }
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
        for (size_t i = parts.size(); i > 0; i--) {
            const std::string& part = parts[i - 1];
            if (numeric(part)) {
                if (id == 0) {
                    id = std::stoll(part);
                }
                continue;
            }
            Kind kind = kindOf(part, i > 1 ? parts[i - 2] : std::string());
            if (kind == Kind::None || id <= 0) {
                return Target();
            }
            return Target{kind, id};
        }
        return Target();
    }

    bool shortened(const std::string& text) {
        return text.find(SHORT_HOST) != std::string::npos;
    }

    void resolve(const std::string& text, std::function<void(Target)> done) {
        std::string link = token(text, SHORT_HOST);
        if (link.empty()) {
            done(Target());
            return;
        }
        MusicApi::request<std::string>(
                [link](MusicApi::Client&) -> MusicApi::Result<std::string> { return follow(link); },
                [done = std::move(done)](MusicApi::Result<std::string> result) {
                    done(result ? parse(*result) : Target());
                });
    }
}
