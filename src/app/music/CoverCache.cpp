#include "app/music/CoverCache.h"
#include "app/system/Paths.h"
#include "app/system/ProxyHttp.h"
#include "core/crypto/crypto.hpp"
#include "core/network/ca_bundle.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <unordered_map>

namespace CoverCache {

    namespace {
        namespace fs = std::filesystem;
        namespace crypto = b_music_base_ncm::crypto;
        using Clock = std::chrono::steady_clock;
        using Result = std::shared_ptr<const Image>;
        constexpr size_t MAX_BYTES = 8u << 20;
        constexpr size_t MEMORY_LIMIT = 16u << 20;
        constexpr size_t DISK_LIMIT = 512u << 20;

        struct Entry {
            std::shared_future<Result> pending;
            Result image;
            Clock::time_point used;
            size_t size = 0;
        };

        std::mutex lock;
        std::unordered_map<std::string, Entry> entries;
        size_t resident = 0;

        void trim() {
            while (resident > MEMORY_LIMIT || entries.size() > 64) {
                auto oldest = entries.end();
                for (auto it = entries.begin(); it != entries.end(); ++it) {
                    if (!it->second.pending.valid() &&
                        (oldest == entries.end() || it->second.used < oldest->second.used)) {
                        oldest = it;
                    }
                }
                if (oldest == entries.end()) {
                    break;
                }
                resident -= oldest->second.size;
                entries.erase(oldest);
            }
        }

        size_t receive(char* data, size_t size, size_t count, void* user) {
            auto& bytes = *static_cast<std::string*>(user);
            if (size * count > MAX_BYTES - bytes.size()) {
                return 0;
            }
            bytes.append(data, size * count);
            return size * count;
        }

        int progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
            return static_cast<std::stop_token*>(user)->stop_requested();
        }

        bool fetch(const std::string& url, std::string& bytes, std::stop_token stop) {
            CURL* curl = curl_easy_init();
            if (!curl) {
                return false;
            }
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            b_music_base_ncm::apply_system_ca(curl);
            ProxyHttp::applyCurl(curl, false);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "Java/17");
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bytes);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
            curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &stop);
            CURLcode code = curl_easy_perform(curl);
            long status = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
            curl_easy_cleanup(curl);
            return code == CURLE_OK && status == 200;
        }

        void save(const fs::path& path, const std::string& bytes) {
            static std::mutex writing;
            static uintmax_t total = DISK_LIMIT;
            std::lock_guard guard(writing);
            std::error_code error;
            fs::create_directories(path.parent_path(), error);
            auto temp = path;
            temp += ".tmp";
            std::ofstream out(temp, std::ios::binary);
            out.write(bytes.data(), bytes.size());
            out.close();
            if (out) {
                fs::rename(temp, path, error);
            }
            if (!out || error) {
                fs::remove(temp, error);
                return;
            }
            total += bytes.size();
            if (total <= DISK_LIMIT) {
                return;
            }
            struct File {
                fs::file_time_type used;
                fs::path path;
                uintmax_t size;
            };
            std::vector<File> files;
            total = 0;
            for (fs::directory_iterator it(path.parent_path(), error), end; !error && it != end; it.increment(error)) {
                if (it->path().extension() != ".jpg" || !it->is_regular_file(error)) {
                    continue;
                }
                auto size = it->file_size(error);
                if (!error) {
                    files.push_back({it->last_write_time(error), it->path(), size});
                    total += size;
                }
            }
            if (total > DISK_LIMIT) {
                std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.used < b.used; });
                for (const auto& file : files) {
                    if (total <= DISK_LIMIT - (32u << 20)) {
                        break;
                    }
                    if (file.path != path && fs::remove(file.path, error)) {
                        total -= file.size;
                    }
                }
            }
        }

#if !defined(_WIN32) && !defined(__APPLE__)
        std::string uri(const fs::path& path) {
            std::string out = "file://";
            for (const auto& part : path.relative_path()) {
                out += "/" + crypto::url_encode(part.string());
            }
            return out;
        }
#endif

        Result read(const std::string& url, std::stop_token stop) {
            auto path = Paths::cacheDirectory() / "covers" / (crypto::hex_encode(crypto::sha256_bytes(url)) + ".jpg");
            auto image = std::make_shared<Image>();
            auto& bytes = image->bytes;
            std::error_code error;
            auto size = fs::file_size(path, error);
            if (!error && size > 0 && size <= MAX_BYTES) {
                std::ifstream input(path, std::ios::binary);
                bytes.resize(size);
                if (input.read(bytes.data(), size)) {
                    image->pixels = Pixels::decode(bytes.data(), size);
                }
            }
            if (image->pixels) {
                fs::last_write_time(path, fs::file_time_type::clock::now(), error);
            } else {
                if (size != (uintmax_t) -1) {
                    fs::remove(path, error);
                }
                bytes.clear();
                if (stop.stop_requested() || !fetch(url, bytes, stop) || bytes.empty()) {
                    return {};
                }
                image->pixels = Pixels::decode(bytes.data(), bytes.size());
                if (!image->pixels) {
                    return {};
                }
                save(path, bytes);
            }
#if !defined(_WIN32) && !defined(__APPLE__)
            if (fs::exists(path, error)) {
                image->fileUri = uri(path);
            }
#endif
            return image;
        }
    }

    namespace {
        std::string address(const std::string& source, const std::string& size) {
            size_t name = source.find("://");
            if (name == std::string::npos || source[name + 3] != 'p') {
                return source;
            }
            size_t host = source.find_first_not_of("0123456789", name + 4);
            if (host == std::string::npos || source.compare(host, 15, ".music.126.net/") != 0) {
                return source;
            }
            size_t query = source.find('?', host);
            std::string url = "https://p1" + source.substr(host, query - host) + "?" + size;
            while (query != std::string::npos) {
                size_t next = source.find('&', query + 1);
                auto part = source.substr(query + 1, next - query - 1);
                if (!part.empty() && !part.starts_with("param=") && part != "imageView" &&
                    !part.starts_with("thumbnail=") && part != "type=jpg") {
                    url += "&" + part;
                }
                query = next;
            }
            return url;
        }

        int fetchBucket(int pixels) {
            static constexpr int TIERS[] = {192, 384, 512, 800, 1200};
            int wanted = std::max(64, pixels * 2);
            for (int tier : TIERS) {
                if (wanted <= tier) {
                    return tier;
                }
            }
            return 1200;
        }

        std::string sized(const std::string& source, int pixels, int tall) {
            int fetch = fetchBucket(pixels);
            int fetchTall = tall > 0 ? std::max(1, fetch * tall / std::max(1, pixels)) : fetch;
            return address(source,
                           "imageView&thumbnail=" + std::to_string(fetch) + "y" + std::to_string(fetchTall) +
                                   "&type=jpg");
        }
    }

    std::string canonical(const std::string& source) {
        return address(source, "param=800y800");
    }

    std::shared_ptr<const Image> load(const std::string& source, std::stop_token stop, int pixels, int tall) {
        if (stop.stop_requested() || (!source.starts_with("https://") && !source.starts_with("http://"))) {
            return {};
        }
        auto url = pixels < 0 ? source : pixels > 0 ? sized(source, pixels, tall) : canonical(source);
        std::promise<Result> promise;
        std::shared_future<Result> pending;
        {
            std::lock_guard guard(lock);
            auto& entry = entries[url];
            auto now = Clock::now();
            if (entry.image) {
                entry.used = now;
                return entry.image;
            }
            pending = entry.pending;
            if (!pending.valid()) {
                if (entry.used != Clock::time_point{} && now - entry.used < std::chrono::seconds(30)) {
                    return {};
                }
                entry.pending = promise.get_future().share();
            }
        }
        if (pending.valid()) {
            return pending.get();
        }
        Result image;
        try {
            image = read(url, stop);
        } catch (const std::exception&) {
        }
        std::lock_guard guard(lock);
        auto& entry = entries.at(url);
        entry.pending = {};
        entry.used = Clock::now();
        entry.image = image;
        if (image) {
            entry.size = image->bytes.size() + image->pixels->rgba.size();
            resident += entry.size;
        }
        promise.set_value(image);
        trim();
        return image;
    }
}
