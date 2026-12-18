#include "app/music/LocalIndex.h"
#include "app/music/Downloads.h"
#include "app/system/Paths.h"
#include "app/system/Text.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace LocalIndex {

    namespace {
        struct Snapshot {
            std::unordered_map<std::string, IndexedFile> byPathKey;
            std::unordered_map<std::int64_t, std::vector<IndexedFile>> bySongId;
            std::int64_t loadMs = 0;
            bool initialLoad = false;
        };

        struct DownloadSyncItem {
            MusicSearch::Song song;
            std::string path;
            std::int64_t size = 0;
            int quality = 0;
            std::int64_t finished = 0;
        };

        std::unordered_map<std::string, IndexedFile> byPathKey_;
        std::unordered_map<std::int64_t, std::vector<IndexedFile>> bySongId_;
        bool ready_ = false;
        int revision_ = 0;
        std::int64_t lastLoadMs_ = 0;
        std::string lastDownloadsSignature_;
        bool downloadsSyncedOnce_ = false;

        std::thread worker_;
        std::mutex queueLock_;
        std::condition_variable queueCv_;
        std::deque<std::function<void(LocalDatabase::Db&)>> tasks_;
        bool stopping_ = false;

        std::mutex snapshotLock_;
        std::optional<Snapshot> pendingSnapshot_;

        std::string lowerAscii(std::string text) {
            for (char& c : text) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c + ('a' - 'A'));
                }
            }
            return text;
        }

        int formatRank(const LocalDatabase::FileRecord& file) {
            if (file.ext == ".flac") {
                return 4;
            }
            if (file.ext == ".ncm") {
                if (file.format == "mp3") {
                    return 1;
                }
                if (file.format == "m4a" || file.format == "aac") {
                    return 2;
                }
                return 3;
            }
            if (file.ext == ".m4a" || file.ext == ".aac") {
                return 2;
            }
            if (file.ext == ".mp3") {
                return 1;
            }
            return 0;
        }

        bool betterEntry(const IndexedFile& a, const IndexedFile& b) {
            if (a.file.available != b.file.available) {
                return a.file.available;
            }
            bool aPref = a.binding && a.binding->preferred;
            bool bPref = b.binding && b.binding->preferred;
            if (aPref != bPref) {
                return aPref;
            }
            if (a.file.qualityLevel != b.file.qualityLevel) {
                return a.file.qualityLevel > b.file.qualityLevel;
            }
            int aFmt = formatRank(a.file);
            int bFmt = formatRank(b.file);
            if (aFmt != bFmt) {
                return aFmt > bFmt;
            }
            if (a.file.bitrateKbps != b.file.bitrateKbps) {
                return a.file.bitrateKbps > b.file.bitrateKbps;
            }
            return a.file.id < b.file.id;
        }

        Snapshot buildSnapshot(std::vector<LocalDatabase::LoadedEntry> entries, std::int64_t loadMs, bool initialLoad) {
            Snapshot snap;
            snap.loadMs = loadMs;
            snap.initialLoad = initialLoad;
            snap.byPathKey.reserve(entries.size());
            for (LocalDatabase::LoadedEntry& entry : entries) {
                IndexedFile item;
                item.file = std::move(entry.file);
                item.binding = std::move(entry.binding);
                item.cloud = std::move(entry.cloud);
                if (item.bound()) {
                    snap.bySongId[item.songId()].push_back(item);
                }
                std::string key = item.file.pathKey.empty() ? LocalDatabase::normalizePathKey(item.file.path)
                                                            : item.file.pathKey;
                snap.byPathKey[std::move(key)] = std::move(item);
            }
            for (auto& [songId, list] : snap.bySongId) {
                std::sort(list.begin(), list.end(), betterEntry);
            }
            return snap;
        }

        void publishSnapshot(LocalDatabase::Db& db, bool initialLoad) {
            auto t0 = std::chrono::steady_clock::now();
            std::vector<LocalDatabase::LoadedEntry> entries = db.loadAll();
            auto t1 = std::chrono::steady_clock::now();
            std::int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
            Snapshot snap = buildSnapshot(std::move(entries), ms, initialLoad);
            std::lock_guard<std::mutex> guard(snapshotLock_);
            pendingSnapshot_ = std::move(snap);
        }

        void enqueue(std::function<void(LocalDatabase::Db&)> task) {
            {
                std::lock_guard<std::mutex> guard(queueLock_);
                if (stopping_ || !worker_.joinable()) {
                    return;
                }
                tasks_.push_back(std::move(task));
            }
            queueCv_.notify_one();
        }

        bool sameCloudMetadata(const LocalDatabase::CloudTrackRecord& a, const LocalDatabase::CloudTrackRecord& b) {
            return a.songId == b.songId && a.name == b.name && a.artists == b.artists &&
                    a.artistIds == b.artistIds && a.artistNames == b.artistNames &&
                    a.translation == b.translation && a.album == b.album && a.albumId == b.albumId &&
                    a.mvId == b.mvId && a.cover == b.cover && a.durationMs == b.durationMs && a.vip == b.vip &&
                    a.detailSynced == b.detailSynced;
        }

        void applyDownloadsSync(LocalDatabase::Db& db, std::vector<DownloadSyncItem> items) {
            if (!db.isOpen()) {
                return;
            }
            std::vector<LocalDatabase::LoadedEntry> existing = db.loadAll();
            std::unordered_map<std::string, LocalDatabase::LoadedEntry> byPath;
            std::unordered_map<std::int64_t, LocalDatabase::CloudTrackRecord> cloudById;
            byPath.reserve(existing.size());
            for (LocalDatabase::LoadedEntry& entry : existing) {
                if (entry.cloud && entry.cloud->songId > 0) {
                    cloudById.try_emplace(entry.cloud->songId, *entry.cloud);
                }
                byPath.try_emplace(entry.file.pathKey, std::move(entry));
            }

            std::unordered_set<std::string> presentKeys;
            presentKeys.reserve(items.size());

            std::vector<LocalDatabase::FileRecord> filesToUpsert;
            std::vector<std::int64_t> fileDesiredSongs;
            std::vector<LocalDatabase::CloudTrackRecord> cloudsToUpsert;
            std::unordered_set<std::int64_t> queuedCloudIds;
            std::vector<LocalDatabase::BindingRecord> directBindings;

            std::int64_t ts = LocalDatabase::nowMs();

            for (const DownloadSyncItem& item : items) {
                std::filesystem::path fsPath = Text::toPath(item.path);
                std::string pathKey = LocalDatabase::normalizePathKey(fsPath);
                if (pathKey.empty()) {
                    continue;
                }
                presentKeys.insert(pathKey);

                std::error_code ec;
                bool exists = std::filesystem::exists(fsPath, ec);
                std::int64_t size = exists ? (std::int64_t) std::filesystem::file_size(fsPath, ec) : item.size;
                if (ec) {
                    size = item.size;
                }
                std::int64_t mtimeNs = exists ? LocalDatabase::fileMtimeNs(fsPath) : 0;
                std::string ext = lowerAscii(Text::fromPath(fsPath.extension()));
                std::string format = ext.size() > 1 ? ext.substr(1) : std::string();

                auto found = byPath.find(pathKey);
                bool fileChanged = false;
                if (found == byPath.end()) {
                    fileChanged = true;
                } else {
                    const LocalDatabase::FileRecord& cur = found->second.file;
                    fileChanged = cur.path != item.path || cur.fileSize != size || cur.mtimeNs != mtimeNs ||
                            cur.sourceKind != LocalDatabase::SourceKind::OwnDownload ||
                            cur.qualityLevel != item.quality || cur.available != exists ||
                            cur.durationMs != item.song.durationMs || cur.tagTitle != item.song.name ||
                            cur.tagArtists != item.song.artists || cur.tagAlbum != item.song.album;
                }

                if (fileChanged) {
                    LocalDatabase::FileRecord rec;
                    if (found != byPath.end()) {
                        rec = found->second.file;
                    }
                    rec.pathKey = pathKey;
                    rec.path = item.path;
                    rec.parentDir = Text::fromPath(fsPath.parent_path());
                    rec.fileSize = size;
                    rec.mtimeNs = mtimeNs;
                    rec.ext = ext;
                    rec.sourceKind = LocalDatabase::SourceKind::OwnDownload;
                    rec.isNcm = ext == ".ncm";
                    if (rec.format.empty()) {
                        rec.format = format;
                    }
                    rec.durationMs = item.song.durationMs > 0 ? item.song.durationMs : rec.durationMs;
                    rec.qualityLevel = item.quality;
                    rec.tagTitle = item.song.name;
                    rec.tagArtists = item.song.artists;
                    rec.tagAlbum = item.song.album;
                    rec.available = exists;
                    rec.updatedAt = ts;
                    filesToUpsert.push_back(std::move(rec));
                    fileDesiredSongs.push_back(item.song.id);
                } else if (item.song.id > 0) {
                    const auto& existingBinding = found->second.binding;
                    bool locked = existingBinding && existingBinding->locked;
                    bool alreadySame = existingBinding && existingBinding->songId == item.song.id &&
                            existingBinding->bindSource == LocalDatabase::BindSource::OwnDownload;
                    if (!locked && !alreadySame) {
                        LocalDatabase::BindingRecord binding;
                        binding.fileId = found->second.file.id;
                        binding.songId = item.song.id;
                        binding.bindSource = LocalDatabase::BindSource::OwnDownload;
                        binding.confidence = 100;
                        binding.locked = false;
                        binding.preferred = existingBinding ? existingBinding->preferred : false;
                        binding.boundAt = ts;
                        directBindings.push_back(std::move(binding));
                    }
                }

                if (item.song.id > 0 && queuedCloudIds.insert(item.song.id).second) {
                    bool detailComplete = !item.song.cover.empty() && !item.song.artistIds.empty() &&
                            item.song.artistIds.front() > 0;
                    LocalDatabase::CloudTrackRecord rec =
                            LocalDatabase::CloudTrackRecord::fromSong(item.song, detailComplete, ts);
                    auto existingCloud = cloudById.find(item.song.id);
                    bool shouldWriteCloud = existingCloud == cloudById.end() ||
                            (!existingCloud->second.detailSynced && !sameCloudMetadata(existingCloud->second, rec)) ||
                            (detailComplete && !sameCloudMetadata(existingCloud->second, rec));
                    if (shouldWriteCloud) {
                        cloudsToUpsert.push_back(std::move(rec));
                    }
                }
            }

            bool hasMissingOwn = false;
            for (const auto& [key, entry] : byPath) {
                if (entry.file.sourceKind == LocalDatabase::SourceKind::OwnDownload && entry.file.available &&
                    presentKeys.find(key) == presentKeys.end()) {
                    hasMissingOwn = true;
                    break;
                }
            }

            if (filesToUpsert.empty() && cloudsToUpsert.empty() && directBindings.empty() && !hasMissingOwn) {
                return;
            }

            if (!filesToUpsert.empty() && db.upsertFilesBatch(filesToUpsert)) {
                for (size_t i = 0; i < filesToUpsert.size(); i++) {
                    std::int64_t songId = fileDesiredSongs[i];
                    if (songId <= 0 || filesToUpsert[i].id <= 0) {
                        continue;
                    }
                    auto found = byPath.find(filesToUpsert[i].pathKey);
                    const auto existingBinding = found != byPath.end() ? found->second.binding : std::nullopt;
                    if (existingBinding && existingBinding->locked) {
                        continue;
                    }
                    LocalDatabase::BindingRecord binding;
                    binding.fileId = filesToUpsert[i].id;
                    binding.songId = songId;
                    binding.bindSource = LocalDatabase::BindSource::OwnDownload;
                    binding.confidence = 100;
                    binding.locked = false;
                    binding.preferred = existingBinding ? existingBinding->preferred : false;
                    binding.boundAt = ts;
                    directBindings.push_back(std::move(binding));
                }
            }
            if (!cloudsToUpsert.empty()) {
                db.upsertCloudTracksBatch(cloudsToUpsert);
            }
            if (!directBindings.empty()) {
                db.upsertBindingsBatch(directBindings);
            }
            if (hasMissingOwn) {
                db.markMissingExcept(presentKeys, LocalDatabase::SourceKind::OwnDownload);
            }
            publishSnapshot(db, false);
        }

        void checkOwnDownloadsSync() {
            if (!ready_) {
                return;
            }
            std::vector<DownloadSyncItem> items;
            std::string signature;
            const std::vector<Downloads::Task>& tasks = Downloads::tasks();
            items.reserve(tasks.size());
            for (const Downloads::Task& task : tasks) {
                if (task.state != Downloads::State::Done || task.path.empty()) {
                    continue;
                }
                DownloadSyncItem item;
                item.song = task.song;
                item.path = task.path;
                item.size = task.total;
                item.quality = task.quality;
                item.finished = task.finished;

                signature += task.path;
                signature += '|';
                signature += std::to_string(task.song.id);
                signature += '|';
                signature += std::to_string(task.quality);
                signature += '|';
                signature += std::to_string(task.total);
                signature += '|';
                signature += std::to_string(task.finished);
                signature += '|';
                signature += task.song.cover;
                signature += '\n';

                items.push_back(std::move(item));
            }
            if (downloadsSyncedOnce_ && signature == lastDownloadsSignature_) {
                return;
            }
            downloadsSyncedOnce_ = true;
            lastDownloadsSignature_ = std::move(signature);
            enqueue([items = std::move(items)](LocalDatabase::Db& db) mutable {
                applyDownloadsSync(db, std::move(items));
            });
        }
    }

    std::filesystem::path defaultDatabasePath() {
        return Paths::dataDirectory() / "local_library.db";
    }

    void start() {
        start(defaultDatabasePath());
    }

    void start(const std::filesystem::path& dbPath) {
        stop();
        byPathKey_.clear();
        bySongId_.clear();
        ready_ = false;
        revision_ = 0;
        lastLoadMs_ = 0;
        lastDownloadsSignature_.clear();
        downloadsSyncedOnce_ = false;

        {
            std::lock_guard<std::mutex> guard(snapshotLock_);
            pendingSnapshot_.reset();
        }
        {
            std::lock_guard<std::mutex> guard(queueLock_);
            tasks_.clear();
            stopping_ = false;
        }

        worker_ = std::thread([dbPath]() {
            LocalDatabase::Db db;
            if (db.open(dbPath)) {
                publishSnapshot(db, true);
            }
            for (;;) {
                std::function<void(LocalDatabase::Db&)> task;
                {
                    std::unique_lock<std::mutex> lock(queueLock_);
                    queueCv_.wait(lock, [] { return stopping_ || !tasks_.empty(); });
                    if (tasks_.empty()) {
                        if (stopping_) {
                            break;
                        }
                        continue;
                    }
                    task = std::move(tasks_.front());
                    tasks_.pop_front();
                }
                if (task) {
                    task(db);
                }
            }
            db.close();
        });
    }

    void poll() {
        std::optional<Snapshot> snap;
        {
            std::lock_guard<std::mutex> guard(snapshotLock_);
            if (pendingSnapshot_) {
                snap = std::move(pendingSnapshot_);
                pendingSnapshot_.reset();
            }
        }
        if (snap) {
            byPathKey_ = std::move(snap->byPathKey);
            bySongId_ = std::move(snap->bySongId);
            if (snap->initialLoad) {
                lastLoadMs_ = snap->loadMs;
            }
            ready_ = true;
            revision_++;
        }
        checkOwnDownloadsSync();
    }

    void stop() {
        {
            std::lock_guard<std::mutex> guard(queueLock_);
            stopping_ = true;
        }
        queueCv_.notify_all();
        if (worker_.joinable()) {
            worker_.join();
        }
        {
            std::lock_guard<std::mutex> guard(queueLock_);
            tasks_.clear();
            stopping_ = false;
        }
        {
            std::lock_guard<std::mutex> guard(snapshotLock_);
            pendingSnapshot_.reset();
        }
        byPathKey_.clear();
        bySongId_.clear();
        ready_ = false;
        revision_ = 0;
        lastLoadMs_ = 0;
        lastDownloadsSignature_.clear();
        downloadsSyncedOnce_ = false;
    }

    bool ready() {
        return ready_;
    }

    int revision() {
        return revision_;
    }

    std::int64_t lastLoadMs() {
        return lastLoadMs_;
    }

    bool hasLocal(std::int64_t songId) {
        if (songId <= 0) {
            return false;
        }
        auto found = bySongId_.find(songId);
        if (found == bySongId_.end()) {
            return false;
        }
        for (const IndexedFile& item : found->second) {
            if (item.file.available) {
                return true;
            }
        }
        return false;
    }

    std::string bestPath(std::int64_t songId) {
        if (songId <= 0) {
            return {};
        }
        auto found = bySongId_.find(songId);
        if (found == bySongId_.end()) {
            return {};
        }
        for (const IndexedFile& item : found->second) {
            if (item.file.available && !item.file.path.empty()) {
                return item.file.path;
            }
        }
        return {};
    }

    std::optional<IndexedFile> findByPath(std::string_view utf8Path) {
        std::string key = LocalDatabase::normalizePathKey(utf8Path);
        if (key.empty()) {
            return std::nullopt;
        }
        auto found = byPathKey_.find(key);
        if (found == byPathKey_.end()) {
            return std::nullopt;
        }
        return found->second;
    }

    std::vector<IndexedFile> findBySongId(std::int64_t songId) {
        if (songId <= 0) {
            return {};
        }
        auto found = bySongId_.find(songId);
        return found != bySongId_.end() ? found->second : std::vector<IndexedFile>{};
    }

    std::vector<IndexedFile> allFiles() {
        std::vector<IndexedFile> out;
        out.reserve(byPathKey_.size());
        for (const auto& [key, item] : byPathKey_) {
            out.push_back(item);
        }
        return out;
    }

    std::unordered_map<std::string, IndexedFile> snapshotByPath() {
        return byPathKey_;
    }

    size_t fileCount() {
        return byPathKey_.size();
    }

    size_t boundSongCount() {
        return bySongId_.size();
    }

    void upsertBatch(std::vector<LocalDatabase::FileRecord> files,
                     std::vector<LocalDatabase::CloudTrackRecord> clouds,
                     std::vector<LocalDatabase::BindingRecord> bindings) {
        enqueue([files = std::move(files), clouds = std::move(clouds),
                 bindings = std::move(bindings)](LocalDatabase::Db& db) mutable {
            if (!db.isOpen()) {
                return;
            }
            if (!files.empty()) {
                if (!db.upsertFilesBatch(files)) {
                    return;
                }
                if (bindings.size() == files.size()) {
                    for (size_t i = 0; i < files.size(); i++) {
                        if (bindings[i].fileId <= 0 && files[i].id > 0) {
                            bindings[i].fileId = files[i].id;
                        }
                    }
                }
            }
            if (!clouds.empty()) {
                db.upsertCloudTracksBatch(clouds);
            }
            if (!bindings.empty()) {
                db.upsertBindingsBatch(bindings);
            }
            publishSnapshot(db, false);
        });
    }

    void commitScan(ScanCommit commit) {
        enqueue([commit = std::move(commit)](LocalDatabase::Db& db) mutable {
            if (!db.isOpen()) {
                return;
            }
            if (commit.files.empty() && commit.clouds.empty() && commit.bindings.empty() &&
                !commit.reconcileMissing) {
                return;
            }

            std::unordered_map<std::string, std::int64_t> upsertedIds;
            bool changed = false;
            if (!commit.files.empty()) {
                if (!db.upsertFilesBatch(commit.files)) {
                    return;
                }
                changed = true;
                upsertedIds.reserve(commit.files.size());
                for (const LocalDatabase::FileRecord& file : commit.files) {
                    if (file.id > 0 && !file.pathKey.empty()) {
                        upsertedIds[file.pathKey] = file.id;
                    }
                }
            }

            std::unordered_map<std::string, LocalDatabase::LoadedEntry> existingByPath;
            if (!commit.bindings.empty() || commit.reconcileMissing) {
                std::vector<LocalDatabase::LoadedEntry> existing = db.loadAll();
                existingByPath.reserve(existing.size());
                for (LocalDatabase::LoadedEntry& entry : existing) {
                    std::string key = entry.file.pathKey.empty()
                            ? LocalDatabase::normalizePathKey(entry.file.path)
                            : entry.file.pathKey;
                    existingByPath.try_emplace(std::move(key), std::move(entry));
                }
            }

            std::vector<LocalDatabase::BindingRecord> bindingsToWrite;
            if (!commit.bindings.empty()) {
                bindingsToWrite.reserve(commit.bindings.size());
                for (PendingBinding& pb : commit.bindings) {
                    std::int64_t fileId = pb.binding.fileId;
                    if (fileId <= 0) {
                        auto upIt = upsertedIds.find(pb.pathKey);
                        if (upIt != upsertedIds.end()) {
                            fileId = upIt->second;
                        }
                    }
                    auto exIt = existingByPath.find(pb.pathKey);
                    if (exIt != existingByPath.end()) {
                        if (fileId <= 0) {
                            fileId = exIt->second.file.id;
                        }
                        if (exIt->second.binding) {
                            if (exIt->second.binding->locked &&
                                pb.binding.bindSource != LocalDatabase::BindSource::Manual) {
                                continue;
                            }
                            if (!pb.binding.preferred && exIt->second.binding->preferred) {
                                pb.binding.preferred = true;
                            }
                        }
                    }
                    if (fileId <= 0) {
                        continue;
                    }
                    pb.binding.fileId = fileId;
                    bindingsToWrite.push_back(pb.binding);
                }
            }

            if (!commit.clouds.empty()) {
                if (db.upsertCloudTracksBatch(commit.clouds)) {
                    changed = true;
                }
            }
            if (!bindingsToWrite.empty()) {
                if (db.upsertBindingsBatch(bindingsToWrite)) {
                    changed = true;
                }
            }

            if (commit.reconcileMissing) {
                std::vector<std::int64_t> missingIds;
                std::error_code ec;
                for (const auto& [key, entry] : existingByPath) {
                    if (!entry.file.available ||
                        entry.file.sourceKind == LocalDatabase::SourceKind::OwnDownload) {
                        continue;
                    }
                    if (commit.presentPathKeys.find(key) != commit.presentPathKeys.end()) {
                        continue;
                    }
                    if (!std::filesystem::exists(Text::toPath(entry.file.path), ec)) {
                        missingIds.push_back(entry.file.id);
                    }
                }
                if (!missingIds.empty()) {
                    LocalDatabase::Transaction tx(db);
                    if (tx.active()) {
                        bool ok = true;
                        for (std::int64_t id : missingIds) {
                            if (!db.markFileAvailable(id, false)) {
                                ok = false;
                                break;
                            }
                        }
                        if (ok && tx.commit()) {
                            changed = true;
                        }
                    }
                }
            }

            if (changed) {
                publishSnapshot(db, false);
            }
        });
    }

    void markPathMissing(std::string_view utf8Path) {
        std::string key = LocalDatabase::normalizePathKey(utf8Path);
        if (key.empty()) {
            return;
        }
        enqueue([key = std::move(key)](LocalDatabase::Db& db) {
            if (!db.isOpen()) {
                return;
            }
            if (db.markPathAvailable(key, false)) {
                publishSnapshot(db, false);
            }
        });
    }
}
