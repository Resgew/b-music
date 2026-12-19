#include "app/music/OfficialNeteaseImporter.h"
#include "app/system/Paths.h"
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
        std::vector<std::filesystem::path> cachedDirs_;
        bool cachePopulated_ = false;
        std::string cachedSignature_;
        ImportResult cachedImportResult_;
        bool hasCachedImport_ = false;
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

        bool copySnapshotFiles(const std::filesystem::path& srcDb, const std::filesystem::path& dstDb) {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(srcDb, ec)) {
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

        void readLibraryDb(const std::filesystem::path& dbPath, std::int64_t ts,
                           std::unordered_map<std::string, OfficialTrack>& byPathKey,
                           std::unordered_map<std::int64_t, std::vector<std::string>>& libFilesByTid,
                           std::unordered_map<std::string, int>& parentDirCounts,
                           std::unordered_map<std::string, std::string>& parentDirOriginals,
                           int& trackCount) {
            sqlite3* db = openSnapshotDb(dbPath);
            if (db == nullptr) {
                return;
            }
            sqlite3_stmt* stmt = nullptr;
            constexpr const char* SQL =
                    "SELECT file, tid, title, artist, album, duration, bitrate, filesize, parentdir, track, ignored "
                    "FROM track;";
            if (sqlite3_prepare_v2(db, SQL, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
                sqlite3_close_v2(db);
                return;
            }

            while (sqlite3_step(stmt) == SQLITE_ROW) {
                int ignored = sqlite3_column_int(stmt, 10);
                if (ignored != 0) {
                    continue;
                }
                std::string filePath = stmtText(stmt, 0);
                if (filePath.empty()) {
                    continue;
                }
                std::string parentDir = stmtText(stmt, 8);
                if (parentDir.empty()) {
                    parentDir = Text::fromPath(Text::toPath(filePath).parent_path());
                }
                if (!parentDir.empty()) {
                    std::string pKey = LocalDatabase::normalizePathKey(parentDir);
                    parentDirCounts[pKey]++;
                    parentDirOriginals.try_emplace(pKey, parentDir);
                }

                std::string tidText = stmtText(stmt, 1);
                std::int64_t songId = parseInt64String(tidText);
                if (songId <= 0) {
                    songId = sqlite3_column_int64(stmt, 1);
                }
                if (songId <= 0) {
                    continue;
                }

                libFilesByTid[songId].push_back(filePath);
                trackCount++;

                std::filesystem::path fsPath = Text::toPath(filePath);
                std::string pathKey = LocalDatabase::normalizePathKey(fsPath);
                if (pathKey.empty()) {
                    continue;
                }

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

            sqlite3_finalize(stmt);
            sqlite3_close_v2(db);
        }

        void readWebDb(const std::filesystem::path& dbPath, std::int64_t ts, std::vector<OfflineEntry>& out,
                       int& offlineCount) {
            sqlite3* db = openSnapshotDb(dbPath);
            if (db == nullptr) {
                return;
            }
            sqlite3_stmt* stmt = nullptr;
            constexpr const char* SQL =
                    "SELECT type, state, newRelativePath, trackName, artistName, albumName, size, id, jsonStr "
                    "FROM offlineTrack WHERE state = 4;";
            if (sqlite3_prepare_v2(db, SQL, -1, &stmt, nullptr) != SQLITE_OK || stmt == nullptr) {
                sqlite3_close_v2(db);
                return;
            }

            while (sqlite3_step(stmt) == SQLITE_ROW) {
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

            sqlite3_finalize(stmt);
            sqlite3_close_v2(db);
        }

        std::vector<std::filesystem::path> deriveDownloadDirs(
                const std::vector<OfflineEntry>& offlineEntries,
                const std::unordered_map<std::int64_t, std::vector<std::string>>& libFilesByTid,
                const std::unordered_map<std::string, int>& parentDirCounts,
                const std::unordered_map<std::string, std::string>& parentDirOriginals) {
            std::unordered_map<std::string, int> rootScores;
            std::unordered_map<std::string, std::filesystem::path> rootPaths;

            auto addCandidate = [&](const std::filesystem::path& dir, int weight) {
                std::error_code ec;
                if (dir.empty() || !std::filesystem::is_directory(dir, ec)) {
                    return;
                }
                std::filesystem::path normalized = dir.lexically_normal().make_preferred();
                std::string key = LocalDatabase::normalizePathKey(normalized);
                if (key.empty()) {
                    return;
                }
                rootScores[key] += weight;
                rootPaths.try_emplace(key, std::move(normalized));
            };

            for (const OfflineEntry& entry : offlineEntries) {
                if (entry.relPath.empty()) {
                    continue;
                }
                auto found = libFilesByTid.find(entry.songId);
                if (found == libFilesByTid.end()) {
                    continue;
                }
                std::string relNorm = LocalDatabase::normalizePathKey(Text::toPath(entry.relPath));
                if (relNorm.empty()) {
                    continue;
                }
                std::string suffix = "\\" + relNorm;
                for (const std::string& full : found->second) {
                    std::string fullNorm = LocalDatabase::normalizePathKey(Text::toPath(full));
                    if (fullNorm.size() <= suffix.size()) {
                        continue;
                    }
                    if (fullNorm.compare(fullNorm.size() - suffix.size(), suffix.size(), suffix) == 0) {
                        std::filesystem::path fullPath = Text::toPath(full).lexically_normal().make_preferred();
                        std::string fullUtf8 = Text::fromPath(fullPath);
                        size_t cut = fullUtf8.size() >= suffix.size() ? fullUtf8.size() - suffix.size() : 0;
                        if (cut > 0) {
                            addCandidate(Text::toPath(fullUtf8.substr(0, cut)), 10);
                        }
                    }
                }
            }

            std::vector<std::filesystem::path> vipDirs;
            for (const auto& [pKey, count] : parentDirCounts) {
                auto origIt = parentDirOriginals.find(pKey);
                if (origIt == parentDirOriginals.end()) {
                    continue;
                }
                std::filesystem::path dir = Text::toPath(origIt->second);
                std::string leaf = lowerAscii(Text::fromPath(dir.filename()));
                if (leaf == "vipsongsdownload") {
                    std::filesystem::path parent = dir.parent_path();
                    if (!parent.empty()) {
                        addCandidate(parent, count * 2);
                    }
                    vipDirs.push_back(dir);
                }
            }

            if (rootPaths.empty()) {
                for (const auto& [pKey, count] : parentDirCounts) {
                    if (pKey.find("cloudmusic") == std::string::npos) {
                        continue;
                    }
                    auto origIt = parentDirOriginals.find(pKey);
                    if (origIt != parentDirOriginals.end()) {
                        addCandidate(Text::toPath(origIt->second), count);
                    }
                }
            }

            std::vector<std::pair<std::string, int>> ranked(rootScores.begin(), rootScores.end());
            std::sort(ranked.begin(), ranked.end(),
                      [](const auto& a, const auto& b) { return a.second > b.second; });

            int maxScore = ranked.empty() ? 0 : ranked.front().second;
            std::vector<std::filesystem::path> dirs;
            std::unordered_set<std::string> seen;
            for (const auto& [key, score] : ranked) {
                bool keep = (maxScore >= 10)
                        ? (score >= 10 && score * 4 >= maxScore)
                        : (score == maxScore);
                if (!keep && key.find("cloudmusic") != std::string::npos && score * 10 >= maxScore) {
                    keep = true;
                }
                if (keep && seen.insert(key).second) {
                    dirs.push_back(rootPaths[key]);
                }
            }

            for (const std::filesystem::path& vip : vipDirs) {
                std::error_code ec;
                if (!std::filesystem::is_directory(vip, ec)) {
                    continue;
                }
                std::string vipKey = LocalDatabase::normalizePathKey(vip);
                std::string parentKey = LocalDatabase::normalizePathKey(vip.parent_path());
                if (seen.find(parentKey) == seen.end() && seen.insert(vipKey).second) {
                    dirs.push_back(vip.lexically_normal().make_preferred());
                }
            }

            return dirs;
        }

        std::string computeLibrarySignature(const std::filesystem::path& libDir) {
            std::string sig;
            std::error_code ec;
            for (const char* baseName : {"library.dat", "webdb.dat"}) {
                for (const char* suffix : {"", "-wal", "-shm", "-journal"}) {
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

    std::vector<std::filesystem::path> cachedDownloadDirectories() {
        std::lock_guard<std::mutex> guard(cacheLock_);
        return cachedDirs_;
    }

    std::vector<std::filesystem::path> detectDownloadDirectories() {
        {
            std::lock_guard<std::mutex> guard(cacheLock_);
            if (cachePopulated_) {
                return cachedDirs_;
            }
        }
        return load().downloadDirs;
    }

    ImportResult load() {
        ImportResult result;
#if !defined(_WIN32)
        return result;
#else
        std::filesystem::path libDir = officialLibraryDirectory();
        std::error_code ec;
        if (libDir.empty() || !std::filesystem::is_directory(libDir, ec)) {
            result.error = "Official NetEase Library directory not found";
            return result;
        }

        std::lock_guard<std::mutex> loadGuard(loadLock_);
        std::string signature = computeLibrarySignature(libDir);
        if (!signature.empty()) {
            std::lock_guard<std::mutex> lock(cacheLock_);
            if (hasCachedImport_ && signature == cachedSignature_) {
                return cachedImportResult_;
            }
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
        bool hasLib = copySnapshotFiles(libDir / "library.dat", libCopy);
        bool hasWeb = copySnapshotFiles(libDir / "webdb.dat", webCopy);
        if (!hasLib && !hasWeb) {
            result.error = "No readable official NetEase databases found";
            return result;
        }

        result.available = true;
        std::int64_t ts = LocalDatabase::nowMs();

        std::unordered_map<std::string, OfficialTrack> byPathKey;
        std::unordered_map<std::int64_t, std::vector<std::string>> libFilesByTid;
        std::unordered_map<std::string, int> parentDirCounts;
        std::unordered_map<std::string, std::string> parentDirOriginals;

        if (hasLib) {
            readLibraryDb(libCopy, ts, byPathKey, libFilesByTid, parentDirCounts, parentDirOriginals,
                          result.libraryTrackCount);
        }

        std::vector<OfflineEntry> offlineEntries;
        if (hasWeb) {
            readWebDb(webCopy, ts, offlineEntries, result.offlineTrackCount);
        }

        result.downloadDirs = deriveDownloadDirs(offlineEntries, libFilesByTid, parentDirCounts, parentDirOriginals);

        for (OfflineEntry& entry : offlineEntries) {
            if (entry.relPath.empty()) {
                continue;
            }
            std::filesystem::path resolvedPath;
            std::filesystem::path relFs = Text::toPath(entry.relPath);
            for (const std::filesystem::path& root : result.downloadDirs) {
                std::filesystem::path candidate = root / relFs;
                if (std::filesystem::is_regular_file(candidate, ec)) {
                    resolvedPath = candidate.lexically_normal().make_preferred();
                    break;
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

        {
            std::lock_guard<std::mutex> lock(cacheLock_);
            cachedDirs_ = result.downloadDirs;
            cachePopulated_ = true;
            if (!signature.empty()) {
                cachedSignature_ = std::move(signature);
                cachedImportResult_ = result;
                hasCachedImport_ = true;
            }
        }
        return result;
#endif
    }
}
