#include "ui/imgui/screens/shell/Covers.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Pixels.h"

#include "ui/imgui/gl/UiGL.h"
#include "ui/imgui/panel/UiHttp.h"
#include "ui/imgui/panel/UiImages.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Covers {

    namespace {
        constexpr int MAX_ACTIVE = 12;
        constexpr size_t MAX_ENTRIES = 256;
        constexpr int OVERSAMPLE = 3;
        constexpr int MIN_FETCH = 64;
        constexpr int TIMEOUT_MS = 15000;
        constexpr size_t MAX_BYTES = 4u << 20;
        constexpr int AMBIENT_SIZE = 64;
        constexpr int AMBIENT_BLUR = 6;
        constexpr int BLOB_SIZE = 48;
        constexpr int BLOB_BLUR = 4;
        constexpr float BLOB_CROPS[BLOB_COUNT][3] = {{0.0f, 0.0f, 0.62f}, {0.38f, 0.38f, 0.62f}, {0.04f, 0.42f, 0.55f}};

        enum class State { Queued, Loading, Ready, Failed };

        struct Entry {
            std::string url;
            int pixels = 0;
            State state = State::Queued;
            uint32_t id = 0;
            long long used = 0;
            long long seen = 0;
            uint32_t tint = 0;
            std::array<uint32_t, 4> colors{};
            bool ambient = false;
            int tall = 0;
            std::vector<uint32_t> extra;
        };

        std::unordered_map<std::string, Entry> entries;
        std::vector<std::string> queue;
        std::unique_ptr<AsyncTasks> tasks;
        int active = 0;
        long long clock = 0;
        long long frame = 0;

        std::string keyOf(const std::string& url, int pixels) {
            return std::to_string(pixels) + "#" + url;
        }

        std::string canonical(const std::string& url) {
            static const std::string HOST = ".music.126.net/";
            size_t scheme = url.find("://");
            size_t host = url.find(HOST);
            if (scheme == std::string::npos || host == std::string::npos || host < scheme + 4) {
                return url;
            }
            size_t name = scheme + 3;
            if (url[name] != 'p') {
                return url;
            }
            for (size_t i = name + 1; i < host; i++) {
                if (url[i] < '0' || url[i] > '9') {
                    return url;
                }
            }
            return "https://p1" + url.substr(host);
        }

        std::string sized(const std::string& url, int pixels, int tall) {
            int fetch = std::max(MIN_FETCH, pixels * OVERSAMPLE);
            int fetchTall = tall > 0 ? std::max(1, fetch * tall / std::max(1, pixels)) : fetch;
            return url + (url.find('?') == std::string::npos ? "?" : "&") +
                    "imageView&thumbnail=" + std::to_string(fetch) + "y" + std::to_string(fetchTall) + "&type=jpg";
        }

        std::shared_ptr<Pixels> shrink(const std::vector<unsigned char>& data, int pixels, int tall) {
            std::shared_ptr<const Pixels> decoded = Pixels::decode(data.data(), data.size());
            if (!decoded || decoded->width <= 0 || decoded->height <= 0) {
                return nullptr;
            }
            int outH = tall > 0 ? tall : pixels;
            int cropW = decoded->width;
            int cropH = (int) ((long long) cropW * outH / std::max(1, pixels));
            if (cropH > decoded->height) {
                cropH = decoded->height;
                cropW = std::max(1, (int) ((long long) cropH * pixels / std::max(1, outH)));
            }
            int x = (decoded->width - cropW) / 2;
            int y = (decoded->height - cropH) / 2;
            auto out = std::make_shared<Pixels>(Pixels::resized(*decoded, x, y, cropW, cropH, pixels, outH));
            return out->rgba.empty() ? nullptr : out;
        }

        uint32_t dominant(const Pixels& image) {
            size_t count = (size_t) image.width * (size_t) image.height;
            if (count == 0 || image.rgba.size() < count * 4) {
                return 0;
            }
            size_t step = std::max<size_t>(1, count / 4096);
            double red = 0.0;
            double green = 0.0;
            double blue = 0.0;
            double total = 0.0;
            for (size_t i = 0; i < count; i += step) {
                const unsigned char* pixel = image.rgba.data() + i * 4;
                if (pixel[3] < 128) {
                    continue;
                }
                double r = pixel[0] / 255.0;
                double g = pixel[1] / 255.0;
                double b = pixel[2] / 255.0;
                double high = std::max({r, g, b});
                double low = std::min({r, g, b});
                double light = (high + low) * 0.5;
                double saturation = high <= 0.0 ? 0.0 : (high - low) / high;
                double weight = 0.04 + saturation * saturation * std::max(0.0, 1.0 - std::abs(light - 0.5) * 1.6);
                if (light < 0.06 || light > 0.95) {
                    weight *= 0.2;
                }
                red += r * weight;
                green += g * weight;
                blue += b * weight;
                total += weight;
            }
            if (total <= 0.0) {
                return 0;
            }
            auto channel = [total](double value) { return (uint32_t) std::clamp(value / total * 255.0, 0.0, 255.0); };
            return 0xFF000000u | (channel(red) << 16) | (channel(green) << 8) | channel(blue);
        }

        void release(Entry& entry) {
            if (entry.id != 0) {
                GLuint id = entry.id;
                UiGL::DeleteTextures(1, &id);
                entry.id = 0;
            }
            for (uint32_t extra : entry.extra) {
                if (extra != 0) {
                    GLuint id = extra;
                    UiGL::DeleteTextures(1, &id);
                }
            }
            entry.extra.clear();
        }

        void boxPass(Pixels& image, int radius, bool horizontal) {
            int w = image.width;
            int h = image.height;
            std::vector<unsigned char> out(image.rgba.size());
            int lines = horizontal ? h : w;
            int length = horizontal ? w : h;
            for (int line = 0; line < lines; line++) {
                for (int i = 0; i < length; i++) {
                    int sum[4] = {0, 0, 0, 0};
                    for (int d = -radius; d <= radius; d++) {
                        int at = std::clamp(i + d, 0, length - 1);
                        int x = horizontal ? at : line;
                        int y = horizontal ? line : at;
                        const unsigned char* p = image.rgba.data() + ((size_t) y * (size_t) w + (size_t) x) * 4;
                        for (int c = 0; c < 4; c++) {
                            sum[c] += p[c];
                        }
                    }
                    int x = horizontal ? i : line;
                    int y = horizontal ? line : i;
                    unsigned char* q = out.data() + ((size_t) y * (size_t) w + (size_t) x) * 4;
                    for (int c = 0; c < 4; c++) {
                        q[c] = (unsigned char) (sum[c] / (radius * 2 + 1));
                    }
                }
            }
            image.rgba = std::move(out);
        }

        void soften(Pixels& image, int radius) {
            for (int pass = 0; pass < 3; pass++) {
                boxPass(image, radius, true);
                boxPass(image, radius, false);
            }
        }

        void feather(Pixels& image) {
            float half = (float) image.width * 0.5f;
            for (int y = 0; y < image.height; y++) {
                for (int x = 0; x < image.width; x++) {
                    float dx = ((float) x + 0.5f - half) / half;
                    float dy = ((float) y + 0.5f - half) / half;
                    float t = std::clamp((std::sqrt(dx * dx + dy * dy) - 0.35f) / 0.65f, 0.0f, 1.0f);
                    float alpha = 1.0f - t * t * (3.0f - 2.0f * t);
                    image.rgba[((size_t) y * (size_t) image.width + (size_t) x) * 4 + 3] =
                            (unsigned char) std::lround(alpha * 255.0f);
                }
            }
        }

        std::vector<std::shared_ptr<Pixels>> ambientImages(const std::vector<unsigned char>& data) {
            std::vector<std::shared_ptr<Pixels>> out;
            std::shared_ptr<const Pixels> decoded = Pixels::decode(data.data(), data.size());
            if (!decoded || decoded->width <= 0 || decoded->height <= 0) {
                return out;
            }
            int side = std::min(decoded->width, decoded->height);
            int x = (decoded->width - side) / 2;
            int y = (decoded->height - side) / 2;
            auto base =
                    std::make_shared<Pixels>(Pixels::resized(*decoded, x, y, side, side, AMBIENT_SIZE, AMBIENT_SIZE));
            if (base->rgba.empty()) {
                return out;
            }
            soften(*base, AMBIENT_BLUR);
            out.push_back(base);
            for (const auto& crop : BLOB_CROPS) {
                int cropX = x + (int) ((float) side * crop[0]);
                int cropY = y + (int) ((float) side * crop[1]);
                int cropSide = std::max(1, (int) ((float) side * crop[2]));
                auto blob = std::make_shared<Pixels>(
                        Pixels::resized(*decoded, cropX, cropY, cropSide, cropSide, BLOB_SIZE, BLOB_SIZE));
                if (blob->rgba.empty()) {
                    out.clear();
                    return out;
                }
                soften(*blob, BLOB_BLUR);
                feather(*blob);
                out.push_back(blob);
            }
            return out;
        }

        void trim() {
            while (entries.size() > MAX_ENTRIES) {
                auto oldest = entries.end();
                for (auto it = entries.begin(); it != entries.end(); ++it) {
                    if (it->second.state == State::Loading) {
                        continue;
                    }
                    if (oldest == entries.end() || it->second.used < oldest->second.used) {
                        oldest = it;
                    }
                }
                if (oldest == entries.end()) {
                    return;
                }
                release(oldest->second);
                entries.erase(oldest);
            }
        }

        void start(const std::string& key) {
            auto found = entries.find(key);
            if (found == entries.end() || found->second.state != State::Queued) {
                return;
            }
            found->second.state = State::Loading;
            active++;
            std::string url = sized(found->second.url, found->second.pixels, found->second.tall);
            int pixels = found->second.pixels;
            int tall = found->second.tall;
            bool ambient = found->second.ambient;
            tasks->run(
                    [key, url, pixels, tall, ambient](std::stop_token stop) -> AsyncTasks::Continuation {
                        std::vector<unsigned char> data;
                        int status = 0;
                        std::vector<std::shared_ptr<Pixels>> images;
                        uint32_t tint = 0;
                        std::array<uint32_t, 4> colors{};
                        if (UiHttp::get(url, {}, TIMEOUT_MS, MAX_BYTES, data, status, stop) && status == 200) {
                            if (ambient) {
                                images = ambientImages(data);
                            } else if (std::shared_ptr<Pixels> image = shrink(data, pixels, tall)) {
                                images.push_back(image);
                            }
                            if (!images.empty()) {
                                tint = dominant(*images.front());
                                if (ambient) {
                                    const Pixels& image = *images.front();
                                    int side = image.width / 2;
                                    for (int i = 0; i < 4; ++i) {
                                        auto sample = Pixels::resized(image, (i % 2) * side, (i / 2) * side,
                                                                      side, side, 16, 16);
                                        colors[i] = dominant(sample);
                                        if (!colors[i]) colors[i] = tint;
                                    }
                                }
                            }
                        }
                        return [key, images, tint, colors] {
                            active--;
                            auto entry = entries.find(key);
                            if (entry == entries.end()) {
                                return;
                            }
                            uint32_t id = 0;
                            for (size_t i = 0; i < images.size(); i++) {
                                uint32_t uploaded =
                                        UiImages::upload(images[i]->rgba.data(), images[i]->width, images[i]->height);
                                if (i == 0) {
                                    id = uploaded;
                                } else {
                                    entry->second.extra.push_back(uploaded);
                                }
                            }
                            entry->second.id = id;
                            entry->second.tint = tint;
                            entry->second.colors = colors;
                            entry->second.state = id != 0 ? State::Ready : State::Failed;
                        };
                    },
                    [key](const std::string&) -> AsyncTasks::Continuation {
                        return [key] {
                            active--;
                            auto entry = entries.find(key);
                            if (entry != entries.end()) {
                                entry->second.state = State::Failed;
                            }
                        };
                    });
        }
    }

    uint32_t texture(const std::string& source, int pixels) {
        if (source.empty() || pixels <= 0) {
            return 0;
        }
        std::string url = canonical(source);
        std::string key = keyOf(url, pixels);
        auto found = entries.find(key);
        if (found == entries.end()) {
            Entry entry;
            entry.url = url;
            entry.pixels = pixels;
            entry.used = ++clock;
            entry.seen = frame;
            entries.emplace(key, std::move(entry));
            queue.push_back(key);
            return 0;
        }
        found->second.used = ++clock;
        found->second.seen = frame;
        return found->second.state == State::Ready ? found->second.id : 0;
    }

    uint32_t texture(const std::string& source, int width, int height) {
        if (source.empty() || width <= 0 || height <= 0) {
            return 0;
        }
        if (width == height) {
            return texture(source, width);
        }
        std::string url = canonical(source);
        std::string key = std::to_string(width) + "x" + std::to_string(height) + "#" + url;
        auto found = entries.find(key);
        if (found == entries.end()) {
            Entry entry;
            entry.url = url;
            entry.pixels = width;
            entry.tall = height;
            entry.used = ++clock;
            entry.seen = frame;
            entries.emplace(key, std::move(entry));
            queue.push_back(key);
            return 0;
        }
        found->second.used = ++clock;
        found->second.seen = frame;
        return found->second.state == State::Ready ? found->second.id : 0;
    }

    Ambient ambient(const std::string& source) {
        Ambient out;
        if (source.empty()) {
            return out;
        }
        std::string url = canonical(source);
        std::string key = "ambient#" + url;
        auto found = entries.find(key);
        if (found == entries.end()) {
            Entry entry;
            entry.url = url;
            entry.pixels = AMBIENT_SIZE;
            entry.ambient = true;
            entry.used = ++clock;
            entry.seen = frame;
            entries.emplace(key, std::move(entry));
            queue.push_back(key);
            return out;
        }
        found->second.used = ++clock;
        found->second.seen = frame;
        if (found->second.state != State::Ready) {
            return out;
        }
        out.base = found->second.id;
        out.colors = found->second.colors;
        for (int i = 0; i < BLOB_COUNT && i < (int) found->second.extra.size(); i++) {
            out.blobs[i] = found->second.extra[(size_t) i];
        }
        return out;
    }

    uint32_t tint(const std::string& url, int pixels) {
        if (url.empty() || pixels <= 0) {
            return 0;
        }
        auto found = entries.find(keyOf(canonical(url), pixels));
        return found != entries.end() && found->second.state == State::Ready ? found->second.tint : 0;
    }

    void poll() {
        if (!tasks) {
            tasks = std::make_unique<AsyncTasks>();
        }
        tasks->poll();
        queue.erase(std::remove_if(queue.begin(), queue.end(),
                                   [](const std::string& key) {
                                       auto found = entries.find(key);
                                       if (found == entries.end() || found->second.state != State::Queued) {
                                           return true;
                                       }
                                       if (found->second.seen < frame) {
                                           entries.erase(found);
                                           return true;
                                       }
                                       return false;
                                   }),
                    queue.end());
        std::sort(queue.begin(), queue.end(),
                  [](const std::string& a, const std::string& b) { return entries[a].used < entries[b].used; });
        size_t started = 0;
        while (active < MAX_ACTIVE && started < queue.size()) {
            start(queue[started++]);
        }
        queue.erase(queue.begin(), queue.begin() + (std::ptrdiff_t) started);
        trim();
        frame++;
    }

    void shutdown() {
        if (tasks) {
            tasks->stop();
            tasks.reset();
        }
        for (auto& [key, entry] : entries) {
            release(entry);
        }
        entries.clear();
        queue.clear();
        active = 0;
    }
}
