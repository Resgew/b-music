#include "app/music/LocalMusic.h"
#include "app/music/Downloads.h"
#include "app/music/LocalTags.h"
#include "app/music/Together.h"
#include "app/player/MediaSession.h"
#include "app/player/MvPlayer.h"
#include "app/player/Player.h"
#include "app/system/AsyncTasks.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Text.h"

#include <core/crypto/crypto.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace LocalMusic {

    namespace {
        constexpr const char* MY_MUSIC = "<mymusic>";
        constexpr const char* DOWNLOAD = "<download>";
        constexpr const char* WINDOWS_MEDIA = "<windowsmedia>";
        constexpr const char* ITUNES = "<itunes>";
        constexpr const char* NETEASE = "<netease>";
        constexpr const char* CONFIG_KEY = "localFolders";
        constexpr const char* EXTENSIONS[] = {".mp3", ".flac", ".m4a", ".ncm"};

        struct Track {
            MusicSearch::Song song;
            std::int64_t size = 0;
            std::int64_t modified = 0;
        };

        struct Outcome {
            std::vector<Track> tracks;
            std::unordered_map<std::string, Track> cache;
        };

        std::vector<MusicSearch::Song> shownSongs;
        std::vector<std::int64_t> shownSizes;
        std::unordered_map<std::string, Track> cache;
        std::thread worker;
        std::atomic<bool> busy{false};
        std::atomic<bool> cancel{false};
        std::atomic<int> counted{0};
        std::mutex lock;
        std::optional<Outcome> outcome;
        bool again = false;
        bool done = false;
        int changes = 0;

        std::atomic_uint dropGeneration = 0;
        AsyncTasks dropTasks;
        std::deque<std::filesystem::path> pendingFiles;
        std::unordered_set<std::string> dropPaths;
        bool reading = false;
        bool accepted = false;

        std::filesystem::path fromUtf8(const std::string& text) {
            return std::filesystem::path(std::u8string(text.begin(), text.end()));
        }

        std::string toUtf8(const std::filesystem::path& path) {
            std::u8string text = path.u8string();
            return std::string(text.begin(), text.end());
        }

        bool directory(const std::filesystem::path& path) {
            std::error_code error;
            return !path.empty() && std::filesystem::is_directory(path, error);
        }

        bool builtin(const std::string& key) {
            return key == MY_MUSIC || key == DOWNLOAD || key == WINDOWS_MEDIA || key == ITUNES || key == NETEASE;
        }

        std::filesystem::path netease() {
            std::filesystem::path best;
            std::uint64_t most = 0;
            for (const Platform::Drive& drive : Platform::fixedDrives()) {
                std::filesystem::path candidate = drive.root / "CloudMusic";
                if (directory(candidate) && (best.empty() || drive.free > most)) {
                    best = candidate;
                    most = drive.free;
                }
            }
            return best;
        }

        std::filesystem::path itunes() {
            std::filesystem::path base = Platform::musicFolder() / "iTunes";
            for (const char* name : {"iTunes Music Library.xml", "iTunes Library.xml"}) {
                std::ifstream in(base / name, std::ios::binary);
                if (!in) {
                    continue;
                }
                std::string head(256 * 1024, '\0');
                in.read(head.data(), (std::streamsize) head.size());
                head.resize((size_t) in.gcount());
                size_t key = head.find("<key>Music Folder</key>");
                size_t open = key == std::string::npos ? key : head.find("<string>", key);
                size_t close = open == std::string::npos ? open : head.find("</string>", open);
                if (close == std::string::npos) {
                    continue;
                }
                std::string url = b_music_base_ncm::crypto::url_decode(head.substr(open + 8, close - open - 8));
                for (const char* prefix : {"file://localhost/", "file:///"}) {
                    if (url.rfind(prefix, 0) == 0) {
                        url = url.substr(std::char_traits<char>::length(prefix));
#ifndef _WIN32
                        url = "/" + url;
#endif
                        break;
                    }
                }
                std::filesystem::path folder = fromUtf8(url);
                if (directory(folder)) {
                    return folder;
                }
            }
            for (std::filesystem::path folder : {base / "iTunes Media", Platform::musicFolder() / "Music" / "Media"}) {
                if (directory(folder)) {
                    return folder;
                }
            }
            return std::filesystem::path();
        }

        std::vector<std::filesystem::path> resolve(const std::string& key) {
            if (key == MY_MUSIC) {
                return {Platform::musicFolder()};
            }
            if (key == DOWNLOAD) {
                return {Platform::downloadsFolder()};
            }
            if (key == WINDOWS_MEDIA) {
                return Platform::musicLibrary();
            }
            if (key == ITUNES) {
                return {itunes()};
            }
            if (key == NETEASE) {
                return {netease()};
            }
            return {fromUtf8(key)};
        }

        std::vector<std::string> defaults() {
            std::vector<std::string> keys = {MY_MUSIC, DOWNLOAD};
#ifdef _WIN32
            keys.push_back(WINDOWS_MEDIA);
#endif
#if defined(_WIN32) || defined(__APPLE__)
            keys.push_back(ITUNES);
#endif
#ifdef _WIN32
            keys.push_back(NETEASE);
#endif
            return keys;
        }

        std::string labelOf(const std::string& key) {
            if (key == MY_MUSIC) {
                return "我的音乐";
            }
            if (key == DOWNLOAD) {
                return "下载";
            }
            if (key == WINDOWS_MEDIA) {
                return "Windows Media Player";
            }
            if (key == ITUNES) {
                return "iTunes";
            }
            if (key == NETEASE) {
                return toUtf8(netease().make_preferred());
            }
            return key;
        }

        std::string identity(const std::filesystem::path& path) {
            auto normal = path.lexically_normal();
#ifdef _WIN32
            std::wstring text = normal.native();
            CharLowerBuffW(text.data(), (DWORD) text.size());
            return Text::narrow(text);
#else
            return toUtf8(normal);
#endif
        }

        void receive(unsigned generation, std::vector<MusicSearch::Song> songs) {
            if (generation != dropGeneration) {
                return;
            }
            reading = false;
            if (!songs.empty()) {
                accepted = true;
                Player::playTemporary(std::move(songs));
            }
            if (pendingFiles.empty()) {
                dropPaths.clear();
                if (!accepted) {
                    Notices::add(Notices::Kind::Info, "没有可播放的音乐文件", 2000);
                }
            }
        }

        void readDropped() {
            if (reading || pendingFiles.empty()) {
                return;
            }
            // Start playback as soon as the first track is ready, then append in batches.
            size_t count = Player::temporary() ? 32 : 1;
            std::vector<std::filesystem::path> files;
            while (!pendingFiles.empty() && files.size() < count) {
                files.push_back(std::move(pendingFiles.front()));
                pendingFiles.pop_front();
            }
            unsigned generation = dropGeneration;
            reading = true;
            dropTasks.run(
                    [generation, files = std::move(files)](std::stop_token stop) -> AsyncTasks::Continuation {
                        std::vector<MusicSearch::Song> songs;
                        for (const auto& path : files) {
                            if (stop.stop_requested() || generation != dropGeneration) {
                                return {};
                            }
                            if (checkDrop(path) != DropStatus::Playable) {
                                continue;
                            }
                            try {
                                auto song = LocalTags::read(path);
                                song.file = toUtf8(path);
                                songs.push_back(std::move(song));
                            } catch (const std::exception&) {
                                continue;
                            }
                        }
                        return [generation, songs = std::move(songs)]() mutable {
                            receive(generation, std::move(songs));
                        };
                    },
                    [generation](const std::string&) { return [generation] { receive(generation, {}); }; });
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

        std::string sameKey(const MusicSearch::Song& song) {
            std::string artists;
            for (const std::string& name : song.artistNames) {
                artists += name;
            }
            return folded(song.name) + "|" + folded(artists.empty() ? song.artists : artists);
        }

        bool sameSong(const MusicSearch::Song& a, const MusicSearch::Song& b) {
            if (a.id > 0 && b.id > 0 && a.id != b.id) {
                return false;
            }
            if (a.durationMs <= 0 || b.durationMs <= 0) {
                return true;
            }
            return std::llabs(a.durationMs - b.durationMs) <= 3000;
        }

        int rank(const MusicSearch::Song& song) {
            return (song.id > 0 ? 2 : 0) + (song.cover.empty() ? 0 : 1);
        }

        std::vector<std::string> checkedKeys() {
            std::vector<std::string> keys;
            for (const Folder& folder : folders()) {
                if (folder.checked) {
                    keys.push_back(folder.key);
                }
            }
            return keys;
        }

        Outcome scan(const std::vector<std::string>& keys, std::unordered_map<std::string, Track> previous) {
            Outcome out;
            std::unordered_set<std::string> seen;
            for (const std::string& key : keys) {
                for (const std::filesystem::path& root : resolve(key)) {
                    if (!directory(root)) {
                        continue;
                    }
                    std::error_code error;
                    std::filesystem::recursive_directory_iterator it(
                            root, std::filesystem::directory_options::skip_permission_denied, error);
                    std::filesystem::recursive_directory_iterator end;
                    for (; !error && it != end; it.increment(error)) {
                        try {
                            if (cancel) {
                                return out;
                            }
                            const std::filesystem::directory_entry& entry = *it;
                            std::error_code status;
                            if (!entry.is_regular_file(status) || !hasAudioExtension(entry.path())) {
                                continue;
                            }
                            std::string id = identity(entry.path());
                            if (!seen.insert(id).second) {
                                continue;
                            }
                            Track track;
                            track.size = (std::int64_t) entry.file_size(status);
                            track.modified = (std::int64_t) entry.last_write_time(status).time_since_epoch().count();
                            auto known = previous.find(id);
                            if (known != previous.end() && known->second.size == track.size &&
                                known->second.modified == track.modified) {
                                track.song = known->second.song;
                            } else {
                                track.song = LocalTags::read(entry.path());
                                track.song.file = toUtf8(entry.path());
                            }
                            out.cache[id] = track;
                            out.tracks.push_back(std::move(track));
                            counted++;
                        } catch (const std::exception&) {
                        }
                    }
                }
            }
            std::stable_sort(out.tracks.begin(), out.tracks.end(),
                             [](const Track& a, const Track& b) { return a.modified > b.modified; });
            return out;
        }

        void start() {
            if (worker.joinable()) {
                worker.join();
            }
            cancel = false;
            busy = true;
            counted = 0;
            std::vector<std::string> keys = checkedKeys();
            worker = std::thread([keys, previous = cache]() mutable {
                Outcome result = scan(keys, std::move(previous));
                std::lock_guard<std::mutex> guard(lock);
                outcome = std::move(result);
                busy = false;
            });
        }
    }

    bool hasAudioExtension(const std::filesystem::path& path) {
        std::string extension = Text::extension(path);
        return std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS),
                           [&](const char* known) { return extension == known; });
    }

    const char* dropRestriction() {
        if (MvPlayer::active()) {
            return "请退出 MV 后再拖入音乐";
        }
        return Together::active() ? "请退出一起听后再拖入音乐" : nullptr;
    }

    DropStatus checkDrop(const std::filesystem::path& path) {
        std::error_code error;
        auto status = std::filesystem::status(path, error);
        if (error || !std::filesystem::exists(status)) {
            return DropStatus::Unknown;
        }
        if (!std::filesystem::is_regular_file(status)) {
            return DropStatus::Unplayable;
        }
        try {
            if (hasAudioExtension(path) && MediaSession::canDecode(path)) {
                return DropStatus::Playable;
            }
#ifdef _WIN32
            auto file = _wfopen(path.c_str(), L"rb");
#else
            auto file = std::fopen(path.c_str(), "rb");
#endif
            if (!file) {
                return DropStatus::Unknown;
            }
            std::fgetc(file);
            bool failed = std::ferror(file) != 0;
            std::fclose(file);
            return failed ? DropStatus::Unknown : DropStatus::Unplayable;
        } catch (const std::exception&) {
            return DropStatus::Unknown;
        }
    }

    void dropFiles(std::vector<std::filesystem::path> files) {
        if (const char* reason = dropRestriction()) {
            Notices::add(Notices::Kind::Info, reason, 2000);
            return;
        }
        if (!dropping()) {
            accepted = false;
            if (Player::temporary()) {
                for (const auto& song : Player::queue()) {
                    dropPaths.insert(identity(fromUtf8(song.file)));
                }
            }
        }
        bool duplicate = false;
        for (auto& path : files) {
            if (!path.is_absolute() || !hasAudioExtension(path)) {
                continue;
            }
            if (!dropPaths.insert(identity(path)).second) {
                duplicate = true;
                continue;
            }
            pendingFiles.push_back(std::move(path));
        }
        if (!dropping()) {
            dropPaths.clear();
            Notices::add(Notices::Kind::Info, duplicate ? "歌曲已在临时列表中" : "没有可播放的音乐文件", 2000);
            return;
        }
        readDropped();
    }

    bool dropping() {
        return reading || !pendingFiles.empty();
    }

    void cancelDrops() {
        if (!dropping()) {
            return;
        }
        ++dropGeneration;
        pendingFiles.clear();
        dropPaths.clear();
        reading = false;
    }

    void poll() {
        dropTasks.poll();
        readDropped();
        std::optional<Outcome> result;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (outcome) {
                result = std::move(outcome);
                outcome.reset();
            }
        }
        if (!result) {
            return;
        }
        if (worker.joinable()) {
            worker.join();
        }
        if (cancel) {
            return;
        }
        cache = std::move(result->cache);
        std::unordered_map<std::string, const MusicSearch::Song*> recorded;
        for (const Downloads::Task& task : Downloads::tasks()) {
            if (task.state == Downloads::State::Done && !task.path.empty() && task.song.id > 0) {
                recorded[identity(fromUtf8(task.path))] = &task.song;
            }
        }
        std::vector<Track> merged;
        std::unordered_map<std::string, std::vector<size_t>> groups;
        for (Track& track : result->tracks) {
            if (track.song.id <= 0) {
                auto known = recorded.find(identity(fromUtf8(track.song.file)));
                if (known != recorded.end()) {
                    std::string file = track.song.file;
                    track.song = *known->second;
                    track.song.file = file;
                }
            }
            std::vector<size_t>& group = groups[sameKey(track.song)];
            auto twin = std::find_if(group.begin(), group.end(),
                                     [&](size_t index) { return sameSong(merged[index].song, track.song); });
            if (twin == group.end()) {
                group.push_back(merged.size());
                merged.push_back(std::move(track));
            } else if (rank(track.song) > rank(merged[*twin].song)) {
                merged[*twin] = std::move(track);
            }
        }
        shownSongs.clear();
        shownSizes.clear();
        for (Track& track : merged) {
            shownSongs.push_back(std::move(track.song));
            shownSizes.push_back(track.size);
        }
        done = true;
        changes++;
        if (again) {
            again = false;
            start();
        }
    }

    void stop() {
        cancelDrops();
        dropTasks.stop();
        cancel = true;
        if (worker.joinable()) {
            worker.join();
        }
    }

    void refresh() {
        if (busy) {
            again = true;
            return;
        }
        start();
    }

    bool scanning() {
        return busy;
    }

    bool scanned() {
        return done;
    }

    int found() {
        return counted;
    }

    int revision() {
        return changes;
    }

    const std::vector<MusicSearch::Song>& songs() {
        return shownSongs;
    }

    const std::vector<std::int64_t>& sizes() {
        return shownSizes;
    }

    std::vector<Folder> folders() {
        std::vector<Folder> out;
        const nlohmann::json& data = Config::data();
        auto stored = data.find(CONFIG_KEY);
        std::vector<std::string> builtins = defaults();
        if (stored != data.end() && stored->is_array()) {
            for (const nlohmann::json& item : *stored) {
                if (!item.is_object() || !item.contains("key") || !item["key"].is_string()) {
                    continue;
                }
                Folder folder;
                folder.key = item["key"].get<std::string>();
                folder.checked = item.value("checked", true);
                folder.custom = !builtin(folder.key);
                if (!folder.custom && std::find(builtins.begin(), builtins.end(), folder.key) == builtins.end()) {
                    continue;
                }
                out.push_back(std::move(folder));
            }
        }
        for (const std::string& key : builtins) {
            bool present = std::any_of(out.begin(), out.end(), [&](const Folder& folder) { return folder.key == key; });
            if (!present) {
                Folder folder;
                folder.key = key;
                out.push_back(std::move(folder));
            }
        }
        std::vector<Folder> shown;
        for (Folder& folder : out) {
            folder.label = labelOf(folder.key);
            if (folder.label.empty()) {
                continue;
            }
            shown.push_back(std::move(folder));
        }
        std::stable_partition(shown.begin(), shown.end(), [](const Folder& folder) { return !folder.custom; });
        return shown;
    }

    void apply(const std::vector<Folder>& folders) {
        nlohmann::json items = nlohmann::json::array();
        for (const Folder& folder : folders) {
            items.push_back({{"key", folder.key}, {"checked", folder.checked}});
        }
        Config::data()[CONFIG_KEY] = items;
        Config::save();
        refresh();
    }

    Folder custom(const std::string& path) {
        Folder folder;
        folder.key = toUtf8(fromUtf8(path).make_preferred());
        folder.label = folder.key;
        folder.custom = true;
        return folder;
    }
}
