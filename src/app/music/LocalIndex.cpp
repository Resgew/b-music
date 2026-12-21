#include "app/music/LocalIndex.h"
#include "app/music/AudioProbe.h"
#include "app/music/Downloads.h"
#include "app/music/MusicApi.h"
#include "app/system/Notices.h"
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
        constexpr size_t INCREMENTAL_REFRESH_LIMIT = 256;
        constexpr int CLOUD_SYNC_BACKOFF_SECONDS[] = {15, 30, 60, 120};

        struct Snapshot {
            std::shared_ptr<PathMap> byPathKey;
            std::unordered_map<std::int64_t, std::vector<EntryPtr>> bySongId;
            std::unordered_map<std::int64_t, std::string> pathKeyByFileId;
            std::unordered_set<std::string> ownDownloadKeys;
            std::int64_t loadMs = 0;
            std::uint64_t appliedMutationSeq = 0;
            std::uint64_t appliedCommitSeq = 0;
            bool initialLoad = false;
            bool failed = false;
            std::string error;
        };

        struct WorkerState {
            PathMap byPathKey;
            std::unordered_map<std::int64_t, std::vector<EntryPtr>> bySongId;
            std::unordered_map<std::int64_t, std::string> pathKeyByFileId;
            std::unordered_set<std::string> ownDownloadKeys;

            void clear() {
                byPathKey.clear();
                bySongId.clear();
                pathKeyByFileId.clear();
                ownDownloadKeys.clear();
            }
        };

        struct DownloadsDigest {
            std::uint64_t h1 = 0;
            std::uint64_t h2 = 0;
            size_t count = 0;

            bool operator==(const DownloadsDigest&) const = default;
        };

        struct DownloadSyncItem {
            MusicSearch::Song song;
            std::string path;
            std::int64_t size = 0;
            int quality = 0;
            std::int64_t finished = 0;
        };

        struct MutationFailure {
            std::string action;
            std::string error;
        };

        std::shared_ptr<PathMap> byPathKey_ = std::make_shared<PathMap>();
        std::unordered_map<std::int64_t, std::vector<EntryPtr>> bySongId_;
        std::unordered_map<std::int64_t, std::string> pathKeyByFileId_;
        std::unordered_set<std::string> ownDownloadKeys_;
        bool ready_ = false;
        bool failed_ = false;
        bool syncDownloadsEnabled_ = true;
        std::string openError_;
        int revision_ = 0;
        std::int64_t lastLoadMs_ = 0;

        SnapshotSeqState seqState_;
        std::uint64_t workerAppliedMutationSeq_ = 0;
        std::uint64_t completedMutationSeq_ = 0;
        std::uint64_t workerAppliedCommitSeq_ = 0;
        std::uint64_t completedCommitSeq_ = 0;

        std::vector<std::string> stagedMissingKeys_;
        std::unordered_set<std::string> stagedMissingKeySet_;
        std::uint64_t stagedMissingSeq_ = 0;

        DownloadsDigest lastDownloadsDigest_;
        std::uint64_t lastDownloadsRevision_ = 0;
        bool downloadsSyncedOnce_ = false;

        bool cloudSyncActive_ = false;
        bool cloudSyncPendingForce_ = false;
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

        WorkerState workerState_;
        std::thread worker_;
        std::mutex queueLock_;
        std::condition_variable queueCv_;
        std::deque<std::function<void(LocalDatabase::Db&)>> tasks_;
        bool stopping_ = false;

        std::mutex snapshotLock_;
        std::optional<Snapshot> pendingSnapshot_;
        std::vector<MutationFailure> pendingMutationErrors_;

        std::string lowerAscii(std::string text) {
            for (char& c : text) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c + ('a' - 'A'));
                }
            }
            return text;
        }

        std::string keyOf(const LocalDatabase::FileRecord& file) {
            return file.pathKey.empty() ? LocalDatabase::normalizePathKey(file.path) : file.pathKey;
        }

        PathMap& mutableByPathKey() {
            if (!byPathKey_) {
                byPathKey_ = std::make_shared<PathMap>();
            } else if (byPathKey_.use_count() > 1) {
                byPathKey_ = std::make_shared<PathMap>(*byPathKey_);
            }
            return *byPathKey_;
        }

        bool isOwnAvailable(const IndexedFile& item) {
            return item.file.available && item.file.sourceKind == LocalDatabase::SourceKind::OwnDownload &&
                    !item.file.path.empty();
        }

        bool decodable(const LocalDatabase::FileRecord& file) {
            return file.format != "alac";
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
            return !cloud || cloud->songId <= 0 || !cloud->detailSynced;
        }

        int countPendingCloudSync() {
            int count = 0;
            for (const auto& [songId, list] : bySongId_) {
                if (songId <= 0 || syncedAttemptedInSession_.find(songId) != syncedAttemptedInSession_.end()) {
                    continue;
                }
                bool complete = false;
                for (const EntryPtr& item : list) {
                    if (item && !needsCloudDetailSync(item->cloud)) {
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

        bool betterEntryPtr(const EntryPtr& a, const EntryPtr& b) {
            if (!a || !b) {
                return (bool) a;
            }
            return betterEntry(*a, *b);
        }

        void removeFromSongMap(std::unordered_map<std::int64_t, std::vector<EntryPtr>>& bySongId, std::int64_t songId,
                               std::int64_t fileId) {
            if (songId <= 0) {
                return;
            }
            auto it = bySongId.find(songId);
            if (it == bySongId.end()) {
                return;
            }
            std::vector<EntryPtr>& list = it->second;
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [fileId](const EntryPtr& item) { return !item || item->file.id == fileId; }),
                       list.end());
            if (list.empty()) {
                bySongId.erase(it);
            }
        }

        void rebuildWorkerState(WorkerState& state, std::vector<LocalDatabase::LoadedEntry> entries) {
            state.clear();
            state.byPathKey.reserve(entries.size());
            state.pathKeyByFileId.reserve(entries.size());
            for (LocalDatabase::LoadedEntry& entry : entries) {
                auto item = std::make_shared<IndexedFile>();
                item->file = std::move(entry.file);
                item->binding = std::move(entry.binding);
                item->cloud = std::move(entry.cloud);
                EntryPtr ptr = item;
                if (ptr->bound()) {
                    state.bySongId[ptr->songId()].push_back(ptr);
                }
                std::string key = keyOf(ptr->file);
                if (ptr->file.id > 0) {
                    state.pathKeyByFileId[ptr->file.id] = key;
                }
                if (isOwnAvailable(*ptr)) {
                    state.ownDownloadKeys.insert(key);
                }
                state.byPathKey[std::move(key)] = std::move(ptr);
            }
            for (auto& [songId, list] : state.bySongId) {
                std::sort(list.begin(), list.end(), betterEntryPtr);
            }
        }

        bool applyLoadedEntriesToWorker(WorkerState& state, std::vector<LocalDatabase::LoadedEntry> entries) {
            if (entries.empty()) {
                return false;
            }
            std::unordered_set<std::int64_t> dirtySongs;
            for (LocalDatabase::LoadedEntry& raw : entries) {
                auto item = std::make_shared<IndexedFile>();
                item->file = std::move(raw.file);
                item->binding = std::move(raw.binding);
                item->cloud = std::move(raw.cloud);
                std::string key = keyOf(item->file);
                if (key.empty()) {
                    continue;
                }

                auto oldPathIt = state.byPathKey.find(key);
                if (oldPathIt != state.byPathKey.end() && oldPathIt->second) {
                    std::int64_t oldSongId = oldPathIt->second->songId();
                    std::int64_t oldFileId = oldPathIt->second->file.id;
                    if (oldSongId > 0) {
                        removeFromSongMap(state.bySongId, oldSongId, oldFileId);
                        dirtySongs.insert(oldSongId);
                    }
                    if (oldFileId > 0 && oldFileId != item->file.id) {
                        state.pathKeyByFileId.erase(oldFileId);
                    }
                    state.ownDownloadKeys.erase(key);
                } else if (item->file.id > 0) {
                    auto idIt = state.pathKeyByFileId.find(item->file.id);
                    if (idIt != state.pathKeyByFileId.end() && idIt->second != key) {
                        auto prevIt = state.byPathKey.find(idIt->second);
                        if (prevIt != state.byPathKey.end() && prevIt->second) {
                            std::int64_t prevSongId = prevIt->second->songId();
                            if (prevSongId > 0) {
                                removeFromSongMap(state.bySongId, prevSongId, item->file.id);
                                dirtySongs.insert(prevSongId);
                            }
                        }
                        state.ownDownloadKeys.erase(idIt->second);
                        state.byPathKey.erase(idIt->second);
                    }
                }

                EntryPtr ptr = item;
                if (ptr->file.id > 0) {
                    state.pathKeyByFileId[ptr->file.id] = key;
                }
                if (isOwnAvailable(*ptr)) {
                    state.ownDownloadKeys.insert(key);
                } else {
                    state.ownDownloadKeys.erase(key);
                }
                if (ptr->bound()) {
                    std::int64_t newSongId = ptr->songId();
                    removeFromSongMap(state.bySongId, newSongId, ptr->file.id);
                    state.bySongId[newSongId].push_back(ptr);
                    dirtySongs.insert(newSongId);
                }
                state.byPathKey[std::move(key)] = std::move(ptr);
            }
            for (std::int64_t songId : dirtySongs) {
                auto it = state.bySongId.find(songId);
                if (it != state.bySongId.end()) {
                    std::sort(it->second.begin(), it->second.end(), betterEntryPtr);
                }
            }
            return true;
        }

        bool markKeysMissingInWorker(WorkerState& state, const std::vector<std::string>& keys) {
            std::unordered_set<std::int64_t> dirtySongs;
            bool changed = false;
            for (const std::string& key : keys) {
                auto it = state.byPathKey.find(key);
                if (it == state.byPathKey.end() || !it->second || !it->second->file.available) {
                    continue;
                }
                auto updated = std::make_shared<IndexedFile>(*it->second);
                updated->file.available = false;
                EntryPtr ptr = updated;
                it->second = ptr;
                state.ownDownloadKeys.erase(key);
                std::int64_t songId = ptr->songId();
                if (songId > 0) {
                    auto songIt = state.bySongId.find(songId);
                    if (songIt != state.bySongId.end()) {
                        for (EntryPtr& entry : songIt->second) {
                            if (entry && entry->file.id == ptr->file.id) {
                                entry = ptr;
                            }
                        }
                        dirtySongs.insert(songId);
                    }
                }
                changed = true;
            }
            for (std::int64_t songId : dirtySongs) {
                auto songIt = state.bySongId.find(songId);
                if (songIt != state.bySongId.end()) {
                    std::sort(songIt->second.begin(), songIt->second.end(), betterEntryPtr);
                }
            }
            return changed;
        }

        void publishWorkerState(const WorkerState& state, std::int64_t loadMs, bool initialLoad) {
            Snapshot snap;
            snap.byPathKey = std::make_shared<PathMap>(state.byPathKey);
            snap.bySongId = state.bySongId;
            snap.pathKeyByFileId = state.pathKeyByFileId;
            snap.ownDownloadKeys = state.ownDownloadKeys;
            snap.loadMs = loadMs;
            snap.appliedMutationSeq = workerAppliedMutationSeq_;
            snap.appliedCommitSeq = workerAppliedCommitSeq_;
            snap.initialLoad = initialLoad;

            std::lock_guard<std::mutex> guard(snapshotLock_);
            completedMutationSeq_ = std::max(completedMutationSeq_, workerAppliedMutationSeq_);
            completedCommitSeq_ = std::max(completedCommitSeq_, workerAppliedCommitSeq_);
            pendingSnapshot_ = std::move(snap);
        }

        void publishIncrementalRefresh(LocalDatabase::Db& db, const std::vector<std::int64_t>& fileIds,
                                       const std::vector<std::int64_t>& songIds) {
            auto t0 = std::chrono::steady_clock::now();
            size_t totalHint = fileIds.size() + songIds.size();
            if (totalHint <= INCREMENTAL_REFRESH_LIMIT && totalHint <= std::max<size_t>(1, workerState_.byPathKey.size() / 2)) {
                std::vector<LocalDatabase::LoadedEntry> loaded;
                if (!fileIds.empty()) {
                    std::vector<LocalDatabase::LoadedEntry> byFiles = db.loadByFileIds(fileIds);
                    loaded.insert(loaded.end(), std::make_move_iterator(byFiles.begin()),
                                  std::make_move_iterator(byFiles.end()));
                }
                if (!songIds.empty()) {
                    std::vector<LocalDatabase::LoadedEntry> bySongs = db.loadBySongIds(songIds);
                    loaded.insert(loaded.end(), std::make_move_iterator(bySongs.begin()),
                                  std::make_move_iterator(bySongs.end()));
                }
                applyLoadedEntriesToWorker(workerState_, std::move(loaded));
            } else {
                std::vector<LocalDatabase::LoadedEntry> entries = db.loadAll();
                rebuildWorkerState(workerState_, std::move(entries));
            }
            auto t1 = std::chrono::steady_clock::now();
            std::int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
            publishWorkerState(workerState_, ms, false);
        }

        void publishFullLoad(LocalDatabase::Db& db, bool initialLoad) {
            auto t0 = std::chrono::steady_clock::now();
            std::vector<LocalDatabase::LoadedEntry> entries = db.loadAll();
            rebuildWorkerState(workerState_, std::move(entries));
            auto t1 = std::chrono::steady_clock::now();
            std::int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
            publishWorkerState(workerState_, ms, initialLoad);
        }

        void completeMutationWithoutSnapshot(std::uint64_t seq) {
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            std::lock_guard<std::mutex> guard(snapshotLock_);
            completedMutationSeq_ = std::max(completedMutationSeq_, workerAppliedMutationSeq_);
        }

        void reportMutationFailure(std::uint64_t seq, std::string action, std::string error) {
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            {
                std::lock_guard<std::mutex> guard(snapshotLock_);
                completedMutationSeq_ = std::max(completedMutationSeq_, workerAppliedMutationSeq_);
                if (pendingSnapshot_ && pendingSnapshot_->appliedMutationSeq < seq) {
                    pendingSnapshot_.reset();
                }
                pendingMutationErrors_.push_back({std::move(action), std::move(error)});
            }
            publishWorkerState(workerState_, 0, false);
        }

        void completeCommitWithoutSnapshot(std::uint64_t seq) {
            workerAppliedCommitSeq_ = std::max(workerAppliedCommitSeq_, seq);
            std::lock_guard<std::mutex> guard(snapshotLock_);
            completedMutationSeq_ = std::max(completedMutationSeq_, workerAppliedMutationSeq_);
            completedCommitSeq_ = std::max(completedCommitSeq_, workerAppliedCommitSeq_);
            if (pendingSnapshot_) {
                pendingSnapshot_->appliedCommitSeq =
                        std::max(pendingSnapshot_->appliedCommitSeq, workerAppliedCommitSeq_);
            }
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

        void flushPendingMissing() {
            if (stagedMissingKeys_.empty()) {
                return;
            }
            std::vector<std::string> keys;
            keys.swap(stagedMissingKeys_);
            stagedMissingKeySet_.clear();
            std::uint64_t seq = stagedMissingSeq_;
            stagedMissingSeq_ = 0;

            enqueue([keys = std::move(keys), seq](LocalDatabase::Db& db) {
                if (!db.isOpen()) {
                    completeMutationWithoutSnapshot(seq);
                    return;
                }
                if (!db.markPathsAvailable(keys, false)) {
                    reportMutationFailure(seq, "没能更新本地文件状态", db.lastError());
                    return;
                }
                markKeysMissingInWorker(workerState_, keys);
                workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
                publishWorkerState(workerState_, 0, false);
            });
        }

        void mixByte(std::uint64_t& h1, std::uint64_t& h2, unsigned char b) {
            h1 ^= b;
            h1 *= 1099511628211ULL;
            h2 ^= (std::uint64_t) b + 0x9e3779b97f4a7c15ULL + (h2 << 6) + (h2 >> 2);
        }

        void mixBytes(DownloadsDigest& d, std::string_view text) {
            for (char c : text) {
                mixByte(d.h1, d.h2, (unsigned char) c);
            }
            mixByte(d.h1, d.h2, 0xFF);
        }

        void mixInt64(DownloadsDigest& d, std::int64_t value) {
            std::uint64_t v = (std::uint64_t) value;
            for (int i = 0; i < 8; i++) {
                mixByte(d.h1, d.h2, (unsigned char) (v & 0xFFu));
                v >>= 8;
            }
        }

        void mergeCloudTrackRecord(LocalDatabase::CloudTrackRecord& dst,
                                   const LocalDatabase::CloudTrackRecord& fallback) {
            if (dst.songId <= 0) {
                dst.songId = fallback.songId;
            }
            if (dst.name.empty()) {
                dst.name = fallback.name;
            }
            if (dst.artistNames.empty() && !fallback.artistNames.empty()) {
                dst.artistNames = fallback.artistNames;
                dst.artistIds = fallback.artistIds;
                dst.artistIds.resize(dst.artistNames.size(), 0);
                dst.artists = fallback.artists;
            } else {
                if (dst.artists.empty()) {
                    dst.artists = fallback.artists;
                }
                if (dst.artistIds.empty() && !fallback.artistIds.empty()) {
                    dst.artistIds = fallback.artistIds;
                } else if (dst.artistIds.size() == fallback.artistIds.size()) {
                    for (size_t i = 0; i < dst.artistIds.size(); i++) {
                        if (dst.artistIds[i] <= 0 && fallback.artistIds[i] > 0) {
                            dst.artistIds[i] = fallback.artistIds[i];
                        }
                    }
                }
            }
            if (dst.translation.empty()) {
                dst.translation = fallback.translation;
            }
            if (dst.album.empty()) {
                dst.album = fallback.album;
            }
            if (dst.albumId <= 0) {
                dst.albumId = fallback.albumId;
            }
            if (dst.mvId <= 0) {
                dst.mvId = fallback.mvId;
            }
            if (dst.cover.empty()) {
                dst.cover = fallback.cover;
            }
            if (dst.durationMs <= 0) {
                dst.durationMs = fallback.durationMs;
            }
            dst.vip = dst.vip || fallback.vip;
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
            const PathMap& byPath = workerState_.byPathKey;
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
                bool hasExisting = found != byPath.end() && found->second;
                bool contentChanged = !hasExisting || found->second->file.fileSize != size ||
                        found->second->file.mtimeNs != mtimeNs;
                bool fileChanged = false;
                if (!hasExisting) {
                    fileChanged = true;
                } else {
                    const LocalDatabase::FileRecord& cur = found->second->file;
                    fileChanged = cur.path != item.path || contentChanged ||
                            cur.sourceKind != LocalDatabase::SourceKind::OwnDownload ||
                            cur.qualityLevel != item.quality || cur.available != exists ||
                            cur.durationMs != item.song.durationMs || cur.tagTitle != item.song.name ||
                            cur.tagArtists != item.song.artists || cur.tagAlbum != item.song.album;
                }

                if (fileChanged) {
                    LocalDatabase::FileRecord rec;
                    if (hasExisting) {
                        rec = found->second->file;
                    }
                    rec.pathKey = pathKey;
                    rec.path = item.path;
                    rec.parentDir = Text::fromPath(fsPath.parent_path());
                    rec.fileSize = size;
                    rec.mtimeNs = mtimeNs;
                    rec.ext = ext;
                    rec.sourceKind = LocalDatabase::SourceKind::OwnDownload;
                    rec.isNcm = ext == ".ncm";
                    if (contentChanged) {
                        rec.probed = false;
                        rec.format = format;
                        rec.bitrateKbps = 0;
                        rec.sampleRate = 0;
                        rec.bitDepth = 0;
                        rec.channels = 0;
                    } else if (rec.format.empty()) {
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
                    const auto& existingBinding = found->second->binding;
                    bool locked = existingBinding && existingBinding->locked;
                    bool alreadySame = existingBinding && existingBinding->songId == item.song.id &&
                            existingBinding->bindSource == LocalDatabase::BindSource::OwnDownload;
                    if (!locked && !alreadySame) {
                        LocalDatabase::BindingRecord binding;
                        binding.fileId = found->second->file.id;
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
                    std::optional<LocalDatabase::CloudTrackRecord> existingCloud;
                    auto songIt = workerState_.bySongId.find(item.song.id);
                    if (songIt != workerState_.bySongId.end()) {
                        for (const EntryPtr& sib : songIt->second) {
                            if (sib && sib->cloud && sib->cloud->songId == item.song.id) {
                                existingCloud = sib->cloud;
                                break;
                            }
                        }
                    }
                    bool shouldWriteCloud = !existingCloud ||
                            (!existingCloud->detailSynced && !sameCloudMetadata(*existingCloud, rec)) ||
                            (detailComplete && !sameCloudMetadata(*existingCloud, rec));
                    if (shouldWriteCloud) {
                        cloudsToUpsert.push_back(std::move(rec));
                    }
                }
            }

            std::vector<std::int64_t> missingOwnIds;
            for (const auto& [key, entry] : byPath) {
                if (entry && entry->file.sourceKind == LocalDatabase::SourceKind::OwnDownload &&
                    entry->file.available && presentKeys.find(key) == presentKeys.end()) {
                    std::error_code ec;
                    if (!std::filesystem::exists(Text::toPath(entry->file.path), ec)) {
                        missingOwnIds.push_back(entry->file.id);
                    }
                }
            }

            if (filesToUpsert.empty() && cloudsToUpsert.empty() && directBindings.empty() && missingOwnIds.empty()) {
                return;
            }

            std::vector<std::int64_t> affectedFileIds;
            std::vector<std::int64_t> affectedSongIds;
            if (!filesToUpsert.empty() && db.upsertFilesBatch(filesToUpsert)) {
                affectedFileIds.reserve(filesToUpsert.size() + directBindings.size() + missingOwnIds.size());
                for (size_t i = 0; i < filesToUpsert.size(); i++) {
                    if (filesToUpsert[i].id > 0) {
                        affectedFileIds.push_back(filesToUpsert[i].id);
                    }
                    std::int64_t songId = fileDesiredSongs[i];
                    if (songId <= 0 || filesToUpsert[i].id <= 0) {
                        continue;
                    }
                    auto found = byPath.find(filesToUpsert[i].pathKey);
                    const auto existingBinding = (found != byPath.end() && found->second) ? found->second->binding
                                                                                          : std::nullopt;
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
            if (!cloudsToUpsert.empty() && db.upsertCloudTracksBatch(cloudsToUpsert)) {
                affectedSongIds.reserve(cloudsToUpsert.size());
                for (const LocalDatabase::CloudTrackRecord& c : cloudsToUpsert) {
                    if (c.songId > 0) {
                        affectedSongIds.push_back(c.songId);
                    }
                }
            }
            if (!directBindings.empty() && db.upsertBindingsBatch(directBindings)) {
                for (const LocalDatabase::BindingRecord& b : directBindings) {
                    if (b.fileId > 0) {
                        affectedFileIds.push_back(b.fileId);
                    }
                }
            }
            if (!missingOwnIds.empty()) {
                LocalDatabase::Transaction tx(db);
                if (tx.active()) {
                    bool ok = true;
                    for (std::int64_t id : missingOwnIds) {
                        if (!db.markFileAvailable(id, false)) {
                            ok = false;
                            break;
                        }
                    }
                    if (ok && tx.commit()) {
                        affectedFileIds.insert(affectedFileIds.end(), missingOwnIds.begin(), missingOwnIds.end());
                    }
                }
            }
            publishIncrementalRefresh(db, affectedFileIds, affectedSongIds);
        }

        void resetCloudSyncState() {
            cloudSyncGen_++;
            cloudSyncActive_ = false;
            cloudSyncPendingForce_ = false;
            seqState_.pendingForceCloudSyncSeq = 0;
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
                            if (result.error().status == 301 || !MusicApi::hasSession()) {
                                cloudSyncRetryAt_ = {};
                            } else {
                                int idx = std::min(cloudSyncFailures_, 3);
                                cloudSyncFailures_++;
                                cloudSyncRetryAt_ = std::chrono::steady_clock::now() +
                                        std::chrono::seconds(CLOUD_SYNC_BACKOFF_SECONDS[idx]);
                            }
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
                        bool hasMore = cloudSyncCursor_ < cloudSyncQueue_.size();
                        if (!records.empty()) {
                            flushPendingMissing();
                            std::uint64_t commitSeq = 0;
                            if (!hasMore && cloudSyncPendingForce_) {
                                commitSeq = ++seqState_.commitSeq;
                                seqState_.pendingForceCloudSyncSeq = commitSeq;
                                cloudSyncPendingForce_ = false;
                            }
                            enqueue([records = std::move(records), commitSeq](LocalDatabase::Db& db) {
                                bool published = false;
                                if (db.isOpen() && db.upsertCloudTracksBatch(records)) {
                                    std::vector<std::int64_t> songIds;
                                    songIds.reserve(records.size());
                                    for (const LocalDatabase::CloudTrackRecord& r : records) {
                                        if (r.songId > 0) {
                                            songIds.push_back(r.songId);
                                        }
                                    }
                                    if (commitSeq > 0) {
                                        workerAppliedCommitSeq_ = std::max(workerAppliedCommitSeq_, commitSeq);
                                    }
                                    publishIncrementalRefresh(db, {}, songIds);
                                    published = true;
                                }
                                if (commitSeq > 0 && !published) {
                                    completeCommitWithoutSnapshot(commitSeq);
                                }
                            });
                        }
                        if (hasMore) {
                            dispatchNextCloudBatch(gen);
                        } else {
                            cloudSyncActive_ = false;
                            cloudSyncPending_ = countPendingCloudSync();
                        }
                    });
        }

        void checkOwnDownloadsSync() {
            if (!syncDownloadsEnabled_ || !ready_ || failed_) {
                return;
            }
            std::uint64_t dlRev = Downloads::revision();
            if (downloadsSyncedOnce_ && dlRev == lastDownloadsRevision_) {
                return;
            }
            DownloadsDigest digest;
            digest.h1 = 14695981039346656037ULL;
            digest.h2 = 0xcbf29ce484222325ULL;
            const std::vector<Downloads::Task>& tasks = Downloads::tasks();
            for (const Downloads::Task& task : tasks) {
                if (task.state != Downloads::State::Done || task.path.empty()) {
                    continue;
                }
                digest.count++;
                mixBytes(digest, task.path);
                mixInt64(digest, task.song.id);
                mixInt64(digest, task.quality);
                mixInt64(digest, task.total);
                mixInt64(digest, task.finished);
                mixBytes(digest, task.song.cover);
                mixBytes(digest, task.song.name);
                mixBytes(digest, task.song.artists);
                mixBytes(digest, task.song.album);
                mixInt64(digest, task.song.durationMs);
                mixInt64(digest, (std::int64_t) task.song.artistIds.size());
                mixInt64(digest, task.song.artistIds.empty() ? 0 : task.song.artistIds.front());
            }
            lastDownloadsRevision_ = dlRev;
            if (downloadsSyncedOnce_ && digest == lastDownloadsDigest_) {
                return;
            }
            std::vector<DownloadSyncItem> items;
            items.reserve(digest.count);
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
                items.push_back(std::move(item));
            }
            downloadsSyncedOnce_ = true;
            lastDownloadsDigest_ = digest;
            flushPendingMissing();
            enqueue([items = std::move(items)](LocalDatabase::Db& db) mutable {
                applyDownloadsSync(db, std::move(items));
            });
        }
    }

    std::filesystem::path defaultDatabasePath() {
        return Paths::dataDirectory() / "local_library.db";
    }

    void start() {
        start(defaultDatabasePath(), true);
    }

    void start(const std::filesystem::path& dbPath, bool syncDownloads) {
        stop();
        byPathKey_ = std::make_shared<PathMap>();
        bySongId_.clear();
        pathKeyByFileId_.clear();
        ownDownloadKeys_.clear();
        ready_ = false;
        failed_ = false;
        syncDownloadsEnabled_ = syncDownloads;
        openError_.clear();
        revision_ = 0;
        lastLoadMs_ = 0;
        seqState_.reset();
        workerAppliedMutationSeq_ = 0;
        completedMutationSeq_ = 0;
        workerAppliedCommitSeq_ = 0;
        completedCommitSeq_ = 0;
        stagedMissingKeys_.clear();
        stagedMissingKeySet_.clear();
        stagedMissingSeq_ = 0;
        lastDownloadsDigest_ = {};
        lastDownloadsRevision_ = 0;
        downloadsSyncedOnce_ = false;
        resetCloudSyncState();

        {
            std::lock_guard<std::mutex> guard(snapshotLock_);
            pendingSnapshot_.reset();
            pendingMutationErrors_.clear();
        }
        {
            std::lock_guard<std::mutex> guard(queueLock_);
            tasks_.clear();
            stopping_ = false;
        }

        worker_ = std::thread([dbPath]() {
            workerState_.clear();
            LocalDatabase::Db db;
            if (db.open(dbPath)) {
                publishFullLoad(db, true);
            } else {
                Snapshot snap;
                snap.byPathKey = std::make_shared<PathMap>();
                snap.initialLoad = true;
                snap.failed = true;
                snap.error = db.lastError().empty() ? "无法打开本地音乐记录" : db.lastError();
                std::lock_guard<std::mutex> guard(snapshotLock_);
                pendingSnapshot_ = std::move(snap);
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
            workerState_.clear();
        });
    }

    void poll() {
        flushPendingMissing();

        std::optional<Snapshot> snap;
        std::uint64_t doneCommit = 0;
        std::uint64_t doneMutation = 0;
        std::vector<MutationFailure> failures;
        {
            std::lock_guard<std::mutex> guard(snapshotLock_);
            doneCommit = completedCommitSeq_;
            doneMutation = completedMutationSeq_;
            if (!pendingMutationErrors_.empty()) {
                failures.swap(pendingMutationErrors_);
            }
            if (pendingSnapshot_) {
                snap = std::move(pendingSnapshot_);
                pendingSnapshot_.reset();
            }
        }
        for (const MutationFailure& failure : failures) {
            Notices::add(Notices::Kind::Failed, failure.action, 4000);
        }
        if (snap) {
            if (seqState_.onSnapshot(snap->appliedMutationSeq, snap->appliedCommitSeq)) {
                byPathKey_ = snap->byPathKey ? std::move(snap->byPathKey) : std::make_shared<PathMap>();
                bySongId_ = std::move(snap->bySongId);
                pathKeyByFileId_ = std::move(snap->pathKeyByFileId);
                ownDownloadKeys_ = std::move(snap->ownDownloadKeys);
                if (snap->initialLoad) {
                    lastLoadMs_ = snap->loadMs;
                    failed_ = snap->failed;
                    openError_ = std::move(snap->error);
                }
                ready_ = true;
                revision_++;
                if (!cloudSyncActive_ && !failed_) {
                    cloudSyncPending_ = countPendingCloudSync();
                }
            }
        } else {
            seqState_.onNoSnapshot(doneMutation, doneCommit);
        }
        checkOwnDownloadsSync();

        bool apiReady = MusicApi::ready();
        bool hasSession = apiReady && MusicApi::hasSession();
        std::uint64_t apiSession = apiReady ? MusicApi::sessionId() : 0;
        if (apiSession != lastCloudCheckSession_) {
            syncedAttemptedInSession_.clear();
            cloudSyncFailures_ = 0;
            cloudSyncRetryAt_ = {};
            lastCloudCheckSession_ = apiSession;
            lastCloudCheckRevision_ = -1;
        }
        if (hasSession != lastCloudCheckReady_) {
            lastCloudCheckReady_ = hasSession;
            lastCloudCheckRevision_ = -1;
            if (!hasSession) {
                cloudSyncFailures_ = 0;
                cloudSyncRetryAt_ = {};
            }
        }
        if (seqState_.consumePendingForceCloudSync()) {
            syncCloudDetails(true);
        }
        if (cloudSyncPendingForce_ && ready_ && !failed_ && apiReady && !cloudSyncActive_) {
            cloudSyncPendingForce_ = false;
            syncCloudDetails(true);
        }
        if (ready_ && !failed_ && hasSession && !cloudSyncActive_) {
            auto now = std::chrono::steady_clock::now();
            bool hasRetryAt = cloudSyncFailures_ > 0 && cloudSyncRetryAt_ != std::chrono::steady_clock::time_point{};
            bool inBackoff = hasRetryAt && now < cloudSyncRetryAt_;
            bool backoffExpired = hasRetryAt && now >= cloudSyncRetryAt_;
            if (!inBackoff && (revision_ != lastCloudCheckRevision_ || backoffExpired)) {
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
        flushPendingMissing();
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
            pendingMutationErrors_.clear();
        }
        byPathKey_ = std::make_shared<PathMap>();
        bySongId_.clear();
        pathKeyByFileId_.clear();
        ownDownloadKeys_.clear();
        ready_ = false;
        failed_ = false;
        syncDownloadsEnabled_ = true;
        openError_.clear();
        revision_ = 0;
        lastLoadMs_ = 0;
        seqState_.reset();
        workerAppliedMutationSeq_ = 0;
        completedMutationSeq_ = 0;
        workerAppliedCommitSeq_ = 0;
        completedCommitSeq_ = 0;
        stagedMissingKeys_.clear();
        stagedMissingKeySet_.clear();
        stagedMissingSeq_ = 0;
        lastDownloadsDigest_ = {};
        lastDownloadsRevision_ = 0;
        downloadsSyncedOnce_ = false;
        resetCloudSyncState();
    }

    bool ready() {
        return ready_;
    }

    bool available() {
        return ready_ && !failed_;
    }

    std::string lastError() {
        return openError_;
    }

    int revision() {
        return revision_;
    }

    std::int64_t lastLoadMs() {
        return lastLoadMs_;
    }

    std::string formatQualityLabel(int qualityLevel) {
        int clamped = std::clamp(qualityLevel, 0, Player::QUALITY_COUNT - 1);
        return std::string("本地 ") + Player::qualityName((Player::Quality) clamped);
    }

    bool hasLocal(std::int64_t songId) {
        if (songId <= 0) {
            return false;
        }
        auto found = bySongId_.find(songId);
        if (found == bySongId_.end()) {
            return false;
        }
        for (const EntryPtr& item : found->second) {
            if (item && item->file.available) {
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
        for (const EntryPtr& item : found->second) {
            if (item && item->file.available && !item->file.path.empty()) {
                return item->file.path;
            }
        }
        return {};
    }

    bool containsPath(std::string_view utf8Path) {
        std::string key = LocalDatabase::normalizePathKey(utf8Path);
        return containsPathKey(key);
    }

    bool containsPathKey(const std::string& pathKey) {
        if (pathKey.empty() || !byPathKey_) {
            return false;
        }
        return byPathKey_->find(pathKey) != byPathKey_->end();
    }

    std::optional<IndexedFile> findByPath(std::string_view utf8Path) {
        std::string key = LocalDatabase::normalizePathKey(utf8Path);
        EntryPtr ptr = findByPathKey(key);
        if (!ptr) {
            return std::nullopt;
        }
        return *ptr;
    }

    EntryPtr findByPathKey(const std::string& pathKey) {
        if (pathKey.empty() || !byPathKey_) {
            return nullptr;
        }
        auto found = byPathKey_->find(pathKey);
        return found != byPathKey_->end() ? found->second : nullptr;
    }

    std::vector<IndexedFile> findBySongId(std::int64_t songId) {
        std::vector<IndexedFile> out;
        if (songId <= 0) {
            return out;
        }
        auto found = bySongId_.find(songId);
        if (found == bySongId_.end()) {
            return out;
        }
        out.reserve(found->second.size());
        for (const EntryPtr& item : found->second) {
            if (item) {
                out.push_back(*item);
            }
        }
        return out;
    }

    bool canHijackDirectly(std::int64_t songId, Player::Quality targetQuality, HijackPolicy policy,
                           const std::unordered_set<std::string>* excludedPathKeys) {
        if (songId <= 0 || policy == HijackPolicy::Off || policy == HijackPolicy::FallbackOnly) {
            return false;
        }
        auto found = bySongId_.find(songId);
        if (found == bySongId_.end()) {
            return false;
        }
        for (const EntryPtr& item : found->second) {
            if (!item || !item->file.available || item->file.path.empty() || !decodable(item->file)) {
                continue;
            }
            if (excludedPathKeys != nullptr) {
                std::string key = keyOf(item->file);
                if (excludedPathKeys->find(key) != excludedPathKeys->end()) {
                    continue;
                }
            }
            if (policy == HijackPolicy::Always) {
                return true;
            }
            if (policy == HijackPolicy::QualityMatch && item->file.qualityLevel >= (int) targetQuality) {
                return true;
            }
        }
        return false;
    }

    std::optional<HijackMatch> resolveForPlayback(std::int64_t songId, Player::Quality targetQuality,
                                                  HijackPolicy policy, bool cloudUnavailableOrTrial,
                                                  const std::unordered_set<std::string>* excludedPathKeys) {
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

        for (const EntryPtr& item : found->second) {
            if (!item || !item->file.available || item->file.path.empty() || !decodable(item->file)) {
                continue;
            }
            if (excludedPathKeys != nullptr) {
                std::string key = keyOf(item->file);
                if (excludedPathKeys->find(key) != excludedPathKeys->end()) {
                    continue;
                }
            }
            if (policy == HijackPolicy::QualityMatch && !cloudUnavailableOrTrial &&
                item->file.qualityLevel < (int) targetQuality) {
                continue;
            }
            HijackMatch out;
            out.fileId = item->file.id;
            out.songId = songId;
            out.path = item->file.path;
            out.format = item->file.format;
            out.qualityLabel = formatQualityLabel(item->file.qualityLevel);
            out.sourceKind = item->file.sourceKind;
            out.bindSource = item->binding ? item->binding->bindSource : LocalDatabase::BindSource::None;
            out.qualityLevel = item->file.qualityLevel;
            out.bitrateKbps = item->file.bitrateKbps;
            out.sampleRate = item->file.sampleRate;
            out.bitDepth = item->file.bitDepth;
            out.channels = item->file.channels;
            out.durationMs = item->file.durationMs;
            out.isNcm = item->file.isNcm;
            out.preferred = item->preferred();
            return out;
        }
        return std::nullopt;
    }

    std::vector<EntryPtr> availableOwnDownloads() {
        std::vector<EntryPtr> out;
        if (!byPathKey_ || ownDownloadKeys_.empty()) {
            return out;
        }
        out.reserve(ownDownloadKeys_.size());
        for (const std::string& key : ownDownloadKeys_) {
            auto found = byPathKey_->find(key);
            if (found != byPathKey_->end() && found->second && isOwnAvailable(*found->second)) {
                out.push_back(found->second);
            }
        }
        return out;
    }

    PathSnapshot snapshotByPath() {
        if (!byPathKey_) {
            byPathKey_ = std::make_shared<PathMap>();
        }
        return byPathKey_;
    }

    bool bindManual(std::int64_t fileId, const MusicSearch::Song& song) {
        if (!available() || fileId <= 0 || song.id <= 0) {
            return false;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return false;
        }
        const std::string pathKey = keyIt->second;
        auto pathIt = byPathKey_->find(pathKey);
        if (pathIt == byPathKey_->end() || !pathIt->second) {
            return false;
        }

        const IndexedFile& prev = *pathIt->second;
        std::int64_t oldSongId = prev.songId();
        bool keepPreferred = prev.binding && prev.binding->songId == song.id && prev.binding->preferred;
        std::int64_t ts = LocalDatabase::nowMs();
        bool detailComplete = !song.name.empty() && !song.cover.empty() && !song.artistIds.empty() &&
                song.artistIds.front() > 0 && song.albumId > 0;

        std::optional<LocalDatabase::CloudTrackRecord> existingDetailed;
        auto songIt = bySongId_.find(song.id);
        if (songIt != bySongId_.end()) {
            for (const EntryPtr& candidate : songIt->second) {
                if (candidate && candidate->cloud && candidate->cloud->songId == song.id &&
                    candidate->cloud->detailSynced) {
                    existingDetailed = candidate->cloud;
                    break;
                }
            }
        }

        LocalDatabase::CloudTrackRecord dbCloud = LocalDatabase::CloudTrackRecord::fromSong(song, detailComplete, ts);
        if (existingDetailed) {
            mergeCloudTrackRecord(dbCloud, *existingDetailed);
            dbCloud.detailSynced = true;
        }

        auto updated = std::make_shared<IndexedFile>(prev);
        LocalDatabase::BindingRecord binding;
        binding.fileId = fileId;
        binding.songId = song.id;
        binding.bindSource = LocalDatabase::BindSource::Manual;
        binding.confidence = 100;
        binding.locked = true;
        binding.preferred = keepPreferred;
        binding.boundAt = ts;
        updated->binding = binding;
        updated->cloud = dbCloud;

        EntryPtr updatedPtr = updated;
        removeFromSongMap(bySongId_, oldSongId, fileId);
        removeFromSongMap(bySongId_, song.id, fileId);
        mutableByPathKey()[pathKey] = updatedPtr;

        std::vector<EntryPtr>& targetList = bySongId_[song.id];
        targetList.push_back(updatedPtr);
        std::sort(targetList.begin(), targetList.end(), betterEntryPtr);

        if (needsCloudDetailSync(updatedPtr->cloud)) {
            syncedAttemptedInSession_.erase(song.id);
        }
        revision_++;
        if (!cloudSyncActive_) {
            cloudSyncPending_ = countPendingCloudSync();
        }

        flushPendingMissing();
        std::uint64_t seq = ++seqState_.mutationSeq;
        enqueue([fileId, dbCloud = std::move(dbCloud), ts, seq](LocalDatabase::Db& db) {
            if (!db.isOpen()) {
                reportMutationFailure(seq, "没能保存绑定", db.lastError().empty() ? "本地数据库未打开" : db.lastError());
                return;
            }
            if (!db.bindFileManual(fileId, dbCloud, ts)) {
                reportMutationFailure(seq, "没能保存绑定", db.lastError());
                return;
            }
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            if (std::optional<LocalDatabase::LoadedEntry> loaded = db.loadByFileId(fileId)) {
                std::vector<LocalDatabase::LoadedEntry> one;
                one.push_back(std::move(*loaded));
                applyLoadedEntriesToWorker(workerState_, std::move(one));
            }
            publishWorkerState(workerState_, 0, false);
        });
        return true;
    }

    bool unbind(std::int64_t fileId) {
        if (!available() || fileId <= 0) {
            return false;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return false;
        }
        const std::string pathKey = keyIt->second;
        auto pathIt = byPathKey_->find(pathKey);
        if (pathIt == byPathKey_->end() || !pathIt->second) {
            return false;
        }

        const IndexedFile& prev = *pathIt->second;
        std::int64_t oldSongId = prev.songId();
        std::int64_t ts = LocalDatabase::nowMs();

        auto updated = std::make_shared<IndexedFile>(prev);
        LocalDatabase::BindingRecord binding;
        binding.fileId = fileId;
        binding.songId = 0;
        binding.bindSource = LocalDatabase::BindSource::Manual;
        binding.confidence = 0;
        binding.locked = true;
        binding.preferred = false;
        binding.boundAt = ts;
        updated->binding = binding;
        updated->cloud.reset();

        EntryPtr updatedPtr = updated;
        removeFromSongMap(bySongId_, oldSongId, fileId);
        mutableByPathKey()[pathKey] = updatedPtr;

        revision_++;
        if (!cloudSyncActive_) {
            cloudSyncPending_ = countPendingCloudSync();
        }

        flushPendingMissing();
        std::uint64_t seq = ++seqState_.mutationSeq;
        enqueue([fileId, ts, seq](LocalDatabase::Db& db) {
            if (!db.isOpen()) {
                reportMutationFailure(seq, "没能解除绑定",
                                      db.lastError().empty() ? "本地数据库未打开" : db.lastError());
                return;
            }
            if (!db.unbindFile(fileId, ts)) {
                reportMutationFailure(seq, "没能解除绑定", db.lastError());
                return;
            }
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            if (std::optional<LocalDatabase::LoadedEntry> loaded = db.loadByFileId(fileId)) {
                std::vector<LocalDatabase::LoadedEntry> one;
                one.push_back(std::move(*loaded));
                applyLoadedEntriesToWorker(workerState_, std::move(one));
            }
            publishWorkerState(workerState_, 0, false);
        });
        return true;
    }

    bool setPreferred(std::int64_t fileId) {
        if (!available() || fileId <= 0) {
            return false;
        }
        auto keyIt = pathKeyByFileId_.find(fileId);
        if (keyIt == pathKeyByFileId_.end()) {
            return false;
        }
        auto pathIt = byPathKey_->find(keyIt->second);
        if (pathIt == byPathKey_->end() || !pathIt->second || !pathIt->second->bound()) {
            return false;
        }

        std::int64_t songId = pathIt->second->songId();
        auto songIt = bySongId_.find(songId);
        if (songIt == bySongId_.end()) {
            return false;
        }
        PathMap& map = mutableByPathKey();
        for (EntryPtr& item : songIt->second) {
            if (!item || !item->binding) {
                continue;
            }
            bool isPref = (item->file.id == fileId);
            if (item->binding->preferred == isPref) {
                continue;
            }
            auto updated = std::make_shared<IndexedFile>(*item);
            updated->binding->preferred = isPref;
            EntryPtr updatedPtr = updated;
            std::string key = keyOf(updatedPtr->file);
            map[key] = updatedPtr;
            item = updatedPtr;
        }
        std::sort(songIt->second.begin(), songIt->second.end(), betterEntryPtr);
        revision_++;

        flushPendingMissing();
        std::uint64_t seq = ++seqState_.mutationSeq;
        enqueue([fileId, songId, seq](LocalDatabase::Db& db) {
            if (!db.isOpen()) {
                reportMutationFailure(seq, "没能设为首选文件",
                                      db.lastError().empty() ? "本地数据库未打开" : db.lastError());
                return;
            }
            if (!db.setPreferredBinding(fileId)) {
                reportMutationFailure(seq, "没能设为首选文件", db.lastError());
                return;
            }
            workerAppliedMutationSeq_ = std::max(workerAppliedMutationSeq_, seq);
            std::vector<LocalDatabase::LoadedEntry> loaded = db.loadBySongIds({songId});
            applyLoadedEntriesToWorker(workerState_, std::move(loaded));
            publishWorkerState(workerState_, 0, false);
        });
        return true;
    }

    void syncCloudDetails(bool force) {
        if (failed_) {
            return;
        }
        if (!ready_ || !MusicApi::ready() || cloudSyncActive_) {
            if (force) {
                cloudSyncPendingForce_ = true;
            }
            return;
        }
        if (!force && !MusicApi::hasSession()) {
            return;
        }
        if (!force && cloudSyncFailures_ > 0 && cloudSyncRetryAt_ != std::chrono::steady_clock::time_point{} &&
            std::chrono::steady_clock::now() < cloudSyncRetryAt_) {
            return;
        }

        cloudSyncPendingForce_ = false;
        if (force) {
            syncedAttemptedInSession_.clear();
            cloudSyncFailures_ = 0;
            cloudSyncRetryAt_ = {};
        }

        bool resumingAfterFailure = !force && cloudSyncFailures_ > 0;
        std::vector<std::int64_t> queue;
        for (const auto& [songId, list] : bySongId_) {
            if (songId <= 0 || syncedAttemptedInSession_.find(songId) != syncedAttemptedInSession_.end()) {
                continue;
            }
            bool complete = false;
            for (const EntryPtr& item : list) {
                if (item && !needsCloudDetailSync(item->cloud)) {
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
            cloudSyncFailures_ = 0;
            cloudSyncRetryAt_ = {};
            return;
        }

        cloudSyncQueue_ = std::move(queue);
        cloudSyncCursor_ = 0;
        if (!resumingAfterFailure) {
            cloudSyncSynced_ = 0;
            cloudSyncBatches_ = 0;
            cloudSyncTotal_ = (int) cloudSyncQueue_.size();
        } else {
            cloudSyncTotal_ = cloudSyncSynced_ + (int) cloudSyncQueue_.size();
        }
        cloudSyncPending_ = (int) cloudSyncQueue_.size();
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

    void commitScan(ScanCommit commit) {
        if (!available()) {
            return;
        }
        flushPendingMissing();
        std::uint64_t seq = ++seqState_.commitSeq;
        if (commit.forceCloudSync) {
            seqState_.pendingForceCloudSyncSeq = seq;
        }
        enqueue([commit = std::move(commit), seq](LocalDatabase::Db& db) mutable {
            bool changed = false;
            std::vector<std::int64_t> affectedFileIds;
            std::vector<std::int64_t> affectedSongIds;
            if (db.isOpen() &&
                (!commit.files.empty() || !commit.clouds.empty() || !commit.bindings.empty() ||
                 commit.reconcileMissing)) {
                std::unordered_map<std::string, std::int64_t> upsertedIds;
                bool fileBatchOk = true;
                if (!commit.files.empty()) {
                    if (!db.upsertFilesBatch(commit.files)) {
                        fileBatchOk = false;
                    } else {
                        changed = true;
                        upsertedIds.reserve(commit.files.size());
                        affectedFileIds.reserve(commit.files.size() + commit.bindings.size());
                        for (const LocalDatabase::FileRecord& file : commit.files) {
                            if (file.id > 0) {
                                affectedFileIds.push_back(file.id);
                                if (!file.pathKey.empty()) {
                                    upsertedIds[file.pathKey] = file.id;
                                }
                            }
                        }
                    }
                }

                if (fileBatchOk) {
                    const PathMap& existingByPath = workerState_.byPathKey;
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
                            if (exIt != existingByPath.end() && exIt->second) {
                                if (fileId <= 0) {
                                    fileId = exIt->second->file.id;
                                }
                                if (exIt->second->binding) {
                                    if (exIt->second->binding->locked &&
                                        pb.binding.bindSource != LocalDatabase::BindSource::Manual) {
                                        continue;
                                    }
                                    if (!pb.binding.preferred && exIt->second->binding->preferred && pb.binding.songId > 0) {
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
                            affectedSongIds.reserve(commit.clouds.size());
                            for (const LocalDatabase::CloudTrackRecord& c : commit.clouds) {
                                if (c.songId > 0) {
                                    affectedSongIds.push_back(c.songId);
                                }
                            }
                        }
                    }
                    if (!bindingsToWrite.empty()) {
                        if (db.upsertBindingsBatch(bindingsToWrite)) {
                            changed = true;
                            for (const LocalDatabase::BindingRecord& b : bindingsToWrite) {
                                if (b.fileId > 0) {
                                    affectedFileIds.push_back(b.fileId);
                                }
                            }
                        }
                    }

                    if (commit.reconcileMissing) {
                        std::vector<std::int64_t> missingIds;
                        for (const auto& [key, entry] : existingByPath) {
                            if (!entry || !entry->file.available) {
                                continue;
                            }
                            if (commit.presentPathKeys.find(key) != commit.presentPathKeys.end()) {
                                continue;
                            }
                            std::error_code ec;
                            if (!std::filesystem::exists(Text::toPath(entry->file.path), ec)) {
                                missingIds.push_back(entry->file.id);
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
                                    affectedFileIds.insert(affectedFileIds.end(), missingIds.begin(), missingIds.end());
                                }
                            }
                        }
                    }
                }
            }

            if (changed && db.isOpen()) {
                workerAppliedCommitSeq_ = std::max(workerAppliedCommitSeq_, seq);
                publishIncrementalRefresh(db, affectedFileIds, affectedSongIds);
            } else {
                completeCommitWithoutSnapshot(seq);
            }
        });
    }

    void markPathMissing(std::string_view utf8Path) {
        std::string key = LocalDatabase::normalizePathKey(utf8Path);
        if (key.empty() || !byPathKey_) {
            return;
        }
        auto pathIt = byPathKey_->find(key);
        if (pathIt == byPathKey_->end() || !pathIt->second || !pathIt->second->file.available) {
            return;
        }
        auto updated = std::make_shared<IndexedFile>(*pathIt->second);
        updated->file.available = false;
        EntryPtr updatedPtr = updated;
        mutableByPathKey()[key] = updatedPtr;
        ownDownloadKeys_.erase(key);

        std::int64_t songId = updatedPtr->songId();
        if (songId > 0) {
            auto songIt = bySongId_.find(songId);
            if (songIt != bySongId_.end()) {
                for (EntryPtr& item : songIt->second) {
                    if (item && item->file.id == updatedPtr->file.id) {
                        item = updatedPtr;
                    }
                }
                std::sort(songIt->second.begin(), songIt->second.end(), betterEntryPtr);
            }
        }
        revision_++;
        stagedMissingSeq_ = ++seqState_.mutationSeq;
        if (stagedMissingKeySet_.insert(key).second) {
            stagedMissingKeys_.push_back(std::move(key));
        }
    }

    void markPathsMissing(const std::vector<std::string>& utf8Paths) {
        for (const std::string& path : utf8Paths) {
            markPathMissing(path);
        }
        flushPendingMissing();
    }
}
