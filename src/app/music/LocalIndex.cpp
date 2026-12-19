#include "app/music/LocalIndex.h"
#include "app/music/AudioProbe.h"
#include "app/music/Downloads.h"
#include "app/music/MusicApi.h"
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
        constexpr size_t CLOUD_SYNC_BATCH_SIZE = 200;
        constexpr int CLOUD_SYNC_BACKOFF_SECONDS[] = {15, 30, 60, 120};

        struct Snapshot {
            std::unordered_map<std::string, IndexedFile> byPathKey;
            std::unordered_map<std::int64_t, std::vector<IndexedFile>> bySongId;
            std::unordered_map<std::int64_t, std::string> pathKeyByFileId;
            std::int64_t loadMs = 0;
            std::uint64_t appliedMutationSeq = 0;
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
        std::unordered_map<std::int64_t, std::string> pathKeyByFileId_;
        bool ready_ = false;
        int revision_ = 0;
        std::int64_t lastLoadMs_ = 0;
        std::uint64_t mutationSeq_ = 0;
        std::uint64_t workerAppliedMutationSeq_ = 0;
        std::string lastDownloadsSignature_;
        bool downloadsSyncedOnce_ = false;

        bool cloudSyncActive_ = false;
        std::uint64_t cloudSyncGen_ = 0;
        std::vector<std::int64_t> cloudSyncQueue_;
        size_t cloudSyncCursor_ = 0;
        int cloudSyncTotal_ = 0;
        int cloudSyncSynced_ = 0;
        int cloudSyncPending_ = 0;
        int cloudSyncBatches_ = 0;
        int cloudSyncFailures_ = 0;
        std::string cloudSyncLastError_;
        std::chrono::steady_clock::time_point cloudSyncRetryAt_{};
        std::unordered_set<std::int64_t> syncedAttemptedInSession_;
        int lastCloudCheckRevision_ = -1;
        std::uint64_t lastCloudCheckSession_ = 0;
        bool lastCloudCheckReady_ = false;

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
                if (!file.format.empty() && !AudioProbe::isLosslessFormat(file.format)) {
                    return 1;
                }
                return 3;
            }
            if (AudioProbe::isLosslessFormat(file.format)) {
                return 4;
            }
            if (file.ext == ".m4a" || file.ext == ".aac" || file.format == "m4a" || file.format == "aac") {
                return 2;
            }
            if (file.ext == ".mp3" || file.format == "mp3") {
                return 1;
            }
            return 0;
        }

        bool needsCloudDetailSync(const std::optional<LocalDatabase::CloudTrackRecord>& cloud) {
            return !cloud || cloud->songId <= 0 || !cloud->detailSynced || cloud->name.empty() ||
                    cloud->cover.empty() || cloud->artistIds.empty() || cloud->artistIds.front() <= 0;
        }

        int countPendingCloudSync() {
            int count = 0;
            for (const auto& [songId, list] : bySongId_) {
                if (songId <= 0 || syncedAttemptedInSession_.find(songId) != syncedAttemptedInSession_.end()) {
                    continue;
                }
                bool complete = false;
                for (const IndexedFile& item : list) {
                    if (!needsCloudDetailSync(item.cloud)) {
                        complete = true;
                        break;
                    }
                }
                if (!complete) {
                    count++;
                }
            }
            return count;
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

        Snapshot buildSnapshot(std::vector<LocalDatabase::LoadedEntry> entries, std::int64_t loadMs, bool initialLoad,
                               std::uint64_t appliedMutationSeq) {
            Snapshot snap;
            snap.loadMs = loadMs;
            snap.appliedMutationSeq = appliedMutationSeq;
            snap.initialLoad = initialLoad;
            snap.byPathKey.reserve(entries.size());
            snap.pathKeyByFileId.reserve(entries.size());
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
                if (item.file.id > 0) {
                    snap.pathKeyByFileId[item.file.id] = key;
                }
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
            Snapshot snap = buildSnapshot(std::move(entries), ms, initialLoad, workerAppliedMutationSeq_);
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

        void enqueueMarkPathMissing(std::string key) {
            if (key.empty()) {
                return;
            }
            std::uint64_t seq = ++mutationSeq_;
            enqueue([key = std::move(key), seq](LocalDatabase::Db& db) {
                bool changed = false;
                if (db.isOpen()) {
                    changed = db.markPathAvailable(key, false);
                }
                workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
                if (changed) {
                    publishSnapshot(db, false);
                }
            });
        }

        void removeFromSongIndex(std::int64_t songId, std::int64_t fileId) {
            if (songId <= 0) {
                return;
            }
            auto it = bySongId_.find(songId);
            if (it == bySongId_.end()) {
                return;
            }
            std::vector<IndexedFile>& list = it->second;
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [fileId](const IndexedFile& item) { return item.file.id == fileId; }),
                       list.end());
            if (list.empty()) {
                bySongId_.erase(it);
            }
        }

        void resetCloudSyncState() {
            cloudSyncGen_++;
            cloudSyncActive_ = false;
            cloudSyncQueue_.clear();
            cloudSyncCursor_ = 0;
            cloudSyncTotal_ = 0;
            cloudSyncSynced_ = 0;
            cloudSyncPending_ = 0;
            cloudSyncBatches_ = 0;
            cloudSyncFailures_ = 0;
            cloudSyncLastError_.clear();
            cloudSyncRetryAt_ = {};
            syncedAttemptedInSession_.clear();
            lastCloudCheckRevision_ = -1;
            lastCloudCheckSession_ = 0;
            lastCloudCheckReady_ = false;
        }

        void dispatchNextCloudBatch(std::uint64_t gen) {
            if (gen != cloudSyncGen_ || !ready_) {
                return;
            }
            if (cloudSyncCursor_ >= cloudSyncQueue_.size()) {
                cloudSyncActive_ = false;
                cloudSyncPending_ = countPendingCloudSync();
                return;
            }
            if (!MusicApi::ready()) {
                cloudSyncActive_ = false;
                cloudSyncPending_ = countPendingCloudSync();
                return;
            }

            size_t end = std::min(cloudSyncCursor_ + CLOUD_SYNC_BATCH_SIZE, cloudSyncQueue_.size());
            std::vector<std::int64_t> batch(cloudSyncQueue_.begin() + (ptrdiff_t) cloudSyncCursor_,
                                            cloudSyncQueue_.begin() + (ptrdiff_t) end);
            MusicApi::request<std::vector<b_music_base_ncm::MusicDetail>>(
                    [batch](MusicApi::Client& client) { return client.get_songs_detail(batch); },
                    [gen, batch](MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result) {
                        if (gen != cloudSyncGen_ || !ready_) {
                            return;
                        }
                        if (!result.has_value()) {
                            cloudSyncActive_ = false;
                            cloudSyncLastError_ = MusicApi::describe(result.error());
                            int idx = std::min(cloudSyncFailures_, 3);
                            cloudSyncFailures_++;
                            cloudSyncRetryAt_ = std::chrono::steady_clock::now() +
                                    std::chrono::seconds(CLOUD_SYNC_BACKOFF_SECONDS[idx]);
                            cloudSyncPending_ = countPendingCloudSync();
                            return;
                        }
                        cloudSyncFailures_ = 0;
                        cloudSyncRetryAt_ = {};
                        cloudSyncLastError_.clear();
                        for (std::int64_t id : batch) {
                            syncedAttemptedInSession_.insert(id);
                        }
                        std::int64_t ts = LocalDatabase::nowMs();
                        std::vector<LocalDatabase::CloudTrackRecord> records;
                        records.reserve(result.value().size());
                        for (const b_music_base_ncm::MusicDetail& detail : result.value()) {
                            if (detail.song_id <= 0) {
                                continue;
                            }
                            MusicSearch::Song song = MusicSearch::songFrom(detail);
                            records.push_back(LocalDatabase::CloudTrackRecord::fromSong(song, true, ts));
                        }
                        cloudSyncSynced_ += (int) records.size();
                        cloudSyncBatches_++;
                        cloudSyncCursor_ += batch.size();
                        cloudSyncPending_ = (int) (cloudSyncQueue_.size() - cloudSyncCursor_);
                        if (!records.empty()) {
                            enqueue([records = std::move(records)](LocalDatabase::Db& db) {
                                if (!db.isOpen()) {
                                    return;
                                }
                                if (db.upsertCloudTracksBatch(records)) {
                                    publishSnapshot(db, false);
                                }
                            });
                        }
                        if (cloudSyncCursor_ < cloudSyncQueue_.size()) {
                            dispatchNextCloudBatch(gen);
                        } else {
                            cloudSyncActive_ = false;
                            cloudSyncPending_ = countPendingCloudSync();
                        }
                    });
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
        pathKeyByFileId_.clear();
        ready_ = false;
        revision_ = 0;
        lastLoadMs_ = 0;
        mutationSeq_ = 0;
        workerAppliedMutationSeq_ = 0;
        lastDownloadsSignature_.clear();
        downloadsSyncedOnce_ = false;
        resetCloudSyncState();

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
        if (snap && snap->appliedMutationSeq >= mutationSeq_) {
            byPathKey_ = std::move(snap->byPathKey);
            bySongId_ = std::move(snap->bySongId);
            pathKeyByFileId_ = std::move(snap->pathKeyByFileId);
            if (snap->initialLoad) {
                lastLoadMs_ = snap->loadMs;
            }
            ready_ = true;
            revision_++;
            if (!cloudSyncActive_) {
                cloudSyncPending_ = countPendingCloudSync();
            }
        }
        checkOwnDownloadsSync();

        bool apiReady = MusicApi::ready();
        std::uint64_t apiSession = apiReady ? MusicApi::sessionId() : 0;
        if (apiSession != lastCloudCheckSession_) {
            syncedAttemptedInSession_.clear();
            cloudSyncFailures_ = 0;
            cloudSyncRetryAt_ = {};
            lastCloudCheckSession_ = apiSession;
            lastCloudCheckRevision_ = -1;
        }
        if (apiReady != lastCloudCheckReady_) {
            lastCloudCheckReady_ = apiReady;
            lastCloudCheckRevision_ = -1;
        }
        if (ready_ && apiReady && !cloudSyncActive_) {
            bool backoffExpired = cloudSyncFailures_ > 0 &&
                    cloudSyncRetryAt_ != std::chrono::steady_clock::time_point{} &&
                    std::chrono::steady_clock::now() >= cloudSyncRetryAt_;
            if (revision_ != lastCloudCheckRevision_ || backoffExpired) {
                lastCloudCheckRevision_ = revision_;
                if (backoffExpired) {
                    cloudSyncRetryAt_ = {};
                }
                syncCloudDetails(false);
            }
        }
    }

    void stop() {
        cloudSyncGen_++;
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
        pathKeyByFileId_.clear();
        ready_ = false;
        revision_ = 0;
        lastLoadMs_ = 0;
        mutationSeq_ = 0;
        workerAppliedMutationSeq_ = 0;
        lastDownloadsSignature_.clear();
        downloadsSyncedOnce_ = false;
        resetCloudSyncState();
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

    std::string formatQualityLabel(int qualityLevel) {
        int clamped = std::clamp(qualityLevel, 0, Player::QUALITY_COUNT - 1);
        return std::string("本地 · ") + Player::qualityName((Player::Quality) clamped);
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

    std::optional<IndexedFile> findById(std::int64_t fileId) {
        if (fileId <= 0) {
            return std::nullopt;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return std::nullopt;
        }
        auto found = byPathKey_.find(keyIt->second);
        if (found == byPathKey_.end()) {
            return std::nullopt;
        }
        return found->second;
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

    std::optional<HijackMatch> resolveForPlayback(std::int64_t songId, Player::Quality targetQuality,
                                                  HijackPolicy policy, bool cloudUnavailableOrTrial) {
        if (songId <= 0 || policy == HijackPolicy::Off) {
            return std::nullopt;
        }
        if (policy == HijackPolicy::FallbackOnly && !cloudUnavailableOrTrial) {
            return std::nullopt;
        }
        auto found = bySongId_.find(songId);
        if (found == bySongId_.end()) {
            return std::nullopt;
        }

        std::optional<HijackMatch> match;
        bool markedAnyMissing = false;
        std::error_code ec;

        for (IndexedFile& item : found->second) {
            if (!item.file.available || item.file.path.empty()) {
                continue;
            }
            if (policy == HijackPolicy::QualityMatch && !cloudUnavailableOrTrial &&
                item.file.qualityLevel < (int) targetQuality) {
                continue;
            }
            if (!std::filesystem::is_regular_file(Text::toPath(item.file.path), ec)) {
                item.file.available = false;
                std::string key = item.file.pathKey.empty() ? LocalDatabase::normalizePathKey(item.file.path)
                                                            : item.file.pathKey;
                auto pathIt = byPathKey_.find(key);
                if (pathIt != byPathKey_.end()) {
                    pathIt->second.file.available = false;
                }
                enqueueMarkPathMissing(std::move(key));
                markedAnyMissing = true;
                continue;
            }
            HijackMatch out;
            out.fileId = item.file.id;
            out.songId = songId;
            out.path = item.file.path;
            out.format = item.file.format;
            out.qualityLabel = formatQualityLabel(item.file.qualityLevel);
            out.sourceKind = item.file.sourceKind;
            out.bindSource = item.binding ? item.binding->bindSource : LocalDatabase::BindSource::None;
            out.qualityLevel = item.file.qualityLevel;
            out.bitrateKbps = item.file.bitrateKbps;
            out.sampleRate = item.file.sampleRate;
            out.bitDepth = item.file.bitDepth;
            out.channels = item.file.channels;
            out.durationMs = item.file.durationMs;
            out.isNcm = item.file.isNcm;
            out.preferred = item.preferred();
            match = std::move(out);
            break;
        }

        if (markedAnyMissing) {
            std::sort(found->second.begin(), found->second.end(), betterEntry);
            revision_++;
        }
        return match;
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

    bool bindManual(std::int64_t fileId, const MusicSearch::Song& song) {
        if (fileId <= 0 || song.id <= 0) {
            return false;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return false;
        }
        auto pathIt = byPathKey_.find(keyIt->second);
        if (pathIt == byPathKey_.end()) {
            return false;
        }

        IndexedFile& entry = pathIt->second;
        std::int64_t oldSongId = entry.songId();
        bool keepPreferred = entry.binding && entry.binding->songId == song.id && entry.binding->preferred;
        std::int64_t ts = LocalDatabase::nowMs();
        bool detailComplete = !song.name.empty() && !song.cover.empty() && !song.artistIds.empty() &&
                song.artistIds.front() > 0 && song.albumId > 0;

        std::optional<LocalDatabase::CloudTrackRecord> existingDetailed;
        auto songIt = bySongId_.find(song.id);
        if (songIt != bySongId_.end()) {
            for (const IndexedFile& candidate : songIt->second) {
                if (candidate.cloud && candidate.cloud->songId == song.id && candidate.cloud->detailSynced) {
                    existingDetailed = candidate.cloud;
                    break;
                }
            }
        }

        LocalDatabase::CloudTrackRecord dbCloud = LocalDatabase::CloudTrackRecord::fromSong(song, detailComplete, ts);
        LocalDatabase::CloudTrackRecord memCloud =
                (existingDetailed && !detailComplete) ? *existingDetailed : dbCloud;

        if (oldSongId != song.id) {
            removeFromSongIndex(oldSongId, fileId);
        } else {
            removeFromSongIndex(song.id, fileId);
        }

        LocalDatabase::BindingRecord binding;
        binding.fileId = fileId;
        binding.songId = song.id;
        binding.bindSource = LocalDatabase::BindSource::Manual;
        binding.confidence = 100;
        binding.locked = true;
        binding.preferred = keepPreferred;
        binding.boundAt = ts;

        entry.binding = binding;
        entry.cloud = std::move(memCloud);

        std::vector<IndexedFile>& targetList = bySongId_[song.id];
        targetList.push_back(entry);
        std::sort(targetList.begin(), targetList.end(), betterEntry);

        if (needsCloudDetailSync(entry.cloud)) {
            syncedAttemptedInSession_.erase(song.id);
        }
        revision_++;
        if (!cloudSyncActive_) {
            cloudSyncPending_ = countPendingCloudSync();
        }

        std::uint64_t seq = ++mutationSeq_;
        enqueue([fileId, dbCloud = std::move(dbCloud), ts, seq](LocalDatabase::Db& db) {
            if (db.isOpen()) {
                (void) db.bindFileManual(fileId, dbCloud, ts);
            }
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            if (db.isOpen()) {
                publishSnapshot(db, false);
            }
        });
        return true;
    }

    bool unbind(std::int64_t fileId) {
        if (fileId <= 0) {
            return false;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return false;
        }
        auto pathIt = byPathKey_.find(keyIt->second);
        if (pathIt == byPathKey_.end()) {
            return false;
        }

        IndexedFile& entry = pathIt->second;
        std::int64_t oldSongId = entry.songId();
        std::int64_t ts = LocalDatabase::nowMs();

        removeFromSongIndex(oldSongId, fileId);

        LocalDatabase::BindingRecord binding;
        binding.fileId = fileId;
        binding.songId = 0;
        binding.bindSource = LocalDatabase::BindSource::Manual;
        binding.confidence = 0;
        binding.locked = true;
        binding.preferred = false;
        binding.boundAt = ts;

        entry.binding = binding;
        entry.cloud.reset();

        revision_++;
        if (!cloudSyncActive_) {
            cloudSyncPending_ = countPendingCloudSync();
        }

        std::uint64_t seq = ++mutationSeq_;
        enqueue([fileId, ts, seq](LocalDatabase::Db& db) {
            if (db.isOpen()) {
                (void) db.unbindFile(fileId, ts);
            }
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            if (db.isOpen()) {
                publishSnapshot(db, false);
            }
        });
        return true;
    }

    bool setPreferred(std::int64_t fileId) {
        if (fileId <= 0) {
            return false;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return false;
        }
        auto pathIt = byPathKey_.find(keyIt->second);
        if (pathIt == byPathKey_.end() || !pathIt->second.bound()) {
            return false;
        }

        std::int64_t songId = pathIt->second.songId();
        auto songIt = bySongId_.find(songId);
        if (songIt == bySongId_.end()) {
            return false;
        }
        for (IndexedFile& item : songIt->second) {
            bool isPref = (item.file.id == fileId);
            if (item.binding) {
                item.binding->preferred = isPref;
            }
            std::string key = item.file.pathKey.empty() ? LocalDatabase::normalizePathKey(item.file.path)
                                                        : item.file.pathKey;
            auto pIt = byPathKey_.find(key);
            if (pIt != byPathKey_.end() && pIt->second.binding) {
                pIt->second.binding->preferred = isPref;
            }
        }
        std::sort(songIt->second.begin(), songIt->second.end(), betterEntry);
        revision_++;

        std::uint64_t seq = ++mutationSeq_;
        enqueue([fileId, seq](LocalDatabase::Db& db) {
            if (db.isOpen()) {
                (void) db.setPreferredBinding(fileId);
            }
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            if (db.isOpen()) {
                publishSnapshot(db, false);
            }
        });
        return true;
    }

    void syncCloudDetails(bool force) {
        if (force) {
            syncedAttemptedInSession_.clear();
            cloudSyncFailures_ = 0;
            cloudSyncRetryAt_ = {};
        }
        if (!ready_ || !MusicApi::ready() || cloudSyncActive_) {
            return;
        }

        std::vector<std::int64_t> queue;
        for (const auto& [songId, list] : bySongId_) {
            if (songId <= 0 || syncedAttemptedInSession_.find(songId) != syncedAttemptedInSession_.end()) {
                continue;
            }
            bool complete = false;
            for (const IndexedFile& item : list) {
                if (!needsCloudDetailSync(item.cloud)) {
                    complete = true;
                    break;
                }
            }
            if (!complete) {
                queue.push_back(songId);
            }
        }
        std::sort(queue.begin(), queue.end());
        if (queue.empty()) {
            cloudSyncPending_ = 0;
            return;
        }

        cloudSyncQueue_ = std::move(queue);
        cloudSyncCursor_ = 0;
        cloudSyncTotal_ = (int) cloudSyncQueue_.size();
        cloudSyncSynced_ = 0;
        cloudSyncPending_ = cloudSyncTotal_;
        cloudSyncBatches_ = 0;
        cloudSyncLastError_.clear();
        cloudSyncActive_ = true;
        dispatchNextCloudBatch(cloudSyncGen_);
    }

    CloudSyncStats cloudSyncStats() {
        CloudSyncStats out;
        out.syncing = cloudSyncActive_;
        out.pendingSongs = cloudSyncPending_;
        out.totalSongs = cloudSyncTotal_;
        out.syncedSongs = cloudSyncSynced_;
        out.batchesCompleted = cloudSyncBatches_;
        out.lastError = cloudSyncLastError_;
        return out;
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
        auto pathIt = byPathKey_.find(key);
        if (pathIt != byPathKey_.end() && pathIt->second.file.available) {
            pathIt->second.file.available = false;
            std::int64_t songId = pathIt->second.songId();
            if (songId > 0) {
                auto songIt = bySongId_.find(songId);
                if (songIt != bySongId_.end()) {
                    for (IndexedFile& item : songIt->second) {
                        if (item.file.id == pathIt->second.file.id) {
                            item.file.available = false;
                        }
                    }
                    std::sort(songIt->second.begin(), songIt->second.end(), betterEntry);
                }
            }
            revision_++;
        }
        enqueueMarkPathMissing(std::move(key));
    }
}
