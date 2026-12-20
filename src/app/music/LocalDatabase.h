#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace LocalDatabase {

    inline constexpr int SCHEMA_VERSION = 1;

    enum class SourceKind : int {
        PlainLocal = 0,
        OfficialDb = 1,
        Ncm163Key = 2,
        OwnDownload = 3,
    };

    enum class BindSource : int {
        None = 0,
        OfficialDb = 1,
        Ncm163Key = 2,
        OwnDownload = 3,
        Manual = 4,
    };

    struct FileRecord {
        std::int64_t id = 0;
        std::string pathKey;
        std::string path;
        std::string parentDir;
        std::int64_t fileSize = 0;
        std::int64_t mtimeNs = 0;
        std::string ext;
        SourceKind sourceKind = SourceKind::PlainLocal;
        bool isNcm = false;
        std::int64_t embeddedSongId = 0;
        std::int64_t officialSongId = 0;
        std::string officialMd5;
        std::string format;
        int bitrateKbps = 0;
        int sampleRate = 0;
        int bitDepth = 0;
        int channels = 0;
        std::int64_t durationMs = 0;
        int qualityLevel = 0;
        std::string tagTitle;
        std::string tagArtists;
        std::string tagAlbum;
        bool available = true;
        bool probed = false;
        std::int64_t updatedAt = 0;
    };

    struct CloudTrackRecord {
        std::int64_t songId = 0;
        std::string name;
        std::string artists;
        std::vector<std::int64_t> artistIds;
        std::vector<std::string> artistNames;
        std::string translation;
        std::string album;
        std::int64_t albumId = 0;
        std::int64_t mvId = 0;
        std::string cover;
        std::int64_t durationMs = 0;
        bool vip = false;
        bool detailSynced = false;
        std::int64_t syncedAt = 0;

        static CloudTrackRecord fromSong(const MusicSearch::Song& song, bool detailSynced, std::int64_t syncedAt);
        MusicSearch::Song toSong() const;
    };

    struct BindingRecord {
        std::int64_t fileId = 0;
        std::int64_t songId = 0;
        BindSource bindSource = BindSource::None;
        int confidence = 100;
        bool locked = false;
        bool preferred = false;
        std::int64_t boundAt = 0;
    };

    struct LoadedEntry {
        FileRecord file;
        std::optional<BindingRecord> binding;
        std::optional<CloudTrackRecord> cloud;
    };

    std::string normalizePathKey(const std::filesystem::path& path);
    std::string normalizePathKey(std::string_view utf8Path);
    inline std::string normalizePathKey(const std::string& utf8Path) {
        return normalizePathKey(std::string_view(utf8Path));
    }
    inline std::string normalizePathKey(const char* utf8Path) {
        return normalizePathKey(std::string_view(utf8Path != nullptr ? utf8Path : ""));
    }
    std::int64_t nowMs();
    std::int64_t fileMtimeNs(const std::filesystem::path& path);

    class Statement {
    public:
        enum class Step { Row, Done, Error };

        Statement() = default;
        Statement(sqlite3* db, sqlite3_stmt* stmt);
        Statement(const Statement&) = delete;
        Statement& operator=(const Statement&) = delete;
        Statement(Statement&& other) noexcept;
        Statement& operator=(Statement&& other) noexcept;
        ~Statement();

        bool valid() const;
        bool bindInt(int index, int value);
        bool bindInt64(int index, std::int64_t value);
        bool bindText(int index, std::string_view value);
        Step step();
        bool reset();

        int colInt(int col) const;
        std::int64_t colInt64(int col) const;
        std::string colText(int col) const;
        bool colIsNull(int col) const;

        int lastRc() const;
        void finalize();

    private:
        sqlite3* db_ = nullptr;
        sqlite3_stmt* stmt_ = nullptr;
        int lastRc_ = 0;
    };

    class Db;

    class Transaction {
    public:
        explicit Transaction(Db& db);
        Transaction(const Transaction&) = delete;
        Transaction& operator=(const Transaction&) = delete;
        ~Transaction();

        bool active() const;
        bool commit();
        void rollback();

    private:
        Db& db_;
        bool active_ = false;
    };

    class Db {
    public:
        Db() = default;
        Db(const Db&) = delete;
        Db& operator=(const Db&) = delete;
        Db(Db&& other) noexcept;
        Db& operator=(Db&& other) noexcept;
        ~Db();

        bool open(const std::filesystem::path& dbPath);
        void close();
        bool isOpen() const;
        const std::string& lastError() const;

        bool exec(std::string_view sql);
        Statement prepare(std::string_view sql);

        std::optional<std::string> getMeta(std::string_view key);
        bool setMeta(std::string_view key, std::string_view value);

        bool upsertFilesBatch(std::vector<FileRecord>& records);

        bool upsertCloudTrack(const CloudTrackRecord& track);
        bool upsertCloudTracksBatch(const std::vector<CloudTrackRecord>& tracks);

        bool upsertBinding(const BindingRecord& binding);
        bool upsertBindingsBatch(const std::vector<BindingRecord>& bindings);
        bool bindFileManual(std::int64_t fileId, const CloudTrackRecord& cloud, std::int64_t boundAt = 0);
        bool unbindFile(std::int64_t fileId, std::int64_t boundAt = 0);
        bool setPreferredBinding(std::int64_t fileId);

        bool markFileAvailable(std::int64_t fileId, bool available);
        bool markPathAvailable(std::string_view pathKey, bool available);
        bool markPathsAvailable(const std::vector<std::string>& pathKeys, bool available);

        std::vector<LoadedEntry> loadAll();
        std::optional<LoadedEntry> loadByFileId(std::int64_t fileId);
        std::vector<LoadedEntry> loadByFileIds(const std::vector<std::int64_t>& fileIds);
        std::vector<LoadedEntry> loadBySongIds(const std::vector<std::int64_t>& songIds);

    private:
        bool migrate();
        void setErrorFromDb();

        sqlite3* db_ = nullptr;
        std::string lastError_;
    };
}
