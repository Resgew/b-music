#include "ui/imgui/screens/shell/Covers.h"
#include "app/music/CoverCache.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Pixels.h"

#include "ui/imgui/gl/UiGL.h"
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
        constexpr size_t MAX_ENTRIES = 160;
        constexpr int AMBIENT_SIZE = 64;
        constexpr int BLOB_SIZE = 48;
        constexpr float BLOB_CROPS[BLOB_COUNT][3] = {{0.0f, 0.0f, 0.62f}, {0.38f, 0.38f, 0.62f}, {0.04f, 0.42f, 0.55f}};

        enum class State { Queued, Loading, Ready, Failed };

        struct Entry {
            std::string url;
            int pixels = 0;
            State state = State::Queued;
            std::chrono::steady_clock::time_point retry;
            uint32_t id = 0;
            long long used = 0;
            long long seen = 0;
            uint32_t tint = 0;
            std::array<uint32_t, 4> colors{};
            CoverPalette::Colors palette{};
            bool ambient = false;
            bool original = false;
            int tall = 0;
            std::vector<uint32_t> extra;
        };

        std::unordered_map<std::string, Entry> entries;
        std::unordered_map<std::string, std::vector<std::string>> byUrl;
        std::vector<std::string> queue;
        std::unique_ptr<AsyncTasks> tasks;
        int active = 0;
        long long clock = 0;
        long long frame = 0;

        int bucketSize(int pixels) {
            static constexpr int TIERS[] = {64, 128, 256, 384, 512, 768, 1024};
            for (int tier : TIERS) {
                if (pixels <= tier) {
                    return tier;
                }
            }
            return ((pixels + 255) / 256) * 256;
        }

        std::string keyOf(const std::string& url, int pixels) {
            return std::to_string(pixels) + "#" + url;
        }

        void indexKey(const std::string& url, const std::string& key) {
            auto& keys = byUrl[url];
            if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
                keys.push_back(key);
            }
        }

        void unindexKey(const std::string& url, const std::string& key) {
            auto found = byUrl.find(url);
            if (found == byUrl.end()) {
                return;
            }
            auto& keys = found->second;
            keys.erase(std::remove(keys.begin(), keys.end(), key), keys.end());
            if (keys.empty()) {
                byUrl.erase(found);
            }
        }

        uint32_t fallbackTexture(const std::string& url, bool wide, int targetPixels) {
            auto found = byUrl.find(url);
            if (found == byUrl.end()) {
                return 0;
            }
            uint32_t bestId = 0;
            int bestDiff = 0;
            bool bestLarger = false;
            for (const std::string& key : found->second) {
                auto it = entries.find(key);
                if (it == entries.end() || it->second.state != State::Ready || it->second.ambient ||
                    it->second.id == 0 || (it->second.tall > 0) != wide) {
                    continue;
                }
                int diff = std::abs(it->second.pixels - targetPixels);
                bool larger = it->second.pixels >= targetPixels;
                if (bestId == 0 || (larger && !bestLarger) || (larger == bestLarger && diff < bestDiff)) {
                    bestId = it->second.id;
                    bestDiff = diff;
                    bestLarger = larger;
                }
            }
            return bestId;
        }

        std::shared_ptr<Pixels> shrink(const std::shared_ptr<const Pixels>& decoded, int pixels, int tall, bool crisp) {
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
            auto out = std::make_shared<Pixels>(Pixels::resized(*decoded, x, y, cropW, cropH, pixels, outH, crisp));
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

        std::vector<std::shared_ptr<Pixels>> ambientImages(const std::shared_ptr<const Pixels>& decoded,
                                                           std::array<uint32_t, 4>& colors) {
            std::vector<std::shared_ptr<Pixels>> out;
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
            uint32_t overall = dominant(*base);
            int half = AMBIENT_SIZE / 2;
            for (int i = 0; i < 4; ++i) {
                auto sample = Pixels::resized(*base, (i % 2) * half, (i / 2) * half, half, half, 16, 16);
                colors[i] = dominant(sample);
                if (!colors[i]) colors[i] = overall;
            }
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
                unindexKey(oldest->second.url, oldest->first);
                entries.erase(oldest);
            }
        }

        void touch(const std::string& key, Entry& entry) {
            entry.used = ++clock;
            entry.seen = frame;
            if (entry.state == State::Failed && std::chrono::steady_clock::now() >= entry.retry) {
                entry.state = State::Queued;
                queue.push_back(key);
            }
        }

        void start(const std::string& key) {
            auto found = entries.find(key);
            if (found == entries.end() || found->second.state != State::Queued) {
                return;
            }
            found->second.state = State::Loading;
            active++;
            std::string url = found->second.url;
            int pixels = found->second.pixels;
            int tall = found->second.tall;
            bool ambient = found->second.ambient;
            bool original = found->second.original;
            tasks->run(
                    [key, url, pixels, tall, ambient, original](std::stop_token stop) -> AsyncTasks::Continuation {
                        std::vector<std::shared_ptr<Pixels>> images;
                        uint32_t tint = 0;
                        std::array<uint32_t, 4> colors{};
                        CoverPalette::Colors palette{};
                        if (auto source = CoverCache::load(url, stop, original ? -1 : pixels, tall)) {
                            if (ambient) {
                                images = ambientImages(source->pixels, colors);
                                if (!images.empty()) {
                                    palette = CoverPalette::extract(*images.front());
                                }
                            } else if (std::shared_ptr<Pixels> image =
                                               shrink(source->pixels, pixels, tall, original)) {
                                images.push_back(image);
                            }
                            if (!images.empty()) {
                                tint = dominant(*images.front());
                            }
                        }
                        return [key, images, tint, colors, palette] {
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
                            entry->second.retry = std::chrono::steady_clock::now() + std::chrono::seconds(30);
                            entry->second.colors = colors;
                            entry->second.palette = palette;
                            entry->second.state = id != 0 ? State::Ready : State::Failed;
                        };
                    },
                    [key](const std::string&) -> AsyncTasks::Continuation {
                        return [key] {
                            active--;
                            auto entry = entries.find(key);
                            if (entry != entries.end()) {
                                entry->second.retry = std::chrono::steady_clock::now() + std::chrono::seconds(30);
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
        int bucket = bucketSize(pixels);
        std::string url = CoverCache::canonical(source);
        std::string key = keyOf(url, bucket);
        auto found = entries.find(key);
        if (found == entries.end()) {
            Entry entry;
            entry.url = url;
            entry.pixels = bucket;
            entry.used = ++clock;
            entry.seen = frame;
            entries.emplace(key, std::move(entry));
            indexKey(url, key);
            queue.push_back(key);
            return fallbackTexture(url, false, bucket);
        }
        touch(key, found->second);
        return found->second.state == State::Ready ? found->second.id : fallbackTexture(url, false, bucket);
    }

    uint32_t texture(const std::string& source, int width, int height) {
        if (source.empty() || width <= 0 || height <= 0) {
            return 0;
        }
        if (width == height) {
            return texture(source, width);
        }
        int bucketW = bucketSize(width);
        int bucketH = std::max(1, (int) std::lround((double) bucketW * (double) height / (double) std::max(1, width)));
        bucketH = ((bucketH + 7) / 8) * 8;
        std::string url = CoverCache::canonical(source);
        std::string key = std::to_string(bucketW) + "x" + std::to_string(bucketH) + "#" + url;
        auto found = entries.find(key);
        if (found == entries.end()) {
            Entry entry;
            entry.url = url;
            entry.pixels = bucketW;
            entry.tall = bucketH;
            entry.used = ++clock;
            entry.seen = frame;
            entries.emplace(key, std::move(entry));
            indexKey(url, key);
            queue.push_back(key);
            return fallbackTexture(url, true, bucketW);
        }
        touch(key, found->second);
        return found->second.state == State::Ready ? found->second.id : fallbackTexture(url, true, bucketW);
    }

    uint32_t original(const std::string& url, int width, int height) {
        if (url.empty() || width <= 0 || height <= 0) {
            return 0;
        }
        std::string key = "original" + std::to_string(width) + "x" + std::to_string(height) + "#" + url;
        auto found = entries.find(key);
        if (found == entries.end()) {
            Entry entry;
            entry.url = url;
            entry.pixels = width;
            entry.tall = height;
            entry.original = true;
            entry.used = ++clock;
            entry.seen = frame;
            entries.emplace(key, std::move(entry));
            indexKey(url, key);
            queue.push_back(key);
            return fallbackTexture(url, true, width);
        }
        touch(key, found->second);
        return found->second.state == State::Ready ? found->second.id : fallbackTexture(url, true, width);
    }

    bool ready(const std::string& source, int pixels) {
        if (texture(source, pixels) == 0) {
            return false;
        }
        auto found = entries.find(keyOf(CoverCache::canonical(source), bucketSize(pixels)));
        return found != entries.end() && found->second.state == State::Ready;
    }

    Ambient ambient(const std::string& source) {
        Ambient out;
        if (source.empty()) {
            return out;
        }
        std::string url = CoverCache::canonical(source);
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
            indexKey(url, key);
            queue.push_back(key);
            return out;
        }
        touch(key, found->second);
        if (found->second.state != State::Ready) {
            return out;
        }
        out.base = found->second.id;
        out.colors = found->second.colors;
        out.palette = found->second.palette;
        for (int i = 0; i < BLOB_COUNT && i < (int) found->second.extra.size(); i++) {
            out.blobs[i] = found->second.extra[(size_t) i];
        }
        return out;
    }

    uint32_t tint(const std::string& url, int pixels) {
        if (url.empty() || pixels <= 0) {
            return 0;
        }
        std::string canon = CoverCache::canonical(url);
        auto found = entries.find(keyOf(canon, bucketSize(pixels)));
        if (found != entries.end() && found->second.state == State::Ready && found->second.tint != 0) {
            return found->second.tint;
        }
        auto group = byUrl.find(canon);
        if (group != byUrl.end()) {
            for (const std::string& key : group->second) {
                auto it = entries.find(key);
                if (it != entries.end() && it->second.state == State::Ready && it->second.tint != 0) {
                    return it->second.tint;
                }
            }
        }
        return 0;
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
                                           unindexKey(found->second.url, found->first);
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
        byUrl.clear();
        queue.clear();
        active = 0;
    }
}
