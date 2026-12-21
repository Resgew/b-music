#pragma once

#include "app/music/LocalDatabase.h"
#include "app/player/Player.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace LocalIndex {

    struct IndexedFile {
        LocalDatabase::FileRecord file;
        std::optional<LocalDatabase::BindingRecord> binding;
        std::optional<LocalDatabase::CloudTrackRecord> cloud;

        std::int64_t songId() const { return binding && binding->songId > 0 ? binding->songId : 0; }
        bool bound() const { return songId() > 0; }
        bool locked() const { return binding && binding->locked; }
        bool manuallyUnbound() const { return binding && binding->locked && binding->songId <= 0; }
        bool preferred() const { return binding && binding->preferred && binding->songId > 0; }
    };

    using EntryPtr = std::shared_ptr<const IndexedFile>;
    using PathMap = std::unordered_map<std::string, EntryPtr>;
    using PathSnapshot = std::shared_ptr<const PathMap>;

    struct SnapshotSeqState {
        std::uint64_t mutationSeq = 0;
        std::uint64_t commitSeq = 0;
        std::uint64_t appliedCommitSeq = 0;
        std::uint64_t pendingForceCloudSyncSeq = 0;
        bool droppedSnapshot = false;

        bool onSnapshot(std::uint64_t snapAppliedMutationSeq, std::uint64_t snapAppliedCommitSeq) {
            if (snapAppliedMutationSeq >= mutationSeq) {
                if (snapAppliedCommitSeq > appliedCommitSeq) {
                    appliedCommitSeq = snapAppliedCommitSeq;
                }
                droppedSnapshot = false;
                return true;
            }
            droppedSnapshot = true;
            return false;
        }

        void onNoSnapshot(std::uint64_t doneMutationSeq, std::uint64_t doneCommitSeq) {
            if (droppedSnapshot && doneMutationSeq >= mutationSeq) {
                droppedSnapshot = false;
            }
            if (!droppedSnapshot && doneCommitSeq > appliedCommitSeq) {
                appliedCommitSeq = doneCommitSeq;
            }
        }

        bool consumePendingForceCloudSync() {
            if (pendingForceCloudSyncSeq > 0 && appliedCommitSeq >= pendingForceCloudSyncSeq) {
                pendingForceCloudSyncSeq = 0;
                return true;
            }
            return false;
        }

        void reset() {
            mutationSeq = 0;
            commitSeq = 0;
            appliedCommitSeq = 0;
            pendingForceCloudSyncSeq = 0;
            droppedSnapshot = false;
        }
    };

    enum class HijackPolicy {
        Always = 0,
        QualityMatch = 1,
        FallbackOnly = 2,
        Off = 3,
    };

    struct HijackMatch {
        std::int64_t fileId = 0;
        std::int64_t songId = 0;
        std::string path;
        std::string format;
        std::string qualityLabel;
        LocalDatabase::SourceKind sourceKind = LocalDatabase::SourceKind::PlainLocal;
        LocalDatabase::BindSource bindSource = LocalDatabase::BindSource::None;
        int qualityLevel = 0;
        int bitrateKbps = 0;
        int sampleRate = 0;
        int bitDepth = 0;
        int channels = 0;
        std::int64_t durationMs = 0;
        bool isNcm = false;
        bool preferred = false;
    };

    struct CloudSyncStats {
        bool syncing = false;
        int pendingSongs = 0;
        int totalSongs = 0;
        int syncedSongs = 0;
        int batchesCompleted = 0;
        std::string lastError;
    };

    struct PendingBinding {
        std::string pathKey;
        LocalDatabase::BindingRecord binding;
    };

    struct ScanCommit {
        std::vector<LocalDatabase::FileRecord> files;
        std::vector<LocalDatabase::CloudTrackRecord> clouds;
        std::vector<PendingBinding> bindings;
        std::unordered_set<std::string> presentPathKeys;
        bool reconcileMissing = false;
        bool forceCloudSync = false;
    };

    std::filesystem::path defaultDatabasePath();

    void start();
    void start(const std::filesystem::path& dbPath, bool syncDownloads = true);
    void poll();
    void stop();

    bool ready();
    bool available();
    std::string lastError();
    int revision();
    std::int64_t lastLoadMs();

    std::string formatQualityLabel(int qualityLevel);
    bool hasLocal(std::int64_t songId);
    std::string bestPath(std::int64_t songId);
    bool containsPath(std::string_view utf8Path);
    bool containsPathKey(const std::string& pathKey);
    std::optional<IndexedFile> findByPath(std::string_view utf8Path);
    EntryPtr findByPathKey(const std::string& pathKey);
    std::vector<IndexedFile> findBySongId(std::int64_t songId);
    bool canHijackDirectly(std::int64_t songId, Player::Quality targetQuality, HijackPolicy policy,
                           const std::unordered_set<std::string>* excludedPathKeys = nullptr);
    std::optional<HijackMatch> resolveForPlayback(std::int64_t songId, Player::Quality targetQuality,
                                                  HijackPolicy policy, bool cloudUnavailableOrTrial = false,
                                                  const std::unordered_set<std::string>* excludedPathKeys = nullptr);
    std::vector<EntryPtr> availableOwnDownloads();
    PathSnapshot snapshotByPath();

    bool bindManual(std::int64_t fileId, const MusicSearch::Song& song);
    bool unbind(std::int64_t fileId);
    bool setPreferred(std::int64_t fileId);
    void syncCloudDetails(bool force = false);
    CloudSyncStats cloudSyncStats();

    void commitScan(ScanCommit commit);
    void markPathMissing(std::string_view utf8Path);
    void markPathsMissing(const std::vector<std::string>& utf8Paths);
}
