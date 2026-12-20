#include "app/music/LocalDatabase.h"
#include "app/system/Text.h"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <charconv>
#include <chrono>
#include <system_error>
#include <utility>

namespace LocalDatabase {

    namespace {
        constexpr const char* SCHEMA_SQL = R"SQL(
CREATE TABLE IF NOT EXISTS meta (
    key   TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS local_files (
    id                INTEGER PRIMARY KEY AUTOINCREMENT,
    path_key          TEXT NOT NULL UNIQUE,
    path              TEXT NOT NULL,
    parent_dir        TEXT NOT NULL,
    file_size         INTEGER NOT NULL DEFAULT 0,
    mtime_ns          INTEGER NOT NULL DEFAULT 0,
    ext               TEXT NOT NULL,
    source_kind       INTEGER NOT NULL DEFAULT 0,
    is_ncm            INTEGER NOT NULL DEFAULT 0,
    embedded_song_id  INTEGER NOT NULL DEFAULT 0,
    official_song_id  INTEGER NOT NULL DEFAULT 0,
    official_md5      TEXT NOT NULL DEFAULT '',
    format            TEXT NOT NULL DEFAULT '',
    bitrate_kbps      INTEGER NOT NULL DEFAULT 0,
    sample_rate       INTEGER NOT NULL DEFAULT 0,
    bit_depth         INTEGER NOT NULL DEFAULT 0,
    channels          INTEGER NOT NULL DEFAULT 0,
    duration_ms       INTEGER NOT NULL DEFAULT 0,
    quality_level     INTEGER NOT NULL DEFAULT 0,
    tag_title         TEXT NOT NULL DEFAULT '',
    tag_artists       TEXT NOT NULL DEFAULT '',
    tag_album         TEXT NOT NULL DEFAULT '',
    available         INTEGER NOT NULL DEFAULT 1,
    probed            INTEGER NOT NULL DEFAULT 0,
    updated_at        INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS cloud_tracks (
    song_id           INTEGER PRIMARY KEY,
    name              TEXT NOT NULL DEFAULT '',
    artists           TEXT NOT NULL DEFAULT '',
    artist_ids_json   TEXT NOT NULL DEFAULT '[]',
    artist_names_json TEXT NOT NULL DEFAULT '[]',
    translation       TEXT NOT NULL DEFAULT '',
    album             TEXT NOT NULL DEFAULT '',
    album_id          INTEGER NOT NULL DEFAULT 0,
    mv_id             INTEGER NOT NULL DEFAULT 0,
    cover             TEXT NOT NULL DEFAULT '',
    duration_ms       INTEGER NOT NULL DEFAULT 0,
    vip               INTEGER NOT NULL DEFAULT 0,
    detail_synced     INTEGER NOT NULL DEFAULT 0,
    synced_at         INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS track_bindings (
    file_id           INTEGER PRIMARY KEY REFERENCES local_files(id) ON DELETE CASCADE,
    song_id           INTEGER NOT NULL,
    bind_source       INTEGER NOT NULL,
    confidence        INTEGER NOT NULL DEFAULT 100,
    locked            INTEGER NOT NULL DEFAULT 0,
    preferred         INTEGER NOT NULL DEFAULT 0,
    bound_at          INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_local_files_available ON local_files(available);
CREATE INDEX IF NOT EXISTS idx_local_files_source    ON local_files(source_kind);
CREATE INDEX IF NOT EXISTS idx_bindings_song_id      ON track_bindings(song_id);
CREATE INDEX IF NOT EXISTS idx_cloud_tracks_synced   ON cloud_tracks(detail_synced);
)SQL";

        constexpr const char* UPSERT_FILE_SQL = R"SQL(
INSERT INTO local_files(
    path_key, path, parent_dir, file_size, mtime_ns, ext, source_kind, is_ncm,
    embedded_song_id, official_song_id, official_md5, format, bitrate_kbps,
    sample_rate, bit_depth, channels, duration_ms, quality_level,
    tag_title, tag_artists, tag_album, available, probed, updated_at
) VALUES (
    ?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8,
    ?9, ?10, ?11, ?12, ?13,
    ?14, ?15, ?16, ?17, ?18,
    ?19, ?20, ?21, ?22, ?23, ?24
)
ON CONFLICT(path_key) DO UPDATE SET
    path = excluded.path,
    parent_dir = excluded.parent_dir,
    file_size = excluded.file_size,
    mtime_ns = excluded.mtime_ns,
    ext = excluded.ext,
    source_kind = excluded.source_kind,
    is_ncm = excluded.is_ncm,
    embedded_song_id = excluded.embedded_song_id,
    official_song_id = excluded.official_song_id,
    official_md5 = excluded.official_md5,
    format = excluded.format,
    bitrate_kbps = excluded.bitrate_kbps,
    sample_rate = excluded.sample_rate,
    bit_depth = excluded.bit_depth,
    channels = excluded.channels,
    duration_ms = excluded.duration_ms,
    quality_level = excluded.quality_level,
    tag_title = excluded.tag_title,
    tag_artists = excluded.tag_artists,
    tag_album = excluded.tag_album,
    available = excluded.available,
    probed = excluded.probed,
    updated_at = excluded.updated_at
RETURNING id;
)SQL";

        constexpr const char* SELECT_LOADED_PREFIX = R"SQL(
SELECT
    f.id, f.path_key, f.path, f.parent_dir, f.file_size, f.mtime_ns, f.ext,
    f.source_kind, f.is_ncm, f.embedded_song_id, f.official_song_id, f.official_md5,
    f.format, f.bitrate_kbps, f.sample_rate, f.bit_depth, f.channels, f.duration_ms,
    f.quality_level, f.tag_title, f.tag_artists, f.tag_album, f.available, f.probed,
    f.updated_at,
    b.file_id, b.song_id, b.bind_source, b.confidence, b.locked, b.preferred, b.bound_at,
    c.song_id, c.name, c.artists, c.artist_ids_json, c.artist_names_json,
    c.translation, c.album, c.album_id, c.mv_id, c.cover, c.duration_ms, c.vip,
    c.detail_synced, c.synced_at
FROM local_files f
LEFT JOIN track_bindings b ON b.file_id = f.id
LEFT JOIN cloud_tracks c ON c.song_id = b.song_id
)SQL";

        constexpr size_t IN_QUERY_BATCH_SIZE = 400;

        constexpr const char* UPSERT_CLOUD_SQL = R"SQL(
INSERT INTO cloud_tracks(
    song_id, name, artists, artist_ids_json, artist_names_json,
    translation, album, album_id, mv_id, cover, duration_ms, vip, detail_synced, synced_at
) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14)
ON CONFLICT(song_id) DO UPDATE SET
    name = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.name WHEN excluded.name = '' THEN cloud_tracks.name ELSE excluded.name END,
    artists = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.artists WHEN excluded.artists = '' THEN cloud_tracks.artists ELSE excluded.artists END,
    artist_ids_json = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.artist_ids_json WHEN excluded.artist_ids_json = '[]' OR excluded.artist_ids_json = '' THEN cloud_tracks.artist_ids_json ELSE excluded.artist_ids_json END,
    artist_names_json = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.artist_names_json WHEN excluded.artist_names_json = '[]' OR excluded.artist_names_json = '' THEN cloud_tracks.artist_names_json ELSE excluded.artist_names_json END,
    translation = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.translation WHEN excluded.translation = '' THEN cloud_tracks.translation ELSE excluded.translation END,
    album = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.album WHEN excluded.album = '' THEN cloud_tracks.album ELSE excluded.album END,
    album_id = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.album_id WHEN excluded.album_id <= 0 THEN cloud_tracks.album_id ELSE excluded.album_id END,
    mv_id = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.mv_id WHEN excluded.mv_id <= 0 THEN cloud_tracks.mv_id ELSE excluded.mv_id END,
    cover = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.cover WHEN excluded.cover = '' THEN cloud_tracks.cover ELSE excluded.cover END,
    duration_ms = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.duration_ms WHEN excluded.duration_ms <= 0 THEN cloud_tracks.duration_ms ELSE excluded.duration_ms END,
    vip = CASE WHEN excluded.detail_synced = 1 THEN excluded.vip WHEN cloud_tracks.detail_synced = 1 THEN cloud_tracks.vip ELSE MAX(cloud_tracks.vip, excluded.vip) END,
    detail_synced = MAX(cloud_tracks.detail_synced, excluded.detail_synced),
    synced_at = CASE WHEN cloud_tracks.detail_synced = 1 AND excluded.detail_synced = 0 THEN cloud_tracks.synced_at ELSE excluded.synced_at END;
)SQL";

        constexpr const char* UPSERT_BINDING_SQL = R"SQL(
INSERT INTO track_bindings(
    file_id, song_id, bind_source, confidence, locked, preferred, bound_at
) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7)
ON CONFLICT(file_id) DO UPDATE SET
    song_id = excluded.song_id,
    bind_source = excluded.bind_source,
    confidence = excluded.confidence,
    locked = excluded.locked,
    preferred = excluded.preferred,
    bound_at = excluded.bound_at
WHERE track_bindings.locked = 0 OR excluded.bind_source = ?8;
)SQL";

        std::string dumpInt64Array(const std::vector<std::int64_t>& values) {
            nlohmann::json arr = nlohmann::json::array();
            for (std::int64_t v : values) {
                arr.push_back(v);
            }
            return arr.dump();
        }

        std::string dumpStringArray(const std::vector<std::string>& values) {
            nlohmann::json arr = nlohmann::json::array();
            for (const std::string& v : values) {
                arr.push_back(v);
            }
            return arr.dump();
        }

        std::vector<std::int64_t> parseInt64Array(const std::string& json) {
            std::vector<std::int64_t> out;
            nlohmann::json doc = nlohmann::json::parse(json, nullptr, false);
            if (!doc.is_array()) {
                return out;
            }
            out.reserve(doc.size());
            for (const nlohmann::json& item : doc) {
                out.push_back(item.is_number_integer() ? item.get<std::int64_t>() : 0);
            }
            return out;
        }

        std::vector<std::string> parseStringArray(const std::string& json) {
            std::vector<std::string> out;
            nlohmann::json doc = nlohmann::json::parse(json, nullptr, false);
            if (!doc.is_array()) {
                return out;
            }
            out.reserve(doc.size());
            for (const nlohmann::json& item : doc) {
                out.push_back(item.is_string() ? item.get<std::string>() : std::string());
            }
            return out;
        }

        bool bindFileRecord(Statement& stmt, const FileRecord& record, std::int64_t fallbackTime) {
            std::string pathKey = record.pathKey.empty() ? normalizePathKey(record.path) : record.pathKey;
            std::int64_t updatedAt = record.updatedAt > 0 ? record.updatedAt : fallbackTime;
            return stmt.bindText(1, pathKey) && stmt.bindText(2, record.path) &&
                    stmt.bindText(3, record.parentDir) && stmt.bindInt64(4, record.fileSize) &&
                    stmt.bindInt64(5, record.mtimeNs) && stmt.bindText(6, record.ext) &&
                    stmt.bindInt(7, (int) record.sourceKind) && stmt.bindInt(8, record.isNcm ? 1 : 0) &&
                    stmt.bindInt64(9, record.embeddedSongId) && stmt.bindInt64(10, record.officialSongId) &&
                    stmt.bindText(11, record.officialMd5) && stmt.bindText(12, record.format) &&
                    stmt.bindInt(13, record.bitrateKbps) && stmt.bindInt(14, record.sampleRate) &&
                    stmt.bindInt(15, record.bitDepth) && stmt.bindInt(16, record.channels) &&
                    stmt.bindInt64(17, record.durationMs) && stmt.bindInt(18, record.qualityLevel) &&
                    stmt.bindText(19, record.tagTitle) && stmt.bindText(20, record.tagArtists) &&
                    stmt.bindText(21, record.tagAlbum) && stmt.bindInt(22, record.available ? 1 : 0) &&
                    stmt.bindInt(23, record.probed ? 1 : 0) && stmt.bindInt64(24, updatedAt);
        }

        bool bindCloudTrack(Statement& stmt, const CloudTrackRecord& track, std::int64_t fallbackTime) {
            std::int64_t syncedAt = track.syncedAt > 0 ? track.syncedAt : fallbackTime;
            return stmt.bindInt64(1, track.songId) && stmt.bindText(2, track.name) &&
                    stmt.bindText(3, track.artists) && stmt.bindText(4, dumpInt64Array(track.artistIds)) &&
                    stmt.bindText(5, dumpStringArray(track.artistNames)) && stmt.bindText(6, track.translation) &&
                    stmt.bindText(7, track.album) && stmt.bindInt64(8, track.albumId) &&
                    stmt.bindInt64(9, track.mvId) && stmt.bindText(10, track.cover) &&
                    stmt.bindInt64(11, track.durationMs) && stmt.bindInt(12, track.vip ? 1 : 0) &&
                    stmt.bindInt(13, track.detailSynced ? 1 : 0) && stmt.bindInt64(14, syncedAt);
        }

        bool bindBinding(Statement& stmt, const BindingRecord& binding, std::int64_t fallbackTime) {
            std::int64_t boundAt = binding.boundAt > 0 ? binding.boundAt : fallbackTime;
            return stmt.bindInt64(1, binding.fileId) && stmt.bindInt64(2, binding.songId) &&
                    stmt.bindInt(3, (int) binding.bindSource) && stmt.bindInt(4, binding.confidence) &&
                    stmt.bindInt(5, binding.locked ? 1 : 0) && stmt.bindInt(6, binding.preferred ? 1 : 0) &&
                    stmt.bindInt64(7, boundAt) && stmt.bindInt(8, (int) BindSource::Manual);
        }

        LoadedEntry readLoadedEntry(const Statement& stmt) {
            LoadedEntry entry;
            entry.file.id = stmt.colInt64(0);
            entry.file.pathKey = stmt.colText(1);
            entry.file.path = stmt.colText(2);
            entry.file.parentDir = stmt.colText(3);
            entry.file.fileSize = stmt.colInt64(4);
            entry.file.mtimeNs = stmt.colInt64(5);
            entry.file.ext = stmt.colText(6);
            entry.file.sourceKind = (SourceKind) stmt.colInt(7);
            entry.file.isNcm = stmt.colInt(8) != 0;
            entry.file.embeddedSongId = stmt.colInt64(9);
            entry.file.officialSongId = stmt.colInt64(10);
            entry.file.officialMd5 = stmt.colText(11);
            entry.file.format = stmt.colText(12);
            entry.file.bitrateKbps = stmt.colInt(13);
            entry.file.sampleRate = stmt.colInt(14);
            entry.file.bitDepth = stmt.colInt(15);
            entry.file.channels = stmt.colInt(16);
            entry.file.durationMs = stmt.colInt64(17);
            entry.file.qualityLevel = stmt.colInt(18);
            entry.file.tagTitle = stmt.colText(19);
            entry.file.tagArtists = stmt.colText(20);
            entry.file.tagAlbum = stmt.colText(21);
            entry.file.available = stmt.colInt(22) != 0;
            entry.file.probed = stmt.colInt(23) != 0;
            entry.file.updatedAt = stmt.colInt64(24);

            if (!stmt.colIsNull(25)) {
                BindingRecord binding;
                binding.fileId = stmt.colInt64(25);
                binding.songId = stmt.colInt64(26);
                binding.bindSource = (BindSource) stmt.colInt(27);
                binding.confidence = stmt.colInt(28);
                binding.locked = stmt.colInt(29) != 0;
                binding.preferred = stmt.colInt(30) != 0;
                binding.boundAt = stmt.colInt64(31);
                entry.binding = std::move(binding);
            }

            if (!stmt.colIsNull(32)) {
                CloudTrackRecord cloud;
                cloud.songId = stmt.colInt64(32);
                cloud.name = stmt.colText(33);
                cloud.artists = stmt.colText(34);
                cloud.artistIds = parseInt64Array(stmt.colText(35));
                cloud.artistNames = parseStringArray(stmt.colText(36));
                cloud.artistIds.resize(cloud.artistNames.size(), 0);
                cloud.translation = stmt.colText(37);
                cloud.album = stmt.colText(38);
                cloud.albumId = stmt.colInt64(39);
                cloud.mvId = stmt.colInt64(40);
                cloud.cover = stmt.colText(41);
                cloud.durationMs = stmt.colInt64(42);
                cloud.vip = stmt.colInt(43) != 0;
                cloud.detailSynced = stmt.colInt(44) != 0;
                cloud.syncedAt = stmt.colInt64(45);
                entry.cloud = std::move(cloud);
            }

            return entry;
        }

        std::string makePlaceholders(size_t count) {
            std::string out;
            out.reserve(count * 4);
            for (size_t i = 0; i < count; i++) {
                if (i > 0) {
                    out += ',';
                }
                out += '?';
                out += std::to_string(i + 1);
            }
            return out;
        }

        bool parseSchemaVersion(std::string_view text, int& outVersion) {
            if (text.empty()) {
                return false;
            }
            int value = 0;
            const char* begin = text.data();
            const char* end = text.data() + text.size();
            auto res = std::from_chars(begin, end, value);
            if (res.ec != std::errc{} || res.ptr != end || value < 0) {
                return false;
            }
            outVersion = value;
            return true;
        }
    }

    CloudTrackRecord CloudTrackRecord::fromSong(const MusicSearch::Song& song, bool detailSynced,
                                                std::int64_t syncedAt) {
        CloudTrackRecord out;
        out.songId = song.id;
        out.name = song.name;
        out.artists = song.artists;
        out.artistIds = song.artistIds;
        out.artistNames = song.artistNames;
        out.translation = song.translation;
        out.album = song.album;
        out.albumId = song.albumId;
        out.mvId = song.mvId;
        out.cover = song.cover;
        out.durationMs = song.durationMs;
        out.vip = song.vip;
        out.detailSynced = detailSynced;
        out.syncedAt = syncedAt;
        return out;
    }

    MusicSearch::Song CloudTrackRecord::toSong() const {
        MusicSearch::Song song;
        song.id = songId;
        song.name = name;
        song.artists = artists;
        song.artistIds = artistIds;
        song.artistNames = artistNames;
        song.artistIds.resize(song.artistNames.size(), 0);
        song.translation = translation;
        song.album = album;
        song.albumId = albumId;
        song.mvId = mvId;
        song.cover = cover;
        song.durationMs = durationMs;
        song.vip = vip;
        return song;
    }

    std::string normalizePathKey(const std::filesystem::path& path) {
        if (path.empty()) {
            return {};
        }
        std::filesystem::path normalized = path.lexically_normal().make_preferred();
        std::string key = Text::fromPath(normalized);
#ifdef _WIN32
        for (char& c : key) {
            if (c >= 'A' && c <= 'Z') {
                c = (char) (c + ('a' - 'A'));
            }
        }
#endif
        return key;
    }

    std::string normalizePathKey(std::string_view utf8Path) {
        if (utf8Path.empty()) {
            return {};
        }
        return normalizePathKey(Text::toPath(utf8Path));
    }

    std::int64_t nowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                .count();
    }

    std::int64_t fileMtimeNs(const std::filesystem::path& path) {
        std::error_code ec;
        auto ft = std::filesystem::last_write_time(path, ec);
        if (ec) {
            return 0;
        }
        auto sys = std::chrono::clock_cast<std::chrono::system_clock>(ft);
        return std::chrono::duration_cast<std::chrono::nanoseconds>(sys.time_since_epoch()).count();
    }

    Statement::Statement(sqlite3* db, sqlite3_stmt* stmt) : db_(db), stmt_(stmt) {}

    Statement::Statement(Statement&& other) noexcept : db_(other.db_), stmt_(other.stmt_), lastRc_(other.lastRc_) {
        other.db_ = nullptr;
        other.stmt_ = nullptr;
        other.lastRc_ = 0;
    }

    Statement& Statement::operator=(Statement&& other) noexcept {
        if (this != &other) {
            finalize();
            db_ = other.db_;
            stmt_ = other.stmt_;
            lastRc_ = other.lastRc_;
            other.db_ = nullptr;
            other.stmt_ = nullptr;
            other.lastRc_ = 0;
        }
        return *this;
    }

    Statement::~Statement() {
        finalize();
    }

    bool Statement::valid() const {
        return stmt_ != nullptr;
    }

    bool Statement::bindInt(int index, int value) {
        if (stmt_ == nullptr) {
            return false;
        }
        lastRc_ = sqlite3_bind_int(stmt_, index, value);
        return lastRc_ == SQLITE_OK;
    }

    bool Statement::bindInt64(int index, std::int64_t value) {
        if (stmt_ == nullptr) {
            return false;
        }
        lastRc_ = sqlite3_bind_int64(stmt_, index, (sqlite3_int64) value);
        return lastRc_ == SQLITE_OK;
    }

    bool Statement::bindText(int index, std::string_view value) {
        if (stmt_ == nullptr) {
            return false;
        }
        lastRc_ = sqlite3_bind_text(stmt_, index, value.empty() ? "" : value.data(), (int) value.size(),
                                    SQLITE_TRANSIENT);
        return lastRc_ == SQLITE_OK;
    }

    Statement::Step Statement::step() {
        if (stmt_ == nullptr) {
            lastRc_ = SQLITE_MISUSE;
            return Step::Error;
        }
        lastRc_ = sqlite3_step(stmt_);
        if (lastRc_ == SQLITE_ROW) {
            return Step::Row;
        }
        if (lastRc_ == SQLITE_DONE) {
            return Step::Done;
        }
        return Step::Error;
    }

    bool Statement::reset() {
        if (stmt_ == nullptr) {
            return false;
        }
        int rc1 = sqlite3_reset(stmt_);
        int rc2 = sqlite3_clear_bindings(stmt_);
        lastRc_ = rc1 != SQLITE_OK ? rc1 : rc2;
        return lastRc_ == SQLITE_OK;
    }

    int Statement::colInt(int col) const {
        return stmt_ != nullptr ? sqlite3_column_int(stmt_, col) : 0;
    }

    std::int64_t Statement::colInt64(int col) const {
        return stmt_ != nullptr ? (std::int64_t) sqlite3_column_int64(stmt_, col) : 0;
    }

    std::string Statement::colText(int col) const {
        if (stmt_ == nullptr) {
            return {};
        }
        const unsigned char* text = sqlite3_column_text(stmt_, col);
        int bytes = sqlite3_column_bytes(stmt_, col);
        if (text == nullptr || bytes <= 0) {
            return {};
        }
        return std::string((const char*) text, (size_t) bytes);
    }

    bool Statement::colIsNull(int col) const {
        return stmt_ == nullptr || sqlite3_column_type(stmt_, col) == SQLITE_NULL;
    }

    int Statement::lastRc() const {
        return lastRc_;
    }

    void Statement::finalize() {
        if (stmt_ != nullptr) {
            sqlite3_finalize(stmt_);
            stmt_ = nullptr;
        }
        db_ = nullptr;
    }

    Transaction::Transaction(Db& db) : db_(db) {
        active_ = db_.exec("BEGIN IMMEDIATE;");
    }

    Transaction::~Transaction() {
        rollback();
    }

    bool Transaction::active() const {
        return active_;
    }

    bool Transaction::commit() {
        if (!active_) {
            return false;
        }
        if (!db_.exec("COMMIT;")) {
            return false;
        }
        active_ = false;
        return true;
    }

    void Transaction::rollback() {
        if (active_) {
            db_.exec("ROLLBACK;");
            active_ = false;
        }
    }

    Db::Db(Db&& other) noexcept : db_(other.db_), lastError_(std::move(other.lastError_)) {
        other.db_ = nullptr;
    }

    Db& Db::operator=(Db&& other) noexcept {
        if (this != &other) {
            close();
            db_ = other.db_;
            lastError_ = std::move(other.lastError_);
            other.db_ = nullptr;
        }
        return *this;
    }

    Db::~Db() {
        close();
    }

    bool Db::open(const std::filesystem::path& dbPath) {
        close();
        lastError_.clear();
        std::error_code ec;
        if (!dbPath.parent_path().empty()) {
            std::filesystem::create_directories(dbPath.parent_path(), ec);
        }
        std::string utf8 = Text::fromPath(dbPath);
        int rc = sqlite3_open_v2(utf8.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr);
        if (rc != SQLITE_OK) {
            if (db_ != nullptr) {
                setErrorFromDb();
                sqlite3_close_v2(db_);
                db_ = nullptr;
            } else {
                lastError_ = sqlite3_errstr(rc);
            }
            return false;
        }
        if (!exec("PRAGMA journal_mode = WAL;") || !exec("PRAGMA synchronous = NORMAL;") ||
            !exec("PRAGMA foreign_keys = ON;") || !exec("PRAGMA busy_timeout = 3000;")) {
            close();
            return false;
        }
        if (!migrate()) {
            close();
            return false;
        }
        return true;
    }

    void Db::close() {
        if (db_ != nullptr) {
            sqlite3_close_v2(db_);
            db_ = nullptr;
        }
    }

    bool Db::isOpen() const {
        return db_ != nullptr;
    }

    const std::string& Db::lastError() const {
        return lastError_;
    }

    bool Db::exec(std::string_view sql) {
        if (db_ == nullptr) {
            lastError_ = "database not open";
            return false;
        }
        std::string text(sql);
        char* errMsg = nullptr;
        int rc = sqlite3_exec(db_, text.c_str(), nullptr, nullptr, &errMsg);
        if (rc != SQLITE_OK) {
            if (errMsg != nullptr) {
                lastError_ = errMsg;
                sqlite3_free(errMsg);
            } else {
                setErrorFromDb();
            }
            return false;
        }
        return true;
    }

    Statement Db::prepare(std::string_view sql) {
        if (db_ == nullptr) {
            lastError_ = "database not open";
            return {};
        }
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db_, sql.data(), (int) sql.size(), &stmt, nullptr);
        if (rc != SQLITE_OK || stmt == nullptr) {
            setErrorFromDb();
            if (stmt != nullptr) {
                sqlite3_finalize(stmt);
            }
            return {};
        }
        return Statement(db_, stmt);
    }

    std::optional<std::string> Db::getMeta(std::string_view key) {
        Statement stmt = prepare("SELECT value FROM meta WHERE key = ?1;");
        if (!stmt.valid() || !stmt.bindText(1, key)) {
            return std::nullopt;
        }
        if (stmt.step() == Statement::Step::Row) {
            return stmt.colText(0);
        }
        return std::nullopt;
    }

    bool Db::setMeta(std::string_view key, std::string_view value) {
        Statement stmt = prepare(
                "INSERT INTO meta(key, value) VALUES(?1, ?2) "
                "ON CONFLICT(key) DO UPDATE SET value = excluded.value;");
        if (!stmt.valid() || !stmt.bindText(1, key) || !stmt.bindText(2, value)) {
            return false;
        }
        if (stmt.step() != Statement::Step::Done) {
            setErrorFromDb();
            return false;
        }
        return true;
    }

    bool Db::upsertFilesBatch(std::vector<FileRecord>& records) {
        if (records.empty()) {
            return true;
        }
        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        Statement stmt = prepare(UPSERT_FILE_SQL);
        if (!stmt.valid()) {
            return false;
        }
        std::int64_t ts = nowMs();
        for (FileRecord& record : records) {
            if (!bindFileRecord(stmt, record, ts)) {
                setErrorFromDb();
                return false;
            }
            if (stmt.step() != Statement::Step::Row) {
                setErrorFromDb();
                return false;
            }
            record.id = stmt.colInt64(0);
            if (!stmt.reset()) {
                setErrorFromDb();
                return false;
            }
        }
        return tx.commit();
    }

    bool Db::upsertCloudTrack(const CloudTrackRecord& track) {
        if (track.songId <= 0) {
            return false;
        }
        Statement stmt = prepare(UPSERT_CLOUD_SQL);
        if (!stmt.valid() || !bindCloudTrack(stmt, track, nowMs())) {
            setErrorFromDb();
            return false;
        }
        if (stmt.step() != Statement::Step::Done) {
            setErrorFromDb();
            return false;
        }
        return true;
    }

    bool Db::upsertCloudTracksBatch(const std::vector<CloudTrackRecord>& tracks) {
        if (tracks.empty()) {
            return true;
        }
        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        Statement stmt = prepare(UPSERT_CLOUD_SQL);
        if (!stmt.valid()) {
            return false;
        }
        std::int64_t ts = nowMs();
        for (const CloudTrackRecord& track : tracks) {
            if (track.songId <= 0) {
                continue;
            }
            if (!bindCloudTrack(stmt, track, ts)) {
                setErrorFromDb();
                return false;
            }
            if (stmt.step() != Statement::Step::Done) {
                setErrorFromDb();
                return false;
            }
            if (!stmt.reset()) {
                setErrorFromDb();
                return false;
            }
        }
        return tx.commit();
    }

    bool Db::upsertBinding(const BindingRecord& binding) {
        if (binding.fileId <= 0) {
            return false;
        }
        Statement stmt = prepare(UPSERT_BINDING_SQL);
        if (!stmt.valid() || !bindBinding(stmt, binding, nowMs())) {
            setErrorFromDb();
            return false;
        }
        if (stmt.step() != Statement::Step::Done) {
            setErrorFromDb();
            return false;
        }
        return true;
    }

    bool Db::upsertBindingsBatch(const std::vector<BindingRecord>& bindings) {
        if (bindings.empty()) {
            return true;
        }
        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        Statement stmt = prepare(UPSERT_BINDING_SQL);
        if (!stmt.valid()) {
            return false;
        }
        std::int64_t ts = nowMs();
        for (const BindingRecord& binding : bindings) {
            if (binding.fileId <= 0) {
                continue;
            }
            if (!bindBinding(stmt, binding, ts)) {
                setErrorFromDb();
                return false;
            }
            if (stmt.step() != Statement::Step::Done) {
                setErrorFromDb();
                return false;
            }
            if (!stmt.reset()) {
                setErrorFromDb();
                return false;
            }
        }
        return tx.commit();
    }

    bool Db::bindFileManual(std::int64_t fileId, const CloudTrackRecord& cloud, std::int64_t boundAt) {
        if (!isOpen()) {
            lastError_ = "本地数据库未打开";
            return false;
        }
        if (fileId <= 0 || cloud.songId <= 0) {
            lastError_ = "绑定参数无效";
            return false;
        }
        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        bool keepPreferred = false;
        {
            Statement q = prepare("SELECT song_id, preferred FROM track_bindings WHERE file_id = ?1;");
            if (!q.valid() || !q.bindInt64(1, fileId)) {
                setErrorFromDb();
                return false;
            }
            Statement::Step s = q.step();
            if (s == Statement::Step::Row) {
                keepPreferred = q.colInt64(0) == cloud.songId && q.colInt(1) != 0;
            } else if (s == Statement::Step::Error) {
                setErrorFromDb();
                return false;
            }
        }
        std::int64_t ts = boundAt > 0 ? boundAt : nowMs();
        CloudTrackRecord cloudCopy = cloud;
        if (cloudCopy.syncedAt <= 0) {
            cloudCopy.syncedAt = ts;
        }
        if (!upsertCloudTrack(cloudCopy)) {
            return false;
        }
        BindingRecord binding;
        binding.fileId = fileId;
        binding.songId = cloud.songId;
        binding.bindSource = BindSource::Manual;
        binding.confidence = 100;
        binding.locked = true;
        binding.preferred = keepPreferred;
        binding.boundAt = ts;
        if (!upsertBinding(binding)) {
            return false;
        }
        return tx.commit();
    }

    bool Db::unbindFile(std::int64_t fileId, std::int64_t boundAt) {
        if (!isOpen()) {
            lastError_ = "本地数据库未打开";
            return false;
        }
        if (fileId <= 0) {
            lastError_ = "解绑参数无效";
            return false;
        }
        BindingRecord binding;
        binding.fileId = fileId;
        binding.songId = 0;
        binding.bindSource = BindSource::Manual;
        binding.confidence = 0;
        binding.locked = true;
        binding.preferred = false;
        binding.boundAt = boundAt > 0 ? boundAt : nowMs();
        return upsertBinding(binding);
    }

    bool Db::setPreferredBinding(std::int64_t fileId) {
        if (!isOpen()) {
            lastError_ = "本地数据库未打开";
            return false;
        }
        if (fileId <= 0) {
            lastError_ = "优先本地源参数无效";
            return false;
        }
        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        std::int64_t songId = 0;
        {
            Statement q = prepare("SELECT song_id FROM track_bindings WHERE file_id = ?1;");
            if (!q.valid() || !q.bindInt64(1, fileId)) {
                setErrorFromDb();
                return false;
            }
            Statement::Step s = q.step();
            if (s == Statement::Step::Error) {
                setErrorFromDb();
                return false;
            }
            if (s != Statement::Step::Row) {
                lastError_ = "未找到有效的歌曲绑定记录";
                return false;
            }
            songId = q.colInt64(0);
            if (songId <= 0) {
                lastError_ = "未找到有效的歌曲绑定记录";
                return false;
            }
        }
        {
            Statement clearStmt = prepare("UPDATE track_bindings SET preferred = 0 WHERE song_id = ?1 AND file_id != ?2;");
            if (!clearStmt.valid() || !clearStmt.bindInt64(1, songId) || !clearStmt.bindInt64(2, fileId)) {
                setErrorFromDb();
                return false;
            }
            if (clearStmt.step() != Statement::Step::Done) {
                setErrorFromDb();
                return false;
            }
        }
        {
            Statement setStmt = prepare("UPDATE track_bindings SET preferred = 1 WHERE file_id = ?1;");
            if (!setStmt.valid() || !setStmt.bindInt64(1, fileId)) {
                setErrorFromDb();
                return false;
            }
            if (setStmt.step() != Statement::Step::Done) {
                setErrorFromDb();
                return false;
            }
        }
        return tx.commit();
    }

    bool Db::markFileAvailable(std::int64_t fileId, bool available) {
        Statement stmt = prepare("UPDATE local_files SET available = ?1, updated_at = ?2 WHERE id = ?3;");
        if (!stmt.valid() || !stmt.bindInt(1, available ? 1 : 0) || !stmt.bindInt64(2, nowMs()) ||
            !stmt.bindInt64(3, fileId)) {
            setErrorFromDb();
            return false;
        }
        if (stmt.step() != Statement::Step::Done) {
            setErrorFromDb();
            return false;
        }
        return true;
    }

    bool Db::markPathAvailable(std::string_view pathKey, bool available) {
        Statement stmt = prepare("UPDATE local_files SET available = ?1, updated_at = ?2 WHERE path_key = ?3;");
        if (!stmt.valid() || !stmt.bindInt(1, available ? 1 : 0) || !stmt.bindInt64(2, nowMs()) ||
            !stmt.bindText(3, pathKey)) {
            setErrorFromDb();
            return false;
        }
        if (stmt.step() != Statement::Step::Done) {
            setErrorFromDb();
            return false;
        }
        return true;
    }

    bool Db::markPathsAvailable(const std::vector<std::string>& pathKeys, bool available) {
        if (pathKeys.empty()) {
            return true;
        }
        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        Statement stmt = prepare("UPDATE local_files SET available = ?1, updated_at = ?2 WHERE path_key = ?3;");
        if (!stmt.valid()) {
            return false;
        }
        std::int64_t ts = nowMs();
        int flag = available ? 1 : 0;
        for (const std::string& pathKey : pathKeys) {
            if (pathKey.empty()) {
                continue;
            }
            if (!stmt.bindInt(1, flag) || !stmt.bindInt64(2, ts) || !stmt.bindText(3, pathKey)) {
                setErrorFromDb();
                return false;
            }
            if (stmt.step() != Statement::Step::Done) {
                setErrorFromDb();
                return false;
            }
            if (!stmt.reset()) {
                setErrorFromDb();
                return false;
            }
        }
        return tx.commit();
    }

    std::vector<LoadedEntry> Db::loadAll() {
        std::vector<LoadedEntry> out;
        std::string sql = std::string(SELECT_LOADED_PREFIX) + "ORDER BY f.id ASC;";
        Statement stmt = prepare(sql);
        if (!stmt.valid()) {
            return out;
        }
        for (;;) {
            Statement::Step s = stmt.step();
            if (s == Statement::Step::Done) {
                break;
            }
            if (s == Statement::Step::Error) {
                setErrorFromDb();
                break;
            }
            out.push_back(readLoadedEntry(stmt));
        }
        return out;
    }

    std::optional<LoadedEntry> Db::loadByFileId(std::int64_t fileId) {
        if (fileId <= 0) {
            return std::nullopt;
        }
        std::string sql = std::string(SELECT_LOADED_PREFIX) + "WHERE f.id = ?1;";
        Statement stmt = prepare(sql);
        if (!stmt.valid() || !stmt.bindInt64(1, fileId)) {
            return std::nullopt;
        }
        Statement::Step s = stmt.step();
        if (s == Statement::Step::Row) {
            return readLoadedEntry(stmt);
        }
        if (s == Statement::Step::Error) {
            setErrorFromDb();
        }
        return std::nullopt;
    }

    std::vector<LoadedEntry> Db::loadByFileIds(const std::vector<std::int64_t>& fileIds) {
        std::vector<LoadedEntry> out;
        if (fileIds.empty()) {
            return out;
        }
        out.reserve(fileIds.size());
        for (size_t offset = 0; offset < fileIds.size(); offset += IN_QUERY_BATCH_SIZE) {
            size_t count = std::min(IN_QUERY_BATCH_SIZE, fileIds.size() - offset);
            std::string sql = std::string(SELECT_LOADED_PREFIX) + "WHERE f.id IN (" + makePlaceholders(count) +
                    ") ORDER BY f.id ASC;";
            Statement stmt = prepare(sql);
            if (!stmt.valid()) {
                return out;
            }
            bool bound = true;
            for (size_t i = 0; i < count; i++) {
                if (!stmt.bindInt64((int) i + 1, fileIds[offset + i])) {
                    setErrorFromDb();
                    bound = false;
                    break;
                }
            }
            if (!bound) {
                return out;
            }
            for (;;) {
                Statement::Step s = stmt.step();
                if (s == Statement::Step::Done) {
                    break;
                }
                if (s == Statement::Step::Error) {
                    setErrorFromDb();
                    return out;
                }
                out.push_back(readLoadedEntry(stmt));
            }
        }
        return out;
    }

    std::vector<LoadedEntry> Db::loadBySongIds(const std::vector<std::int64_t>& songIds) {
        std::vector<LoadedEntry> out;
        if (songIds.empty()) {
            return out;
        }
        for (size_t offset = 0; offset < songIds.size(); offset += IN_QUERY_BATCH_SIZE) {
            size_t count = std::min(IN_QUERY_BATCH_SIZE, songIds.size() - offset);
            std::string sql = std::string(SELECT_LOADED_PREFIX) + "WHERE b.song_id IN (" + makePlaceholders(count) +
                    ") ORDER BY f.id ASC;";
            Statement stmt = prepare(sql);
            if (!stmt.valid()) {
                return out;
            }
            bool bound = true;
            for (size_t i = 0; i < count; i++) {
                if (!stmt.bindInt64((int) i + 1, songIds[offset + i])) {
                    setErrorFromDb();
                    bound = false;
                    break;
                }
            }
            if (!bound) {
                return out;
            }
            for (;;) {
                Statement::Step s = stmt.step();
                if (s == Statement::Step::Done) {
                    break;
                }
                if (s == Statement::Step::Error) {
                    setErrorFromDb();
                    return out;
                }
                out.push_back(readLoadedEntry(stmt));
            }
        }
        return out;
    }

    bool Db::migrate() {
        bool hasMeta = false;
        {
            Statement q = prepare("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = 'meta';");
            if (!q.valid()) {
                return false;
            }
            Statement::Step s = q.step();
            if (s == Statement::Step::Error) {
                setErrorFromDb();
                return false;
            }
            hasMeta = (s == Statement::Step::Row);
        }

        int currentVersion = 0;
        if (hasMeta) {
            Statement q = prepare("SELECT value FROM meta WHERE key = 'schema_version';");
            if (!q.valid()) {
                return false;
            }
            Statement::Step s = q.step();
            if (s == Statement::Step::Error) {
                setErrorFromDb();
                return false;
            }
            if (s == Statement::Step::Row) {
                std::string raw = q.colText(0);
                if (!parseSchemaVersion(raw, currentVersion)) {
                    lastError_ = "本地数据库 schema 版本号无效：" + raw;
                    return false;
                }
            }
        }

        if (currentVersion > SCHEMA_VERSION) {
            lastError_ = "本地数据库 schema 版本过新（当前 " + std::to_string(currentVersion) + "，最高支持 " +
                    std::to_string(SCHEMA_VERSION) + "），请升级程序";
            return false;
        }
        if (currentVersion == SCHEMA_VERSION) {
            return true;
        }

        Transaction tx(*this);
        if (!tx.active()) {
            return false;
        }
        while (currentVersion < SCHEMA_VERSION) {
            switch (currentVersion) {
                case 0:
                    if (!exec(SCHEMA_SQL)) {
                        return false;
                    }
                    currentVersion = 1;
                    break;
                default:
                    lastError_ = "不支持的本地数据库 schema 迁移版本：" + std::to_string(currentVersion);
                    return false;
            }
        }
        if (!setMeta("schema_version", std::to_string(currentVersion))) {
            return false;
        }
        return tx.commit();
    }

    void Db::setErrorFromDb() {
        if (db_ != nullptr) {
            const char* msg = sqlite3_errmsg(db_);
            lastError_ = msg != nullptr ? msg : "sqlite error";
        }
    }
}
