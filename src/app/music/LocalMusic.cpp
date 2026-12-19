#include "app/music/LocalMusic.h"
#include "app/music/AudioProbe.h"
#include "app/music/Downloads.h"
#include "app/music/LocalDatabase.h"
#include "app/music/LocalIndex.h"
#include "app/music/LocalTags.h"
#include "app/music/OfficialNeteaseImporter.h"
#include "app/system/Config.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "app/system/Text.h"

#include <core/crypto/crypto.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace LocalMusic {

    namespace {
        constexpr const char* MY_MUSIC = "<mymusic>";
        constexpr const char* DOWNLOAD = "<download>";
        constexpr const char* WINDOWS_MEDIA = "<windowsmedia>";
        constexpr const char* ITUNES = "<itunes>";
        constexpr const char* NETEASE = "<netease>";
        constexpr const char* CONFIG_KEY = "localFolders";
        constexpr const char* AUTO_SYNC_OFFICIAL_KEY = "localAutoSyncOfficial";
        constexpr const char* OFFICIAL_DIRS_KEY = "localOfficialDirs";
        constexpr const char* EXTENSIONS[] = {".mp3", ".flac", ".m4a", ".ncm"};

        struct Track {
            MusicSearch::Song song;
            std::string pathKey;
            std::int64_t size = 0;
            std::int64_t modified = 0;
        };

        struct Candidate {
            std::filesystem::path path;
            std::string pathKey;
            std::int64_t size = 0;
            std::int64_t mtimeNs = 0;
        };

        struct Outcome {
            std::vector<Track> tracks;
            LocalIndex::ScanCommit commit;
            SyncStats stats;
            std::vector<std::filesystem::path> detectedOfficialDirs;
        };

        std::vector<MusicSearch::Song> shownSongs;
        std::vector<std::int64_t> shownSizes;
        std::vector<std::string> shownPathKeys;
        SyncStats currentStats;
        std::thread worker;
        std::atomic<bool> busy{false};
        std::atomic<bool> cancel{false};
        std::atomic<int> counted{0};
        std::mutex lock;
        std::optional<Outcome> outcome;
        bool again = false;
        bool waitingIndex = false;
        bool done = false;
        int changes = 0;
        int lastIndexRevision = 0;
        int scanBaseRevision = 0;
        int autoSyncOfficialState = -1;
        bool pendingForceOfficial = false;
        bool activeOfficialSync = false;
        std::string officialSyncNoticeId;

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return text;
        }

        bool directory(const std::filesystem::path& path) {
            std::error_code error;
            return !path.empty() && std::filesystem::is_directory(path, error);
        }

        bool builtin(const std::string& key) {
            return key == MY_MUSIC || key == DOWNLOAD || key == WINDOWS_MEDIA || key == ITUNES || key == NETEASE;
        }

        std::vector<std::filesystem::path> fallbackNeteaseDirectories() {
            std::filesystem::path best;
            std::uint64_t most = 0;
            for (const Platform::Drive& drive : Platform::fixedDrives()) {
                std::filesystem::path candidate = drive.root / "CloudMusic";
                if (directory(candidate) && (best.empty() || drive.free > most)) {
                    best = candidate;
                    most = drive.free;
                }
            }
            if (best.empty()) {
                return {};
            }
            return {best};
        }

        std::vector<std::filesystem::path> neteaseDirectoriesCachedOnly() {
            std::vector<std::filesystem::path> dirs = OfficialNeteaseImporter::cachedDownloadDirectories();
            if (dirs.empty()) {
                const nlohmann::json& data = Config::data();
                auto stored = data.find(OFFICIAL_DIRS_KEY);
                if (stored != data.end() && stored->is_array()) {
                    for (const nlohmann::json& item : *stored) {
                        if (!item.is_string()) {
                            continue;
                        }
                        std::filesystem::path path = Text::toPath(item.get<std::string>());
                        if (directory(path)) {
                            dirs.push_back(std::move(path));
                        }
                    }
                }
            }
            if (dirs.empty()) {
                dirs = fallbackNeteaseDirectories();
            }
            return dirs;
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
                std::filesystem::path folder = Text::toPath(url);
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

        std::vector<std::filesystem::path> resolve(const std::string& key,
                                                   const std::vector<std::filesystem::path>* officialDirs) {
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
                if (officialDirs != nullptr && !officialDirs->empty()) {
                    return *officialDirs;
                }
                return neteaseDirectoriesCachedOnly();
            }
            return {Text::toPath(key)};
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
                std::vector<std::filesystem::path> dirs = neteaseDirectoriesCachedOnly();
                if (!dirs.empty()) {
                    return Text::fromPath(dirs.front().make_preferred());
                }
                return directory(OfficialNeteaseImporter::officialLibraryDirectory()) ? "网易云音乐下载目录"
                                                                                       : std::string();
            }
            return key;
        }

        bool audio(const std::filesystem::path& path) {
            std::string extension = lower(path.extension().string());
            return std::any_of(std::begin(EXTENSIONS), std::end(EXTENSIONS),
                               [&](const char* known) { return extension == known; });
        }

        std::int64_t entryMtimeNs(const std::filesystem::directory_entry& entry, std::error_code& ec) {
            auto ft = entry.last_write_time(ec);
            if (ec) {
                return 0;
            }
            auto sys = std::chrono::clock_cast<std::chrono::system_clock>(ft);
            return std::chrono::duration_cast<std::chrono::nanoseconds>(sys.time_since_epoch()).count();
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

        std::vector<std::filesystem::path> deduplicateRoots(std::vector<std::filesystem::path> raw) {
            std::vector<std::pair<std::string, std::filesystem::path>> keyed;
            keyed.reserve(raw.size());
            for (std::filesystem::path& p : raw) {
                if (!directory(p)) {
                    continue;
                }
                std::filesystem::path norm = p.lexically_normal().make_preferred();
                std::string key = LocalDatabase::normalizePathKey(norm);
                while (key.size() > 1 && (key.back() == '\\' || key.back() == '/')) {
                    if (key.size() == 3 && key[1] == ':') {
                        break;
                    }
                    key.pop_back();
                }
                if (!key.empty()) {
                    keyed.emplace_back(std::move(key), std::move(norm));
                }
            }
            std::sort(keyed.begin(), keyed.end(),
                      [](const auto& a, const auto& b) { return a.first.size() < b.first.size(); });

            std::vector<std::string> keptKeys;
            std::vector<std::filesystem::path> out;
            for (auto& [key, path] : keyed) {
                bool covered = false;
                for (const std::string& parent : keptKeys) {
                    if (key == parent) {
                        covered = true;
                        break;
                    }
                    if (key.size() > parent.size() && key.compare(0, parent.size(), parent) == 0 &&
                        (parent.back() == '\\' || parent.back() == '/' || key[parent.size()] == '\\' ||
                         key[parent.size()] == '/')) {
                        covered = true;
                        break;
                    }
                }
                if (!covered) {
                    keptKeys.push_back(key);
                    out.push_back(std::move(path));
                }
            }
            return out;
        }

        MusicSearch::Song songFromFileRecord(const LocalDatabase::FileRecord& file, std::int64_t songId) {
            MusicSearch::Song song;
            song.id = songId;
            song.name = file.tagTitle;
            song.artists = file.tagArtists;
            if (!file.tagArtists.empty()) {
                size_t start = 0;
                while (start < file.tagArtists.size()) {
                    size_t sep = file.tagArtists.find(" / ", start);
                    std::string part = sep == std::string::npos ? file.tagArtists.substr(start)
                                                                : file.tagArtists.substr(start, sep - start);
                    if (!part.empty()) {
                        song.artistNames.push_back(std::move(part));
                    }
                    if (sep == std::string::npos) {
                        break;
                    }
                    start = sep + 3;
                }
                song.artistIds.assign(song.artistNames.size(), 0);
            }
            song.album = file.tagAlbum;
            song.durationMs = file.durationMs;
            song.file = file.path;
            return song;
        }

        void enrichCloudFromSong(LocalDatabase::CloudTrackRecord& cloud, const MusicSearch::Song& song) {
            if (cloud.name.empty()) {
                cloud.name = song.name;
            }
            if (cloud.artistNames.empty() && !song.artistNames.empty()) {
                cloud.artistNames = song.artistNames;
                cloud.artistIds = song.artistIds;
                cloud.artistIds.resize(cloud.artistNames.size(), 0);
                cloud.artists = song.artists;
            }
            if (cloud.album.empty()) {
                cloud.album = song.album;
            }
            if (cloud.albumId <= 0) {
                cloud.albumId = song.albumId;
            }
            if (cloud.mvId <= 0) {
                cloud.mvId = song.mvId;
            }
            if (cloud.cover.empty()) {
                cloud.cover = song.cover;
            }
            if (cloud.translation.empty()) {
                cloud.translation = song.translation;
            }
            if (cloud.durationMs <= 0) {
                cloud.durationMs = song.durationMs;
            }
        }

        Outcome scan(const std::vector<std::string>& keys,
                     const std::unordered_map<std::string, LocalIndex::IndexedFile>& dbSnapshot, bool includeOfficial,
                     bool forceOfficial) {
            Outcome out;
            auto t0 = std::chrono::steady_clock::now();

            if (keys.empty() && !forceOfficial) {
                auto t1 = std::chrono::steady_clock::now();
                out.stats.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
                return out;
            }

            bool neteaseChecked = forceOfficial || std::find(keys.begin(), keys.end(), NETEASE) != keys.end();
            OfficialNeteaseImporter::ImportResult official;
            std::vector<std::filesystem::path> officialDirs;
            if (includeOfficial) {
                official = OfficialNeteaseImporter::load();
                out.stats.officialAvailable = official.available;
                out.stats.officialError = official.error;
                officialDirs = official.downloadDirs;
            } else if (neteaseChecked) {
                officialDirs = OfficialNeteaseImporter::detectDownloadDirectories();
            }
            out.detectedOfficialDirs = officialDirs;
            if (cancel) {
                return out;
            }

            std::unordered_map<std::string, const OfficialNeteaseImporter::OfficialTrack*> officialByPathKey;
            officialByPathKey.reserve(official.tracks.size());
            for (const OfficialNeteaseImporter::OfficialTrack& item : official.tracks) {
                if (!item.pathKey.empty()) {
                    officialByPathKey[item.pathKey] = &item;
                }
            }

            std::vector<std::filesystem::path> rawRoots;
            bool hasNeteaseKey = false;
            for (const std::string& key : keys) {
                if (key == NETEASE) {
                    hasNeteaseKey = true;
                }
                for (std::filesystem::path& root : resolve(key, &officialDirs)) {
                    rawRoots.push_back(std::move(root));
                }
            }
            if (forceOfficial && !hasNeteaseKey) {
                for (std::filesystem::path& root : resolve(NETEASE, &officialDirs)) {
                    rawRoots.push_back(std::move(root));
                }
            }
            std::vector<std::filesystem::path> scanRoots = deduplicateRoots(std::move(rawRoots));

            std::vector<Candidate> candidates;
            std::unordered_set<std::string> seen;

            for (const std::filesystem::path& root : scanRoots) {
                std::error_code error;
                std::filesystem::recursive_directory_iterator it(
                        root, std::filesystem::directory_options::skip_permission_denied, error);
                std::filesystem::recursive_directory_iterator end;
                for (; !error && it != end; it.increment(error)) {
                    if (cancel) {
                        return out;
                    }
                    const std::filesystem::directory_entry& entry = *it;
                    std::error_code status;
                    if (!entry.is_regular_file(status) || !audio(entry.path())) {
                        continue;
                    }
                    std::string pathKey = LocalDatabase::normalizePathKey(entry.path());
                    if (pathKey.empty() || !seen.insert(pathKey).second) {
                        continue;
                    }
                    Candidate cand;
                    cand.path = entry.path();
                    cand.pathKey = std::move(pathKey);
                    cand.size = (std::int64_t) entry.file_size(status);
                    if (status) {
                        cand.size = 0;
                    }
                    cand.mtimeNs = entryMtimeNs(entry, status);
                    candidates.push_back(std::move(cand));
                }
            }

            if (neteaseChecked) {
                for (const OfficialNeteaseImporter::OfficialTrack& item : official.tracks) {
                    if (cancel) {
                        return out;
                    }
                    if (item.path.empty() || item.pathKey.empty() || seen.find(item.pathKey) != seen.end()) {
                        continue;
                    }
                    std::filesystem::path fsPath = Text::toPath(item.path);
                    if (!audio(fsPath)) {
                        continue;
                    }
                    std::error_code status;
                    if (!std::filesystem::is_regular_file(fsPath, status)) {
                        continue;
                    }
                    seen.insert(item.pathKey);
                    Candidate cand;
                    cand.path = std::move(fsPath);
                    cand.pathKey = item.pathKey;
                    cand.size = (std::int64_t) std::filesystem::file_size(cand.path, status);
                    if (status) {
                        cand.size = 0;
                    }
                    cand.mtimeNs = LocalDatabase::fileMtimeNs(cand.path);
                    candidates.push_back(std::move(cand));
                }
            }

            out.tracks.reserve(candidates.size());
            out.commit.presentPathKeys.reserve(candidates.size());
            std::unordered_set<std::int64_t> queuedCloudIds;
            std::int64_t ts = LocalDatabase::nowMs();

            for (const Candidate& cand : candidates) {
                if (cancel) {
                    return out;
                }
                out.commit.presentPathKeys.insert(cand.pathKey);

                auto dbIt = dbSnapshot.find(cand.pathKey);
                auto offIt = officialByPathKey.find(cand.pathKey);

                bool dbValid = dbIt != dbSnapshot.end() && dbIt->second.file.available && dbIt->second.file.probed &&
                        dbIt->second.file.fileSize == cand.size && dbIt->second.file.mtimeNs == cand.mtimeNs;
                bool isLocked = dbIt != dbSnapshot.end() && dbIt->second.binding && dbIt->second.binding->locked;
                bool officialChanged = offIt != officialByPathKey.end() && offIt->second->songId > 0 &&
                        (!dbValid || dbIt->second.file.officialSongId != offIt->second->songId ||
                         (!dbIt->second.bound() && !isLocked &&
                          dbIt->second.file.sourceKind != LocalDatabase::SourceKind::OwnDownload));

                if (dbValid && !officialChanged) {
                    out.stats.cachedHits++;
                    out.stats.totalFiles++;
                    switch (dbIt->second.file.sourceKind) {
                        case LocalDatabase::SourceKind::OfficialDb:
                            out.stats.officialFiles++;
                            break;
                        case LocalDatabase::SourceKind::Ncm163Key:
                            out.stats.embedded163Files++;
                            break;
                        case LocalDatabase::SourceKind::PlainLocal:
                            out.stats.plainLocalFiles++;
                            break;
                        case LocalDatabase::SourceKind::OwnDownload:
                            out.stats.ownDownloadFiles++;
                            break;
                    }
                    if (dbIt->second.bound()) {
                        out.stats.boundFiles++;
                    }

                    Track track;
                    track.pathKey = cand.pathKey;
                    track.size = cand.size;
                    track.modified = cand.mtimeNs;
                    if (dbIt->second.cloud && dbIt->second.cloud->songId > 0) {
                        track.song = dbIt->second.cloud->toSong();
                        track.song.file = dbIt->second.file.path;
                        if (track.song.durationMs <= 0) {
                            track.song.durationMs = dbIt->second.file.durationMs;
                        }
                    } else {
                        track.song = songFromFileRecord(dbIt->second.file, dbIt->second.songId());
                    }
                    out.tracks.push_back(std::move(track));
                    counted++;
                    continue;
                }

                LocalTags::ProbeResult tag = LocalTags::probe(cand.path);

                LocalDatabase::FileRecord rec;
                if (dbIt != dbSnapshot.end()) {
                    rec = dbIt->second.file;
                }
                rec.pathKey = cand.pathKey;
                rec.path = Text::fromPath(cand.path);
                rec.parentDir = Text::fromPath(cand.path.parent_path());
                rec.fileSize = cand.size;
                rec.mtimeNs = cand.mtimeNs;
                rec.ext = lower(Text::fromPath(cand.path.extension()));
                rec.isNcm = (rec.ext == ".ncm");
                rec.tagTitle = tag.song.name;
                rec.tagArtists = tag.song.artists;
                rec.tagAlbum = tag.song.album;
                rec.available = true;
                rec.updatedAt = ts;

                if (offIt != officialByPathKey.end() && offIt->second->songId > 0) {
                    rec.officialSongId = offIt->second->songId;
                    rec.officialMd5 = offIt->second->md5;
                }
                if (tag.has163Key && tag.embeddedSongId > 0) {
                    rec.embeddedSongId = tag.embeddedSongId;
                }

                bool keepOwn = dbIt != dbSnapshot.end() &&
                        dbIt->second.file.sourceKind == LocalDatabase::SourceKind::OwnDownload;
                bool oldPreferred =
                        dbIt != dbSnapshot.end() && dbIt->second.binding && dbIt->second.binding->preferred;
                std::optional<LocalDatabase::CloudTrackRecord> cloudToSave;

                if (keepOwn) {
                    rec.sourceKind = LocalDatabase::SourceKind::OwnDownload;
                    if (isLocked) {
                        if (dbIt->second.bound()) {
                            cloudToSave = dbIt->second.cloud;
                        }
                    } else if (dbIt->second.cloud && dbIt->second.cloud->songId > 0) {
                        cloudToSave = dbIt->second.cloud;
                    }
                } else if (offIt != officialByPathKey.end() && offIt->second->songId > 0) {
                    rec.sourceKind = LocalDatabase::SourceKind::OfficialDb;
                    std::int64_t songId = offIt->second->songId;
                    if (!isLocked) {
                        LocalDatabase::BindingRecord binding;
                        binding.fileId = rec.id;
                        binding.songId = songId;
                        binding.bindSource = LocalDatabase::BindSource::OfficialDb;
                        binding.confidence = 100;
                        binding.locked = false;
                        binding.preferred = oldPreferred;
                        binding.boundAt = ts;
                        out.commit.bindings.push_back({cand.pathKey, std::move(binding)});
                        if (offIt->second->cloudTrack) {
                            cloudToSave = offIt->second->cloudTrack;
                        } else {
                            LocalDatabase::CloudTrackRecord c;
                            c.songId = songId;
                            c.syncedAt = ts;
                            cloudToSave = std::move(c);
                        }
                        if (tag.has163Key && tag.embeddedSongId == songId) {
                            enrichCloudFromSong(*cloudToSave, tag.song);
                        }
                    } else if (dbIt->second.bound()) {
                        cloudToSave = dbIt->second.cloud;
                    }
                } else if (tag.has163Key && tag.embeddedSongId > 0) {
                    rec.sourceKind = LocalDatabase::SourceKind::Ncm163Key;
                    std::int64_t songId = tag.embeddedSongId;
                    if (!isLocked) {
                        LocalDatabase::BindingRecord binding;
                        binding.fileId = rec.id;
                        binding.songId = songId;
                        binding.bindSource = LocalDatabase::BindSource::Ncm163Key;
                        binding.confidence = 100;
                        binding.locked = false;
                        binding.preferred = oldPreferred;
                        binding.boundAt = ts;
                        out.commit.bindings.push_back({cand.pathKey, std::move(binding)});
                        cloudToSave = LocalDatabase::CloudTrackRecord::fromSong(tag.song, false, ts);
                    } else if (dbIt->second.bound()) {
                        cloudToSave = dbIt->second.cloud;
                    }
                } else {
                    rec.sourceKind = LocalDatabase::SourceKind::PlainLocal;
                    if (isLocked && dbIt->second.bound()) {
                        cloudToSave = dbIt->second.cloud;
                    }
                }

                std::string fmt = (offIt != officialByPathKey.end() && !offIt->second->format.empty())
                        ? offIt->second->format
                        : (!tag.metaFormat.empty() ? tag.metaFormat
                                                   : (rec.ext.size() > 1 ? rec.ext.substr(1) : std::string()));
                std::int64_t dur = tag.song.durationMs > 0
                        ? tag.song.durationMs
                        : (offIt != officialByPathKey.end() ? offIt->second->durationMs : 0);
                int sr = tag.sampleRate;
                int bd = tag.bitDepth;
                int ch = tag.channels;
                int br = tag.streamBitrateKbps > 0
                        ? tag.streamBitrateKbps
                        : (offIt != officialByPathKey.end() && offIt->second->bitrateKbps > 0
                                   ? offIt->second->bitrateKbps
                                   : tag.metaBitrateKbps);

                if (rec.ext == ".flac" && sr > 0 && bd > 0 && ch > 0 && dur > 0) {
                    fmt = "flac";
                    br = (int) ((cand.size * 8) / dur);
                } else {
                    bool unknownNcmFormat = rec.isNcm && (fmt.empty() || fmt == "ncm");
                    bool isLossless = AudioProbe::isLosslessFormat(fmt);
                    bool needProbe = unknownNcmFormat || (isLossless && (sr <= 0 || bd <= 0 || ch <= 0)) || dur <= 0 ||
                            br <= 0;
                    if (needProbe) {
                        AudioProbe::Info info = AudioProbe::probe(cand.path);
                        out.stats.probedFiles++;
                        if (info.valid) {
                            if (!info.format.empty()) {
                                fmt = std::move(info.format);
                            }
                            if (info.sampleRate > 0) {
                                sr = info.sampleRate;
                            }
                            if (info.bitDepth > 0) {
                                bd = info.bitDepth;
                            }
                            if (info.channels > 0) {
                                ch = info.channels;
                            }
                            if (info.durationMs > 0) {
                                dur = info.durationMs;
                            }
                            if (info.bitrateKbps > 0) {
                                br = info.bitrateKbps;
                            }
                        }
                    }
                }

                rec.format = std::move(fmt);
                rec.sampleRate = sr;
                rec.bitDepth = bd;
                rec.channels = ch;
                rec.durationMs = dur;
                rec.bitrateKbps = br;
                rec.qualityLevel = AudioProbe::estimateQuality(rec.format, rec.bitrateKbps, rec.sampleRate,
                                                               rec.bitDepth, rec.channels);
                rec.probed = true;

                if (cloudToSave && cloudToSave->songId > 0 && !keepOwn && !isLocked &&
                    queuedCloudIds.insert(cloudToSave->songId).second) {
                    bool alreadyDetailed = dbIt != dbSnapshot.end() && dbIt->second.cloud &&
                            dbIt->second.cloud->songId == cloudToSave->songId && dbIt->second.cloud->detailSynced;
                    if (!alreadyDetailed) {
                        out.commit.clouds.push_back(*cloudToSave);
                    }
                }

                out.stats.totalFiles++;
                switch (rec.sourceKind) {
                    case LocalDatabase::SourceKind::OfficialDb:
                        out.stats.officialFiles++;
                        break;
                    case LocalDatabase::SourceKind::Ncm163Key:
                        out.stats.embedded163Files++;
                        break;
                    case LocalDatabase::SourceKind::PlainLocal:
                        out.stats.plainLocalFiles++;
                        break;
                    case LocalDatabase::SourceKind::OwnDownload:
                        out.stats.ownDownloadFiles++;
                        break;
                }
                if ((cloudToSave && cloudToSave->songId > 0) || (keepOwn && dbIt->second.bound())) {
                    out.stats.boundFiles++;
                }

                Track track;
                track.pathKey = cand.pathKey;
                track.size = cand.size;
                track.modified = cand.mtimeNs;
                if (cloudToSave && cloudToSave->songId > 0) {
                    track.song = cloudToSave->toSong();
                    track.song.file = rec.path;
                    if (track.song.durationMs <= 0) {
                        track.song.durationMs = rec.durationMs;
                    }
                } else {
                    track.song = std::move(tag.song);
                    track.song.file = rec.path;
                    if (track.song.durationMs <= 0) {
                        track.song.durationMs = rec.durationMs;
                    }
                    if (rec.sourceKind == LocalDatabase::SourceKind::PlainLocal ||
                        (isLocked && (!dbIt->second.bound()))) {
                        track.song.id = 0;
                    }
                }

                out.commit.files.push_back(std::move(rec));
                out.tracks.push_back(std::move(track));
                counted++;
            }

            out.commit.reconcileMissing = true;
            std::stable_sort(out.tracks.begin(), out.tracks.end(),
                             [](const Track& a, const Track& b) { return a.modified > b.modified; });
            auto t1 = std::chrono::steady_clock::now();
            out.stats.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
            return out;
        }

        bool applyIndexOverlay() {
            lastIndexRevision = LocalIndex::revision();
            bool updated = false;
            size_t count = std::min(shownSongs.size(), shownPathKeys.size());
            for (size_t i = 0; i < count; i++) {
                MusicSearch::Song& song = shownSongs[i];
                if (song.file.empty()) {
                    continue;
                }
                const LocalIndex::IndexedFile* entry = LocalIndex::findByPathKey(shownPathKeys[i]);
                if (entry == nullptr) {
                    continue;
                }
                MusicSearch::Song next = song;
                if (entry->bound() && entry->cloud && entry->cloud->songId > 0) {
                    next = entry->cloud->toSong();
                    next.file = song.file;
                    if (next.durationMs <= 0) {
                        next.durationMs = entry->file.durationMs > 0 ? entry->file.durationMs : song.durationMs;
                    }
                } else if (entry->manuallyUnbound()) {
                    next = songFromFileRecord(entry->file, 0);
                    next.file = song.file;
                    if (next.durationMs <= 0) {
                        next.durationMs = song.durationMs;
                    }
                } else {
                    continue;
                }
                if (next.id != song.id || next.name != song.name || next.artists != song.artists ||
                    next.artistIds != song.artistIds || next.artistNames != song.artistNames ||
                    next.translation != song.translation || next.album != song.album ||
                    next.albumId != song.albumId || next.mvId != song.mvId || next.cover != song.cover ||
                    next.durationMs != song.durationMs || next.vip != song.vip) {
                    song = std::move(next);
                    updated = true;
                }
            }
            return updated;
        }

        bool appendMissingOwnDownloads() {
            std::unordered_set<std::string> present;
            present.reserve(shownPathKeys.size());
            for (const std::string& key : shownPathKeys) {
                present.insert(key);
            }
            bool added = false;
            for (const LocalIndex::IndexedFile& item : LocalIndex::allFiles()) {
                if (!item.file.available || item.file.sourceKind != LocalDatabase::SourceKind::OwnDownload ||
                    item.file.path.empty()) {
                    continue;
                }
                std::string key = item.file.pathKey.empty() ? LocalDatabase::normalizePathKey(item.file.path)
                                                            : item.file.pathKey;
                if (key.empty() || present.find(key) != present.end()) {
                    continue;
                }
                MusicSearch::Song song;
                if (item.cloud && item.cloud->songId > 0) {
                    song = item.cloud->toSong();
                    song.file = item.file.path;
                    if (song.durationMs <= 0) {
                        song.durationMs = item.file.durationMs;
                    }
                } else {
                    song = songFromFileRecord(item.file, item.songId());
                }
                present.insert(key);
                shownSongs.push_back(std::move(song));
                shownSizes.push_back(item.file.fileSize);
                shownPathKeys.push_back(std::move(key));
                added = true;
            }
            return added;
        }

        void startScan(bool forceOfficial) {
            if (worker.joinable()) {
                worker.join();
            }
            cancel = false;
            busy = true;
            counted = 0;
            bool includeOfficial = forceOfficial || autoSyncOfficial();
            activeOfficialSync = forceOfficial;
            pendingForceOfficial = false;
            std::vector<std::string> keys = checkedKeys();
            scanBaseRevision = LocalIndex::revision();
            std::unordered_map<std::string, LocalIndex::IndexedFile> snapshot = LocalIndex::snapshotByPath();
            worker = std::thread([keys = std::move(keys), snapshot = std::move(snapshot), includeOfficial,
                                  forceOfficial]() mutable {
                Outcome result = scan(keys, snapshot, includeOfficial, forceOfficial);
                std::lock_guard<std::mutex> guard(lock);
                outcome = std::move(result);
                busy = false;
            });
        }
    }

    void start() {
        if (autoSyncOfficial()) {
            refresh();
        }
    }

    void poll() {
        if (waitingIndex && LocalIndex::ready() && !busy) {
            waitingIndex = false;
            startScan(pendingForceOfficial);
        }

        std::optional<Outcome> result;
        {
            std::lock_guard<std::mutex> guard(lock);
            if (outcome) {
                result = std::move(outcome);
                outcome.reset();
            }
        }
        if (!result) {
            if (done && !busy && LocalIndex::ready() && LocalIndex::revision() != lastIndexRevision) {
                bool updated = applyIndexOverlay();
                bool added = appendMissingOwnDownloads();
                if (updated || added) {
                    changes++;
                }
            }
            return;
        }
        if (worker.joinable()) {
            worker.join();
        }
        if (cancel) {
            return;
        }

        if (!result->detectedOfficialDirs.empty()) {
            nlohmann::json savedDirs = nlohmann::json::array();
            for (const std::filesystem::path& dir : result->detectedOfficialDirs) {
                std::filesystem::path preferred = dir;
                savedDirs.push_back(Text::fromPath(preferred.make_preferred()));
            }
            auto existing = Config::data().find(OFFICIAL_DIRS_KEY);
            if (existing == Config::data().end() || *existing != savedDirs) {
                Config::data()[OFFICIAL_DIRS_KEY] = std::move(savedDirs);
                Config::save();
            }
        }

        bool wasOfficialSync = activeOfficialSync;
        activeOfficialSync = false;
        result->commit.forceCloudSync = wasOfficialSync;

        LocalIndex::commitScan(std::move(result->commit));
        lastIndexRevision = scanBaseRevision;
        currentStats = result->stats;

        std::unordered_map<std::string, const MusicSearch::Song*> recorded;
        for (const Downloads::Task& task : Downloads::tasks()) {
            if (task.state == Downloads::State::Done && !task.path.empty() && task.song.id > 0) {
                recorded[LocalDatabase::normalizePathKey(task.path)] = &task.song;
            }
        }
        shownSongs.clear();
        shownSizes.clear();
        shownPathKeys.clear();
        shownSongs.reserve(result->tracks.size());
        shownSizes.reserve(result->tracks.size());
        shownPathKeys.reserve(result->tracks.size());
        for (Track& track : result->tracks) {
            if (track.song.id <= 0) {
                const LocalIndex::IndexedFile* indexed = LocalIndex::findByPathKey(track.pathKey);
                if (!indexed || !indexed->manuallyUnbound()) {
                    auto known = recorded.find(track.pathKey);
                    if (known != recorded.end()) {
                        std::string file = track.song.file;
                        track.song = *known->second;
                        track.song.file = file;
                    }
                }
            }
            shownSongs.push_back(std::move(track.song));
            shownSizes.push_back(track.size);
            shownPathKeys.push_back(std::move(track.pathKey));
        }
        (void) appendMissingOwnDownloads();
        if (LocalIndex::ready() && LocalIndex::revision() != lastIndexRevision) {
            (void) applyIndexOverlay();
            (void) appendMissingOwnDownloads();
        }
        done = true;
        changes++;

        if (wasOfficialSync && (!again || !pendingForceOfficial)) {
            if (!officialSyncNoticeId.empty()) {
                int officialTotal = currentStats.officialFiles + currentStats.embedded163Files;
                if (officialTotal > 0) {
                    std::string message = "已识别 " + std::to_string(officialTotal) + " 首官方下载，绑定 " +
                            std::to_string(currentStats.boundFiles) + " 首云端数据";
                    Notices::finish(officialSyncNoticeId, Notices::Kind::Done, message, 4000);
                } else if (!currentStats.officialAvailable && !currentStats.officialError.empty()) {
                    std::string message = "未检测到网易云官方下载库，已扫描 " +
                            std::to_string(currentStats.totalFiles) + " 首本地音乐";
                    Notices::finish(officialSyncNoticeId, Notices::Kind::Info, message, 4000);
                } else {
                    std::string message = "同步完成，共 " + std::to_string(currentStats.totalFiles) +
                            " 首本地音乐，绑定 " + std::to_string(currentStats.boundFiles) + " 首云端数据";
                    Notices::finish(officialSyncNoticeId, Notices::Kind::Done, message, 4000);
                }
                officialSyncNoticeId.clear();
            }
        }
        if (again) {
            again = false;
            if (!LocalIndex::ready()) {
                waitingIndex = true;
            } else {
                startScan(pendingForceOfficial);
            }
        }
    }

    void stop() {
        cancel = true;
        waitingIndex = false;
        again = false;
        pendingForceOfficial = false;
        activeOfficialSync = false;
        officialSyncNoticeId.clear();
        lastIndexRevision = 0;
        scanBaseRevision = 0;
        if (worker.joinable()) {
            worker.join();
        }
    }

    void refresh() {
        if (!LocalIndex::ready()) {
            waitingIndex = true;
            return;
        }
        if (busy) {
            again = true;
            return;
        }
        startScan(false);
    }

    void syncOfficial() {
        if (officialSyncNoticeId.empty()) {
            officialSyncNoticeId = Notices::live(Notices::Kind::Info, "正在同步网易云官方下载...");
        }
        pendingForceOfficial = true;
        if (!LocalIndex::ready()) {
            waitingIndex = true;
            return;
        }
        if (busy) {
            again = true;
            return;
        }
        startScan(true);
    }

    bool syncingOfficial() {
        return activeOfficialSync || pendingForceOfficial;
    }

    bool autoSyncOfficial() {
        if (autoSyncOfficialState < 0) {
            autoSyncOfficialState = Config::data().value(AUTO_SYNC_OFFICIAL_KEY, true) ? 1 : 0;
        }
        return autoSyncOfficialState == 1;
    }

    void setAutoSyncOfficial(bool enabled) {
        autoSyncOfficialState = enabled ? 1 : 0;
        Config::data()[AUTO_SYNC_OFFICIAL_KEY] = enabled;
        Config::save();
    }

    bool scanning() {
        return busy || waitingIndex;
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

    SyncStats lastSyncStats() {
        return currentStats;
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
        folder.key = Text::fromPath(Text::toPath(path).make_preferred());
        folder.label = folder.key;
        folder.custom = true;
        return folder;
    }
}
