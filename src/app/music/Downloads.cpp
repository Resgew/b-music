#include "app/music/Downloads.h"
#include "app/music/AudioProbe.h"
#include "app/music/AudioTags.h"
#include "app/music/CoverCache.h"
#include "app/music/LocalTags.h"
#include "app/music/MusicApi.h"
#include "app/music/NcmFile.h"
#include "app/music/PlaybackSource.h"
#include "app/music/SongJson.h"
#include "app/music/SongRights.h"
#include "app/player/Player.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/ProxyHttp.h"
#include "app/system/Store.h"
#include "app/system/TaskThreads.h"
#include "app/system/Text.h"

#include <core/network/ca_bundle.hpp>
#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Downloads {

    namespace {
        constexpr int PARALLEL = 3;
        constexpr double SAMPLE_SECONDS = 1.0;
        constexpr size_t NAME_LIMIT = 120;
        constexpr int ADOPT_DEPTH = 2;
        const char* const LEVELS[] = {"standard", "higher",   "exhigh", "lossless", "hires",
                                      "jyeffect", "sky",      "jymaster", "vivid"};

        enum Phase { PHASE_RUNNING, PHASE_TAGGING, PHASE_DONE, PHASE_FAILED, PHASE_CANCELLED };

        struct Progress {
            std::atomic<std::int64_t> done{0};
            std::atomic<std::int64_t> total{0};
            std::atomic<bool> cancel{false};
            std::atomic<int> phase{PHASE_RUNNING};
            std::mutex lock;
            std::string error;
            std::string path;
            std::string sourceName;
        };

        std::vector<Task> list;
        std::unordered_map<std::uint64_t, std::shared_ptr<Progress>> active;
        std::unordered_map<std::uint64_t, std::int64_t> lastBytes;
        std::vector<float> samples;
        std::unique_ptr<TaskThreads> threads;
        std::uint64_t nextId = 1;
        std::uint64_t tasksRevision = 0;
        int generation = 0;
        double currentSpeed = 0.0;
        std::int64_t windowBytes = 0;
        std::chrono::steady_clock::time_point windowStart = std::chrono::steady_clock::now();
        bool loaded = false;

        std::int64_t now() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                    .count();
        }

        std::filesystem::path fromUtf8(const std::string& text) {
            return std::filesystem::path(std::u8string(text.begin(), text.end()));
        }

        std::string toUtf8(const std::filesystem::path& path) {
            std::u8string text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        constexpr const char* RECORD_STORE = "Downloads";

        Task* find(std::uint64_t id) {
            auto found = std::find_if(list.begin(), list.end(), [id](const Task& task) { return task.id == id; });
            return found == list.end() ? nullptr : &*found;
        }

        void save() {
            nlohmann::json items = nlohmann::json::array();
            for (const Task& task : list) {
                if (task.state != State::Done) {
                    continue;
                }
                items.push_back({{"song", SongJson::write(task.song)},
                                 {"path", task.path},
                                 {"size", task.total},
                                 {"quality", task.quality},
                                 {"finished", task.finished}});
            }
            Store::save(RECORD_STORE, items.dump(), true);
        }

        std::string pathKey(const std::string& path) {
            std::string key = toUtf8(fromUtf8(path).lexically_normal());
#ifdef _WIN32
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) { return (char) std::tolower(c); });
#endif
            return key;
        }

        std::string folded(const std::string& text) {
            std::string out;
            for (unsigned char c : text) {
                if (c >= 0x80 || std::isalnum(c)) {
                    out += (char) std::tolower(c);
                }
            }
            return out;
        }

        int estimate(const std::string& extension, std::int64_t size, std::int64_t durationMs) {
            if (extension == ".flac") {
                return durationMs > 0 && size * 8 / durationMs > 1600 ? (int) Player::Quality::Hires
                                                                      : (int) Player::Quality::Lossless;
            }
            if (durationMs <= 0) {
                return (int) Player::Quality::Exhigh;
            }
            std::int64_t kbps = size * 8 / durationMs;
            int low = extension == ".m4a" ? 128 : 160;
            int high = extension == ".m4a" ? 208 : 256;
            return kbps < low     ? (int) Player::Quality::Standard
                    : kbps < high ? (int) Player::Quality::Higher
                                  : (int) Player::Quality::Exhigh;
        }

        std::int64_t epochOf(std::filesystem::file_time_type time) {
            auto delta = time - std::filesystem::file_time_type::clock::now();
            auto moment = std::chrono::system_clock::now() +
                    std::chrono::duration_cast<std::chrono::system_clock::duration>(delta);
            return std::chrono::duration_cast<std::chrono::milliseconds>(moment.time_since_epoch()).count();
        }

        void refill(std::uint64_t id, const MusicSearch::Song& found) {
            Task* target = find(id);
            if (target == nullptr) {
                return;
            }
            target->song = found;
            tasksRevision++;
            save();
        }

        void identify(std::uint64_t id) {
            Task* task = find(id);
            if (task == nullptr || task->song.name.empty()) {
                return;
            }
            if (task->song.id > 0) {
                std::int64_t song = task->song.id;
                MusicApi::request<b_music_base_ncm::MusicDetail>(
                        [song](MusicApi::Client& client) { return client.get_song_detail(song); },
                        [id](MusicApi::Result<b_music_base_ncm::MusicDetail> result) {
                            if (result) {
                                refill(id, MusicSearch::songFrom(*result));
                            }
                        });
                return;
            }
            std::string keywords = task->song.name;
            if (!task->song.artists.empty()) {
                keywords += " " + task->song.artists;
            }
            MusicSearch::Song wanted = task->song;
            MusicApi::request<b_music_base_ncm::MusicSearchResult>(
                    [keywords](MusicApi::Client& client) {
                        return client.cloud_search(keywords, b_music_base_ncm::SearchType::Song, 5);
                    },
                    [id, wanted](MusicApi::Result<b_music_base_ncm::MusicSearchResult> result) {
                        if (!result) {
                            return;
                        }
                        for (const auto& detail : result->songs) {
                            MusicSearch::Song found = MusicSearch::songFrom(detail);
                            if (folded(found.name) != folded(wanted.name)) {
                                continue;
                            }
                            bool sameArtist = wanted.artistNames.empty();
                            for (const std::string& mine : wanted.artistNames) {
                                for (const std::string& theirs : found.artistNames) {
                                    sameArtist = sameArtist || folded(mine) == folded(theirs);
                                }
                            }
                            if (sameArtist) {
                                refill(id, found);
                                return;
                            }
                        }
                    });
        }

        void adopt() {
            std::filesystem::path dir = folder();
            std::error_code error;
            if (!std::filesystem::is_directory(dir, error)) {
                return;
            }
            std::unordered_set<std::string> known;
            for (const Task& task : list) {
                if (!task.path.empty()) {
                    known.insert(pathKey(task.path));
                }
            }
            bool added = false;
            std::filesystem::recursive_directory_iterator it(
                    dir, std::filesystem::directory_options::skip_permission_denied, error);
            std::filesystem::recursive_directory_iterator end;
            for (; !error && it != end; it.increment(error)) {
                try {
                    const std::filesystem::directory_entry& entry = *it;
                    std::error_code status;
                    if (it.depth() >= ADOPT_DEPTH && entry.is_directory(status)) {
                        it.disable_recursion_pending();
                        continue;
                    }
                    std::string extension = Text::extension(entry.path());
                    if (!entry.is_regular_file(status) ||
                        (extension != ".mp3" && extension != ".flac" && extension != ".m4a")) {
                        continue;
                    }
                    std::string path = toUtf8(entry.path());
                    if (known.count(pathKey(path)) != 0) {
                        continue;
                    }
                    Task task;
                    task.id = nextId++;
                    task.song = LocalTags::read(entry.path());
                    task.path = path;
                    task.total = task.done = (std::int64_t) entry.file_size(status);
                    task.quality = estimate(extension, task.total, task.song.durationMs);
                    task.finished = epochOf(entry.last_write_time(status));
                    task.state = State::Done;
                    list.push_back(std::move(task));
                    added = true;
                } catch (const std::exception&) {
                }
            }
            if (!added) {
                return;
            }
            std::stable_sort(list.begin(), list.end(),
                             [](const Task& a, const Task& b) { return a.finished < b.finished; });
            save();
        }

        void readRecord() {
            std::optional<std::string> text = Store::load(RECORD_STORE);
            if (!text) {
                return;
            }
            nlohmann::json items = nlohmann::json::parse(*text, nullptr, false);
            if (!items.is_array()) {
                return;
            }
            for (const nlohmann::json& item : items) {
                if (!item.is_object() || !item.contains("song")) {
                    continue;
                }
                Task task;
                task.id = nextId++;
                task.song = SongJson::read(item["song"]);
                task.path = item.value("path", std::string());
                task.total = item.value("size", (std::int64_t) 0);
                task.done = task.total;
                task.quality = item.value("quality", 0);
                task.finished = item.value("finished", (std::int64_t) 0);
                task.state = State::Done;
                std::error_code error;
                if (task.song.id > 0 && !task.path.empty() && std::filesystem::exists(fromUtf8(task.path), error)) {
                    list.push_back(std::move(task));
                }
            }
        }

        void load() {
            if (loaded) {
                return;
            }
            loaded = true;
            readRecord();
            adopt();
            tasksRevision++;
            for (const Task& task : list) {
                if (task.state == State::Done && (task.song.id <= 0 || task.song.cover.empty())) {
                    identify(task.id);
                }
            }
        }

        std::string clean(const std::string& text) {
            std::string out;
            for (char c : text) {
                unsigned char byte = (unsigned char) c;
                bool bad = byte < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' ||
                        c == '|' || c == '?' || c == '*';
                out += bad ? '_' : c;
            }
            while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
                out.pop_back();
            }
            if (out.size() > NAME_LIMIT) {
                size_t cut = NAME_LIMIT;
                while (cut > 0 && ((unsigned char) out[cut] & 0xC0) == 0x80) {
                    cut--;
                }
                out.resize(cut);
            }
            return out.empty() ? std::string("未命名") : out;
        }

        std::string primaryArtist(const MusicSearch::Song& song) {
            for (const std::string& name : song.artistNames) {
                if (!name.empty()) {
                    return name;
                }
            }
            return song.artists;
        }

        std::string fileName(const MusicSearch::Song& song) {
            switch (naming()) {
                case Naming::ArtistTitle: return song.artists.empty() ? song.name : song.artists + " - " + song.name;
                case Naming::TitleArtist: return song.artists.empty() ? song.name : song.name + " - " + song.artists;
                default: return song.name;
            }
        }

        std::filesystem::path target(const MusicSearch::Song& song, const std::string& extension) {
            std::string base = clean(fileName(song));
            std::filesystem::path dir = folder();
            Grouping mode = grouping();
            if (mode != Grouping::None) {
                std::string artist = primaryArtist(song);
                dir /= fromUtf8(clean(artist.empty() ? "未知歌手" : artist));
                if (mode == Grouping::ArtistAlbum) {
                    dir /= fromUtf8(clean(song.album.empty() ? "未知专辑" : song.album));
                }
            }
            std::filesystem::path path = dir / fromUtf8(base + "." + extension);
            std::error_code error;
            for (int n = 2; std::filesystem::exists(path, error) && n < 1000; n++) {
                path = dir / fromUtf8(base + " (" + std::to_string(n) + ")." + extension);
            }
            return path;
        }

        int qualityOf(const std::string& level, int fallback) {
            for (int i = 0; i < (int) (sizeof(LEVELS) / sizeof(LEVELS[0])); i++) {
                if (level == LEVELS[i]) {
                    return i;
                }
            }
            return fallback;
        }

        std::string extensionOf(const b_music_base_ncm::PlayUrlInfo& info) {
            std::string type = info.type;
            for (char& c : type) {
                c = (char) std::tolower((unsigned char) c);
            }
            if (type == "mp3" || type == "flac" || type == "m4a") {
                return type;
            }
            std::string url = info.url.substr(0, info.url.find('?'));
            size_t dot = url.find_last_of('.');
            std::string guess = dot == std::string::npos ? std::string() : url.substr(dot + 1);
            if (guess == "mp3" || guess == "flac" || guess == "m4a") {
                return guess;
            }
            return "mp3";
        }

        size_t onWrite(char* data, size_t size, size_t count, void* user) {
            std::ofstream* out = (std::ofstream*) user;
            out->write(data, (std::streamsize) (size * count));
            return *out ? size * count : 0;
        }

        int onProgress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t) {
            Progress* progress = (Progress*) user;
            if (total > 0) {
                progress->total.store((std::int64_t) total);
            }
            progress->done.store((std::int64_t) now);
            return progress->cancel.load() ? 1 : 0;
        }

        void configure(CURL* curl, const std::string& url) {
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            b_music_base_ncm::apply_system_ca(curl);
            ProxyHttp::applyCurl(curl, false);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
#if LIBCURL_VERSION_NUM >= 0x075500
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTP | CURLPROTO_HTTPS);
#endif
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 256L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");
        }

        void fail(const std::shared_ptr<Progress>& progress, const std::string& error) {
            std::lock_guard<std::mutex> guard(progress->lock);
            progress->error = error;
            progress->phase.store(PHASE_FAILED);
        }

        void transfer(std::shared_ptr<Progress> progress, std::string url, std::filesystem::path path,
                      AudioTags::Info info, std::string cover) {
            std::filesystem::path part = path;
            part += ".part";
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            bool ok = false;
            long status = 0;
            {
                std::ofstream out(part, std::ios::binary | std::ios::trunc);
                if (!out) {
                    fail(progress, "无法写入下载文件夹");
                    return;
                }
                CURL* curl = curl_easy_init();
                if (curl == nullptr) {
                    fail(progress, "网络初始化失败");
                    return;
                }
                configure(curl, url);
                curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &onWrite);
                curl_easy_setopt(curl, CURLOPT_WRITEDATA, &out);
                curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
                curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &onProgress);
                curl_easy_setopt(curl, CURLOPT_XFERINFODATA, progress.get());
                CURLcode code = curl_easy_perform(curl);
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
                curl_easy_cleanup(curl);
                out.flush();
                ok = code == CURLE_OK && status < 400 && (bool) out;
            }
            if (progress->cancel.load()) {
                std::filesystem::remove(part, error);
                progress->phase.store(PHASE_CANCELLED);
                return;
            }
            if (!ok) {
                std::filesystem::remove(part, error);
                fail(progress, status >= 400 ? "服务器拒绝了下载请求" : "下载中断，请重试");
                return;
            }
            if (!progress->sourceName.empty() && !AudioProbe::probe(part).valid) {
                std::filesystem::remove(part, error);
                fail(progress, "音源未返回有效音频");
                return;
            }
            progress->phase.store(PHASE_TAGGING);
            if (auto image = CoverCache::load(cover)) {
                info.cover = image->bytes;
            }
            if (!AudioTags::write(part, path, info)) {
                std::filesystem::rename(part, path, error);
                if (error) {
                    fail(progress, "无法保存文件");
                    return;
                }
            } else {
                std::filesystem::remove(part, error);
            }
            {
                std::lock_guard<std::mutex> guard(progress->lock);
                progress->path = toUtf8(path);
            }
            progress->phase.store(PHASE_DONE);
        }

        int running() {
            int count = 0;
            for (const Task& task : list) {
                if (task.state == State::Resolving || task.state == State::Running || task.state == State::Tagging) {
                    count++;
                }
            }
            return count;
        }

        void begin(Task& task) {
            task.state = State::Resolving;
            task.error.clear();
            task.done = 0;
            task.total = 0;
            std::uint64_t id = task.id;
            auto song = PlaybackSource::detail(task.song);
            auto options = Player::sourceOptions();
            auto level = (b_music_base_ncm::AudioLevel) task.quality;
            int serial = generation;
            MusicApi::request<b_music_base_ncm::PlayUrlInfo>(
                    [song, level, options](MusicApi::Client& client) {
                        return PlaybackSource::resolveDownload(client, song, level, options);
                    },
                    [id, serial](MusicApi::Result<b_music_base_ncm::PlayUrlInfo> result) {
                        if (serial != generation) {
                            return;
                        }
                        Task* task = find(id);
                        if (task == nullptr || task->state != State::Resolving) {
                            return;
                        }
                        if (SongRights::blocked(task->song)) {
                            task->state = State::Failed;
                            task->error = "无版权";
                            tasksRevision++;
                            return;
                        }
                        if (!result) {
                            task->state = State::Failed;
                            switch (result.error().code) {
                                case b_music_base_ncm::Errc::Unsupported: task->error = "只能试听片段，无法下载"; break;
                                case b_music_base_ncm::Errc::NotFound: task->error = "没有可下载的音源"; break;
                                default: task->error = MusicApi::describe(result.error()); break;
                            }
                            tasksRevision++;
                            return;
                        }
                        const auto& options = Player::sourceOptions();
                        const auto* source = options.find(result->source);
                        if (source && !options.allows(result->source)) {
                            task->state = State::Queued;
                            tasksRevision++;
                            return;
                        }
                        task->quality = qualityOf(result->level, task->quality);
                        task->total = result->size;
                        task->state = State::Running;
                        tasksRevision++;
                        auto progress = std::make_shared<Progress>();
                        if (source) {
                            progress->sourceName = source->name;
                        }
                        progress->total.store(result->size);
                        active[id] = progress;
                        lastBytes[id] = 0;
                        AudioTags::Info info;
                        info.title = task->song.name;
                        info.artists = task->song.artistNames;
                        if (info.artists.empty() && !task->song.artists.empty()) {
                            info.artists.push_back(task->song.artists);
                        }
                        info.album = task->song.album;
                        std::string extension = extensionOf(*result);
                        info.comment = NcmFile::describe(task->song, extension == "flac" ? "flac" : "mp3", result->br);
                        std::filesystem::path path = target(task->song, extension);
                        if (!threads) {
                            threads = std::make_unique<TaskThreads>();
                        }
                        threads->start([progress, url = result->url, path, info, cover = task->song.cover]() mutable {
                            transfer(std::move(progress), std::move(url), std::move(path), std::move(info),
                                     std::move(cover));
                        });
                    });
        }

        bool queue(const MusicSearch::Song& song) {
            if (song.id <= 0) {
                return false;
            }
            for (const Task& task : list) {
                if (task.song.id == song.id && task.state != State::Failed && task.state != State::Cancelled) {
                    return false;
                }
            }
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [&song](const Task& task) {
                                          return task.song.id == song.id &&
                                                  (task.state == State::Failed || task.state == State::Cancelled);
                                      }),
                       list.end());
            Task task;
            task.id = nextId++;
            task.song = song;
            int preferred = Config::data().value("downloadQuality", -1);
            task.quality = preferred >= 0 && preferred < Player::QUALITY_COUNT ? preferred : (int) Player::quality();
            list.push_back(std::move(task));
            tasksRevision++;
            return true;
        }
    }

    const std::vector<Task>& tasks() {
        load();
        return list;
    }

    std::uint64_t revision() {
        load();
        return tasksRevision;
    }

    void add(const MusicSearch::Song& song) {
        if (downloaded(song.id)) {
            Notices::add(Notices::Kind::Info, "这首歌已经下载过了", 2000);
            return;
        }
        if (SongRights::pending(song)) {
            SongRights::whenReady(song, [song] { add(song); });
            return;
        }
        if (SongRights::blocked(song)) {
            Notices::add(Notices::Kind::Failed, "无版权", 3000);
            return;
        }
        Notices::add(Notices::Kind::Info, queue(song) ? "已加入下载队列" : "这首歌已在下载队列中", 2000);
    }

    void add(const std::vector<MusicSearch::Song>& songs) {
        if (SongRights::pending(songs)) {
            SongRights::whenReady(songs, [songs] { add(songs); });
            return;
        }
        load();
        size_t added = 0;
        size_t locked = 0;
        for (const MusicSearch::Song& song : songs) {
            if (SongRights::blocked(song) && !downloaded(song.id)) {
                locked++;
            } else if (queue(song)) {
                added++;
            }
        }
        if (locked && locked == songs.size()) {
            Notices::add(Notices::Kind::Failed, "无版权", 3000);
            return;
        }
        std::string message = added ? "已加入下载队列 " + std::to_string(added) + " 首"
                : locked            ? "其余歌曲已下载或在队列中"
                                    : "这些歌都已下载或在队列中";
        if (locked) {
            message = "已跳过 " + std::to_string(locked) + " 首无版权歌曲，" + message;
        }
        Notices::add(Notices::Kind::Info, message, 2000);
    }

    void cancel(std::uint64_t id) {
        Task* task = find(id);
        if (task == nullptr) {
            return;
        }
        auto found = active.find(id);
        if (found != active.end()) {
            found->second->cancel.store(true);
        }
        if (task->state == State::Queued || task->state == State::Resolving) {
            task->state = State::Cancelled;
            tasksRevision++;
        }
    }

    void retry(std::uint64_t id) {
        Task* task = find(id);
        if (task != nullptr && (task->state == State::Failed || task->state == State::Cancelled)) {
            task->state = State::Queued;
            task->error.clear();
            task->done = 0;
            tasksRevision++;
        }
    }

    void remove(std::uint64_t id) {
        cancel(id);
        size_t before = list.size();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [id](const Task& task) {
                                      return task.id == id && task.state != State::Running &&
                                              task.state != State::Tagging;
                                  }),
                   list.end());
        if (list.size() != before) {
            tasksRevision++;
        }
        save();
    }

    void removeRecords(const std::vector<std::uint64_t>& ids) {
        std::unordered_set<std::uint64_t> selected(ids.begin(), ids.end());
        auto removed = std::erase_if(list, [&](const Task& task) {
            return task.state == State::Done && selected.contains(task.id);
        });
        if (removed) {
            ++tasksRevision;
            save();
            Notices::add(Notices::Kind::Done, "已移除 " + std::to_string(removed) + " 条下载记录", 2000);
        }
    }

    void clearFinished() {
        size_t before = list.size();
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [](const Task& task) {
                                      return task.state == State::Failed || task.state == State::Cancelled;
                                  }),
                   list.end());
        if (list.size() != before) {
            tasksRevision++;
        }
    }

    bool downloaded(std::int64_t song) {
        load();
        return std::any_of(list.begin(), list.end(),
                           [song](const Task& task) { return task.song.id == song && task.state == State::Done; });
    }

    std::string pathOf(std::int64_t song) {
        load();
        for (const Task& task : list) {
            if (task.song.id == song && task.state == State::Done && !task.path.empty()) {
                return task.path;
            }
        }
        return std::string();
    }

    bool pending(std::int64_t song) {
        return std::any_of(list.begin(), list.end(), [song](const Task& task) {
            return task.song.id == song && task.state != State::Done && task.state != State::Failed &&
                    task.state != State::Cancelled;
        });
    }

    const std::vector<float>& history() {
        return samples;
    }

    double speed() {
        return currentSpeed;
    }

    Naming naming() {
        int value = Config::data().value("downloadNaming", (int) Naming::ArtistTitle);
        if (value < (int) Naming::Title || value > (int) Naming::TitleArtist) {
            value = (int) Naming::ArtistTitle;
        }
        return (Naming) value;
    }

    void setNaming(Naming value) {
        Config::data()["downloadNaming"] = (int) value;
        Config::save();
    }

    Grouping grouping() {
        int value = Config::data().value("downloadGrouping", (int) Grouping::None);
        if (value < (int) Grouping::None || value > (int) Grouping::ArtistAlbum) {
            value = (int) Grouping::None;
        }
        return (Grouping) value;
    }

    void setGrouping(Grouping value) {
        Config::data()["downloadGrouping"] = (int) value;
        Config::save();
    }

    std::filesystem::path folder() {
        nlohmann::json& data = Config::data();
        std::string custom = data.value("downloadFolder", std::string());
        if (!custom.empty()) {
            return fromUtf8(custom);
        }
        return Platform::musicFolder() / "B Music";
    }

    void reveal(std::uint64_t id) {
        Task* task = find(id);
        if (task == nullptr || task->path.empty()) {
            return;
        }
        std::filesystem::path path = fromUtf8(task->path);
        std::error_code error;
        if (!std::filesystem::exists(path, error)) {
            Notices::add(Notices::Kind::Failed, "文件已经不在了", 3000);
            return;
        }
        Platform::reveal(path);
    }

    void openFolder() {
        std::filesystem::path path = folder();
        std::error_code error;
        std::filesystem::create_directories(path, error);
        Platform::open(path);
    }

    void start() {
        load();
    }

    void poll() {
        if (!loaded) {
            return;
        }
        for (auto it = active.begin(); it != active.end();) {
            Task* task = find(it->first);
            std::shared_ptr<Progress> progress = it->second;
            std::int64_t done = progress->done.load();
            std::int64_t previous = lastBytes[it->first];
            if (done > previous) {
                windowBytes += done - previous;
            }
            lastBytes[it->first] = done;
            int phase = progress->phase.load();
            if (task != nullptr) {
                task->done = done;
                std::int64_t total = progress->total.load();
                if (total > 0) {
                    task->total = total;
                }
                if (phase == PHASE_TAGGING) {
                    task->state = State::Tagging;
                }
            }
            if (phase == PHASE_DONE || phase == PHASE_FAILED || phase == PHASE_CANCELLED) {
                if (task != nullptr) {
                    std::lock_guard<std::mutex> guard(progress->lock);
                    if (phase == PHASE_DONE) {
                        task->state = State::Done;
                        task->path = progress->path;
                        task->done = task->total = std::max(task->total, done);
                        task->finished = now();
                        task->speed = 0.0;
                        if (!progress->sourceName.empty()) {
                            Notices::add(Notices::Kind::Done,
                                         "《" + task->song.name + "》已通过" + progress->sourceName + "源下载", 3000);
                        }
                    } else if (phase == PHASE_FAILED) {
                        task->state = State::Failed;
                        task->error = progress->error;
                    } else {
                        task->state = State::Cancelled;
                    }
                    tasksRevision++;
                }
                lastBytes.erase(it->first);
                it = active.erase(it);
                if (phase == PHASE_DONE) {
                    save();
                }
                continue;
            }
            ++it;
        }
        auto clock = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(clock - windowStart).count();
        if (elapsed >= SAMPLE_SECONDS) {
            currentSpeed = (double) windowBytes / elapsed;
            bool busy = !active.empty();
            if (busy || !samples.empty()) {
                samples.push_back((float) currentSpeed);
                if (samples.size() > HISTORY) {
                    samples.erase(samples.begin());
                }
            }
            if (!busy && std::all_of(samples.begin(), samples.end(), [](float value) { return value <= 0.0f; })) {
                samples.clear();
            }
            std::int64_t share = active.empty() ? 0 : windowBytes / (std::int64_t) active.size();
            for (Task& task : list) {
                if (task.state == State::Running) {
                    task.speed = (double) share / elapsed;
                }
            }
            windowBytes = 0;
            windowStart = clock;
        }
        if (threads) {
            threads->reap();
        }
        if (!MusicApi::ready()) {
            return;
        }
        int slots = PARALLEL - running();
        for (Task& task : list) {
            if (slots <= 0) {
                break;
            }
            if (task.state == State::Queued && !SongRights::pending(task.song)) {
                if (SongRights::blocked(task.song)) {
                    task.state = State::Failed;
                    task.error = "无版权";
                    tasksRevision++;
                    continue;
                }
                begin(task);
                slots--;
            }
        }
    }

    void stop() {
        ++generation;
        for (auto& [id, progress] : active) {
            progress->cancel.store(true);
        }
        if (threads) {
            threads->joinAll();
            threads.reset();
        }
        active.clear();
    }
}
