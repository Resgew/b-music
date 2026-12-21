#pragma once

#include "app/music/MusicSearch.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace LocalMusic {

    enum class DropStatus { Playable, Unplayable, Unknown };

    struct Folder {
        std::string key;
        std::string label;
        bool checked = true;
        bool custom = false;
    };

    struct SyncStats {
        int totalFiles = 0;
        int officialFiles = 0;
        int embedded163Files = 0;
        int ownDownloadFiles = 0;
        int plainLocalFiles = 0;
        int boundFiles = 0;
        int probedFiles = 0;
        int cachedHits = 0;
        std::int64_t elapsedMs = 0;
        bool officialAvailable = false;
        bool officialClientMissing = false;
        bool officialUndetected = false;
        std::string officialError;
        std::string officialWarning;
        std::string detectedOfficialDir;
    };

    void start();
    void poll();
    void stop();
    bool hasAudioExtension(const std::filesystem::path& path);
    const char* dropRestriction();
    DropStatus checkDrop(const std::filesystem::path& path);
    void dropFiles(std::vector<std::filesystem::path> files);
    bool dropping();
    void cancelDrops();
    void refresh();
    void syncOfficial();
    bool syncingOfficial();
    std::string officialDownloadDir();
    std::string detectedOfficialDownloadDir();
    void setOfficialDownloadDir(const std::string& path);
    bool autoSyncOfficial();
    void setAutoSyncOfficial(bool enabled);
    bool scanOnStart();
    void setScanOnStart(bool enabled);
    bool scanning();
    bool scanned();
    int found();
    int revision();
    SyncStats lastSyncStats();
    const std::vector<MusicSearch::Song>& songs();
    const std::vector<std::int64_t>& sizes();
    std::vector<Folder> folders();
    void apply(const std::vector<Folder>& folders);
    Folder custom(const std::string& path);
}
