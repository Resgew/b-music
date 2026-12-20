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
        bool missingOfficialClient = false;
        std::vector<OfficialTrack> tracks;
        int libraryTrackCount = 0;
        int offlineTrackCount = 0;
        std::string error;
    };

    struct DetectedDir {
        std::filesystem::path dir;
        bool missingOfficialClient = false;
        int matchedOffline = 0;
        int totalOffline = 0;
        int libraryInDir = 0;
        std::string error;
    };

    struct DirValidation {
        std::filesystem::path effectiveDir;
        std::filesystem::path detectedDir;
        bool missingOfficialClient = false;
        bool usedDetectedFallback = false;
        std::string warning;
        std::string error;
    };

    struct ResolveAndLoadResult {
        DirValidation validation;
        ImportResult import;
    };

    std::filesystem::path officialLibraryDirectory();
    void cleanupStaleTempDirs();
    DetectedDir detectDownloadDirectory();
    DirValidation resolveDownloadDirectory(const std::filesystem::path& configuredDir);
    ImportResult load(const std::filesystem::path& downloadDir);
    ResolveAndLoadResult resolveAndLoad(const std::filesystem::path& configuredDir);
}
