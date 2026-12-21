#include "app/music/LocalDatabase.h"
#include "app/music/LocalIndex.h"
#include "app/music/OfficialNeteaseImporter.h"
#include "app/player/FileStream.h"
#include "app/player/Player.h"
#include "app/system/Text.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include <sqlite3.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

namespace {
    int failures = 0;

    void check(bool cond, const char* expr, int line) {
        if (!cond) {
            std::cerr << "[FAIL] line " << line << ": " << expr << std::endl;
            failures++;
        }
    }

#define CHECK(expr) check((expr), #expr, __LINE__)

    class TempDir {
    public:
        explicit TempDir(const std::string& name) {
            auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            path_ = std::filesystem::temp_directory_path() / ("b_music_test_" + name + "_" + std::to_string(stamp));
            std::error_code ec;
            std::filesystem::remove_all(path_, ec);
            std::filesystem::create_directories(path_, ec);
        }

        ~TempDir() {
            std::error_code ec;
            std::filesystem::remove_all(path_, ec);
        }

        const std::filesystem::path& path() const { return path_; }

    private:
        std::filesystem::path path_;
    };

    bool waitForIndex(int minRevision, int timeoutMs = 5000) {
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            LocalIndex::poll();
            if (LocalIndex::ready() && LocalIndex::revision() >= minRevision) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

    LocalDatabase::FileRecord makeFile(const std::string& path, const std::string& ext, const std::string& format,
                                       int quality, int bitrateKbps, bool available = true,
                                       LocalDatabase::SourceKind kind = LocalDatabase::SourceKind::OfficialDb) {
        LocalDatabase::FileRecord rec;
        rec.path = path;
        rec.pathKey = LocalDatabase::normalizePathKey(path);
        rec.parentDir = Text::fromPath(Text::toPath(path).parent_path());
        rec.fileSize = 1024;
        rec.mtimeNs = 100;
        rec.ext = ext;
        rec.sourceKind = kind;
        rec.isNcm = (ext == ".ncm");
        rec.format = format;
        rec.qualityLevel = quality;
        rec.bitrateKbps = bitrateKbps;
        rec.durationMs = 180000;
        rec.available = available;
        rec.probed = true;
        rec.updatedAt = LocalDatabase::nowMs();
        return rec;
    }

    void test_normalize_relative_path() {
        std::filesystem::path relFs;
        std::string relKey;
        size_t depth = 0;

        CHECK(OfficialNeteaseImporter::normalizeRelativePath("song.flac", relFs, relKey, depth));
        CHECK(depth == 1);
        CHECK(relKey == "song.flac");

        CHECK(OfficialNeteaseImporter::normalizeRelativePath("\\/VipSongsDownload/Track.NCM", relFs, relKey, depth));
        CHECK(depth == 2);
#ifdef _WIN32
        CHECK(relKey == "vipsongsdownload\\track.ncm");
#else
        CHECK(relKey == "VipSongsDownload/Track.NCM");
#endif

        CHECK(OfficialNeteaseImporter::normalizeRelativePath("a/b/c.mp3", relFs, relKey, depth));
        CHECK(depth == 3);

        CHECK(!OfficialNeteaseImporter::normalizeRelativePath("", relFs, relKey, depth));
        CHECK(!OfficialNeteaseImporter::normalizeRelativePath(".", relFs, relKey, depth));
        CHECK(!OfficialNeteaseImporter::normalizeRelativePath("../secret.mp3", relFs, relKey, depth));
        CHECK(!OfficialNeteaseImporter::normalizeRelativePath("a/../b.mp3", relFs, relKey, depth));
        CHECK(!OfficialNeteaseImporter::normalizeRelativePath("///", relFs, relKey, depth));
#ifdef _WIN32
        CHECK(!OfficialNeteaseImporter::normalizeRelativePath("C:\\Music\\a.mp3", relFs, relKey, depth));
        CHECK(!OfficialNeteaseImporter::normalizeRelativePath("D:/a.mp3", relFs, relKey, depth));
#endif
    }

    void test_schema_migration() {
        TempDir dir("migrate");

        {
            std::filesystem::path dbPath = dir.path() / "fresh.db";
            LocalDatabase::Db db;
            CHECK(db.open(dbPath));
            CHECK(db.getMeta("schema_version") == std::to_string(LocalDatabase::SCHEMA_VERSION));
            db.close();

            LocalDatabase::Db reopen;
            CHECK(reopen.open(dbPath));
            CHECK(reopen.getMeta("schema_version") == std::to_string(LocalDatabase::SCHEMA_VERSION));
            reopen.close();
        }

        {
            std::filesystem::path dbPath = dir.path() / "v0.db";
            sqlite3* raw = nullptr;
            CHECK(sqlite3_open_v2(Text::fromPath(dbPath).c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                  nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw, "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);", nullptr, nullptr,
                               nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw, "INSERT INTO meta(key, value) VALUES('schema_version', '0');", nullptr, nullptr,
                               nullptr) == SQLITE_OK);
            sqlite3_close_v2(raw);

            LocalDatabase::Db db;
            CHECK(db.open(dbPath));
            CHECK(db.getMeta("schema_version") == std::to_string(LocalDatabase::SCHEMA_VERSION));
            std::vector<LocalDatabase::FileRecord> files = {
                    makeFile("C:\\Music\\migrated.flac", ".flac", "flac", (int) Player::Quality::Lossless, 900)};
            CHECK(db.upsertFilesBatch(files));
            CHECK(files[0].id > 0);
            db.close();
        }

        {
            std::filesystem::path dbPath = dir.path() / "future.db";
            sqlite3* raw = nullptr;
            CHECK(sqlite3_open_v2(Text::fromPath(dbPath).c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                  nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw, "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);", nullptr, nullptr,
                               nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw, "INSERT INTO meta(key, value) VALUES('schema_version', '999');", nullptr, nullptr,
                               nullptr) == SQLITE_OK);
            sqlite3_close_v2(raw);

            LocalDatabase::Db db;
            CHECK(!db.open(dbPath));
            CHECK(!db.lastError().empty());
            CHECK(!db.isOpen());

            CHECK(sqlite3_open_v2(Text::fromPath(dbPath).c_str(), &raw, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK);
            sqlite3_stmt* stmt = nullptr;
            CHECK(sqlite3_prepare_v2(raw, "SELECT value FROM meta WHERE key = 'schema_version';", -1, &stmt,
                                     nullptr) == SQLITE_OK);
            CHECK(sqlite3_step(stmt) == SQLITE_ROW);
            std::string ver((const char*) sqlite3_column_text(stmt, 0));
            CHECK(ver == "999");
            sqlite3_finalize(stmt);
            sqlite3_close_v2(raw);
        }

        {
            std::filesystem::path dbPath = dir.path() / "invalid.db";
            sqlite3* raw = nullptr;
            CHECK(sqlite3_open_v2(Text::fromPath(dbPath).c_str(), &raw, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                  nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw, "CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);", nullptr, nullptr,
                               nullptr) == SQLITE_OK);
            CHECK(sqlite3_exec(raw, "INSERT INTO meta(key, value) VALUES('schema_version', 'abc');", nullptr, nullptr,
                               nullptr) == SQLITE_OK);
            sqlite3_close_v2(raw);

            LocalDatabase::Db db;
            CHECK(!db.open(dbPath));
            CHECK(!db.lastError().empty());
        }
    }

    void test_cloud_vip_clearing() {
        TempDir dir("vip");
        LocalDatabase::Db db;
        CHECK(db.open(dir.path() / "test.db"));

        std::vector<LocalDatabase::FileRecord> files = {
                makeFile("C:\\Music\\vip.flac", ".flac", "flac", (int) Player::Quality::Lossless, 900)};
        CHECK(db.upsertFilesBatch(files));

        LocalDatabase::CloudTrackRecord c;
        c.songId = 42;
        c.name = "Test";
        c.vip = true;
        c.detailSynced = true;
        CHECK(db.upsertCloudTrack(c));

        LocalDatabase::BindingRecord b;
        b.fileId = files[0].id;
        b.songId = 42;
        b.bindSource = LocalDatabase::BindSource::OfficialDb;
        CHECK(db.upsertBinding(b));

        LocalDatabase::CloudTrackRecord unsynced;
        unsynced.songId = 42;
        unsynced.name = "Fallback";
        unsynced.vip = false;
        unsynced.detailSynced = false;
        CHECK(db.upsertCloudTrack(unsynced));
        auto afterUnsynced = db.loadByFileId(files[0].id);
        CHECK(afterUnsynced && afterUnsynced->cloud && afterUnsynced->cloud->vip == true);
        CHECK(afterUnsynced->cloud->name == "Test");

        LocalDatabase::CloudTrackRecord freeSynced;
        freeSynced.songId = 42;
        freeSynced.name = "Test";
        freeSynced.vip = false;
        freeSynced.detailSynced = true;
        CHECK(db.upsertCloudTrack(freeSynced));
        auto afterFree = db.loadByFileId(files[0].id);
        CHECK(afterFree && afterFree->cloud && afterFree->cloud->vip == false);

        db.close();
    }

    void test_binding_locked_and_manual() {
        TempDir dir("binding");
        LocalDatabase::Db db;
        CHECK(db.open(dir.path() / "test.db"));

        std::vector<LocalDatabase::FileRecord> files = {
                makeFile("C:\\Music\\lock.flac", ".flac", "flac", (int) Player::Quality::Lossless, 900)};
        CHECK(db.upsertFilesBatch(files));
        std::int64_t fid = files[0].id;

        LocalDatabase::BindingRecord auto1;
        auto1.fileId = fid;
        auto1.songId = 100;
        auto1.bindSource = LocalDatabase::BindSource::OfficialDb;
        auto1.locked = false;
        CHECK(db.upsertBinding(auto1));

        LocalDatabase::BindingRecord auto2;
        auto2.fileId = fid;
        auto2.songId = 200;
        auto2.bindSource = LocalDatabase::BindSource::Ncm163Key;
        auto2.locked = false;
        CHECK(db.upsertBinding(auto2));
        auto loaded = db.loadByFileId(fid);
        CHECK(loaded && loaded->binding && loaded->binding->songId == 200);

        LocalDatabase::CloudTrackRecord manualCloud;
        manualCloud.songId = 300;
        manualCloud.name = "Manual";
        manualCloud.detailSynced = true;
        CHECK(db.bindFileManual(fid, manualCloud, 1000));
        loaded = db.loadByFileId(fid);
        CHECK(loaded && loaded->binding && loaded->binding->songId == 300 && loaded->binding->locked &&
              loaded->binding->bindSource == LocalDatabase::BindSource::Manual);

        LocalDatabase::BindingRecord auto3;
        auto3.fileId = fid;
        auto3.songId = 400;
        auto3.bindSource = LocalDatabase::BindSource::OfficialDb;
        auto3.locked = false;
        CHECK(db.upsertBinding(auto3));
        loaded = db.loadByFileId(fid);
        CHECK(loaded && loaded->binding && loaded->binding->songId == 300 && loaded->binding->locked);

        CHECK(db.unbindFile(fid, 2000));
        loaded = db.loadByFileId(fid);
        CHECK(loaded && loaded->binding && loaded->binding->songId == 0 && loaded->binding->locked);

        CHECK(db.upsertBinding(auto3));
        loaded = db.loadByFileId(fid);
        CHECK(loaded && loaded->binding && loaded->binding->songId == 0 && loaded->binding->locked);

        LocalDatabase::CloudTrackRecord manualRebind;
        manualRebind.songId = 500;
        manualRebind.name = "Rebind";
        manualRebind.detailSynced = true;
        CHECK(db.bindFileManual(fid, manualRebind, 3000));
        loaded = db.loadByFileId(fid);
        CHECK(loaded && loaded->binding && loaded->binding->songId == 500 && loaded->binding->locked);

        db.close();
    }

    void test_snapshot_seq_state_machine() {
        LocalIndex::SnapshotSeqState s;
        s.mutationSeq = 2;
        s.commitSeq = 1;
        s.pendingForceCloudSyncSeq = 1;

        CHECK(!s.onSnapshot(1, 0));
        CHECK(s.droppedSnapshot);
        CHECK(!s.consumePendingForceCloudSync());

        s.onNoSnapshot(1, 1);
        CHECK(s.droppedSnapshot);
        CHECK(!s.consumePendingForceCloudSync());

        s.onNoSnapshot(2, 1);
        CHECK(!s.droppedSnapshot);
        CHECK(s.appliedCommitSeq == 1);
        CHECK(s.consumePendingForceCloudSync());
        CHECK(!s.consumePendingForceCloudSync());

        s.mutationSeq = 3;
        CHECK(s.onSnapshot(3, 2));
        CHECK(!s.droppedSnapshot);
        CHECK(s.appliedCommitSeq == 2);
    }

    void test_local_index_ranking_and_queries() {
        TempDir dir("index");
        std::filesystem::path dbPath = dir.path() / "index.db";
        LocalIndex::start(dbPath, false);
        CHECK(waitForIndex(1));

        LocalIndex::ScanCommit commit;
        const std::string pMp3 = "C:\\VirtualMusic\\song_a.mp3";
        const std::string pM4a = "C:\\VirtualMusic\\song_a.m4a";
        const std::string pNcm = "C:\\VirtualMusic\\song_a.ncm";
        const std::string pFlac = "C:\\VirtualMusic\\song_a.flac";
        const std::string pFlacLow = "C:\\VirtualMusic\\song_a_low.flac";
        const std::string pOwn = "C:\\VirtualMusic\\own_dl.flac";
        const std::string pZeroArtist = "C:\\VirtualMusic\\zero_artist.mp3";

        commit.files.push_back(makeFile(pMp3, ".mp3", "mp3", (int) Player::Quality::Exhigh, 320));
        commit.files.push_back(makeFile(pM4a, ".m4a", "m4a", (int) Player::Quality::Exhigh, 256));
        commit.files.push_back(makeFile(pNcm, ".ncm", "flac", (int) Player::Quality::Lossless, 900));
        commit.files.push_back(makeFile(pFlac, ".flac", "flac", (int) Player::Quality::Lossless, 950));
        commit.files.push_back(makeFile(pFlacLow, ".flac", "flac", (int) Player::Quality::Lossless, 800));
        commit.files.push_back(makeFile(pOwn, ".flac", "flac", (int) Player::Quality::Hires, 1800, true,
                                        LocalDatabase::SourceKind::OwnDownload));
        commit.files.push_back(makeFile(pZeroArtist, ".mp3", "mp3", (int) Player::Quality::Standard, 128));

        for (const std::string& p : {pMp3, pM4a, pNcm, pFlac, pFlacLow}) {
            LocalDatabase::BindingRecord b;
            b.songId = 777;
            b.bindSource = LocalDatabase::BindSource::OfficialDb;
            commit.bindings.push_back({LocalDatabase::normalizePathKey(p), b});
        }
        {
            LocalDatabase::BindingRecord b;
            b.songId = 888;
            b.bindSource = LocalDatabase::BindSource::OfficialDb;
            commit.bindings.push_back({LocalDatabase::normalizePathKey(pZeroArtist), b});
        }
        {
            LocalDatabase::CloudTrackRecord c;
            c.songId = 777;
            c.name = "Song A";
            c.artistIds = {123};
            c.artistNames = {"Artist"};
            c.cover = "https://example.com/a.jpg";
            c.detailSynced = true;
            commit.clouds.push_back(c);
        }
        {
            LocalDatabase::CloudTrackRecord c;
            c.songId = 888;
            c.name = "Zero Artist Song";
            c.artistIds = {0};
            c.artistNames = {"Unknown"};
            c.cover = "";
            c.detailSynced = true;
            commit.clouds.push_back(c);
        }

        int beforeRev = LocalIndex::revision();
        LocalIndex::commitScan(std::move(commit));
        CHECK(waitForIndex(beforeRev + 1));

        CHECK(LocalIndex::cloudSyncStats().pendingSongs == 0);

        CHECK(LocalIndex::containsPath(pFlac));
        CHECK(!LocalIndex::containsPath("C:\\VirtualMusic\\nonexistent.mp3"));

        auto own = LocalIndex::availableOwnDownloads();
        CHECK(own.size() == 1);
        CHECK(own[0]->file.path == pOwn);

        auto snapBefore = LocalIndex::snapshotByPath();
        auto pinnedFlac = LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(pFlac));
        CHECK(pinnedFlac != nullptr);
        CHECK(pinnedFlac->file.available);

        auto matchAlways = LocalIndex::resolveForPlayback(777, Player::Quality::Jymaster,
                                                            LocalIndex::HijackPolicy::Always, false);
        CHECK(matchAlways.has_value());
        CHECK(matchAlways->path == pFlac);

        CHECK(!LocalIndex::resolveForPlayback(777, Player::Quality::Hires, LocalIndex::HijackPolicy::QualityMatch,
                                              false)
                       .has_value());
        CHECK(LocalIndex::resolveForPlayback(777, Player::Quality::Hires, LocalIndex::HijackPolicy::QualityMatch, true)
                      .has_value());
        CHECK(!LocalIndex::resolveForPlayback(777, Player::Quality::Standard, LocalIndex::HijackPolicy::FallbackOnly,
                                              false)
                       .has_value());
        CHECK(LocalIndex::resolveForPlayback(777, Player::Quality::Standard, LocalIndex::HijackPolicy::FallbackOnly,
                                             true)
                      .has_value());
        CHECK(!LocalIndex::resolveForPlayback(777, Player::Quality::Standard, LocalIndex::HijackPolicy::Off, true)
                       .has_value());

        std::unordered_set<std::string> excluded;
        excluded.insert(LocalDatabase::normalizePathKey(pFlac));
        excluded.insert(LocalDatabase::normalizePathKey(pFlacLow));
        auto matchNcm = LocalIndex::resolveForPlayback(777, Player::Quality::Standard, LocalIndex::HijackPolicy::Always,
                                                       false, &excluded);
        CHECK(matchNcm.has_value());
        CHECK(matchNcm->path == pNcm);

        auto mp3Entry = LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(pMp3));
        CHECK(mp3Entry != nullptr);
        beforeRev = LocalIndex::revision();
        CHECK(LocalIndex::setPreferred(mp3Entry->file.id));
        CHECK(waitForIndex(beforeRev + 2));
        auto matchPref = LocalIndex::resolveForPlayback(777, Player::Quality::Standard,
                                                          LocalIndex::HijackPolicy::Always, false);
        CHECK(matchPref.has_value());
        CHECK(matchPref->path == pMp3);

        beforeRev = LocalIndex::revision();
        LocalIndex::markPathsMissing({pMp3, pFlac});
        CHECK(waitForIndex(beforeRev + 3));

        CHECK(pinnedFlac->file.available);
        CHECK(snapBefore->find(LocalDatabase::normalizePathKey(pFlac))->second->file.available);
        CHECK(!LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(pFlac))->file.available);

        auto afterMissing = LocalIndex::resolveForPlayback(777, Player::Quality::Standard,
                                                             LocalIndex::HijackPolicy::Always, false);
        CHECK(afterMissing.has_value());
        CHECK(afterMissing->path == pFlacLow);

        LocalIndex::stop();

        LocalIndex::start(dbPath, false);
        CHECK(waitForIndex(1));
        auto persistedFlac = LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(pFlac));
        auto persistedMp3 = LocalIndex::findByPathKey(LocalDatabase::normalizePathKey(pMp3));
        CHECK(persistedFlac && !persistedFlac->file.available);
        CHECK(persistedMp3 && !persistedMp3->file.available);
        LocalIndex::stop();
    }

    void test_filestream_lazy_open_and_missing() {
        TempDir dir("filestream");

        std::filesystem::path missingPath = dir.path() / "does_not_exist.flac";
        {
            FileStream stream(missingPath);
            CHECK(!stream.failed());
            CHECK(!stream.missingFile());
            CHECK(stream.size() == -1);
            CHECK(stream.failed());
            CHECK(stream.missingFile());
        }

        std::filesystem::path garbagePath = dir.path() / "garbage.mp3";
        {
            std::ofstream out(garbagePath, std::ios::binary);
            out << "not-a-valid-mp3";
        }
        {
            FileStream stream(garbagePath);
            CHECK(stream.size() == 15);
            CHECK(!stream.failed());
            CHECK(!stream.missingFile());
        }

        std::filesystem::path badNcmPath = dir.path() / "broken.ncm";
        {
            std::ofstream out(badNcmPath, std::ios::binary);
            out << "bad-ncm-header";
        }
        {
            FileStream stream(badNcmPath);
            CHECK(stream.size() == -1);
            CHECK(stream.failed());
            CHECK(!stream.missingFile());
        }
    }
}

int main() {
    test_normalize_relative_path();
    test_schema_migration();
    test_cloud_vip_clearing();
    test_binding_locked_and_manual();
    test_snapshot_seq_state_machine();
    test_local_index_ranking_and_queries();
    test_filestream_lazy_open_and_missing();

    if (failures > 0) {
        std::cerr << "Tests failed: " << failures << std::endl;
        return 1;
    }
    std::cout << "All local_index_tests passed." << std::endl;
    return 0;
}
