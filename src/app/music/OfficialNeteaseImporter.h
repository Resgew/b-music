#pragma once

#include "app/music/LocalDatabase.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace OfficialNeteaseImporter {

    struct OfficialTrack {
        std::string path;
        std::string pathKey;
        std::string parentDir;
        std::int64_t songId = 0;
        std::int64_t fileSize = 0;
        std::int64_t durationMs = 0;
        int bitrateKbps = 0;
        std::string format;
        std::string md5;
        bool fromLibraryDb = false;
        bool fromOfflineTrack = false;
        std::optional<LocalDatabase::CloudTrackRecord> cloudTrack;
    };

    struct ImportResult {
        bool available = false;
        std::vector<std::filesystem::path> downloadDirs;
        std::vector<OfficialTrack> tracks;
        int libraryTrackCount = 0;
        int offlineTrackCount = 0;
        std::string error;
    };

    std::filesystem::path officialLibraryDirectory();
    std::vector<std::filesystem::path> cachedDownloadDirectories();
    std::vector<std::filesystem::path> detectDownloadDirectories();
    ImportResult load();
}
