#include "app/music/OfficialNeteaseImporter.h"
#include "app/system/Paths.h"
#include "app/system/Platform.h"
#include "app/system/Text.h"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace OfficialNeteaseImporter {

    namespace {
        std::mutex loadLock_;
        std::mutex cacheLock_;
        std::string cachedSignature_;
        ImportResult cachedImportResult_;
        bool hasCachedImport_ = false;
        std::string cachedDetectSignature_;
        DetectedDir cachedDetectedDir_;
        std::vector<std::string> cachedOfflineRelPaths_;
        bool hasCachedDetect_ = false;
        std::atomic<std::uint64_t> tempCounter_{0};

        std::string lowerAscii(std::string_view text) {
            std::string out(text);
            std::transform(out.begin(), out.end(), out.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return out;
        }

        std::string normalizeHttps(std::string url) {
            if (url.rfind("http://", 0) == 0) {
                return "https://" + url.substr(7);
            }
            return url;
        }

        std::string joinArtists(const std::vector<std::string>& names) {
            std::string out;
            for (const std::string& name : names) {
                if (name.empty()) {
                    continue;
                }
                if (!out.empty()) {
                    out += " / ";
                }
                out += name;
            }
            return out;
        }

        std::vector<std::string> splitCommaArtists(std::string_view text) {
            std::vector<std::string> out;
            size_t start = 0;
            while (start < text.size()) {
                size_t comma = text.find(',', start);
                std::string_view part = comma == std::string_view::npos ? text.substr(start)
                                                                        : text.substr(start, comma - start);
                if (!part.empty()) {
                    out.emplace_back(part);
                }
                if (comma == std::string_view::npos) {
                    break;
                }
                start = comma + 1;
            }
            return out;
        }

        std::int64_t parseInt64String(std::string_view text) {
            if (text.empty() || text.size() >= 19) {
                return 0;
            }
            std::int64_t value = 0;
            for (char c : text) {
                if (c < '0' || c > '9') {
                    return 0;
                }
                value = value * 10 + (c - '0');
            }
            return value;
        }

        std::int64_t parseInt64Json(const nlohmann::json& val) {
            if (val.is_number_integer()) {
                return val.get<std::int64_t>();
            }
            if (val.is_number()) {
                return (std::int64_t) val.get<double>();
            }
            if (val.is_string()) {
                return parseInt64String(val.get_ref<const std::string&>());
            }
            return 0;
        }

        std::string jsonStr(const nlohmann::json& obj, const char* key) {
            auto it = obj.find(key);
            if (it != obj.end() && it->is_string()) {
                return it->get<std::string>();
            }
            return {};
        }

        int normalizeBitrateKbps(std::int64_t raw) {
            if (raw <= 0) {
                return 0;
            }
            return raw > 10000 ? (int) (raw / 1000) : (int) raw;
        }

        std::string extensionFormat(const std::filesystem::path& path) {
            std::string ext = lowerAscii(Text::fromPath(path.extension()));
            if (ext.size() > 1 && ext.front() == '.') {
                return ext.substr(1);
            }
            return {};
        }

        LocalDatabase::CloudTrackRecord parseCloudTrackFromJson(const nlohmann::json& detail, std::int64_t songId,
                                                                 std::int64_t ts) {
            LocalDatabase::CloudTrackRecord rec;
            rec.songId = songId;
            rec.detailSynced = false;
            rec.syncedAt = ts;
            if (!detail.is_object()) {
                return rec;
            }

            rec.name = jsonStr(detail, "name");
            if (auto it = detail.find("artists"); it != detail.end() && it->is_array()) {
                for (const nlohmann::json& artist : *it) {
                    if (!artist.is_object()) {
                        continue;
                    }
                    std::string artistName = jsonStr(artist, "name");
                    if (artistName.empty()) {
                        continue;
                    }
                    rec.artistNames.push_back(std::move(artistName));
                    rec.artistIds.push_back(artist.contains("id") ? parseInt64Json(artist["id"]) : 0);
                }
            }
            rec.artists = joinArtists(rec.artistNames);

            if (auto it = detail.find("album"); it != detail.end() && it->is_object()) {
                rec.album = jsonStr(*it, "name");
                if (rec.album.empty()) {
                    rec.album = jsonStr(*it, "albumName");
                }
                if (it->contains("id")) {
                    rec.albumId = parseInt64Json((*it)["id"]);
                }
                rec.cover = normalizeHttps(jsonStr(*it, "picUrl"));
                if (rec.cover.empty()) {
                    rec.cover = normalizeHttps(jsonStr(*it, "cover"));
                }
            }

            if (detail.contains("duration")) {
                rec.durationMs = std::max<std::int64_t>(0, parseInt64Json(detail["duration"]));
            }
            if (detail.contains("mvId")) {
                rec.mvId = parseInt64Json(detail["mvId"]);
            } else if (detail.contains("mvid")) {
                rec.mvId = parseInt64Json(detail["mvid"]);
            }
            if (detail.contains("fee")) {
                rec.vip = parseInt64Json(detail["fee"]) == 1;
            }
            for (const char* key : {"transNames", "alias"}) {
                if (rec.translation.empty() && detail.contains(key) && detail[key].is_array() &&
                    !detail[key].empty() && detail[key][0].is_string()) {
                    rec.translation = detail[key][0].get<std::string>();
                }
            }
            return rec;
        }

        void mergeCloudTrack(LocalDatabase::CloudTrackRecord& dst, const LocalDatabase::CloudTrackRecord& src) {
            if (dst.songId <= 0) {
                dst.songId = src.songId;
            }
            if (dst.name.empty()) {
                dst.name = src.name;
            }
            if (dst.artistNames.empty() && !src.artistNames.empty()) {
                dst.artistNames = src.artistNames;
                dst.artistIds = src.artistIds;
                dst.artists = src.artists;
            } else if (dst.artists.empty() && !src.artists.empty()) {
                dst.artists = src.artists;
            } else if (dst.artistIds.size() == src.artistIds.size()) {
                for (size_t i = 0; i < dst.artistIds.size(); i++) {
                    if (dst.artistIds[i] <= 0 && src.artistIds[i] > 0) {
                        dst.artistIds[i] = src.artistIds[i];
                    }
                }
            }
            if (dst.translation.empty()) {
                dst.translation = src.translation;
            }
            if (dst.album.empty()) {
                dst.album = src.album;
            }
            if (dst.albumId <= 0) {
                dst.albumId = src.albumId;
            }
            if (dst.mvId <= 0) {
                dst.mvId = src.mvId;
            }
            if (dst.cover.empty()) {
                dst.cover = src.cover;
            }
            if (dst.durationMs <= 0) {
                dst.durationMs = src.durationMs;
            }
            dst.vip = dst.vip || src.vip;
        }

        class TempDirGuard {
        public:
            TempDirGuard(std::filesystem::path root, std::filesystem::path runDir)
                : root_(std::move(root)), runDir_(std::move(runDir)) {}

            TempDirGuard(const TempDirGuard&) = delete;
            TempDirGuard& operator=(const TempDirGuard&) = delete;

            ~TempDirGuard() {
                std::error_code ec;
                if (!runDir_.empty()) {
                    std::filesystem::remove_all(runDir_, ec);
                }
                if (!root_.empty() && std::filesystem::exists(root_, ec) && std::filesystem::is_empty(root_, ec)) {
                    std::filesystem::remove(root_, ec);
                }
            }

            const std::filesystem::path& dir() const { return runDir_; }

        private:
            std::filesystem::path root_;
            std::filesystem::path runDir_;
        };

#if defined(_WIN32)
        bool copyFileShared(const std::filesystem::path& src, const std::filesystem::path& dst) {
            HANDLE h = CreateFileW(src.wstring().c_str(), GENERIC_READ,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                   FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                return false;
            }

            std::ofstream out(dst, std::ios::binary | std::ios::trunc);
            if (!out) {
                CloseHandle(h);
                return false;
            }

            std::vector<char> buffer(1024 * 1024);
            bool ok = true;
            for (;;) {
                DWORD got = 0;
                if (!ReadFile(h, buffer.data(), (DWORD) buffer.size(), &got, nullptr)) {
                    ok = false;
                    break;
                }
                if (got == 0) {
                    break;
                }
                out.write(buffer.data(), (std::streamsize) got);
                if (!out) {
                    ok = false;
                    break;
                }
            }
            CloseHandle(h);
            out.close();
            if (!ok || !out) {
                std::error_code ec;
                std::filesystem::remove(dst, ec);
                return false;
            }
            return true;
        }

        class SqliteGuard {
        public:
            explicit SqliteGuard(sqlite3* db = nullptr) : db_(db) {}

            SqliteGuard(const SqliteGuard&) = delete;
            SqliteGuard& operator=(const SqliteGuard&) = delete;

            ~SqliteGuard() {
                reset(nullptr);
            }

            sqlite3* get() const { return db_; }

            void reset(sqlite3* db) {
                if (db_ != nullptr) {
                    sqlite3_close_v2(db_);
                }
                db_ = db;
            }

        private:
            sqlite3* db_ = nullptr;
        };

        struct LibraryFileRef {
            std::filesystem::path path;
            std::string pathKey;
            std::int64_t songId = 0;
        };

        struct LibraryIndexData {
            std::unordered_map<std::string, std::pair<std::filesystem::path, int>> dirCounts;
            std::unordered_set<std::string> fileKeys;
            std::vector<LibraryFileRef> files;
            std::unordered_map<std::int64_t, std::vector<size_t>> bySongId;
            std::unordered_map<std::string, std::vector<size_t>> byFilename;
        };

        bool copySnapshotFiles(const std::filesystem::path& srcDb, const std::filesystem::path& dstDb,
                               bool& srcExists) {
            std::error_code ec;
            srcExists = std::filesystem::is_regular_file(srcDb, ec);
            if (!srcExists) {
                return false;
            }
            if (!copyFileShared(srcDb, dstDb)) {
                return false;
            }
            for (const char* suffix : {"-wal", "-shm", "-journal"}) {
                std::filesystem::path sideSrc = Text::toPath(Text::fromPath(srcDb) + suffix);
                if (std::filesystem::is_regular_file(sideSrc, ec)) {
                    std::filesystem::path sideDst = Text::toPath(Text::fromPath(dstDb) + suffix);
                    copyFileShared(sideSrc, sideDst);
                }
            }
            return true;
        }

        sqlite3* openSnapshotDb(const std::filesystem::path& dbPath) {
            std::string utf8 = Text::fromPath(dbPath);
            sqlite3* db = nullptr;
            if (sqlite3_open_v2(utf8.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK && db != nullptr) {
                if (sqlite3_exec(db, "SELECT 1 FROM sqlite_master LIMIT 1;", nullptr, nullptr, nullptr) == SQLITE_OK) {
                    return db;
                }
                sqlite3_close_v2(db);
                db = nullptr;
            } else if (db != nullptr) {
                sqlite3_close_v2(db);
                db = nullptr;
            }

            if (sqlite3_open_v2(utf8.c_str(), &db, SQLITE_OPEN_READWRITE, nullptr) == SQLITE_OK && db != nullptr) {
                if (sqlite3_exec(db, "PRAGMA query_only = ON;", nullptr, nullptr, nullptr) == SQLITE_OK &&
                    sqlite3_exec(db, "SELECT 1 FROM sqlite_master LIMIT 1;", nullptr, nullptr, nullptr) == SQLITE_OK) {
                    return db;
                }
                sqlite3_close_v2(db);
                db = nullptr;
            } else if (db != nullptr) {
                sqlite3_close_v2(db);
                db = nullptr;
            }
            return nullptr;
        }

        std::string stmtText(sqlite3_stmt* stmt, int col) {
            const unsigned char* text = sqlite3_column_text(stmt, col);
            int bytes = sqlite3_column_bytes(stmt, col);
            if (text == nullptr || bytes <= 0) {
                return {};
            }
            return std::string((const char*) text, (size_t) bytes);
        }

        struct OfflineEntry {
            std::int64_t songId = 0;
            std::string relPath;
            std::int64_t fileSize = 0;
            int bitrateKbps = 0;
            std::string format;
            std::string md5;
            LocalDatabase::CloudTrackRecord cloudTrack;
        };

        std::string normalizeDirKey(const std::filesystem::path& dir) {
            std::string key = LocalDatabase::normalizePathKey(dir);
            while (key.size() > 1 && (key.back() == '\\' || key.back() == '/')) {
                if (key.size() == 3 && key[1] == ':') {
                    break;
                }
                key.pop_back();
            }
            return key;
        }

        bool isUnderDirectory(const std::string& fileKey, const std::string& dirKey) {
            if (fileKey.empty() || dirKey.empty() || fileKey.size() <= dirKey.size()) {
                return false;
            }
            if (fileKey.compare(0, dirKey.size(), dirKey) != 0) {
                return false;
            }
            if (dirKey.back() == '\\' || dirKey.back() == '/') {
                return true;
            }
            char sep = fileKey[dirKey.size()];
            return sep == '\\' || sep == '/';
        }

        bool readLibraryDb(sqlite3* db, const std::string& rootDirKey, std::int64_t ts,
                           std::unordered_map<std::string, OfficialTrack>& byPathKey, int& trackCount,
                           std::string& error) {
            if (db == nullptr) {
                error = "无法打开官方库快照 library.dat";
                return false;
            }
            sqlite3_stmt* stmt = nullptr;
            constexpr const char* SQL =
                    "SELECT file, tid, title, artist, album, duration, bitrate, filesize, parentdir, track, ignored "
                    "FROM track;";
            if (sqlite3_prepare_v2(db, SQL, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
                const char* msg = sqlite3_errmsg(db);
                error = std::string("读取官方库 library.dat 失败：") + (msg != nullptr ? msg : "SQL 错误");
                return false;
            }

            int rc = SQLITE_OK;
            while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
                int ignored = sqlite3_column_int(stmt, 10);
                if (ignored != 0) {
                    continue;
                }
                std::string filePath = stmtText(stmt, 0);
                if (filePath.empty()) {
                    continue;
                }
                std::filesystem::path fsPath = Text::toPath(filePath);
                std::string pathKey = LocalDatabase::normalizePathKey(fsPath);
                if (pathKey.empty() || !isUnderDirectory(pathKey, rootDirKey)) {
                    continue;
                }

                std::string parentDir = stmtText(stmt, 8);
                if (parentDir.empty()) {
                    parentDir = Text::fromPath(fsPath.parent_path());
                }

                std::string tidText = stmtText(stmt, 1);
                std::int64_t songId = parseInt64String(tidText);
                if (songId <= 0) {
                    songId = sqlite3_column_int64(stmt, 1);
                }
                if (songId <= 0) {
                    continue;
                }

                trackCount++;

                OfficialTrack item;
                item.path = std::move(filePath);
                item.pathKey = pathKey;
                item.parentDir = std::move(parentDir);
                item.songId = songId;
                item.fileSize = sqlite3_column_int64(stmt, 7);
                item.durationMs = (std::int64_t) sqlite3_column_double(stmt, 5);
                item.bitrateKbps = sqlite3_column_int(stmt, 6);
                item.fromLibraryDb = true;

                std::string title = stmtText(stmt, 2);
                std::string artist = stmtText(stmt, 3);
                std::string album = stmtText(stmt, 4);
                std::string trackJsonText = stmtText(stmt, 9);

                LocalDatabase::CloudTrackRecord cloud;
                cloud.songId = songId;
                cloud.syncedAt = ts;

                if (!trackJsonText.empty()) {
                    nlohmann::json trackJson = nlohmann::json::parse(trackJsonText, nullptr, false);
                    if (trackJson.is_object()) {
                        cloud = parseCloudTrackFromJson(trackJson, songId, ts);
                        std::string realSuffix = lowerAscii(jsonStr(trackJson, "realSuffix"));
                        if (!realSuffix.empty()) {
                            item.format = std::move(realSuffix);
                        }
                        if (item.bitrateKbps <= 0 && trackJson.contains("bitrate")) {
                            item.bitrateKbps = normalizeBitrateKbps(parseInt64Json(trackJson["bitrate"]));
                        }
                    }
                }

                if (cloud.name.empty()) {
                    cloud.name = std::move(title);
                }
                if (cloud.artistNames.empty() && !artist.empty()) {
                    cloud.artistNames = splitCommaArtists(artist);
                    cloud.artistIds.assign(cloud.artistNames.size(), 0);
                    cloud.artists = joinArtists(cloud.artistNames);
                }
                if (cloud.album.empty()) {
                    cloud.album = std::move(album);
                }
                if (cloud.durationMs <= 0 && item.durationMs > 0) {
                    cloud.durationMs = item.durationMs;
                } else if (item.durationMs <= 0 && cloud.durationMs > 0) {
                    item.durationMs = cloud.durationMs;
                }
                if (item.format.empty()) {
                    item.format = extensionFormat(fsPath);
                }
                item.cloudTrack = std::move(cloud);

                byPathKey[pathKey] = std::move(item);
            }

            bool ok = (rc == SQLITE_DONE);
            if (!ok) {
                const char* msg = sqlite3_errmsg(db);
                error = std::string("读取官方库 library.dat 中断：") + (msg != nullptr ? msg : "SQL 错误");
            }
            sqlite3_finalize(stmt);
            return ok;
        }

        bool readLibraryDirsAndFiles(sqlite3* db, LibraryIndexData& out, std::string& error) {
            if (db == nullptr) {
                error = "无法打开官方库快照 library.dat";
                return false;
            }
            sqlite3_stmt* stmt = nullptr;
            constexpr const char* SQL = "SELECT file, tid, parentdir, ignored FROM track;";
            if (sqlite3_prepare_v2(db, SQL, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
                const char* msg = sqlite3_errmsg(db);
                error = std::string("读取官方库目录失败：") + (msg != nullptr ? msg : "SQL 错误");
                return false;
            }

            int rc = SQLITE_OK;
            while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
                if (sqlite3_column_int(stmt, 3) != 0) {
                    continue;
                }
                std::string filePath = stmtText(stmt, 0);
                if (filePath.empty()) {
                    continue;
                }
                std::string tidText = stmtText(stmt, 1);
                std::int64_t songId = parseInt64String(tidText);
                if (songId <= 0) {
                    songId = sqlite3_column_int64(stmt, 1);
                }
                if (songId <= 0) {
                    continue;
                }
                std::filesystem::path fsPath = Text::toPath(filePath).lexically_normal().make_preferred();
                std::string pathKey = LocalDatabase::normalizePathKey(fsPath);
                if (!pathKey.empty()) {
                    out.fileKeys.insert(pathKey);
                    size_t idx = out.files.size();
                    std::string fileNameLower = lowerAscii(Text::fromPath(fsPath.filename()));
                    out.files.push_back({fsPath, pathKey, songId});
                    out.bySongId[songId].push_back(idx);
                    if (!fileNameLower.empty()) {
                        out.byFilename[std::move(fileNameLower)].push_back(idx);
                    }
                }
                std::string parentText = stmtText(stmt, 2);
                std::filesystem::path parentPath =
                        parentText.empty() ? fsPath.parent_path() : Text::toPath(parentText);
                parentPath = parentPath.lexically_normal().make_preferred();
                std::string dirKey = normalizeDirKey(parentPath);
                if (dirKey.empty()) {
                    continue;
                }
                auto it = out.dirCounts.find(dirKey);
                if (it == out.dirCounts.end()) {
                    out.dirCounts.emplace(std::move(dirKey), std::make_pair(std::move(parentPath), 1));
                } else {
                    it->second.second++;
                }
            }

            bool ok = (rc == SQLITE_DONE);
            if (!ok) {
                const char* msg = sqlite3_errmsg(db);
                error = std::string("读取官方库目录中断：") + (msg != nullptr ? msg : "SQL 错误");
            }
            sqlite3_finalize(stmt);
            return ok;
        }

        bool readWebDb(const std::filesystem::path& dbPath, std::int64_t ts, std::vector<OfflineEntry>& out,
                       int& offlineCount, std::string& error) {
            sqlite3* db = openSnapshotDb(dbPath);
            if (db == nullptr) {
                error = "无法打开官方库快照 webdb.dat";
                return false;
            }
            sqlite3_stmt* stmt = nullptr;
            constexpr const char* SQL =
                    "SELECT type, state, newRelativePath, trackName, artistName, albumName, size, id, jsonStr "
                    "FROM offlineTrack WHERE state = 4;";
            if (sqlite3_prepare_v2(db, SQL, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
                const char* msg = sqlite3_errmsg(db);
                error = std::string("读取官方库 webdb.dat 失败：") + (msg != nullptr ? msg : "SQL 错误");
                sqlite3_close_v2(db);
                return false;
            }

            int rc = SQLITE_OK;
            while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
                std::string type = stmtText(stmt, 0);
                if (!type.empty() && type != "track") {
                    continue;
                }
                std::string relPath = stmtText(stmt, 2);
                std::string trackName = stmtText(stmt, 3);
                std::string artistName = stmtText(stmt, 4);
                std::string albumName = stmtText(stmt, 5);
                std::int64_t colSize = sqlite3_column_int64(stmt, 6);
                std::string rowId = stmtText(stmt, 7);
                std::string jsonText = stmtText(stmt, 8);

                nlohmann::json doc = jsonText.empty() ? nlohmann::json::object()
                                                      : nlohmann::json::parse(jsonText, nullptr, false);
                std::int64_t songId = 0;
                if (doc.is_object()) {
                    if (doc.contains("trackId")) {
                        songId = parseInt64Json(doc["trackId"]);
                    }
                    if (songId <= 0 && doc.contains("detail") && doc["detail"].is_object() &&
                        doc["detail"].contains("id")) {
                        songId = parseInt64Json(doc["detail"]["id"]);
                    }
                }
                if (songId <= 0 && rowId.rfind("track-", 0) == 0) {
                    songId = parseInt64String(std::string_view(rowId).substr(6));
                }
                if (songId <= 0) {
                    continue;
                }

                OfflineEntry entry;
                entry.songId = songId;
                entry.relPath = std::move(relPath);
                entry.fileSize = colSize;

                if (doc.is_object()) {
                    if (entry.relPath.empty()) {
                        entry.relPath = jsonStr(doc, "newRelativePath");
                    }
                    if (entry.relPath.empty()) {
                        entry.relPath = jsonStr(doc, "relativePath");
                    }
                    if (entry.fileSize <= 0 && doc.contains("size")) {
                        entry.fileSize = parseInt64Json(doc["size"]);
                    }
                    if (doc.contains("bitrate")) {
                        entry.bitrateKbps = normalizeBitrateKbps(parseInt64Json(doc["bitrate"]));
                    }
                    entry.md5 = jsonStr(doc, "md5");
                    entry.format = lowerAscii(jsonStr(doc, "realSuffix"));

                    if (doc.contains("detail") && doc["detail"].is_object()) {
                        entry.cloudTrack = parseCloudTrackFromJson(doc["detail"], songId, ts);
                    } else {
                        entry.cloudTrack.songId = songId;
                        entry.cloudTrack.syncedAt = ts;
                    }
                    if (entry.cloudTrack.name.empty()) {
                        entry.cloudTrack.name = jsonStr(doc, "trackName");
                    }
                    if (entry.cloudTrack.album.empty()) {
                        entry.cloudTrack.album = jsonStr(doc, "albumName");
                    }
                    if (entry.cloudTrack.artists.empty()) {
                        std::string fallbackArtist = jsonStr(doc, "artistName");
                        if (!fallbackArtist.empty()) {
                            entry.cloudTrack.artistNames.push_back(fallbackArtist);
                            entry.cloudTrack.artistIds.push_back(0);
                            entry.cloudTrack.artists = std::move(fallbackArtist);
                        }
                    }
                } else {
                    entry.cloudTrack.songId = songId;
                    entry.cloudTrack.syncedAt = ts;
                }

                if (entry.cloudTrack.name.empty()) {
                    entry.cloudTrack.name = std::move(trackName);
                }
                if (entry.cloudTrack.album.empty()) {
                    entry.cloudTrack.album = std::move(albumName);
                }
                if (entry.cloudTrack.artists.empty() && !artistName.empty()) {
                    entry.cloudTrack.artistNames.push_back(artistName);
                    entry.cloudTrack.artistIds.push_back(0);
                    entry.cloudTrack.artists = std::move(artistName);
                }

                offlineCount++;
                out.push_back(std::move(entry));
            }

            bool ok = (rc == SQLITE_DONE);
            if (!ok) {
                const char* msg = sqlite3_errmsg(db);
                error = std::string("读取官方库 webdb.dat 中断：") + (msg != nullptr ? msg : "SQL 错误");
            }
            sqlite3_finalize(stmt);
            sqlite3_close_v2(db);
            return ok;
        }

        std::string stripLeadingSlashes(std::string rel) {
            while (!rel.empty() && (rel.front() == '\\' || rel.front() == '/')) {
                rel.erase(rel.begin());
            }
            return rel;
        }

        bool normalizeRelativePath(const std::string& rawRel, std::filesystem::path& outRelFs,
                                   std::string& outRelKey, size_t& outDepth) {
            std::string rel = stripLeadingSlashes(rawRel);
            if (rel.empty()) {
                return false;
            }
            std::filesystem::path parsed = Text::toPath(rel).lexically_normal().make_preferred();
            if (parsed.empty() || parsed.is_absolute() || parsed.has_root_name() || parsed.has_root_directory()) {
                return false;
            }
            size_t depth = 0;
            for (const std::filesystem::path& part : parsed) {
                std::string seg = Text::fromPath(part);
                if (seg.empty() || seg == ".") {
                    continue;
                }
                if (seg == "..") {
                    return false;
                }
                depth++;
            }
            if (depth == 0) {
                return false;
            }
            std::string key = LocalDatabase::normalizePathKey(parsed);
            if (key.empty()) {
                return false;
            }
            outRelFs = std::move(parsed);
            outRelKey = std::move(key);
            outDepth = depth;
            return true;
        }

        bool tryInferRootFromPair(const LibraryFileRef& ref, const std::string& relKey, size_t relDepth,
                                  std::filesystem::path& outRoot, std::string& outRootKey) {
            if (relKey.empty() || relDepth == 0 || ref.pathKey.size() <= relKey.size()) {
                return false;
            }
            size_t pos = ref.pathKey.size() - relKey.size();
            if (ref.pathKey.compare(pos, relKey.size(), relKey) != 0) {
                return false;
            }
            char sep = ref.pathKey[pos - 1];
            if (sep != '\\' && sep != '/') {
                return false;
            }
            std::filesystem::path root = ref.path;
            for (size_t i = 0; i < relDepth; i++) {
                std::filesystem::path next = root.parent_path();
                if (next.empty() || next == root) {
                    return false;
                }
                root = std::move(next);
            }
            root = root.lexically_normal().make_preferred();
            std::string rootKey = normalizeDirKey(root);
            if (rootKey.empty()) {
                return false;
            }
            std::string expectedPrefix = ref.pathKey.substr(0, pos);
            while (expectedPrefix.size() > 1 && (expectedPrefix.back() == '\\' || expectedPrefix.back() == '/')) {
                if (expectedPrefix.size() == 3 && expectedPrefix[1] == ':') {
                    break;
                }
                expectedPrefix.pop_back();
            }
            if (rootKey != expectedPrefix) {
                return false;
            }
            outRoot = std::move(root);
            outRootKey = std::move(rootKey);
            return true;
        }

        int countStrictOfflineDiskMatches(const std::filesystem::path& rootDir, const std::string& rootDirKey,
                                          const std::vector<std::string>& relPaths, int maxSamples = 0) {
            int matched = 0;
            int checked = 0;
            std::error_code ec;
            std::unordered_map<std::string, bool> dirExistsCache;
            for (const std::string& rawRel : relPaths) {
                std::string rel = stripLeadingSlashes(rawRel);
                if (rel.empty()) {
                    continue;
                }
                std::filesystem::path relFs = Text::toPath(rel).lexically_normal().make_preferred();
                std::filesystem::path relParent = relFs.parent_path();
                if (!relParent.empty()) {
                    std::string relParentKey = LocalDatabase::normalizePathKey(relParent);
                    auto cached = dirExistsCache.find(relParentKey);
                    if (cached == dirExistsCache.end()) {
                        std::filesystem::path parentAbs = (rootDir / relParent).lexically_normal().make_preferred();
                        bool ok = isUnderDirectory(LocalDatabase::normalizePathKey(parentAbs), rootDirKey) &&
                                std::filesystem::is_directory(parentAbs, ec);
                        cached = dirExistsCache.emplace(std::move(relParentKey), ok).first;
                    }
                    if (!cached->second) {
                        checked++;
                        if (maxSamples > 0 && checked >= maxSamples) {
                            break;
                        }
                        continue;
                    }
                }
                std::filesystem::path candidate = (rootDir / relFs).lexically_normal().make_preferred();
                if (isUnderDirectory(LocalDatabase::normalizePathKey(candidate), rootDirKey) &&
                    std::filesystem::is_regular_file(candidate, ec)) {
                    matched++;
                }
                checked++;
                if (maxSamples > 0 && checked >= maxSamples) {
                    break;
                }
            }
            return matched;
        }

        bool hasAnyStrictOfflineDiskMatch(const std::filesystem::path& rootDir, const std::string& rootDirKey,
                                          const std::vector<std::string>& relPaths) {
            std::error_code ec;
            std::unordered_map<std::string, bool> dirExistsCache;
            for (const std::string& rawRel : relPaths) {
                std::string rel = stripLeadingSlashes(rawRel);
                if (rel.empty()) {
                    continue;
                }
                std::filesystem::path relFs = Text::toPath(rel).lexically_normal().make_preferred();
                std::filesystem::path relParent = relFs.parent_path();
                if (!relParent.empty()) {
                    std::string relParentKey = LocalDatabase::normalizePathKey(relParent);
                    auto cached = dirExistsCache.find(relParentKey);
                    if (cached == dirExistsCache.end()) {
                        std::filesystem::path parentAbs = (rootDir / relParent).lexically_normal().make_preferred();
                        bool ok = isUnderDirectory(LocalDatabase::normalizePathKey(parentAbs), rootDirKey) &&
                                std::filesystem::is_directory(parentAbs, ec);
                        cached = dirExistsCache.emplace(std::move(relParentKey), ok).first;
                    }
                    if (!cached->second) {
                        continue;
                    }
                }
                std::filesystem::path candidate = (rootDir / relFs).lexically_normal().make_preferred();
                if (isUnderDirectory(LocalDatabase::normalizePathKey(candidate), rootDirKey) &&
                    std::filesystem::is_regular_file(candidate, ec)) {
                    return true;
                }
            }
            return false;
        }

        std::vector<std::string> buildRepresentativeSamples(const std::vector<std::string>& relPaths,
                                                            size_t maxCount) {
            std::vector<std::string> samples;
            if (relPaths.empty() || maxCount == 0) {
                return samples;
            }
            if (relPaths.size() <= maxCount) {
                return relPaths;
            }
            std::unordered_map<size_t, std::vector<size_t>> byDepth;
            std::vector<size_t> depths;
            for (size_t i = 0; i < relPaths.size(); i++) {
                std::filesystem::path relFs;
                std::string relKey;
                size_t depth = 0;
                if (!normalizeRelativePath(relPaths[i], relFs, relKey, depth)) {
                    continue;
                }
                auto it = byDepth.find(depth);
                if (it == byDepth.end()) {
                    depths.push_back(depth);
                    byDepth.emplace(depth, std::vector<size_t>{i});
                } else {
                    it->second.push_back(i);
                }
            }
            std::sort(depths.begin(), depths.end());
            samples.reserve(maxCount);
            std::unordered_set<size_t> picked;
            size_t round = 0;
            while (samples.size() < maxCount) {
                bool addedAny = false;
                for (size_t depth : depths) {
                    const std::vector<size_t>& bucket = byDepth[depth];
                    if (round < bucket.size()) {
                        size_t step = std::max<size_t>(1, bucket.size() / std::max<size_t>(1, maxCount));
                        size_t idx = bucket[(round * step) % bucket.size()];
                        if (picked.insert(idx).second) {
                            samples.push_back(relPaths[idx]);
                            addedAny = true;
                            if (samples.size() >= maxCount) {
                                break;
                            }
                        }
                    }
                }
                if (!addedAny) {
                    break;
                }
                round++;
            }
            if (samples.empty()) {
                for (size_t i = 0; i < std::min(maxCount, relPaths.size()); i++) {
                    samples.push_back(relPaths[i]);
                }
            }
            return samples;
        }

        int countStrictOfflineLibraryMatches(const std::filesystem::path& rootDir, const std::string& rootDirKey,
                                             const std::vector<std::string>& relPaths,
                                             const std::unordered_set<std::string>& libraryFileKeys) {
            int matched = 0;
            for (const std::string& rawRel : relPaths) {
                std::string rel = stripLeadingSlashes(rawRel);
                if (rel.empty()) {
                    continue;
                }
                std::filesystem::path candidate = (rootDir / Text::toPath(rel)).lexically_normal().make_preferred();
                std::string key = LocalDatabase::normalizePathKey(candidate);
                if (isUnderDirectory(key, rootDirKey) && libraryFileKeys.find(key) != libraryFileKeys.end()) {
                    matched++;
                }
            }
            return matched;
        }

        std::string joinErrors(const std::string& a, const std::string& b) {
            if (a.empty()) {
                return b;
            }
            if (b.empty()) {
                return a;
            }
            if (a == b) {
                return a;
            }
            return a + "；" + b;
        }

        std::string leafLower(const std::filesystem::path& path) {
            std::filesystem::path leaf = path.has_filename() ? path.filename() : path.parent_path().filename();
            return lowerAscii(Text::fromPath(leaf));
        }

        std::string computeLibrarySignature(const std::filesystem::path& libDir) {
            std::string sig;
            std::error_code ec;
            for (const char* baseName : {"library.dat", "webdb.dat"}) {
                for (const char* suffix : {"", "-wal", "-journal"}) {
                    std::filesystem::path p = libDir / (std::string(baseName) + suffix);
                    if (!std::filesystem::is_regular_file(p, ec)) {
                        continue;
                    }
                    auto sz = std::filesystem::file_size(p, ec);
                    if (ec) {
                        sz = 0;
                    }
                    auto mtime = LocalDatabase::fileMtimeNs(p);
                    sig += baseName;
                    sig += suffix;
                    sig += ':';
                    sig += std::to_string((std::int64_t) sz);
                    sig += ':';
                    sig += std::to_string(mtime);
                    sig += ';';
                }
            }
            return sig;
        }

        DetectedDir detectFromLoadedData(const std::string& signature, bool hasLib, bool libOk,
                                         const std::string& libErr, const LibraryIndexData& libIndex, bool hasWeb,
                                         bool webOk, const std::string& webErr,
                                         const std::vector<OfflineEntry>& offlineEntries) {
            DetectedDir out;
            std::string partialErr = joinErrors(hasLib && !libOk ? libErr : std::string(),
                                                hasWeb && !webOk ? webErr : std::string());
            if ((!hasLib || !libOk) && (!hasWeb || !webOk)) {
                out.error = partialErr;
                return out;
            }

            std::vector<std::string> offlineRelPaths;
            offlineRelPaths.reserve(offlineEntries.size());
            size_t maxRelDepth = 1;
            for (const OfflineEntry& e : offlineEntries) {
                if (e.relPath.empty()) {
                    continue;
                }
                offlineRelPaths.push_back(e.relPath);
                std::filesystem::path relFs;
                std::string relKey;
                size_t depth = 0;
                if (normalizeRelativePath(e.relPath, relFs, relKey, depth)) {
                    maxRelDepth = std::max(maxRelDepth, depth);
                }
            }
            maxRelDepth = std::min<size_t>(maxRelDepth, 6);
            out.totalOffline = (int) offlineRelPaths.size();

            std::error_code ec;
            std::unordered_map<std::string, std::filesystem::path> candidates;
            auto addCandidate = [&](const std::filesystem::path& raw) {
                if (raw.empty()) {
                    return;
                }
                std::filesystem::path norm = raw.lexically_normal().make_preferred();
                std::string key = normalizeDirKey(norm);
                if (key.empty() || candidates.find(key) != candidates.end()) {
                    return;
                }
                if (std::filesystem::is_directory(norm, ec)) {
                    candidates.emplace(std::move(key), std::move(norm));
                }
            };

            struct Score {
                std::string key;
                std::filesystem::path path;
                int diskMatched = 0;
                int libMatched = 0;
                int libraryInDir = 0;
                int directCount = 0;
                int extraInLibrary = 0;
                bool isCloudMusicLeaf = false;
            };

            if (!offlineRelPaths.empty()) {
                if (!libIndex.files.empty()) {
                    std::unordered_map<std::string, std::pair<std::filesystem::path, int>> inferredHits;
                    for (const OfflineEntry& e : offlineEntries) {
                        std::filesystem::path relFs;
                        std::string relKey;
                        size_t relDepth = 0;
                        if (!normalizeRelativePath(e.relPath, relFs, relKey, relDepth)) {
                            continue;
                        }
                        std::unordered_set<std::string> hitRootsForEntry;
                        auto tryMatchIndices = [&](const std::vector<size_t>& indices) {
                            for (size_t idx : indices) {
                                std::filesystem::path rootPath;
                                std::string rootKey;
                                if (tryInferRootFromPair(libIndex.files[idx], relKey, relDepth, rootPath, rootKey)) {
                                    if (!hitRootsForEntry.insert(rootKey).second) {
                                        continue;
                                    }
                                    auto hitIt = inferredHits.find(rootKey);
                                    if (hitIt == inferredHits.end()) {
                                        inferredHits.emplace(std::move(rootKey),
                                                             std::make_pair(std::move(rootPath), 1));
                                    } else {
                                        hitIt->second.second++;
                                    }
                                }
                            }
                        };
                        if (e.songId > 0) {
                            auto byIdIt = libIndex.bySongId.find(e.songId);
                            if (byIdIt != libIndex.bySongId.end()) {
                                tryMatchIndices(byIdIt->second);
                            }
                        }
                        if (hitRootsForEntry.empty()) {
                            std::string fileNameLower = lowerAscii(Text::fromPath(relFs.filename()));
                            if (!fileNameLower.empty()) {
                                auto byNameIt = libIndex.byFilename.find(fileNameLower);
                                if (byNameIt != libIndex.byFilename.end()) {
                                    tryMatchIndices(byNameIt->second);
                                }
                            }
                        }
                    }

                    std::vector<std::pair<std::string, std::pair<std::filesystem::path, int>>> ranked(
                            inferredHits.begin(), inferredHits.end());
                    std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
                        if (a.second.second != b.second.second) {
                            return a.second.second > b.second.second;
                        }
                        bool aLeaf = leafLower(a.second.first) == "cloudmusic";
                        bool bLeaf = leafLower(b.second.first) == "cloudmusic";
                        if (aLeaf != bLeaf) {
                            return aLeaf;
                        }
                        return a.first.size() > b.first.size();
                    });
                    for (const auto& entry : ranked) {
                        if (candidates.size() >= 8) {
                            break;
                        }
                        addCandidate(entry.second.first);
                    }
                }

                if (candidates.empty()) {
                    std::vector<std::pair<std::filesystem::path, int>> sortedDirs;
                    sortedDirs.reserve(libIndex.dirCounts.size());
                    for (const auto& [dirKey, info] : libIndex.dirCounts) {
                        sortedDirs.push_back(info);
                    }
                    std::sort(sortedDirs.begin(), sortedDirs.end(),
                              [](const auto& a, const auto& b) { return a.second > b.second; });
                    auto addAncestors = [&](const std::filesystem::path& start) {
                        std::filesystem::path cur = start;
                        for (size_t d = 0; d <= maxRelDepth; d++) {
                            addCandidate(cur);
                            std::filesystem::path parent = cur.parent_path();
                            if (parent.empty() || parent == cur) {
                                break;
                            }
                            cur = std::move(parent);
                        }
                    };
                    size_t taken = 0;
                    for (const auto& info : sortedDirs) {
                        bool isVip = leafLower(info.first) == "vipsongsdownload";
                        if (taken < 64 || isVip) {
                            addAncestors(info.first);
                            if (taken < 64) {
                                taken++;
                            }
                        }
                    }
                    addCandidate(Platform::musicFolder() / "CloudMusic");
                    for (const Platform::Drive& drive : Platform::fixedDrives()) {
                        addCandidate(drive.root / "CloudMusic");
                    }

                    if (candidates.size() > 5) {
                        std::vector<std::string> samples = buildRepresentativeSamples(offlineRelPaths, 16);
                        struct CoarseScore {
                            std::string key;
                            std::filesystem::path path;
                            int diskHits = 0;
                            int libHits = 0;
                        };
                        std::vector<CoarseScore> coarse;
                        coarse.reserve(candidates.size());
                        for (const auto& [candKey, candPath] : candidates) {
                            CoarseScore cs;
                            cs.key = candKey;
                            cs.path = candPath;
                            cs.diskHits = countStrictOfflineDiskMatches(candPath, candKey, samples);
                            cs.libHits = countStrictOfflineLibraryMatches(candPath, candKey, samples,
                                                                          libIndex.fileKeys);
                            if (cs.diskHits > 0 || cs.libHits > 0) {
                                coarse.push_back(std::move(cs));
                            }
                        }
                        std::sort(coarse.begin(), coarse.end(), [](const CoarseScore& a, const CoarseScore& b) {
                            if (a.diskHits != b.diskHits) {
                                return a.diskHits > b.diskHits;
                            }
                            if (a.libHits != b.libHits) {
                                return a.libHits > b.libHits;
                            }
                            bool aLeaf = leafLower(a.path) == "cloudmusic";
                            bool bLeaf = leafLower(b.path) == "cloudmusic";
                            if (aLeaf != bLeaf) {
                                return aLeaf;
                            }
                            return a.key.size() > b.key.size();
                        });
                        candidates.clear();
                        for (size_t i = 0; i < std::min<size_t>(5, coarse.size()); i++) {
                            candidates.emplace(std::move(coarse[i].key), std::move(coarse[i].path));
                        }
                    }
                }

                bool foundBest = false;
                Score best;
                for (const auto& [candKey, candPath] : candidates) {
                    Score s;
                    s.key = candKey;
                    s.path = candPath;
                    s.diskMatched = countStrictOfflineDiskMatches(candPath, candKey, offlineRelPaths);
                    s.libMatched = countStrictOfflineLibraryMatches(candPath, candKey, offlineRelPaths,
                                                                    libIndex.fileKeys);
                    for (const std::string& fk : libIndex.fileKeys) {
                        if (isUnderDirectory(fk, candKey)) {
                            s.libraryInDir++;
                        }
                    }
                    auto dcIt = libIndex.dirCounts.find(candKey);
                    if (dcIt != libIndex.dirCounts.end()) {
                        s.directCount = dcIt->second.second;
                    }
                    int matched = s.diskMatched > 0 ? s.diskMatched : s.libMatched;
                    s.extraInLibrary = std::max(0, s.libraryInDir - matched);
                    s.isCloudMusicLeaf = leafLower(candPath) == "cloudmusic";

                    if (s.diskMatched <= 0 && s.libMatched <= 0) {
                        continue;
                    }
                    if (!foundBest) {
                        best = std::move(s);
                        foundBest = true;
                        continue;
                    }
                    auto better = [](const Score& a, const Score& b) {
                        if (a.diskMatched != b.diskMatched) {
                            return a.diskMatched > b.diskMatched;
                        }
                        if (a.libMatched != b.libMatched) {
                            return a.libMatched > b.libMatched;
                        }
                        if (a.extraInLibrary != b.extraInLibrary) {
                            return a.extraInLibrary < b.extraInLibrary;
                        }
                        if (a.directCount != b.directCount) {
                            return a.directCount > b.directCount;
                        }
                        if (a.isCloudMusicLeaf != b.isCloudMusicLeaf) {
                            return a.isCloudMusicLeaf;
                        }
                        return a.key.size() > b.key.size();
                    };
                    if (better(s, best)) {
                        best = std::move(s);
                    }
                }
                if (foundBest) {
                    out.dir = std::move(best.path);
                    out.matchedOffline = best.diskMatched > 0 ? best.diskMatched : best.libMatched;
                    out.libraryInDir = best.libraryInDir;
                }
            } else if (!libIndex.dirCounts.empty()) {
                for (const auto& [dirKey, info] : libIndex.dirCounts) {
                    addCandidate(info.first);
                    std::filesystem::path parent = info.first.parent_path();
                    if (!parent.empty() && parent != info.first) {
                        addCandidate(parent);
                    }
                }
                std::unordered_map<std::string, int> foldedCounts;
                for (const auto& [dirKey, info] : libIndex.dirCounts) {
                    std::string targetKey = dirKey;
                    if (leafLower(info.first) == "vipsongsdownload") {
                        std::filesystem::path parent = info.first.parent_path().lexically_normal().make_preferred();
                        std::string parentKey = normalizeDirKey(parent);
                        if (!parentKey.empty() && candidates.find(parentKey) != candidates.end()) {
                            targetKey = std::move(parentKey);
                        }
                    }
                    foldedCounts[targetKey] += info.second;
                }
                std::string bestKey;
                int bestCount = -1;
                bool bestLeaf = false;
                for (const auto& [candKey, count] : foldedCounts) {
                    auto cIt = candidates.find(candKey);
                    if (cIt == candidates.end()) {
                        continue;
                    }
                    bool isLeaf = leafLower(cIt->second) == "cloudmusic";
                    if (count > bestCount || (count == bestCount && isLeaf && !bestLeaf) ||
                        (count == bestCount && isLeaf == bestLeaf && candKey.size() > bestKey.size())) {
                        bestKey = candKey;
                        bestCount = count;
                        bestLeaf = isLeaf;
                    }
                }
                if (!bestKey.empty()) {
                    out.dir = candidates[bestKey];
                    out.libraryInDir = bestCount;
                }
            }

            if (!partialErr.empty()) {
                out.error = std::move(partialErr);
            }

            if (!out.dir.empty() && out.error.empty() && libErr.empty() && webErr.empty() && !signature.empty()) {
                std::lock_guard<std::mutex> lock(cacheLock_);
                cachedDetectSignature_ = signature;
                cachedDetectedDir_ = out;
                cachedOfflineRelPaths_ = std::move(offlineRelPaths);
                hasCachedDetect_ = true;
            }
            return out;
        }

        DirValidation validateConfiguredDir(const std::filesystem::path& configuredDir, const DetectedDir& det,
                                            const std::vector<std::string>& offlineRelPaths) {
            DirValidation out;
            out.detectedDir = det.dir;
            out.missingOfficialClient = det.missingOfficialClient;
            std::error_code ec;

            if (configuredDir.empty()) {
                out.effectiveDir = det.dir;
                if (out.effectiveDir.empty() || !det.error.empty()) {
                    out.error = det.error;
                }
                return out;
            }

            std::filesystem::path normCfg = configuredDir.lexically_normal().make_preferred();
            if (!std::filesystem::is_directory(normCfg, ec)) {
                if (!det.dir.empty()) {
                    out.effectiveDir = det.dir;
                    out.usedDetectedFallback = true;
                    out.warning = "设置的官方下载目录不存在，已回退使用自动识别目录：" + Text::fromPath(det.dir);
                    out.error = det.error;
                } else {
                    out.missingOfficialClient = false;
                    out.error = joinErrors("指定的官方下载目录不存在，请在设置中重新选择", det.error);
                }
                return out;
            }

            if (!det.dir.empty()) {
                std::string cfgKey = normalizeDirKey(normCfg);
                std::string detKey = normalizeDirKey(det.dir);
                if (cfgKey == detKey) {
                    out.effectiveDir = std::move(normCfg);
                    out.error = det.error;
                    return out;
                }
                if (isUnderDirectory(detKey, cfgKey)) {
                    out.effectiveDir = det.dir;
                    out.usedDetectedFallback = true;
                    out.warning = "所选目录为官方下载目录的上级目录，已自动修正为：" + Text::fromPath(det.dir);
                    out.error = det.error;
                    return out;
                }
                if (isUnderDirectory(cfgKey, detKey)) {
                    out.effectiveDir = det.dir;
                    out.usedDetectedFallback = true;
                    out.warning = "所选目录为官方下载子目录，可能导致相对路径解析失败，已自动修正为：" +
                            Text::fromPath(det.dir);
                    out.error = det.error;
                    return out;
                }
                if (det.matchedOffline > 0 && !offlineRelPaths.empty() &&
                    !hasAnyStrictOfflineDiskMatch(normCfg, cfgKey, offlineRelPaths)) {
                    out.effectiveDir = det.dir;
                    out.usedDetectedFallback = true;
                    out.warning = "所选目录未匹配到官方下载记录，已回退使用自动识别目录：" + Text::fromPath(det.dir);
                    out.error = det.error;
                    return out;
                }
            }

            out.effectiveDir = std::move(normCfg);
            out.error = det.error;
            return out;
        }

        ImportResult buildImportFromLoaded(const std::filesystem::path& rootDir, const std::string& rootDirKey,
                                           const std::string& signature, bool hasLib, sqlite3* libDb,
                                           const std::string& initialLibErr, bool hasWeb, bool webOk,
                                           const std::string& webErr, std::vector<OfflineEntry> offlineEntries,
                                           int offlineTrackCount) {
            ImportResult result;
            result.offlineTrackCount = offlineTrackCount;
            std::error_code ec;
            std::int64_t ts = LocalDatabase::nowMs();
            std::unordered_map<std::string, OfficialTrack> byPathKey;
            bool libOk = false;
            std::string libErr = initialLibErr;
            if (hasLib && libDb != nullptr) {
                libOk = readLibraryDb(libDb, rootDirKey, ts, byPathKey, result.libraryTrackCount, libErr);
            }

            if ((!hasLib || !libOk) && (!hasWeb || !webOk)) {
                result.available = false;
                result.error = joinErrors(libErr, webErr);
                return result;
            }
            result.available = true;
            result.error = joinErrors(hasLib && !libOk ? libErr : std::string(),
                                      hasWeb && !webOk ? webErr : std::string());

            std::filesystem::path leafPath =
                    rootDir.has_filename() ? rootDir.filename() : rootDir.parent_path().filename();
            std::string rootLeaf = lowerAscii(Text::fromPath(leafPath));

            for (OfflineEntry& entry : offlineEntries) {
                std::string relUtf8 = stripLeadingSlashes(entry.relPath);
                if (relUtf8.empty()) {
                    continue;
                }
                std::filesystem::path resolvedPath;
                std::filesystem::path relFs = Text::toPath(relUtf8);
                std::filesystem::path candidate = (rootDir / relFs).lexically_normal().make_preferred();
                if (isUnderDirectory(LocalDatabase::normalizePathKey(candidate), rootDirKey) &&
                    std::filesystem::is_regular_file(candidate, ec)) {
                    resolvedPath = std::move(candidate);
                } else {
                    auto partIt = relFs.begin();
                    if (partIt != relFs.end()) {
                        std::string firstSeg = lowerAscii(Text::fromPath(*partIt));
                        ++partIt;
                        if (partIt != relFs.end() && !rootLeaf.empty() && firstSeg == rootLeaf) {
                            std::filesystem::path restRel;
                            for (; partIt != relFs.end(); ++partIt) {
                                restRel /= *partIt;
                            }
                            std::filesystem::path subCandidate = (rootDir / restRel).lexically_normal().make_preferred();
                            if (isUnderDirectory(LocalDatabase::normalizePathKey(subCandidate), rootDirKey) &&
                                std::filesystem::is_regular_file(subCandidate, ec)) {
                                resolvedPath = std::move(subCandidate);
                            }
                        }
                    }
                }
                if (resolvedPath.empty()) {
                    continue;
                }

                std::string pathKey = LocalDatabase::normalizePathKey(resolvedPath);
                auto it = byPathKey.find(pathKey);
                if (it != byPathKey.end()) {
                    OfficialTrack& existing = it->second;
                    existing.fromOfflineTrack = true;
                    if (existing.md5.empty()) {
                        existing.md5 = std::move(entry.md5);
                    }
                    if (existing.format.empty()) {
                        existing.format = !entry.format.empty() ? entry.format : extensionFormat(resolvedPath);
                    }
                    if (existing.bitrateKbps <= 0) {
                        existing.bitrateKbps = entry.bitrateKbps;
                    }
                    if (existing.fileSize <= 0) {
                        existing.fileSize = entry.fileSize;
                    }
                    if (existing.cloudTrack) {
                        mergeCloudTrack(*existing.cloudTrack, entry.cloudTrack);
                    } else {
                        existing.cloudTrack = std::move(entry.cloudTrack);
                    }
                    if (existing.durationMs <= 0 && existing.cloudTrack && existing.cloudTrack->durationMs > 0) {
                        existing.durationMs = existing.cloudTrack->durationMs;
                    }
                } else {
                    OfficialTrack item;
                    item.path = Text::fromPath(resolvedPath);
                    item.pathKey = pathKey;
                    item.parentDir = Text::fromPath(resolvedPath.parent_path());
                    item.songId = entry.songId;
                    item.fileSize = entry.fileSize;
                    item.durationMs = entry.cloudTrack.durationMs;
                    item.bitrateKbps = entry.bitrateKbps;
                    item.format = !entry.format.empty() ? std::move(entry.format) : extensionFormat(resolvedPath);
                    item.md5 = std::move(entry.md5);
                    item.fromOfflineTrack = true;
                    item.cloudTrack = std::move(entry.cloudTrack);
                    byPathKey[pathKey] = std::move(item);
                }
            }

            result.tracks.reserve(byPathKey.size());
            for (auto& [key, track] : byPathKey) {
                result.tracks.push_back(std::move(track));
            }

            if (result.available && result.error.empty() && !signature.empty()) {
                std::lock_guard<std::mutex> lock(cacheLock_);
                cachedSignature_ = signature;
                cachedImportResult_ = result;
                hasCachedImport_ = true;
            }
            return result;
        }

        bool tryGetCachedDetect(const std::string& signature, DetectedDir& outDet,
                                std::vector<std::string>& outRelPaths) {
            if (signature.empty()) {
                return false;
            }
            std::error_code ec;
            std::lock_guard<std::mutex> lock(cacheLock_);
            if (!hasCachedDetect_ || signature != cachedDetectSignature_ || cachedDetectedDir_.dir.empty()) {
                return false;
            }
            if (!std::filesystem::is_directory(cachedDetectedDir_.dir, ec)) {
                hasCachedDetect_ = false;
                cachedDetectSignature_.clear();
                cachedDetectedDir_ = {};
                cachedOfflineRelPaths_.clear();
                return false;
            }
            outDet = cachedDetectedDir_;
            outRelPaths = cachedOfflineRelPaths_;
            return true;
        }

        bool tryGetCachedImport(const std::string& importSignature, ImportResult& outImport) {
            if (importSignature.empty()) {
                return false;
            }
            std::lock_guard<std::mutex> lock(cacheLock_);
            if (hasCachedImport_ && importSignature == cachedSignature_) {
                outImport = cachedImportResult_;
                return true;
            }
            return false;
        }
#endif
    }

    std::filesystem::path officialLibraryDirectory() {
#if defined(_WIN32)
        PWSTR raw = nullptr;
        std::filesystem::path base;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)) && raw != nullptr) {
            base = std::filesystem::path(raw);
        }
        CoTaskMemFree(raw);
        if (base.empty()) {
            if (const wchar_t* env = _wgetenv(L"LOCALAPPDATA")) {
                base = std::filesystem::path(env);
            }
        }
        if (base.empty()) {
            return {};
        }
        return base / "NetEase" / "CloudMusic" / "Library";
#else
        return {};
#endif
    }

    void cleanupStaleTempDirs() {
        std::lock_guard<std::mutex> loadGuard(loadLock_);
        std::error_code ec;
        std::filesystem::path tmpRoot = Paths::cacheDirectory() / "ncm_import_tmp";
        if (!std::filesystem::is_directory(tmpRoot, ec)) {
            return;
        }
        std::vector<std::filesystem::path> stale;
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(tmpRoot, ec)) {
            std::string name = Text::fromPath(entry.path().filename());
            if (name.rfind("run_", 0) == 0) {
                stale.push_back(entry.path());
            }
        }
        for (const std::filesystem::path& p : stale) {
            std::filesystem::remove_all(p, ec);
        }
        if (std::filesystem::exists(tmpRoot, ec) && std::filesystem::is_empty(tmpRoot, ec)) {
            std::filesystem::remove(tmpRoot, ec);
        }
    }

    DetectedDir detectDownloadDirectory() {
        DetectedDir out;
#if !defined(_WIN32)
        return out;
#else
        std::error_code ec;
        std::filesystem::path libDir = officialLibraryDirectory();
        if (libDir.empty() || !std::filesystem::is_directory(libDir, ec)) {
            out.missingOfficialClient = true;
            out.error = "Official NetEase Library directory not found";
            return out;
        }

        std::lock_guard<std::mutex> loadGuard(loadLock_);
        std::string signature = computeLibrarySignature(libDir);
        std::vector<std::string> cachedRels;
        if (tryGetCachedDetect(signature, out, cachedRels)) {
            return out;
        }

        std::filesystem::path tmpRoot = Paths::cacheDirectory() / "ncm_import_tmp";
        std::uint64_t seq = tempCounter_.fetch_add(1) + 1;
        std::filesystem::path runDir =
                tmpRoot / ("run_" + std::to_string(LocalDatabase::nowMs()) + "_" + std::to_string(seq));
        if (!std::filesystem::create_directories(runDir, ec) && !std::filesystem::is_directory(runDir, ec)) {
            out.error = "Failed to create temp snapshot directory";
            return out;
        }
        TempDirGuard guard(tmpRoot, runDir);

        std::filesystem::path libCopy = runDir / "library.dat";
        std::filesystem::path webCopy = runDir / "webdb.dat";
        bool libSrcExists = false;
        bool webSrcExists = false;
        bool hasLib = copySnapshotFiles(libDir / "library.dat", libCopy, libSrcExists);
        bool hasWeb = copySnapshotFiles(libDir / "webdb.dat", webCopy, webSrcExists);
        if (!hasLib && !hasWeb) {
            out.missingOfficialClient = !libSrcExists && !webSrcExists;
            out.error = out.missingOfficialClient ? "No official NetEase databases found"
                                                  : "Failed to copy official NetEase database snapshots";
            return out;
        }

        LibraryIndexData libIndex;
        bool libOk = false;
        std::string libErr;
        {
            SqliteGuard libDb(hasLib ? openSnapshotDb(libCopy) : nullptr);
            if (hasLib) {
                if (libDb.get() == nullptr) {
                    libErr = "无法打开官方库快照 library.dat";
                } else {
                    libOk = readLibraryDirsAndFiles(libDb.get(), libIndex, libErr);
                }
            }
        }

        std::vector<OfflineEntry> offlineEntries;
        int offlineCount = 0;
        bool webOk = false;
        std::string webErr;
        if (hasWeb) {
            webOk = readWebDb(webCopy, LocalDatabase::nowMs(), offlineEntries, offlineCount, webErr);
        }

        return detectFromLoadedData(signature, hasLib, libOk, libErr, libIndex, hasWeb, webOk, webErr, offlineEntries);
#endif
    }

    DirValidation resolveDownloadDirectory(const std::filesystem::path& configuredDir) {
        DirValidation out;
#if !defined(_WIN32)
        (void) configuredDir;
        return out;
#else
        DetectedDir det = detectDownloadDirectory();
        std::vector<std::string> relPaths;
        {
            std::lock_guard<std::mutex> lock(cacheLock_);
            if (hasCachedDetect_) {
                relPaths = cachedOfflineRelPaths_;
            }
        }
        return validateConfiguredDir(configuredDir, det, relPaths);
#endif
    }

    ImportResult load(const std::filesystem::path& downloadDir) {
        ImportResult result;
#if !defined(_WIN32)
        (void) downloadDir;
        return result;
#else
        std::error_code ec;
        if (downloadDir.empty() || !std::filesystem::is_directory(downloadDir, ec)) {
            result.error = "Official NetEase download directory not configured or missing";
            return result;
        }

        std::filesystem::path rootDir = downloadDir.lexically_normal().make_preferred();
        std::string rootDirKey = normalizeDirKey(rootDir);
        if (rootDirKey.empty()) {
            result.error = "Official NetEase download directory is invalid";
            return result;
        }

        std::filesystem::path libDir = officialLibraryDirectory();
        if (libDir.empty() || !std::filesystem::is_directory(libDir, ec)) {
            result.missingOfficialClient = true;
            result.error = "Official NetEase Library directory not found";
            return result;
        }

        std::lock_guard<std::mutex> loadGuard(loadLock_);
        std::string baseSignature = computeLibrarySignature(libDir);
        std::string signature = baseSignature.empty() ? std::string() : (baseSignature + "|dir=" + rootDirKey);
        if (tryGetCachedImport(signature, result)) {
            return result;
        }

        std::filesystem::path tmpRoot = Paths::cacheDirectory() / "ncm_import_tmp";
        std::uint64_t seq = tempCounter_.fetch_add(1) + 1;
        std::filesystem::path runDir =
                tmpRoot / ("run_" + std::to_string(LocalDatabase::nowMs()) + "_" + std::to_string(seq));
        if (!std::filesystem::create_directories(runDir, ec) && !std::filesystem::is_directory(runDir, ec)) {
            result.error = "Failed to create temp snapshot directory";
            return result;
        }
        TempDirGuard guard(tmpRoot, runDir);

        std::filesystem::path libCopy = runDir / "library.dat";
        std::filesystem::path webCopy = runDir / "webdb.dat";
        bool libSrcExists = false;
        bool webSrcExists = false;
        bool hasLib = copySnapshotFiles(libDir / "library.dat", libCopy, libSrcExists);
        bool hasWeb = copySnapshotFiles(libDir / "webdb.dat", webCopy, webSrcExists);
        if (!hasLib && !hasWeb) {
            result.missingOfficialClient = !libSrcExists && !webSrcExists;
            result.error = result.missingOfficialClient ? "No official NetEase databases found"
                                                        : "Failed to copy official NetEase database snapshots";
            return result;
        }

        SqliteGuard libDb(hasLib ? openSnapshotDb(libCopy) : nullptr);
        std::string libErr = (hasLib && libDb.get() == nullptr) ? "无法打开官方库快照 library.dat" : std::string();

        std::vector<OfflineEntry> offlineEntries;
        int offlineCount = 0;
        bool webOk = false;
        std::string webErr;
        if (hasWeb) {
            webOk = readWebDb(webCopy, LocalDatabase::nowMs(), offlineEntries, offlineCount, webErr);
        }

        return buildImportFromLoaded(rootDir, rootDirKey, signature, hasLib, libDb.get(), libErr, hasWeb, webOk, webErr,
                                     std::move(offlineEntries), offlineCount);
#endif
    }

    ResolveAndLoadResult resolveAndLoad(const std::filesystem::path& configuredDir) {
        ResolveAndLoadResult bundle;
#if !defined(_WIN32)
        (void) configuredDir;
        return bundle;
#else
        std::error_code ec;
        std::filesystem::path libDir = officialLibraryDirectory();
        if (libDir.empty() || !std::filesystem::is_directory(libDir, ec)) {
            bundle.validation.missingOfficialClient = true;
            bundle.validation.error = "Official NetEase Library directory not found";
            bundle.import.missingOfficialClient = true;
            bundle.import.error = bundle.validation.error;
            return bundle;
        }

        std::lock_guard<std::mutex> loadGuard(loadLock_);
        std::string baseSignature = computeLibrarySignature(libDir);

        DetectedDir det;
        std::vector<std::string> cachedRelPaths;
        bool detectCached = tryGetCachedDetect(baseSignature, det, cachedRelPaths);
        if (detectCached) {
            bundle.validation = validateConfiguredDir(configuredDir, det, cachedRelPaths);
            if (bundle.validation.effectiveDir.empty()) {
                return bundle;
            }
            std::filesystem::path rootDir = bundle.validation.effectiveDir.lexically_normal().make_preferred();
            std::string rootDirKey = normalizeDirKey(rootDir);
            std::string importSig =
                    (baseSignature.empty() || rootDirKey.empty()) ? std::string() : (baseSignature + "|dir=" + rootDirKey);
            if (tryGetCachedImport(importSig, bundle.import)) {
                bundle.import.error = joinErrors(bundle.import.error, bundle.validation.error);
                return bundle;
            }
        }

        std::filesystem::path tmpRoot = Paths::cacheDirectory() / "ncm_import_tmp";
        std::uint64_t seq = tempCounter_.fetch_add(1) + 1;
        std::filesystem::path runDir =
                tmpRoot / ("run_" + std::to_string(LocalDatabase::nowMs()) + "_" + std::to_string(seq));
        if (!std::filesystem::create_directories(runDir, ec) && !std::filesystem::is_directory(runDir, ec)) {
            bundle.validation.error = joinErrors(bundle.validation.error, "Failed to create temp snapshot directory");
            bundle.import.error = bundle.validation.error;
            return bundle;
        }
        TempDirGuard guard(tmpRoot, runDir);

        std::filesystem::path libCopy = runDir / "library.dat";
        std::filesystem::path webCopy = runDir / "webdb.dat";
        bool libSrcExists = false;
        bool webSrcExists = false;
        bool hasLib = copySnapshotFiles(libDir / "library.dat", libCopy, libSrcExists);
        bool hasWeb = copySnapshotFiles(libDir / "webdb.dat", webCopy, webSrcExists);
        if (!hasLib && !hasWeb) {
            bool missing = !libSrcExists && !webSrcExists;
            std::string err = missing ? "No official NetEase databases found"
                                      : "Failed to copy official NetEase database snapshots";
            if (!detectCached) {
                bundle.validation.missingOfficialClient = missing;
                bundle.validation.error = err;
            }
            bundle.import.missingOfficialClient = missing;
            bundle.import.error = err;
            return bundle;
        }

        SqliteGuard libDb(hasLib ? openSnapshotDb(libCopy) : nullptr);
        std::string libErr = (hasLib && libDb.get() == nullptr) ? "无法打开官方库快照 library.dat" : std::string();

        std::vector<OfflineEntry> offlineEntries;
        int offlineCount = 0;
        bool webOk = false;
        std::string webErr;
        if (hasWeb) {
            webOk = readWebDb(webCopy, LocalDatabase::nowMs(), offlineEntries, offlineCount, webErr);
        }

        if (!detectCached) {
            LibraryIndexData libIndex;
            bool libOk = false;
            std::string libDirErr = libErr;
            if (hasLib && libDb.get() != nullptr) {
                libOk = readLibraryDirsAndFiles(libDb.get(), libIndex, libDirErr);
            }
            det = detectFromLoadedData(baseSignature, hasLib, libOk, libDirErr, libIndex, hasWeb, webOk, webErr,
                                       offlineEntries);
            std::vector<std::string> relPaths;
            relPaths.reserve(offlineEntries.size());
            for (const OfflineEntry& e : offlineEntries) {
                if (!e.relPath.empty()) {
                    relPaths.push_back(e.relPath);
                }
            }
            bundle.validation = validateConfiguredDir(configuredDir, det, relPaths);
        }

        if (bundle.validation.effectiveDir.empty()) {
            return bundle;
        }

        std::filesystem::path rootDir = bundle.validation.effectiveDir.lexically_normal().make_preferred();
        std::string rootDirKey = normalizeDirKey(rootDir);
        if (rootDirKey.empty()) {
            bundle.import.error = joinErrors("Official NetEase download directory is invalid", bundle.validation.error);
            return bundle;
        }

        std::string importSig = baseSignature.empty() ? std::string() : (baseSignature + "|dir=" + rootDirKey);
        if (!tryGetCachedImport(importSig, bundle.import)) {
            bundle.import = buildImportFromLoaded(rootDir, rootDirKey, importSig, hasLib, libDb.get(), libErr, hasWeb,
                                                  webOk, webErr, std::move(offlineEntries), offlineCount);
        }
        bundle.import.error = joinErrors(bundle.import.error, bundle.validation.error);
        return bundle;
#endif
    }
}
