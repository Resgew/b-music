#pragma once

#include "app/music/LocalDatabase.h"
#include "app/player/Player.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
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
    void start(const std::filesystem::path& dbPath);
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
    std::optional<IndexedFile> findById(std::int64_t fileId);
    std::optional<IndexedFile> findByPath(std::string_view utf8Path);
    const IndexedFile* findByPathKey(const std::string& pathKey);
    std::vector<IndexedFile> findBySongId(std::int64_t songId);
    bool canHijackDirectly(std::int64_t songId, Player::Quality targetQuality, HijackPolicy policy);
    std::optional<HijackMatch> resolveForPlayback(std::int64_t songId, Player::Quality targetQuality,
                                                  HijackPolicy policy, bool cloudUnavailableOrTrial = false);
    std::vector<IndexedFile> allFiles();
    std::unordered_map<std::string, IndexedFile> snapshotByPath();
    size_t fileCount();
    size_t boundSongCount();

    bool bindManual(std::int64_t fileId, const MusicSearch::Song& song);
    bool unbind(std::int64_t fileId);
    bool setPreferred(std::int64_t fileId);
    void syncCloudDetails(bool force = false);
    CloudSyncStats cloudSyncStats();

    void upsertBatch(std::vector<LocalDatabase::FileRecord> files,
                     std::vector<LocalDatabase::CloudTrackRecord> clouds,
                     std::vector<LocalDatabase::BindingRecord> bindings);
    void commitScan(ScanCommit commit);
    void markPathMissing(std::string_view utf8Path);
}
