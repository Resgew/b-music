#pragma once

#include "app/music/LocalDatabase.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace LocalIndex {

    struct IndexedFile {
        LocalDatabase::FileRecord file;
        std::optional<LocalDatabase::BindingRecord> binding;
        std::optional<LocalDatabase::CloudTrackRecord> cloud;

        std::int64_t songId() const { return binding && binding->songId > 0 ? binding->songId : 0; }
        bool bound() const { return songId() > 0; }
    };

    std::filesystem::path defaultDatabasePath();

    void start();
    void start(const std::filesystem::path& dbPath);
    void poll();
    void stop();

    bool ready();
    int revision();
    std::int64_t lastLoadMs();

    bool hasLocal(std::int64_t songId);
    std::string bestPath(std::int64_t songId);
    std::optional<IndexedFile> findByPath(std::string_view utf8Path);
    std::vector<IndexedFile> findBySongId(std::int64_t songId);
    std::vector<IndexedFile> allFiles();
    size_t fileCount();
    size_t boundSongCount();

    void upsertBatch(std::vector<LocalDatabase::FileRecord> files,
                     std::vector<LocalDatabase::CloudTrackRecord> clouds,
                     std::vector<LocalDatabase::BindingRecord> bindings);
    void markPathMissing(std::string_view utf8Path);
}
