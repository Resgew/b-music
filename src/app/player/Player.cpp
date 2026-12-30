#include "app/player/Player.h"
#include "app/music/MusicApi.h"
#include "app/player/AudioOutput.h"
#include "app/player/EqPresets.h"
#include "app/player/HttpStream.h"
#include "app/player/MediaControls.h"
#include "app/player/MediaSession.h"
#include "app/player/SoundEffects.h"
#include "app/music/Account.h"
#include "app/music/AudioProbe.h"
#include "app/music/Downloads.h"
#include "app/music/Library.h"
#include "app/music/LocalIndex.h"
#include "app/music/LocalMusic.h"
#include "app/music/SongJson.h"
#include "app/music/SongRights.h"
#include "app/music/Together.h"
#include "app/system/Config.h"
#include "app/system/Store.h"
#include "app/system/Notices.h"
#include "app/system/Text.h"

#include <core/audio/automix.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <iterator>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace Player {

    namespace {
        using b_music_base_ncm::AudioLevel;
        using b_music_base_ncm::MusicDetail;
        using b_music_base_ncm::PlayUrlInfo;
        using b_music_base_ncm::SongRedCount;

        const char* const QUALITY_NAMES[QUALITY_COUNT] = {"标准",   "较高",     "极高",       "无损",
                                                          "Hi-Res", "高清臻音", "沉浸环绕声", "超清母带"};
        const char* const LEVEL_KEYS[QUALITY_COUNT] = {"standard", "higher",   "exhigh", "lossless",
                                                       "hires",    "jyeffect", "sky",    "jymaster"};
        const char* const MODE_NAMES[MODE_COUNT] = {"顺序播放", "列表循环", "单曲循环",
                                                    "随机播放", "心动模式", "漫游模式"};
        const char* const TASTE_KEYS[TASTE_COUNT] = {"DEFAULT", "FAMILIAR", "EXPLORE"};
        const char* const LOCAL_HIJACK_MODE_NAMES[LOCAL_HIJACK_MODE_COUNT] = {
                "总是", "本地音质不低于设定时", "仅无版权或试听时", "关闭"};

        std::vector<MusicSearch::Song> list;
        std::vector<size_t> shuffled;
        std::uint64_t revision = 0;
        size_t at = 0;
        std::shared_ptr<MediaSession> session;
        State status = State::Idle;
        int ticket = 0;
        float volumeLevel = 0.8f;
        bool mute = false;
        bool fadeEnabled = false;
        double playbackSpeed = 1.0;
        unsigned selection = 0;
        bool copyrightNotified = false;
        bool checkingCopyright = false;
        PlaybackSource::Options sourceSettings;
        bool balanceEnabled = false;
        std::string outputName;
        Mode playMode = Mode::Loop;
        Quality preferred = Quality::Exhigh;

        std::string delivered;
        std::string pendingSource;
        bool trialClip = false;
        std::string likeLabel;
        int failures = 0;
        bool confirming = false;
        bool suspended = false;
        bool autoplay = true;
        double pendingSeek = -1.0;
        std::uint64_t seekSerial = 0;
        double seekValue = 0.0;
        double resumeAt = 0.0;
        std::int64_t heardId = 0;
        std::int64_t heardSourceId = 0;
        std::string heardSourceType;
        bool heardLocal = false;
        bool hijackedNow = false;
        std::string hijackedPath;
        std::string activeLocalFile;
        double hijackStartAt = 0.0;
        Quality hijackTargetQuality = Quality::Exhigh;
        bool hijackCloudUnavailable = false;
        bool cloudFallbackTried = false;
        struct CachedDownloadItem {
            std::string path;
            int quality = 0;
            std::int64_t durationMs = 0;
            int bitrateKbps = 0;
        };

        std::unordered_set<std::string> failedLocalPaths;
        std::uint64_t failedLocalPathsRev = 0;
        std::uint64_t dlCacheRev = 0;
        std::uint64_t dlCacheFailedRev = 0;
        int dlCacheIndexRev = -1;
        bool dlCacheIndexAvail = false;
        bool dlCacheValid = false;
        std::unordered_set<std::int64_t> dlDoneSongs;
        std::unordered_set<std::int64_t> dlUsableSongs;
        std::unordered_map<std::int64_t, std::vector<CachedDownloadItem>> dlUnindexedBySong;
        struct ActiveReport {
            std::int64_t songId = 0;
            std::int64_t sourceId = 0;
            std::string sourceType;
            std::int64_t userId = 0;
            std::uint64_t apiSession = 0;
            std::mutex lock;
            std::condition_variable ready;
            bool startDone = false;
        };

        struct ReportStartGuard {
            std::shared_ptr<ActiveReport> state;
            bool done = false;

            ~ReportStartGuard() {
                if (state && !done) {
                    {
                        std::lock_guard<std::mutex> guard(state->lock);
                        state->startDone = true;
                    }
                    state->ready.notify_all();
                }
            }
        };

        double heardAudio = 0.0;
        double heardElapsed = 0.0;
        std::optional<std::chrono::steady_clock::time_point> playingSince;
        bool heardReportableLocal = false;
        std::shared_ptr<ActiveReport> activeReport;
        constexpr double REPORT_SECONDS = 30.0;
        constexpr double FINISH_SECONDS = 10.0;
        std::chrono::steady_clock::time_point lastSaved = std::chrono::steady_clock::now();
        constexpr const char* QUEUE_STORE = "Queue";
        constexpr size_t QUEUE_LIMIT = 2000;
        constexpr double SAVE_SECONDS = 15.0;
        constexpr double ARM_SECONDS = 0.7;
        constexpr double RETRY_SECONDS = 8.0;
        constexpr size_t ROAM_AHEAD = 2;
        std::vector<MusicSearch::Song> parked;
        std::vector<size_t> parkedShuffled;
        size_t parkedAt = 0;
        double parkedPosition = 0.0;
        bool parkedKept = false;
        bool roamReturnable = false;
        Mode baseMode = Mode::Loop;
        Taste roamTaste = Taste::Default;
        bool engaged = false;
        bool armed = false;
        bool fresh = false;
        bool fetching = false;
        bool chasing = false;
        bool retriedRoam = false;
        int sourceTicket = 0;
        std::chrono::steady_clock::time_point armAt = std::chrono::steady_clock::now();
        std::chrono::steady_clock::time_point retryAt = std::chrono::steady_clock::now();

        struct Blend {
            enum class Stage { Idle, Planning, Planned, Armed, Off };

            Stage stage = Stage::Idle;
            int owner = -1;
            unsigned serial = 0;
            std::int64_t toId = 0;
            b_music_base_ncm::audio::MixPlan plan;
            PlayUrlInfo info;
            std::string localPath;
            std::string localLabel;
            bool localHijack = false;
            bool localDirect = false;
            std::shared_ptr<MediaSession> next;
        };

        struct BlendMaterial {
            std::vector<b_music_base_ncm::SongFeature> features;
            std::vector<PlayUrlInfo> urls;
        };

        constexpr double BLEND_LEAD_MS = 75000.0;
        constexpr double BLEND_MARGIN_MS = 400.0;
        constexpr double BLEND_CUT_MS = 30.0;
        Blend blend;
        std::shared_ptr<MediaSession> fading;
        bool automixEnabled = false;
        PreviousAction prevAction = PreviousAction::Restart;
        LocalHijackMode hijackMode = LocalHijackMode::Always;
        bool playReportEnabled = true;
        bool hijackReportEnabled = true;
        bool official = false;

        struct SavedQueue {
            std::vector<MusicSearch::Song> songs;
            std::vector<size_t> order;
            size_t index;
            double position;
            Mode mode;
            bool playing;
            bool chasing;
            bool retriedRoam;
            std::string level;
            std::string likes;
            bool trial;
            bool official;
            bool local;
        };

        std::optional<SavedQueue> original;
        bool advancePending = false;

        LocalIndex::HijackPolicy toHijackPolicy(LocalHijackMode mode) {
            switch (mode) {
                case LocalHijackMode::Always: return LocalIndex::HijackPolicy::Always;
                case LocalHijackMode::QualityMatch: return LocalIndex::HijackPolicy::QualityMatch;
                case LocalHijackMode::FallbackOnly: return LocalIndex::HijackPolicy::FallbackOnly;
                case LocalHijackMode::Off: return LocalIndex::HijackPolicy::Off;
            }
            return LocalIndex::HijackPolicy::Off;
        }

        int downloadFormatRank(const std::string& path) {
            std::string ext = Text::fromPath(Text::toPath(path).extension());
            for (char& c : ext) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c + ('a' - 'A'));
                }
            }
            if (ext == ".flac") {
                return 4;
            }
            if (ext == ".ncm") {
                return 3;
            }
            if (ext == ".m4a" || ext == ".aac") {
                return 2;
            }
            if (ext == ".mp3") {
                return 1;
            }
            return 0;
        }

        int estimatedDownloadBitrate(const Downloads::Task& task) {
            if (task.total > 0 && task.song.durationMs > 0) {
                return (int) ((task.total * 8) / task.song.durationMs);
            }
            return 0;
        }

        bool betterDownloadTask(const Downloads::Task& a, const Downloads::Task& b) {
            if (a.quality != b.quality) {
                return a.quality > b.quality;
            }
            int aFmt = downloadFormatRank(a.path);
            int bFmt = downloadFormatRank(b.path);
            if (aFmt != bFmt) {
                return aFmt > bFmt;
            }
            int aBr = estimatedDownloadBitrate(a);
            int bBr = estimatedDownloadBitrate(b);
            if (aBr != bBr) {
                return aBr > bBr;
            }
            if (a.finished != b.finished) {
                return a.finished > b.finished;
            }
            return a.id < b.id;
        }

        bool isLocalPathFailed(const std::string& path) {
            if (path.empty() || failedLocalPaths.empty()) {
                return false;
            }
            return failedLocalPaths.find(LocalDatabase::normalizePathKey(path)) != failedLocalPaths.end();
        }

        void rememberFailedLocalPath(const std::string& path) {
            if (path.empty()) {
                return;
            }
            std::string key = LocalDatabase::normalizePathKey(path);
            if (!key.empty() && failedLocalPaths.insert(std::move(key)).second) {
                failedLocalPathsRev++;
            }
        }

        void refreshDownloadCache() {
            std::uint64_t rev = Downloads::revision();
            int idxRev = LocalIndex::revision();
            bool idxAvail = LocalIndex::available();
            if (dlCacheValid && dlCacheFailedRev == failedLocalPathsRev && (dlCacheRev != rev || dlCacheIndexRev != idxRev) &&
                !failedLocalPaths.empty()) {
                failedLocalPaths.clear();
                failedLocalPathsRev++;
            }
            if (dlCacheValid && dlCacheRev == rev && dlCacheFailedRev == failedLocalPathsRev &&
                dlCacheIndexRev == idxRev && dlCacheIndexAvail == idxAvail) {
                return;
            }
            dlDoneSongs.clear();
            dlUsableSongs.clear();
            dlUnindexedBySong.clear();
            std::unordered_map<std::int64_t, std::vector<const Downloads::Task*>> grouped;
            for (const Downloads::Task& task : Downloads::tasks()) {
                if (task.state != Downloads::State::Done || task.song.id <= 0 || task.path.empty()) {
                    continue;
                }
                dlDoneSongs.insert(task.song.id);
                if (!isLocalPathFailed(task.path)) {
                    dlUsableSongs.insert(task.song.id);
                }
                if (!(idxAvail && LocalIndex::containsPath(task.path))) {
                    if (!isLocalPathFailed(task.path)) {
                        grouped[task.song.id].push_back(&task);
                    }
                }
            }
            for (auto& [songId, tasks] : grouped) {
                std::sort(tasks.begin(), tasks.end(),
                          [](const Downloads::Task* a, const Downloads::Task* b) { return betterDownloadTask(*a, *b); });
                std::vector<CachedDownloadItem> items;
                items.reserve(tasks.size());
                for (const Downloads::Task* task : tasks) {
                    CachedDownloadItem item;
                    item.path = task->path;
                    item.quality = task->quality;
                    item.durationMs = task->song.durationMs;
                    item.bitrateKbps = estimatedDownloadBitrate(*task);
                    items.push_back(std::move(item));
                }
                dlUnindexedBySong.emplace(songId, std::move(items));
            }
            dlCacheRev = rev;
            dlCacheFailedRev = failedLocalPathsRev;
            dlCacheIndexRev = idxRev;
            dlCacheIndexAvail = idxAvail;
            dlCacheValid = true;
        }

        bool canDownloadFallbackDirectly(std::int64_t songId, Quality targetQuality, LocalHijackMode mode) {
            if (songId <= 0 || mode == LocalHijackMode::Off || mode == LocalHijackMode::FallbackOnly) {
                return false;
            }
            if (LocalIndex::available() && LocalIndex::hasLocal(songId)) {
                return false;
            }
            refreshDownloadCache();
            auto it = dlUnindexedBySong.find(songId);
            if (it == dlUnindexedBySong.end()) {
                return false;
            }
            for (const CachedDownloadItem& item : it->second) {
                if (mode == LocalHijackMode::Always) {
                    return true;
                }
                if (mode == LocalHijackMode::QualityMatch && item.quality >= (int) targetQuality) {
                    return true;
                }
            }
            return false;
        }

        bool hasAnyDownload(std::int64_t songId) {
            if (songId <= 0) {
                return false;
            }
            refreshDownloadCache();
            return dlUsableSongs.find(songId) != dlUsableSongs.end();
        }

        std::string bestDownloadPath(std::int64_t songId) {
            if (songId <= 0) {
                return {};
            }
            std::vector<const Downloads::Task*> candidates;
            for (const Downloads::Task& task : Downloads::tasks()) {
                if (task.state == Downloads::State::Done && task.song.id == songId && !task.path.empty() &&
                    !isLocalPathFailed(task.path)) {
                    candidates.push_back(&task);
                }
            }
            std::sort(candidates.begin(), candidates.end(),
                      [](const Downloads::Task* a, const Downloads::Task* b) { return betterDownloadTask(*a, *b); });
            if (!candidates.empty()) {
                return candidates.front()->path;
            }
            std::string legacy = Downloads::pathOf(songId);
            if (!legacy.empty() && !isLocalPathFailed(legacy)) {
                return legacy;
            }
            return {};
        }

        std::optional<LocalIndex::HijackMatch> resolveDownloadFallback(std::int64_t songId, Quality targetQuality,
                                                                       LocalHijackMode mode,
                                                                       bool cloudUnavailableOrTrial) {
            if (songId <= 0 || mode == LocalHijackMode::Off) {
                return std::nullopt;
            }
            if (mode == LocalHijackMode::FallbackOnly && !cloudUnavailableOrTrial) {
                return std::nullopt;
            }
            if (LocalIndex::available() && LocalIndex::hasLocal(songId)) {
                return std::nullopt;
            }
            refreshDownloadCache();
            auto it = dlUnindexedBySong.find(songId);
            if (it == dlUnindexedBySong.end()) {
                return std::nullopt;
            }
            for (const CachedDownloadItem& item : it->second) {
                if (mode == LocalHijackMode::QualityMatch && !cloudUnavailableOrTrial &&
                    item.quality < (int) targetQuality) {
                    continue;
                }
                LocalIndex::HijackMatch match;
                match.songId = songId;
                match.path = item.path;
                match.qualityLevel = std::clamp(item.quality, 0, QUALITY_COUNT - 1);
                match.qualityLabel = LocalIndex::formatQualityLabel(match.qualityLevel);
                match.sourceKind = LocalDatabase::SourceKind::OwnDownload;
                match.bindSource = LocalDatabase::BindSource::OwnDownload;
                match.durationMs = item.durationMs;
                match.bitrateKbps = item.bitrateKbps;
                return match;
            }
            return std::nullopt;
        }

        bool hasLocalFallback(const MusicSearch::Song& song) {
            if (hijackMode == LocalHijackMode::Off || song.id <= 0) {
                return false;
            }
            if (LocalIndex::canHijackDirectly(song.id, preferred, LocalIndex::HijackPolicy::Always, &failedLocalPaths)) {
                return true;
            }
            refreshDownloadCache();
            auto found = dlUnindexedBySong.find(song.id);
            return found != dlUnindexedBySong.end() && !found->second.empty();
        }

        bool canPlayLocallyNow(const MusicSearch::Song& song) {
            if (!song.file.empty()) {
                return true;
            }
            return hasLocalFallback(song);
        }

        void resetBlendLocal() {
            blend.localPath.clear();
            blend.localLabel.clear();
            blend.localHijack = false;
            blend.localDirect = false;
        }

        bool special(Mode value) {
            return value == Mode::Heart || value == Mode::Roam;
        }

        bool needsReload() {
            return !session || session->ended();
        }

        double currentPosition() {
            if (session) {
                return std::max(0.0, session->position() - AudioOutput::lag());
            }
            if (pendingSeek >= 0.0) {
                return pendingSeek;
            }
            return resumeAt;
        }

        void saveQueue() {
            if (original) {
                return;
            }
            lastSaved = std::chrono::steady_clock::now();
            if (list.empty()) {
                Store::remove(QUEUE_STORE);
                return;
            }
            size_t from = 0;
            size_t to = list.size();
            if (list.size() > QUEUE_LIMIT) {
                from = at > QUEUE_LIMIT / 2 ? std::min(at - QUEUE_LIMIT / 2, list.size() - QUEUE_LIMIT) : 0;
                to = from + QUEUE_LIMIT;
            }
            nlohmann::json songs = nlohmann::json::array();
            for (size_t i = from; i < to; i++) {
                songs.push_back(SongJson::write(list[i]));
            }
            nlohmann::json doc = {{"songs", songs}, {"index", at - from}, {"position", currentPosition()}};
            Store::save(QUEUE_STORE, doc.dump(), true);
        }

        void reshuffle();

        void restoreQueue() {
            std::optional<std::string> stored = Store::load(QUEUE_STORE);
            if (!stored) {
                return;
            }
            nlohmann::json doc = nlohmann::json::parse(*stored, nullptr, false);
            if (!doc.is_object() || !doc.contains("songs") || !doc["songs"].is_array()) {
                return;
            }
            list.clear();
            for (const nlohmann::json& item : doc["songs"]) {
                MusicSearch::Song song = SongJson::read(item);
                if (song.id > 0 || !song.file.empty()) {
                    list.push_back(std::move(song));
                }
            }
            if (list.empty()) {
                return;
            }
            at = std::min(doc.value("index", (size_t) 0), list.size() - 1);
            resumeAt = std::max(0.0, doc.value("position", 0.0));
            status = State::Paused;
            reshuffle();
        }

        void applyVolume() {
            AudioOutput::setVolume(mute ? 0.0f : volumeLevel * volumeLevel);
        }

        void dropBlend(bool audio) {
            if (audio) {
                AudioOutput::unblend();
            }
            if (blend.next) {
                MediaSession::retire(std::move(blend.next));
                blend.next.reset();
            }
            if (fading) {
                MediaSession::retire(std::move(fading));
                fading.reset();
            }
            if (blend.stage == Blend::Stage::Armed) {
                blend.stage = Blend::Stage::Planned;
            }
        }

        void harvestHeard(bool stopClock = false);

        void release() {
            if (session) {
                AudioOutput::detach(session.get());
            }
            harvestHeard(true);
            checkingCopyright = false;
            hijackedNow = false;
            hijackedPath.clear();
            activeLocalFile.clear();
            hijackStartAt = 0.0;
            hijackTargetQuality = preferred;
            hijackCloudUnavailable = false;
            heardLocal = false;
            delivered.clear();
            pendingSource.clear();
            trialClip = false;
            official = false;
            dropBlend(!session);
            if (!session) {
                return;
            }
            MediaSession::retire(std::move(session));
            session.reset();
        }

        void reshuffle() {
            ++revision;
            shuffled.resize(list.size());
            std::iota(shuffled.begin(), shuffled.end(), (size_t) 0);
            if (shuffled.empty()) {
                return;
            }
            static std::mt19937 random{std::random_device{}()};
            std::shuffle(shuffled.begin(), shuffled.end(), random);
            auto found = std::find(shuffled.begin(), shuffled.end(), at);
            if (found != shuffled.end()) {
                std::iter_swap(shuffled.begin(), found);
            }
        }

        bool shuffling() {
            return playMode == Mode::Shuffle && shuffled.size() == list.size();
        }

        void spliceOrder(size_t where, size_t count, bool append = false) {
            ++revision;
            if (shuffled.size() + count != list.size()) {
                reshuffle();
                return;
            }
            for (size_t& entry : shuffled) {
                if (entry >= where) {
                    entry += count;
                }
            }
            auto found = std::find(shuffled.begin(), shuffled.end(), at);
            size_t after =
                    append || found == shuffled.end() ? shuffled.size() : (size_t) (found - shuffled.begin()) + 1;
            for (size_t i = 0; i < count; i++) {
                shuffled.insert(shuffled.begin() + (std::ptrdiff_t) (after + i), where + i);
            }
        }

        void dropOrder(size_t index) {
            ++revision;
            if (shuffled.size() != list.size() + 1) {
                reshuffle();
                return;
            }
            shuffled.erase(std::remove(shuffled.begin(), shuffled.end(), index), shuffled.end());
            for (size_t& entry : shuffled) {
                if (entry > index) {
                    entry--;
                }
            }
        }

        std::optional<Quality> qualityOf(std::string_view key) {
            for (int i = 0; i < QUALITY_COUNT; i++) {
                std::string_view expected = LEVEL_KEYS[i];
                if (key.size() != expected.size()) {
                    continue;
                }
                bool same = true;
                for (size_t j = 0; j < key.size(); j++) {
                    if (std::tolower((unsigned char) key[j]) != (unsigned char) expected[j]) {
                        same = false;
                        break;
                    }
                }
                if (same) {
                    return (Quality) i;
                }
            }
            return std::nullopt;
        }

        std::optional<Quality> qualityOfPlayUrl(const PlayUrlInfo& info) {
            if (auto byLevel = qualityOf(info.level)) {
                return byLevel;
            }
            std::string_view fmt = !info.type.empty() ? std::string_view(info.type)
                                                      : std::string_view(info.encode_type);
            int brKbps = info.br > 0 ? (int) (info.br / 1000) : 0;
            if (AudioProbe::isLosslessFormat(fmt)) {
                return brKbps >= 1600 ? Quality::Hires : Quality::Lossless;
            }
            if (brKbps > 0) {
                int level = AudioProbe::estimateQuality(fmt, brKbps, 0, 0, 0);
                return (Quality) std::clamp(level, 0, QUALITY_COUNT - 1);
            }
            return std::nullopt;
        }

        std::string levelName(const std::string& key) {
            auto value = qualityOf(key);
            return value ? qualityName(*value) : "";
        }

        bool reportingActive() {
            return playReportEnabled && !trialClip && (!hijackedNow || hijackReportEnabled);
        }

        void resetHeardState() {
            heardAudio = 0.0;
            heardElapsed = 0.0;
            playingSince.reset();
            heardReportableLocal = false;
            activeReport.reset();
        }

        void harvestHeard(bool stopClock) {
            const auto now = std::chrono::steady_clock::now();
            const bool allowed = reportingActive();
            double audioSec = session ? session->takePlayedAudio() : 0.0;
            double elapsedSec = 0.0;
            if (playingSince) {
                elapsedSec = std::max(0.0, std::chrono::duration<double>(now - *playingSince).count());
            }
            const bool running = !stopClock && allowed && status == State::Playing && session && !session->paused() &&
                                 !session->buffering() && !session->ended() && !session->failed();
            if (running) {
                playingSince = now;
            } else {
                playingSince.reset();
            }
            if (!allowed) {
                return;
            }
            if (audioSec > 0.0 || elapsedSec > 0.0) {
                heardAudio += audioSec;
                heardElapsed += elapsedSec;
                heardReportableLocal = heardLocal;
            }
        }

        std::shared_ptr<ActiveReport> startReportSession() {
            if (activeReport) {
                return activeReport;
            }
            if (!playReportEnabled || heardId <= 0 || (heardAudio <= 0.0 && heardElapsed <= 0.0) || !Account::signedIn() ||
                !MusicApi::ready()) {
                return nullptr;
            }
            auto state = std::make_shared<ActiveReport>();
            state->songId = heardId;
            state->sourceId = heardSourceId;
            state->sourceType = heardSourceType;
            state->userId = Account::profile().userId;
            state->apiSession = MusicApi::sessionId();
            activeReport = state;
            auto guard = std::make_shared<ReportStartGuard>();
            guard->state = state;
            MusicApi::post(
                    [state, guard](MusicApi::Client& client, std::stop_token) -> AsyncTasks::Continuation {
                        if (MusicApi::sessionId() == state->apiSession) {
                            (void) client.notify_music_play_start(state->songId, state->sourceId);
                        }
                        {
                            std::lock_guard<std::mutex> lock(state->lock);
                            state->startDone = true;
                        }
                        guard->done = true;
                        state->ready.notify_all();
                        return nullptr;
                    },
                    nullptr);
            return state;
        }

        void report(const char* end) {
            harvestHeard(true);
            double audioSec = heardAudio;
            double elapsedSec = heardElapsed;
            bool local = heardReportableLocal;
            std::string_view reasonView(end ? end : "");
            bool validReason = reasonView == "playend" || reasonView == "ui";
            bool isEnd = reasonView == "playend";
            int audioSeconds = (int) std::lround(audioSec);
            int elapsedSeconds = (int) std::lround(elapsedSec);
            int least = isEnd ? (int) FINISH_SECONDS : (int) REPORT_SECONDS;
            int seconds = audioSeconds > 0 ? audioSeconds : elapsedSeconds;
            if (validReason && seconds >= least && !activeReport) {
                (void) startReportSession();
            }
            auto state = std::move(activeReport);
            resetHeardState();
            if (!playReportEnabled || !state || !validReason || seconds < least) {
                return;
            }
            if (!Account::signedIn() || Account::profile().userId != state->userId ||
                MusicApi::sessionId() != state->apiSession) {
                return;
            }
            std::string reason(reasonView);
            MusicApi::post(
                    [state, seconds, reason = std::move(reason), local](MusicApi::Client& client,
                                                                        std::stop_token) -> AsyncTasks::Continuation {
                        {
                            std::unique_lock<std::mutex> lock(state->lock);
                            state->ready.wait(lock, [&] { return state->startDone; });
                        }
                        if (MusicApi::sessionId() != state->apiSession) {
                            return nullptr;
                        }
                        (void) client.notify_music_play_done(state->songId, seconds, reason, local, state->sourceId,
                                                             state->sourceType);
                        return nullptr;
                    },
                    nullptr);
        }

        void announce() {
            if (!reportingActive() || activeReport || status != State::Playing) {
                return;
            }
            (void) startReportSession();
        }

        void listen() {
            if (!session) {
                return;
            }
            harvestHeard();
            announce();
        }

        void load(size_t index, double startAt, bool play, bool samePlay = false);
        void endTemporary(bool resume);
        bool returnToParked();

        std::optional<size_t> upcoming() {
            size_t count = list.size();
            if (count < 2 || at >= count || playMode == Mode::Single) {
                return std::nullopt;
            }
            if ((playMode == Mode::Roam && engaged) || playMode == Mode::Order) {
                if (at + 1 >= count) {
                    return std::nullopt;
                }
            }
            if (playMode == Mode::Shuffle && shuffled.size() == count) {
                size_t place = (size_t) (std::find(shuffled.begin(), shuffled.end(), at) - shuffled.begin());
                return place < count ? std::optional<size_t>(shuffled[(place + 1) % count]) : std::nullopt;
            }
            return (at + 1) % count;
        }

        void noCopyright() {
            Notices::add(Notices::Kind::Failed, "无版权", 3000);
        }

        void notifySkip() {
            if (!copyrightNotified) {
                noCopyright();
                copyrightNotified = true;
            }
        }

        void stopSkipping() {
            report("ui");
            ++ticket;
            release();
            resetHeardState();
            heardId = 0;
            heardSourceId = 0;
            heardSourceType.clear();
            status = State::Paused;
            resumeAt = 0.0;
            failures = 0;
            chasing = false;
            confirming = false;
            Together::syncLocalPause();
        }

        void waitForCopyright() {
            status = State::Paused;
            Together::syncLocalPause();
        }

        void advance(int step, bool automatic = false) {
            if (list.empty()) {
                return;
            }
            if (original) {
                if (step < 0 && at == 0) {
                    if (needsReload()) {
                        load(0, 0.0, true);
                    } else {
                        seek(0.0);
                    }
                } else if (step > 0 && at + 1 == list.size()) {
                    if (LocalMusic::dropping()) {
                        advancePending = true;
                    } else {
                        returnFromTemporary();
                    }
                } else {
                    load(step < 0 ? at - 1 : at + 1, 0.0, true);
                }
                return;
            }
            size_t count = list.size();
            size_t pos = at;
            if (shuffling()) {
                pos = (size_t) (std::find(shuffled.begin(), shuffled.end(), at) - shuffled.begin());
            }
            for (size_t i = 0; i < count; i++) {
                if (automatic && playMode == Mode::Order && pos + 1 >= count) {
                    break;
                }
                if (playMode == Mode::Roam && engaged) {
                    if (step < 0 && pos == 0) {
                        if (returnToParked()) {
                            return;
                        }
                        if (session) {
                            session->seek(0.0);
                        }
                        return;
                    }
                    if (step > 0 && pos + 1 >= count) {
                        if (automatic && retriedRoam && copyrightNotified) {
                            break;
                        }
                        retriedRoam = copyrightNotified;
                        chasing = true;
                        retryAt = std::chrono::steady_clock::now();
                        if (automatic) {
                            status = State::Loading;
                            autoplay = true;
                        }
                        return;
                    }
                }
                pos = (pos + (step > 0 ? 1 : count - 1)) % count;
                size_t target = shuffling() ? shuffled[pos] : pos;
                if (!canPlayLocallyNow(list[target]) && SongRights::pending(list[target])) {
                    for (size_t j = 1; j < std::min(count, SongRights::BATCH); j++) {
                        size_t next = (pos + (step > 0 ? j : count - j)) % count;
                        SongRights::pending(list[shuffling() ? shuffled[next] : next]);
                    }
                    if (automatic) {
                        waitForCopyright();
                    }
                    SongRights::whenReady(list[target],
                                          [serial = automatic ? selection : ++selection, step, automatic] {
                                              if (serial == selection) {
                                                  advance(step, automatic);
                                              }
                                          });
                    return;
                }
                if (!copyrightLocked(list[target])) {
                    load(target, 0.0, true);
                    return;
                }
                notifySkip();
                if (automatic && Together::active()) {
                    break;
                }
            }
            stopSkipping();
        }

        void skipCopyright(bool play) {
            notifySkip();
            if (!play || playMode == Mode::Single || Together::active()) {
                stopSkipping();
            } else {
                advance(1, true);
            }
        }

        void skip(const std::string& message) {
            if (failures == 0) {
                Notices::add(Notices::Kind::Failed, message, 3000);
            }
            report("exception");
            release();
            resetHeardState();
            failures++;
            if (original) {
                advancePending = true;
                return;
            }
            if (failures >= (int) list.size()) {
                failures = 0;
                status = State::Paused;
                return;
            }
            advance(1, true);
        }

        void countLikes(int serial, std::int64_t id) {
            if (id <= 0) {
                return;
            }
            MusicApi::request<SongRedCount>([id](MusicApi::Client& client) { return client.get_song_red_count(id); },
                                            [serial](MusicApi::Result<SongRedCount> result) {
                                                if (serial != ticket || !result || result->count <= 0) {
                                                    return;
                                                }
                                                likeLabel = result->count_desc.empty() ? std::to_string(result->count)
                                                                                       : result->count_desc;
                                            });
        }

        void openLocal(const std::string& path, double startAt) {
            if (path.empty()) {
                skip("找不到这首歌的本地文件");
                return;
            }
            if (!AudioOutput::open()) {
                status = State::Paused;
                Notices::add(Notices::Kind::Failed, "无法打开音频设备", 3000);
                if (original) {
                    endTemporary(false);
                }
                return;
            }
            session = std::make_shared<MediaSession>(MediaSession::local(path), 0, AudioOutput::sampleRate(), false,
                                                     startAt);
            bool running = autoplay && !suspended;
            session->setPaused(!running);
            if (!suspended) {
                AudioOutput::attach(session);
            }
            status = running ? State::Playing : State::Paused;
            heardLocal = true;
            hijackedNow = false;
            hijackedPath.clear();
            activeLocalFile = path;
            delivered = "本地文件";
        }

        bool openHijacked(const LocalIndex::HijackMatch& match, double startAt, Quality targetQuality,
                          bool cloudUnavailableOrTrial) {
            if (match.path.empty() || isLocalPathFailed(match.path)) {
                return false;
            }
            if (!AudioOutput::open()) {
                status = State::Paused;
                Notices::add(Notices::Kind::Failed, "无法打开音频设备", 3000);
                return true;
            }
            session = std::make_shared<MediaSession>(MediaSession::local(match.path), 0, AudioOutput::sampleRate(),
                                                     false, startAt);
            bool running = autoplay && !suspended;
            session->setPaused(!running);
            if (!suspended) {
                AudioOutput::attach(session);
            }
            status = running ? State::Playing : State::Paused;
            heardLocal = true;
            hijackedNow = true;
            hijackedPath = match.path;
            activeLocalFile.clear();
            hijackStartAt = startAt;
            hijackTargetQuality = targetQuality;
            hijackCloudUnavailable = cloudUnavailableOrTrial;
            trialClip = false;
            official = false;
            delivered = match.qualityLabel.empty() ? LocalIndex::formatQualityLabel(match.qualityLevel)
                                                   : match.qualityLabel;
            return true;
        }

        bool tryHijack(std::int64_t songId, double startAt, Quality targetQuality, bool cloudUnavailableOrTrial) {
            if (songId <= 0 || hijackMode == LocalHijackMode::Off) {
                return false;
            }
            LocalIndex::HijackPolicy policy = toHijackPolicy(hijackMode);
            std::optional<LocalIndex::HijackMatch> match = LocalIndex::resolveForPlayback(
                    songId, targetQuality, policy, cloudUnavailableOrTrial, &failedLocalPaths);
            if (match && openHijacked(*match, startAt, targetQuality, cloudUnavailableOrTrial)) {
                return true;
            }
            std::optional<LocalIndex::HijackMatch> fallback =
                    resolveDownloadFallback(songId, targetQuality, hijackMode, cloudUnavailableOrTrial);
            if (fallback && openHijacked(*fallback, startAt, targetQuality, cloudUnavailableOrTrial)) {
                return true;
            }
            return false;
        }

        bool handleCopyright(int serial, double startAt, bool allowHijack = true) {
            if (SongRights::pending(list[at])) {
                checkingCopyright = true;
                resumeAt = startAt;
                return true;
            }
            if (!SongRights::blocked(list[at])) {
                return false;
            }
            if (allowHijack && tryHijack(list[at].id, startAt, preferred, true)) {
                countLikes(serial, list[at].id);
                saveQueue();
            } else if (hijackMode == LocalHijackMode::Off) {
                std::string downloaded = bestDownloadPath(list[at].id);
                if (!downloaded.empty()) {
                    openLocal(downloaded, startAt);
                    countLikes(serial, list[at].id);
                    saveQueue();
                } else {
                    skipCopyright(autoplay);
                }
            } else {
                skipCopyright(autoplay);
            }
            return true;
        }

        void notifySource() {
            if (pendingSource.empty() || status != State::Playing || at >= list.size() || !session->opened() ||
                session->buffering() || session->ended()) {
                return;
            }
            auto [missing, checking] = SongRights::status(list[at]);
            if (checking) {
                return;
            }
            std::string message = missing ? "该歌曲无版权，已切换至" : "已切换至";
            Notices::add(Notices::Kind::Info, message + pendingSource + "源", 3000);
            pendingSource.clear();
        }

        void resolveCloudAndPlay(int serial, double startAt, bool allowHijack) {
            Quality quality = preferred;
            MusicDetail detail = PlaybackSource::detail(list[at]);
            auto options = sourceOptions();
            MusicApi::request<PlayUrlInfo>(
                    [quality, detail, options](MusicApi::Client& client) -> MusicApi::Result<PlayUrlInfo> {
                        return PlaybackSource::resolve(client, detail, (AudioLevel) quality, options);
                    },
                    [serial, startAt, allowHijack](MusicApi::Result<PlayUrlInfo> result) {
                        if (serial != ticket) {
                            return;
                        }
                        double begin = pendingSeek >= 0.0 ? pendingSeek : startAt;
                        if (at >= list.size() || handleCopyright(serial, begin, allowHijack)) {
                            return;
                        }
                        bool cloudFailed = !result || result->url.empty() || !sourceSettings.allows(result->source);
                        bool cloudTrial = !cloudFailed && result->free_trial;
                        bool cloudAlternate = !cloudFailed && !result->source.empty() && result->source != "ncm";
                        if (allowHijack && (cloudFailed || cloudTrial || cloudAlternate) &&
                            tryHijack(list[at].id, begin, preferred, true)) {
                            saveQueue();
                            return;
                        }
                        if (allowHijack && !cloudFailed && !cloudTrial && !cloudAlternate &&
                            hijackMode == LocalHijackMode::QualityMatch) {
                            if (std::optional<Quality> onlineQuality = qualityOfPlayUrl(*result)) {
                                Quality effectiveTarget = std::min(preferred, *onlineQuality);
                                if (tryHijack(list[at].id, begin, effectiveTarget, false)) {
                                    saveQueue();
                                    return;
                                }
                            }
                        }
                        if (cloudFailed && hijackMode == LocalHijackMode::Off && SongRights::missing(list[at])) {
                            std::string downloaded = bestDownloadPath(list[at].id);
                            if (!downloaded.empty()) {
                                openLocal(downloaded, begin);
                                saveQueue();
                                return;
                            }
                        }
                        if (cloudFailed) {
                            skip("这首歌暂时无法播放");
                            return;
                        }
                        if (!AudioOutput::open()) {
                            status = State::Paused;
                            Notices::add(Notices::Kind::Failed, "无法打开音频设备", 3000);
                            return;
                        }
                        const PlayUrlInfo& info = *result;
                        session = std::make_shared<MediaSession>(info.url, info.size, AudioOutput::sampleRate(), false,
                                                                 begin);
                        bool running = autoplay && !suspended;
                        session->setPaused(!running);
                        if (!suspended) {
                            AudioOutput::attach(session);
                        }
                        status = running ? State::Playing : State::Paused;
                        heardLocal = false;
                        hijackedNow = false;
                        hijackedPath.clear();
                        activeLocalFile.clear();
                        delivered = info.source.empty() || info.source == "ncm" ? levelName(info.level)
                                                                                : std::string("其他音源");
                        trialClip = info.free_trial;
                        official = info.source == "ncm";
                        if (cloudAlternate && !trialClip) {
                            if (const auto* source = sourceSettings.find(info.source)) {
                                pendingSource = source->name;
                            }
                        }
                        if (trialClip) {
                            Notices::add(Notices::Kind::Info, "这首歌目前只能试听片段", 3000);
                        }
                    });
        }

        void fallbackHijackToCloud() {
            const std::string failedPath = hijackedPath;
            const bool missing = session && session->fileMissing();
            const Quality targetQ = hijackTargetQuality;
            const bool cloudUnavail = hijackCloudUnavailable;
            const bool alreadyTriedCloud = cloudFallbackTried;
            double begin = pendingSeek >= 0.0
                    ? pendingSeek
                    : (session && session->position() > 0.5 ? session->position() : hijackStartAt);
            rememberFailedLocalPath(failedPath);
            if (missing && !failedPath.empty()) {
                LocalIndex::markPathMissing(failedPath);
            }
            release();
            if (at >= list.size()) {
                status = State::Idle;
                return;
            }
            resumeAt = 0.0;
            pendingSeek = -1.0;
            status = State::Loading;
            confirming = true;
            int serial = ++ticket;
            if (tryHijack(list[at].id, begin, targetQ, cloudUnavail)) {
                countLikes(serial, list[at].id);
                saveQueue();
                return;
            }
            if (alreadyTriedCloud) {
                skip("这首歌播放失败");
                return;
            }
            cloudFallbackTried = true;
            if (SongRights::pending(list[at])) {
                checkingCopyright = true;
                resumeAt = begin;
                return;
            }
            if (SongRights::blocked(list[at])) {
                if (!cloudUnavail && tryHijack(list[at].id, begin, preferred, true)) {
                    countLikes(serial, list[at].id);
                    saveQueue();
                } else {
                    skipCopyright(autoplay);
                }
                return;
            }
            resolveCloudAndPlay(serial, begin, true);
        }

        void load(size_t index, double startAt, bool play, bool samePlay) {
            advancePending = false;
            chasing = false;
            bool keepReport = samePlay && index < list.size() && list[index].id > 0 && list[index].id == heardId;
            if (!keepReport) {
                report("ui");
            }
            release();
            if (index >= list.size()) {
                resetHeardState();
                heardId = 0;
                heardSourceId = 0;
                heardSourceType.clear();
                status = State::Idle;
                return;
            }
            at = index;
            resumeAt = startAt;
            heardId = list[at].id;
            heardSourceId = list[at].sourceId;
            heardSourceType = list[at].sourceType;
            heardLocal = !list[at].file.empty();
            hijackedNow = false;
            hijackedPath.clear();
            activeLocalFile.clear();
            hijackStartAt = 0.0;
            hijackTargetQuality = preferred;
            hijackCloudUnavailable = false;
            cloudFallbackTried = false;
            if (!keepReport) {
                resetHeardState();
            }
            int serial = ++ticket;
            status = State::Loading;
            delivered.clear();
            trialClip = false;
            official = false;
            likeLabel.clear();
            autoplay = play;
            pendingSeek = -1.0;
            confirming = true;
            std::int64_t id = list[at].id;
            if (!list[at].file.empty()) {
                openLocal(list[at].file, startAt);
                if (serial != ticket) {
                    return;
                }
                countLikes(serial, id);
                saveQueue();
                return;
            }
            if (tryHijack(id, startAt, preferred, false)) {
                countLikes(serial, id);
                saveQueue();
                return;
            }
            if (handleCopyright(serial, startAt)) {
                return;
            }
            resolveCloudAndPlay(serial, startAt, true);
            countLikes(serial, id);
            saveQueue();
        }

        void saveSources() {
            SongRights::setUnblock(sourceSettings.canUnblock());
            sourceSettings.save();
        }

        void persist() {
            nlohmann::json& data = Config::data();
            data["volume"] = volumeLevel;
            data["muted"] = mute;
            data["fade"] = fadeEnabled;
            data["playbackSpeed"] = playbackSpeed;
            data["automix"] = automixEnabled;
            data["previousAction"] = (int) prevAction;
            data["localHijackMode"] = (int) hijackMode;
            data["playReport"] = playReportEnabled;
            data["localHijackReport"] = hijackReportEnabled;
            data["volumeBalance"] = balanceEnabled;
            data["outputDevice"] = outputName;
            data["playMode"] = (int) (original ? original->mode : playMode);
            data["playModeBase"] = (int) baseMode;
            data["roamTaste"] = (int) roamTaste;
            data["quality"] = (int) preferred;
            Config::save();
        }

        void restore() {
            if (!parkedKept) {
                return;
            }
            parkedKept = false;
            std::vector<MusicSearch::Song> old = std::move(parked);
            parked.clear();
            if (old.empty()) {
                return;
            }
            size_t where = std::min(parkedAt, old.size() - 1);
            if (at < list.size()) {
                MusicSearch::Song playing = list[at];
                bool found = false;
                for (size_t i = 0; i < old.size(); i++) {
                    if (old[i].id == playing.id && old[i].file == playing.file) {
                        where = i;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    where = std::min(parkedAt + 1, old.size());
                    old.insert(old.begin() + (std::ptrdiff_t) where, std::move(playing));
                }
            } else {
                status = State::Paused;
                resumeAt = 0.0;
            }
            list = std::move(old);
            at = where;
            reshuffle();
            saveQueue();
        }

        void leave(bool keepQueue) {
            ++sourceTicket;
            fetching = false;
            chasing = false;
            armed = false;
            fresh = false;
            if (keepQueue && engaged) {
                restore();
            }
            parked.clear();
            parkedShuffled.clear();
            parkedAt = 0;
            parkedPosition = 0.0;
            parkedKept = false;
            roamReturnable = false;
            retriedRoam = false;
            engaged = false;
        }

        bool returnToParked() {
            if (!roamReturnable || !parkedKept || parked.empty()) {
                return false;
            }
            std::vector<MusicSearch::Song> old = std::move(parked);
            std::vector<size_t> oldShuffled = std::move(parkedShuffled);
            size_t oldAt = std::min(parkedAt, old.size() - 1);
            double oldPos = std::max(0.0, parkedPosition);
            Mode back = baseMode;
            leave(false);
            playMode = back;
            persist();
            list = std::move(old);
            at = oldAt;
            failures = 0;
            copyrightNotified = false;
            if (playMode == Mode::Shuffle && oldShuffled.size() == list.size()) {
                shuffled = std::move(oldShuffled);
                ++revision;
            } else {
                reshuffle();
            }
            if (list[at].durationMs > 0 && oldPos >= (double) list[at].durationMs / 1000.0 - 1.0) {
                oldPos = 0.0;
            }
            Notices::add(Notices::Kind::Info, "已返回上一个播放列表", 2000);
            load(at, oldPos, true);
            return true;
        }

        void fallBack(const std::string& message) {
            Mode back = baseMode;
            leave(false);
            ++revision;
            playMode = back;
            persist();
            Notices::add(Notices::Kind::Failed, message, 3000);
        }

        bool queued(std::int64_t id) {
            for (const MusicSearch::Song& song : list) {
                if (song.id == id) {
                    return true;
                }
            }
            return false;
        }

        void adopt(MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result, std::int64_t reportSourceId,
                   std::string_view reportSourceType) {
            std::vector<MusicSearch::Song> songs;
            bool first = !engaged;
            bool keep = first && !fresh && at < list.size();
            std::int64_t playing = keep ? list[at].id : 0;
            if (result) {
                for (const b_music_base_ncm::MusicDetail& detail : *result) {
                    MusicSearch::Song song = MusicSearch::songFrom(detail);
                    if (song.id <= 0 || (first ? song.id == playing : queued(song.id))) {
                        continue;
                    }
                    song.sourceId = reportSourceId;
                    song.sourceType = std::string(reportSourceType);
                    songs.push_back(std::move(song));
                }
            }
            if (songs.empty()) {
                if (first) {
                    fallBack(playMode == Mode::Heart ? "心动模式开启失败" : "漫游模式开启失败");
                    return;
                }
                retryAt = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds((long long) (RETRY_SECONDS * 1000.0));
                return;
            }
            if (first) {
                if (!parkedKept) {
                    parked = list;
                    parkedShuffled = shuffled;
                    parkedAt = at;
                    double savedPos = (session && session->ended()) ? 0.0 : currentPosition();
                    double total = duration();
                    parkedPosition = total > 0.0 && savedPos >= total - 1.0 ? 0.0 : savedPos;
                    parkedKept = true;
                }
                roamReturnable = playMode == Mode::Roam && fresh && !parked.empty();
                std::vector<MusicSearch::Song> next;
                if (keep) {
                    next.push_back(list[at]);
                }
                next.insert(next.end(), songs.begin(), songs.end());
                list = std::move(next);
                at = 0;
                engaged = true;
                fresh = false;
                failures = 0;
                reshuffle();
                if (keep) {
                    saveQueue();
                } else {
                    load(0, 0.0, true);
                }
                return;
            }
            size_t firstAdded = list.size();
            list.insert(list.end(), songs.begin(), songs.end());
            reshuffle();
            if (chasing) {
                load(firstAdded, 0.0, status == State::Loading ? autoplay : status != State::Paused);
            } else {
                saveQueue();
            }
        }

        void source() {
            if (fetching) {
                return;
            }
            int serial = ++sourceTicket;
            if (playMode == Mode::Heart) {
                std::int64_t liked = Library::liked();
                std::int64_t seed = at < list.size() && list[at].id > 0 ? list[at].id : Library::sample();
                if (liked <= 0 || seed <= 0) {
                    fallBack("还没有喜欢的歌曲，无法开启心动模式");
                    return;
                }
                fetching = true;
                MusicApi::request<std::vector<b_music_base_ncm::MusicDetail>>(
                        [liked, seed](MusicApi::Client& client) { return client.get_intelligence_songs(liked, seed); },
                        [serial, liked](MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result) {
                            if (serial != sourceTicket) {
                                return;
                            }
                            fetching = false;
                            adopt(std::move(result), liked, "list");
                        });
                return;
            }
            fetching = true;
            std::string key = TASTE_KEYS[(int) roamTaste];
            MusicApi::request<std::vector<b_music_base_ncm::MusicDetail>>(
                    [key](MusicApi::Client& client) { return client.get_personal_fm(key); },
                    [serial](MusicApi::Result<std::vector<b_music_base_ncm::MusicDetail>> result) {
                        if (serial != sourceTicket) {
                            return;
                        }
                        fetching = false;
                        adopt(std::move(result), 0, "userfm");
                    });
        }

        void tend() {
            if (!special(playMode)) {
                return;
            }
            std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
            if (armed && now >= armAt) {
                if (Account::restoring()) {
                    return;
                }
                armed = false;
                if (!Account::signedIn()) {
                    fallBack("登录后才能使用这个播放模式");
                    return;
                }
                source();
                return;
            }
            if (playMode == Mode::Roam && engaged && !fetching && Account::signedIn() &&
                (chasing || at + ROAM_AHEAD >= list.size()) && now >= retryAt) {
                source();
            }
        }

        void rewindCurrent(bool repeat) {
            if (!heardLocal && SongRights::pending(list[at])) {
                waitForCopyright();
                SongRights::whenReady(list[at], [serial = selection, repeat] {
                    if (serial == selection && session) {
                        rewindCurrent(repeat);
                    }
                });
                return;
            }
            if (!heardLocal && SongRights::blocked(list[at])) {
                skipCopyright(false);
                return;
            }
            session->seek(0.0);
            session->setPaused(!repeat);
            status = repeat ? State::Playing : State::Paused;
        }

        void finished() {
            report("playend");
            if (original) {
                advance(1, true);
            } else if (playMode == Mode::Single || (playMode == Mode::Order && at + 1 >= list.size())) {
                rewindCurrent(playMode == Mode::Single);
            } else {
                advance(1, true);
            }
        }

        AudioOutput::Shape shapeOf(const b_music_base_ncm::audio::MixTrack& track, bool lead) {
            using b_music_base_ncm::audio::MixFilter;
            AudioOutput::Shape shape;
            shape.volume = {track.volume_times_ms, track.volume_values};
            if (lead && shape.volume.times.empty() && track.fade_start_ms >= 0.0) {
                shape.volume = {{track.fade_start_ms, track.fade_start_ms + BLEND_CUT_MS}, {1.0, 0.0}};
            }
            if (track.filter != MixFilter::None && !track.filter_times_ms.empty()) {
                shape.filter = track.filter == MixFilter::HighPass ? AudioOutput::Filter::HighPass
                                                                   : AudioOutput::Filter::LowPass;
                shape.cutoff = {track.filter_times_ms, track.filter_values_hz};
            }
            shape.tempo = {track.tempo_times_ms, track.tempo_values};
            return shape;
        }

        void planBlend(size_t target) {
            const MusicSearch::Song& from = list[at];
            const MusicSearch::Song& to = list[target];
            std::int64_t fromId = from.id;
            std::int64_t toId = to.id;
            double fromLength = from.durationMs > 0 ? (double) from.durationMs : session->duration() * 1000.0;
            double toLength = (double) to.durationMs;
            Quality quality = preferred;
            unsigned serial = ++blend.serial;
            blend.stage = Blend::Stage::Planning;
            blend.toId = toId;
            blend.info = {};
            resetBlendLocal();

            bool useLocal = false;
            bool localHijack = false;
            bool localDirect = false;
            std::string localPath;
            std::string localLabel;
            if (!to.file.empty()) {
                if (isLocalPathFailed(to.file)) {
                    blend.stage = Blend::Stage::Off;
                    return;
                }
                useLocal = true;
                localDirect = true;
                localPath = to.file;
                localLabel = "本地文件";
            } else {
                bool cloudBlocked = SongRights::blocked(to);
                std::optional<LocalIndex::HijackMatch> match = LocalIndex::resolveForPlayback(
                        toId, quality, toHijackPolicy(hijackMode), cloudBlocked, &failedLocalPaths);
                if (!match) {
                    match = resolveDownloadFallback(toId, quality, hijackMode, cloudBlocked);
                }
                if (match) {
                    useLocal = true;
                    localHijack = true;
                    localPath = match->path;
                    localLabel = match->qualityLabel.empty() ? LocalIndex::formatQualityLabel(match->qualityLevel)
                                                             : match->qualityLabel;
                    if (toLength <= 0.0 && match->durationMs > 0) {
                        toLength = (double) match->durationMs;
                    }
                } else if (cloudBlocked) {
                    blend.stage = Blend::Stage::Off;
                    return;
                }
            }

            MusicApi::request<BlendMaterial>(
                    [fromId, toId, quality, useLocal](MusicApi::Client& client) -> MusicApi::Result<BlendMaterial> {
                        std::int64_t pair[] = {fromId, toId};
                        auto features = client.get_song_features(pair);
                        if (!features) {
                            return features.error();
                        }
                        if (useLocal) {
                            return BlendMaterial{std::move(*features), {}};
                        }
                        std::int64_t ids[] = {toId};
                        auto urls = client.get_songs_play_url(ids, (AudioLevel) quality, "flac");
                        if (!urls) {
                            return BlendMaterial{std::move(*features), {}};
                        }
                        return BlendMaterial{std::move(*features), std::move(*urls)};
                    },
                    [serial, fromId, toId, fromLength, toLength, quality, useLocal, localHijack, localDirect, localPath,
                     localLabel](MusicApi::Result<BlendMaterial> result) mutable {
                        if (serial != blend.serial || blend.stage != Blend::Stage::Planning) {
                            return;
                        }
                        blend.stage = Blend::Stage::Off;
                        if (!result || fromLength <= 0.0) {
                            return;
                        }
                        PlayUrlInfo info;
                        if (!useLocal) {
                            bool cloudOk = !result->urls.empty();
                            if (cloudOk) {
                                info = result->urls.front();
                                cloudOk = !info.url.empty() && !info.free_trial && info.source == "ncm";
                            }
                            if (cloudOk && hijackMode == LocalHijackMode::QualityMatch) {
                                if (std::optional<Quality> onlineQuality = qualityOfPlayUrl(info)) {
                                    Quality effectiveTarget = std::min(quality, *onlineQuality);
                                    std::optional<LocalIndex::HijackMatch> match = LocalIndex::resolveForPlayback(
                                            toId, effectiveTarget, LocalIndex::HijackPolicy::QualityMatch, false,
                                            &failedLocalPaths);
                                    if (!match) {
                                        match = resolveDownloadFallback(toId, effectiveTarget,
                                                                        LocalHijackMode::QualityMatch, false);
                                    }
                                    if (match) {
                                        useLocal = true;
                                        localHijack = true;
                                        localDirect = false;
                                        localPath = match->path;
                                        localLabel = match->qualityLabel.empty()
                                                ? LocalIndex::formatQualityLabel(match->qualityLevel)
                                                : match->qualityLabel;
                                        if (toLength <= 0.0 && match->durationMs > 0) {
                                            toLength = (double) match->durationMs;
                                        }
                                    }
                                }
                            }
                            if (!cloudOk) {
                                if (hijackMode == LocalHijackMode::Off) {
                                    return;
                                }
                                std::optional<LocalIndex::HijackMatch> fallback = LocalIndex::resolveForPlayback(
                                        toId, quality, toHijackPolicy(hijackMode), true, &failedLocalPaths);
                                if (!fallback) {
                                    fallback = resolveDownloadFallback(toId, quality, hijackMode, true);
                                }
                                if (!fallback) {
                                    return;
                                }
                                useLocal = true;
                                localHijack = true;
                                localDirect = false;
                                localPath = fallback->path;
                                localLabel = fallback->qualityLabel.empty()
                                        ? LocalIndex::formatQualityLabel(fallback->qualityLevel)
                                        : fallback->qualityLabel;
                                if (toLength <= 0.0 && fallback->durationMs > 0) {
                                    toLength = (double) fallback->durationMs;
                                }
                            }
                        }
                        if (toLength <= 0.0) {
                            return;
                        }
                        const b_music_base_ncm::SongFeature* left = nullptr;
                        const b_music_base_ncm::SongFeature* right = nullptr;
                        for (const b_music_base_ncm::SongFeature& feature : result->features) {
                            if (feature.song_id == fromId) {
                                left = &feature;
                            }
                            if (feature.song_id == toId) {
                                right = &feature;
                            }
                        }
                        if (left == nullptr || right == nullptr) {
                            return;
                        }
                        b_music_base_ncm::SongFeature a = *left;
                        b_music_base_ncm::SongFeature b = *right;
                        a.length_ms = fromLength;
                        b.length_ms = toLength;
                        b_music_base_ncm::audio::MixPlan plan = b_music_base_ncm::audio::plan_automix(a, b);
                        if (plan.strategy == b_music_base_ncm::audio::MixStrategy::None || plan.to_start_ms < 0.0 ||
                            plan.switch_ms < 0.0) {
                            return;
                        }
                        blend.plan = std::move(plan);
                        if (useLocal) {
                            blend.info = {};
                            blend.localPath = std::move(localPath);
                            blend.localLabel = std::move(localLabel);
                            blend.localHijack = localHijack;
                            blend.localDirect = localDirect;
                        } else {
                            resetBlendLocal();
                            blend.info = std::move(info);
                        }
                        blend.stage = Blend::Stage::Planned;
                    });
        }

        void armBlend() {
            double start = std::max(0.0, blend.plan.to.mix_start_ms) / 1000.0;
            if (blend.localHijack || blend.localDirect) {
                if (blend.localPath.empty() || isLocalPathFailed(blend.localPath)) {
                    resetBlendLocal();
                    blend.stage = Blend::Stage::Off;
                    return;
                }
                blend.next = std::make_shared<MediaSession>(MediaSession::local(blend.localPath), 0,
                                                            AudioOutput::sampleRate(), false, start);
            } else {
                blend.next = std::make_shared<MediaSession>(blend.info.url, blend.info.size, AudioOutput::sampleRate(),
                                                            false, start);
            }
            AudioOutput::blend(blend.next, blend.plan.to_start_ms, shapeOf(blend.plan.from, true),
                               shapeOf(blend.plan.to, false));
            blend.stage = Blend::Stage::Armed;
        }

        void handoverBlend(size_t target) {
            report("playend");
            AudioOutput::handover();
            if (fading) {
                MediaSession::retire(std::move(fading));
            }
            fading = std::move(session);
            session = std::move(blend.next);
            blend.next.reset();
            at = target;
            resumeAt = 0.0;
            heardId = list[at].id;
            heardSourceId = list[at].sourceId;
            heardSourceType = list[at].sourceType;
            bool toLocal = blend.localHijack || blend.localDirect;
            heardLocal = toLocal;
            hijackedNow = blend.localHijack;
            hijackedPath = blend.localHijack ? blend.localPath : std::string();
            activeLocalFile = blend.localDirect ? blend.localPath : std::string();
            hijackStartAt = blend.localHijack ? session->position() : 0.0;
            hijackTargetQuality = preferred;
            hijackCloudUnavailable = SongRights::blocked(list[at]);
            cloudFallbackTried = false;
            resetHeardState();
            session->setPaused(fading->paused());
            int serial = ++ticket;
            delivered = toLocal ? (blend.localLabel.empty() ? std::string("本地文件") : blend.localLabel)
                                : levelName(blend.info.level);
            trialClip = false;
            official = !toLocal;
            pendingSource.clear();
            likeLabel.clear();
            pendingSeek = -1.0;
            confirming = true;
            blend.owner = ticket;
            blend.stage = Blend::Stage::Idle;
            blend.toId = 0;
            resetBlendLocal();
            ++blend.serial;
            listen();
            countLikes(serial, heardId);
            saveQueue();
        }

        void tendBlend() {
            if (fading && AudioOutput::faded()) {
                MediaSession::retire(std::move(fading));
                fading.reset();
            }
            if (blend.owner != ticket) {
                if (blend.next) {
                    dropBlend(true);
                }
                blend.owner = ticket;
                blend.stage = Blend::Stage::Idle;
                blend.toId = 0;
                resetBlendLocal();
                ++blend.serial;
            }
            if (!session || suspended || at >= list.size()) {
                return;
            }
            if (!automixEnabled) {
                if (blend.stage == Blend::Stage::Armed) {
                    dropBlend(true);
                }
                ++blend.serial;
                blend.stage = Blend::Stage::Idle;
                return;
            }
            std::optional<size_t> target = upcoming();
            if (target) {
                const MusicSearch::Song& nextSong = list[*target];
                bool nextDirectLocal = !nextSong.file.empty() ||
                        LocalIndex::canHijackDirectly(nextSong.id, preferred, toHijackPolicy(hijackMode),
                                                      &failedLocalPaths) ||
                        canDownloadFallbackDirectly(nextSong.id, preferred, hijackMode);
                if (!nextDirectLocal && (SongRights::pending(nextSong) || copyrightLocked(nextSong))) {
                    target.reset();
                }
            }
            std::int64_t nextId = target ? list[*target].id : 0;
            double now = session->position() * 1000.0;
            switch (blend.stage) {
                case Blend::Stage::Idle: {
                    const MusicSearch::Song& song = list[at];
                    double length = song.durationMs > 0 ? (double) song.durationMs : session->duration() * 1000.0;
                    bool currentEligible = official || (heardLocal && song.id > 0);
                    if (status != State::Playing || !currentEligible || trialClip || song.id <= 0 || nextId <= 0 ||
                        nextId == song.id || length <= 0.0 || length - now > BLEND_LEAD_MS || !session->opened()) {
                        return;
                    }
                    planBlend(*target);
                    return;
                }
                case Blend::Stage::Planning:
                    if (nextId != blend.toId) {
                        ++blend.serial;
                        blend.stage = Blend::Stage::Idle;
                    }
                    return;
                case Blend::Stage::Planned:
                    if (nextId != blend.toId) {
                        blend.stage = Blend::Stage::Idle;
                        return;
                    }
                    if (status != State::Playing || fading || now < blend.plan.prepare_ms ||
                        now >= blend.plan.to_start_ms - BLEND_MARGIN_MS) {
                        return;
                    }
                    armBlend();
                    return;
                case Blend::Stage::Armed: {
                    if (nextId != blend.toId || blend.next->failed()) {
                        bool moved = nextId != blend.toId;
                        bool retryBlend = false;
                        if (!moved && blend.next->failed() && (blend.localHijack || blend.localDirect) &&
                            !blend.localPath.empty()) {
                            rememberFailedLocalPath(blend.localPath);
                            if (blend.next->fileMissing()) {
                                LocalIndex::markPathMissing(blend.localPath);
                            }
                            retryBlend = blend.localHijack;
                        }
                        dropBlend(true);
                        blend.stage = (moved || retryBlend) ? Blend::Stage::Idle : Blend::Stage::Off;
                        return;
                    }
                    bool live = AudioOutput::blending();
                    if (live && (now >= blend.plan.switch_ms || session->ended())) {
                        handoverBlend(*target);
                        return;
                    }
                    if (!live && session->ended()) {
                        dropBlend(true);
                        blend.stage = Blend::Stage::Off;
                    }
                    return;
                }
                case Blend::Stage::Off:
                    if (nextId != blend.toId) {
                        blend.stage = Blend::Stage::Idle;
                    }
                    return;
                default: return;
            }
        }

        void endTemporary(bool resume) {
            LocalMusic::cancelDrops();
            if (!original) {
                return;
            }
            ++selection;
            ++ticket;
            report("ui");
            release();
            auto saved = std::move(*original);
            original.reset();
            list = std::move(saved.songs);
            shuffled = std::move(saved.order);
            at = saved.index;
            playMode = saved.mode;
            ++revision;
            advancePending = false;
            failures = 0;
            confirming = false;
            copyrightNotified = false;
            pendingSeek = -1.0;
            resumeAt = saved.position;
            delivered = std::move(saved.level);
            likeLabel = std::move(saved.likes);
            trialClip = saved.trial;
            official = saved.official;
            heardLocal = saved.local;
            heardId = 0;
            heardSourceId = 0;
            heardSourceType.clear();
            status = list.empty() ? State::Idle : State::Paused;
            if (resume && saved.playing && !list.empty()) {
                load(at, saved.position, true);
            }
            chasing = resume && saved.chasing;
            retriedRoam = saved.retriedRoam;
        }
    }

    bool temporary() {
        return original.has_value();
    }

    void playTemporary(std::vector<MusicSearch::Song> songs) {
        if (songs.empty() || suspended || Together::active()) {
            return;
        }
        if (original) {
            list.insert(list.end(), std::make_move_iterator(songs.begin()), std::make_move_iterator(songs.end()));
            ++revision;
            return;
        }
        saveQueue();
        auto& saved = original.emplace();
        saved.position = currentPosition();
        saved.playing = willPause();
        saved.songs = std::move(list);
        saved.order = std::move(shuffled);
        saved.index = at;
        saved.mode = playMode;
        saved.chasing = chasing;
        saved.retriedRoam = retriedRoam;
        saved.level = std::move(delivered);
        saved.likes = std::move(likeLabel);
        saved.trial = trialClip;
        saved.official = official;
        saved.local = heardLocal;
        ++selection;
        ++sourceTicket;
        ++blend.serial;
        if (fetching && !engaged) {
            armed = true;
        }
        fetching = false;
        playMode = Mode::Order;
        list = std::move(songs);
        ++revision;
        failures = 0;
        copyrightNotified = false;
        load(0, 0.0, true);
    }

    void returnFromTemporary() {
        endTemporary(true);
    }

    void start() {
        EqPresets::restore();
        SoundEffects::restore();
        const nlohmann::json& data = Config::data();
        volumeLevel = std::clamp(data.value("volume", 0.8f), 0.0f, 1.0f);
        mute = data.value("muted", false);
        fadeEnabled = data.value("fade", false);
        playbackSpeed = std::clamp(data.value("playbackSpeed", 1.0), 0.5, 2.0);
        sourceSettings.load();
        SongRights::setUnblock(sourceSettings.canUnblock());
        automixEnabled = data.value("automix", false);
        prevAction = (PreviousAction) std::clamp(data.value("previousAction", (int) PreviousAction::Restart), 0,
                                                 PREVIOUS_ACTION_COUNT - 1);
        hijackMode = (LocalHijackMode) std::clamp(data.value("localHijackMode", (int) LocalHijackMode::QualityMatch), 0,
                                                  LOCAL_HIJACK_MODE_COUNT - 1);
        playReportEnabled = data.value("playReport", true);
        hijackReportEnabled = data.value("localHijackReport", true);
        failedLocalPaths.clear();
        failedLocalPathsRev = 0;
        dlCacheFailedRev = 0;
        cloudFallbackTried = false;
        dlCacheValid = false;
        dlDoneSongs.clear();
        dlUsableSongs.clear();
        dlUnindexedBySong.clear();
        balanceEnabled = data.value("volumeBalance", false);
        outputName = data.value("outputDevice", std::string());
        playMode = (Mode) std::clamp(data.value("playMode", (int) Mode::Loop), 0, MODE_COUNT - 1);
        baseMode = (Mode) std::clamp(data.value("playModeBase", (int) Mode::Loop), 0, (int) Mode::Shuffle);
        roamTaste = (Taste) std::clamp(data.value("roamTaste", 0), 0, TASTE_COUNT - 1);
        preferred = (Quality) std::clamp(data.value("quality", (int) Quality::Exhigh), 0, QUALITY_COUNT - 1);
        HttpStream::purge();
        AudioOutput::setFade(fadeEnabled);
        AudioOutput::setSpeed(playbackSpeed);
        AudioOutput::setBalance(balanceEnabled);
        AudioOutput::setDevice(outputName);
        applyVolume();
        restoreQueue();
        if (special(playMode)) {
            if (list.empty()) {
                playMode = baseMode;
            } else {
                engaged = true;
            }
        }
    }

    void poll() {
        SongRights::poll();
        SoundEffects::poll();
        if (checkingCopyright && at < list.size() && !SongRights::pending(list[at])) {
            load(at, pendingSeek >= 0.0 ? pendingSeek : resumeAt, autoplay, true);
        }
        MediaControls::poll();
        MediaSession::reap(false);
        AudioOutput::revive();
        tend();
        if (advancePending) {
            if (at + 1 < list.size() || !LocalMusic::dropping()) {
                advance(1, true);
            }
            return;
        }
        if (!session) {
            return;
        }
        if (confirming && session->opened()) {
            confirming = false;
            failures = 0;
            retriedRoam = false;
            copyrightNotified = false;
        }
        if (session->failed()) {
            if (hijackedNow && at < list.size() && list[at].file.empty()) {
                fallbackHijackToCloud();
                return;
            }
            if (!hijackedNow && !activeLocalFile.empty() && at < list.size() && list[at].file.empty()) {
                const bool missing = session->fileMissing();
                const std::string failedPath = activeLocalFile;
                double begin = pendingSeek >= 0.0 ? pendingSeek : session->position();
                rememberFailedLocalPath(failedPath);
                if (missing) {
                    LocalIndex::markPathMissing(failedPath);
                }
                std::string nextDl = bestDownloadPath(list[at].id);
                if (!nextDl.empty()) {
                    int serial = ++ticket;
                    release();
                    resumeAt = 0.0;
                    pendingSeek = -1.0;
                    status = State::Loading;
                    confirming = true;
                    openLocal(nextDl, begin);
                    countLikes(serial, list[at].id);
                    saveQueue();
                    return;
                }
                skipCopyright(autoplay);
                return;
            }
            if (!activeLocalFile.empty() && at < list.size() && !list[at].file.empty()) {
                const bool missing = session->fileMissing();
                if (missing && !original) {
                    LocalIndex::markPathMissing(activeLocalFile);
                }
                skip(missing ? "找不到这首歌的本地文件" : "这首歌播放失败");
                return;
            }
            skip("这首歌播放失败");
            return;
        }
        notifySource();
        listen();
        tendBlend();
        if (status == State::Playing && session->ended()) {
            finished();
        }
        if (!original && status == State::Playing &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - lastSaved).count() >= SAVE_SECONDS) {
            saveQueue();
        }
    }

    void stop() {
        endTemporary(false);
        report("ui");
        saveQueue();
        ++ticket;
        release();
        hijackedNow = false;
        hijackedPath.clear();
        activeLocalFile.clear();
        failedLocalPaths.clear();
        failedLocalPathsRev = 0;
        dlCacheFailedRev = 0;
        cloudFallbackTried = false;
        dlCacheValid = false;
        dlDoneSongs.clear();
        dlUsableSongs.clear();
        dlUnindexedBySong.clear();
        MediaSession::reap(true);
        AudioOutput::close();
        status = State::Idle;
    }

    bool copyrightMissing(const MusicSearch::Song& song) {
        return SongRights::missing(song) && !hasLocalFallback(song) && !hasAnyDownload(song.id);
    }

    bool copyrightLocked(const MusicSearch::Song& song) {
        return !SongRights::unblock() && copyrightMissing(song);
    }

    void playAll(const std::vector<MusicSearch::Song>& songs) {
        LocalMusic::cancelDrops();
        ++selection;
        size_t first = 0;
        while (first < songs.size() && copyrightLocked(songs[first])) {
            first++;
        }
        if (first == songs.size()) {
            if (first > 0) {
                noCopyright();
            }
            return;
        }
        if (!canPlayLocallyNow(songs[first]) && SongRights::pending(songs[first])) {
            SongRights::pending(std::span(songs).subspan(first, std::min(songs.size() - first, SongRights::BATCH)));
            SongRights::whenReady(songs[first], [serial = selection, songs] {
                if (serial == selection) {
                    playAll(songs);
                }
            });
            return;
        }
        play(songs, first);
        if (first > 0) {
            notifySkip();
        }
    }

    void play(const std::vector<MusicSearch::Song>& songs, size_t index) {
        if (index >= songs.size()) {
            return;
        }
        if (original && &songs == &list) {
            jump(index);
            return;
        }
        LocalMusic::cancelDrops();
        unsigned serial = ++selection;
        if (!canPlayLocallyNow(songs[index]) && SongRights::pending(songs[index])) {
            SongRights::whenReady(songs[index], [serial, songs, index] {
                if (serial == selection) {
                    play(songs, index);
                }
            });
            return;
        }
        if (copyrightLocked(songs[index])) {
            noCopyright();
            return;
        }
        endTemporary(false);
        copyrightNotified = false;
        if (special(playMode)) {
            Mode back = baseMode;
            leave(false);
            playMode = back;
            persist();
        }
        list = songs;
        at = index;
        failures = 0;
        reshuffle();
        load(index, 0.0, true);
    }

    void replaceQueue(const std::vector<MusicSearch::Song>& songs, size_t index, bool start) {
        if (songs.empty() || index >= songs.size()) {
            return;
        }
        endTemporary(false);
        if (special(playMode)) {
            Mode back = baseMode;
            leave(false);
            playMode = back;
            persist();
        }
        ++selection;
        bool same = at < list.size() && songs[index].id > 0 && list[at].id == songs[index].id;
        list = songs;
        at = index;
        failures = 0;
        reshuffle();
        if (same) {
            saveQueue();
            return;
        }
        load(index, 0.0, start);
    }

    void jump(size_t index) {
        if (index >= list.size()) {
            return;
        }
        if (!original) {
            LocalMusic::cancelDrops();
        }
        unsigned serial = ++selection;
        if (!canPlayLocallyNow(list[index]) && SongRights::pending(list[index])) {
            SongRights::whenReady(list[index], [serial, index, id = list[index].id] {
                if (serial == selection && index < list.size() && list[index].id == id) {
                    jump(index);
                }
            });
            return;
        }
        if (copyrightLocked(list[index])) {
            noCopyright();
            return;
        }
        copyrightNotified = false;
        load(index, 0.0, true);
    }

    static void enqueue(const std::vector<MusicSearch::Song>& songs, bool append) {
        if (original || songs.empty()) {
            return;
        }
        std::vector<MusicSearch::Song> needRights;
        for (const MusicSearch::Song& song : songs) {
            if (!canPlayLocallyNow(song)) {
                needRights.push_back(song);
            }
        }
        if (!needRights.empty() && SongRights::pending(needRights)) {
            SongRights::whenReady(needRights, [songs, append] { enqueue(songs, append); });
            return;
        }
        auto keyOf = [](const MusicSearch::Song& song) {
            if (song.id > 0) {
                return "i" + std::to_string(song.id) + "|" + song.file;
            }
            return song.file.empty() ? std::string() : "f|" + song.file;
        };
        std::string playing = list.empty() ? std::string() : keyOf(list[at]);
        std::unordered_set<std::string> keys;
        std::vector<MusicSearch::Song> adding;
        size_t locked = 0;
        for (const MusicSearch::Song& song : songs) {
            if (copyrightLocked(song)) {
                locked++;
                continue;
            }
            std::string key = keyOf(song);
            if (key.empty()) {
                adding.push_back(song);
            } else if (key != playing && keys.insert(key).second) {
                adding.push_back(song);
            }
        }
        if (locked == songs.size()) {
            noCopyright();
            return;
        }
        if (adding.empty()) {
            if (locked) {
                Notices::add(Notices::Kind::Info, "已跳过无版权歌曲，其余歌曲正在播放", 2000);
            }
            return;
        }
        std::string message = append ? "已添加到播放队列" : "已添加到下一首播放";
        if (songs.size() > 1) {
            message += " " + std::to_string(adding.size()) + " 首";
        }
        if (list.empty()) {
            play(adding, 0);
            Notices::add(Notices::Kind::Done, message, 1500);
            return;
        }
        for (size_t i = list.size(); i-- > 0;) {
            if (i == at || keys.count(keyOf(list[i])) == 0) {
                continue;
            }
            list.erase(list.begin() + (std::ptrdiff_t) i);
            if (i < at) {
                at--;
            }
            dropOrder(i);
        }
        size_t where = append ? list.size() : std::min(at + 1, list.size());
        list.insert(list.begin() + (std::ptrdiff_t) where, adding.begin(), adding.end());
        spliceOrder(where, adding.size(), append);
        saveQueue();
        Notices::add(Notices::Kind::Done, message, 1500);
    }

    void playNext(const std::vector<MusicSearch::Song>& songs) {
        enqueue(songs, false);
    }

    void appendQueue(const std::vector<MusicSearch::Song>& songs) {
        enqueue(songs, true);
    }

    void playNow(const MusicSearch::Song& song) {
        if (original && !song.file.empty()) {
            for (size_t i = 0; i < list.size(); i++) {
                if (list[i].file == song.file) {
                    jump(i);
                    return;
                }
            }
        }
        LocalMusic::cancelDrops();
        unsigned serial = ++selection;
        if (!canPlayLocallyNow(song) && SongRights::pending(song)) {
            SongRights::whenReady(song, [serial, song] {
                if (serial == selection) {
                    playNow(song);
                }
            });
            return;
        }
        if (copyrightLocked(song)) {
            noCopyright();
            return;
        }
        endTemporary(false);
        if (list.empty()) {
            play({song}, 0);
            return;
        }
        for (size_t i = 0; i < list.size(); i++) {
            bool same = song.id > 0 ? list[i].id == song.id && list[i].file == song.file
                                    : !song.file.empty() && list[i].file == song.file;
            if (same) {
                if (song.sourceId > 0 || !song.sourceType.empty()) {
                    list[i].sourceId = song.sourceId;
                    list[i].sourceType = song.sourceType;
                }
                jump(i);
                return;
            }
        }
        list.insert(list.begin() + (std::ptrdiff_t) (at + 1), song);
        spliceOrder(at + 1, 1);
        jump(at + 1);
    }

    bool canReorderQueue() {
        return list.size() > 1 && !Together::active();
    }

    std::uint64_t queueRevision() {
        return revision;
    }

    unsigned selectionRevision() {
        return selection;
    }

    void moveQueueItem(size_t fromPlace, size_t toPlace) {
        if (!canReorderQueue() || fromPlace >= list.size() || toPlace >= list.size() || fromPlace == toPlace) {
            return;
        }
        auto move = [fromPlace, toPlace](auto& items) {
            auto first = items.begin() + (std::ptrdiff_t) fromPlace;
            auto last = items.begin() + (std::ptrdiff_t) toPlace;
            if (fromPlace < toPlace) {
                std::rotate(first, first + 1, last + 1);
            } else {
                std::rotate(last, first, first + 1);
            }
        };
        ++revision;
        if (shuffling()) {
            move(shuffled);
            return;
        }
        move(list);
        if (at == fromPlace) {
            at = toPlace;
        } else if (fromPlace < at && at <= toPlace) {
            --at;
        } else if (toPlace <= at && at < fromPlace) {
            ++at;
        }
        saveQueue();
    }

    void removeQueueItems(const std::vector<size_t>& indices) {
        if (list.empty() || indices.empty()) {
            return;
        }
        std::vector<bool> removed(list.size());
        for (size_t index : indices) {
            if (index >= list.size()) {
                return;
            }
            removed[index] = true;
        }
        size_t next = at;
        if (removed[at]) {
            size_t start = place();
            for (size_t i = 1; i < list.size(); ++i) {
                next = slot((start + i) % list.size());
                if (!removed[next]) {
                    break;
                }
            }
            if (removed[next]) {
                clear();
                return;
            }
        }
        bool reload = removed[at];
        std::vector<size_t> remap(list.size());
        size_t count = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            if (!removed[i]) {
                remap[i] = count;
                if (count != i) {
                    list[count] = std::move(list[i]);
                }
                ++count;
            }
        }
        list.resize(count);
        at = remap[next];
        std::erase_if(shuffled, [&](size_t i) { return removed[i]; });
        for (size_t& i : shuffled) {
            i = remap[i];
        }
        ++revision;
        if (reload) {
            load(at, 0.0, status == State::Playing || status == State::Loading);
        } else {
            saveQueue();
        }
    }

    void remove(size_t index) {
        if (index >= list.size()) {
            return;
        }
        if (list.size() == 1) {
            clear();
            return;
        }
        size_t follower = at;
        bool ordered = index == at && shuffling();
        if (ordered) {
            size_t spot = (size_t) (std::find(shuffled.begin(), shuffled.end(), at) - shuffled.begin());
            follower = shuffled[(spot + 1) % shuffled.size()];
        }
        list.erase(list.begin() + (std::ptrdiff_t) index);
        if (index < at) {
            at--;
            dropOrder(index);
            saveQueue();
            return;
        }
        if (index == at) {
            at = ordered ? (follower > index ? follower - 1 : follower) : std::min(at, list.size() - 1);
            dropOrder(index);
            load(at, 0.0, status == State::Playing || status == State::Loading);
            return;
        }
        dropOrder(index);
        saveQueue();
    }

    void clear() {
        if (original) {
            returnFromTemporary();
            return;
        }
        LocalMusic::cancelDrops();
        ++selection;
        report("ui");
        if (special(playMode)) {
            Mode back = baseMode;
            leave(false);
            playMode = back;
            persist();
        }
        ++ticket;
        release();
        hijackedNow = false;
        hijackedPath.clear();
        activeLocalFile.clear();
        list.clear();
        shuffled.clear();
        ++revision;
        at = 0;
        resumeAt = 0.0;
        heardId = 0;
        heardSourceId = 0;
        heardSourceType.clear();
        status = State::Idle;
        saveQueue();
    }

    bool willPause() {
        return status == State::Playing || (status == State::Loading && autoplay);
    }

    bool toggleLocked(bool knownLocked) {
        const auto* song = current();
        return song && !willPause() && needsReload() && song->file.empty() && (knownLocked || copyrightLocked(*song));
    }

    void toggle() {
        if (willPause()) {
            pause();
        } else {
            resume();
        }
    }

    void pause() {
        ++selection;
        if (status == State::Loading) {
            autoplay = false;
        }
        if (session) {
            session->setPaused(true);
        }
        if (status == State::Playing) {
            status = State::Paused;
        }
        harvestHeard(true);
        saveQueue();
    }

    void resume() {
        if (suspended || list.empty()) {
            return;
        }
        bool reload = needsReload();
        if (reload && !canPlayLocallyNow(list[at]) && SongRights::pending(list[at])) {
            SongRights::whenReady(list[at], [serial = ++selection] {
                if (serial == selection) {
                    resume();
                }
            });
            return;
        }
        if (reload && copyrightLocked(list[at])) {
            noCopyright();
            return;
        }
        if (status == State::Loading) {
            autoplay = true;
            return;
        }
        if (!session) {
            double from = resumeAt;
            load(at, from, true);
            return;
        }
        if (session->ended()) {
            report("playend");
            session->seek(0.0);
        }
        AudioOutput::attach(session);
        session->setPaused(false);
        status = State::Playing;
    }

    void next() {
        if (!original) {
            LocalMusic::cancelDrops();
        }
        ++selection;
        copyrightNotified = false;
        advance(1);
    }

    void previous() {
        ++selection;
        copyrightNotified = false;
        if (original) {
            advance(-1);
            return;
        }
        LocalMusic::cancelDrops();
        if (prevAction == PreviousAction::Restart && session && position() > 3.0) {
            seek(0.0);
            return;
        }
        advance(-1);
    }

    void seek(double seconds) {
        seekSerial++;
        seekValue = std::max(0.0, seconds);
        if (session) {
            advancePending = false;
            dropBlend(true);
            session->seek(std::max(0.0, seconds));
        } else if (status == State::Loading) {
            pendingSeek = std::max(0.0, seconds);
        } else if (!list.empty()) {
            resumeAt = std::max(0.0, seconds);
        }
    }

    void suspend() {
        endTemporary(false);
        suspended = true;
        if (status == State::Loading) {
            autoplay = false;
        }
        if (session) {
            session->setPaused(true);
            AudioOutput::detach(session.get());
            dropBlend(false);
        }
        if (status == State::Playing) {
            status = State::Paused;
        }
        harvestHeard(true);
    }

    void reclaim() {
        suspended = false;
        if (session) {
            AudioOutput::attach(session);
        }
    }

    State state() {
        return status;
    }

    std::uint64_t seeks() {
        return seekSerial;
    }

    double seekedTo() {
        return seekValue;
    }

    bool waiting() {
        return status == State::Loading || chasing || (status == State::Playing && session && session->buffering());
    }

    const MusicSearch::Song* current() {
        return at < list.size() ? &list[at] : nullptr;
    }

    const std::vector<MusicSearch::Song>& queue() {
        return list;
    }

    size_t index() {
        return at;
    }

    size_t place() {
        if (!shuffling()) {
            return at;
        }
        auto found = std::find(shuffled.begin(), shuffled.end(), at);
        return found == shuffled.end() ? 0 : (size_t) (found - shuffled.begin());
    }

    size_t slot(size_t place) {
        return shuffling() && place < shuffled.size() ? shuffled[place] : place;
    }

    double position() {
        return currentPosition();
    }

    double duration() {
        if (session && session->duration() > 0.0) {
            return session->duration();
        }
        const MusicSearch::Song* song = current();
        return song != nullptr ? (double) song->durationMs / 1000.0 : 0.0;
    }

    float buffered() {
        return session ? session->buffered() : 0.0f;
    }

    float volume() {
        return volumeLevel;
    }

    void setVolume(float value) {
        volumeLevel = std::clamp(value, 0.0f, 1.0f);
        if (volumeLevel > 0.0f) {
            mute = false;
        }
        applyVolume();
    }

    bool muted() {
        return mute;
    }

    void setMuted(bool value) {
        mute = value;
        applyVolume();
        persist();
    }

    bool fade() {
        return fadeEnabled;
    }

    void setFade(bool value) {
        fadeEnabled = value;
        AudioOutput::setFade(value);
        persist();
    }

    bool automix() {
        return automixEnabled;
    }

    void setAutomix(bool value) {
        automixEnabled = value;
        persist();
    }

    PreviousAction previousAction() {
        return prevAction;
    }

    void setPreviousAction(PreviousAction value) {
        if (value == prevAction) {
            return;
        }
        prevAction = value;
        persist();
    }

    double speed() {
        return playbackSpeed;
    }

    void setSpeed(double value) {
        playbackSpeed = std::clamp(value, 0.5, 2.0);
        AudioOutput::setSpeed(playbackSpeed);
        persist();
    }

    bool unblock() {
        return sourceSettings.alternate;
    }

    void setUnblock(bool value) {
        sourceSettings.alternate = value;
        saveSources();
    }

    void setSourceEnabled(PlaybackSource::Provider provider, bool enabled) {
        for (auto& source : sourceSettings.sources) {
            if (source.provider == provider && source.enabled != enabled) {
                source.enabled = enabled;
                saveSources();
                return;
            }
        }
    }

    void moveSource(size_t from, size_t to) {
        auto& order = sourceSettings.sources;
        if (from >= order.size() || to >= order.size() || from == to) {
            return;
        }
        auto begin = order.begin();
        if (from < to) {
            std::rotate(begin + from, begin + from + 1, begin + to + 1);
        } else {
            std::rotate(begin + to, begin + from, begin + from + 1);
        }
        saveSources();
    }

    bool allowTrial() {
        return sourceSettings.allowTrial;
    }

    void setAllowTrial(bool value) {
        sourceSettings.allowTrial = value;
        saveSources();
    }

    const PlaybackSource::Options& sourceOptions() {
        return sourceSettings;
    }

    bool volumeBalance() {
        return balanceEnabled;
    }

    void setVolumeBalance(bool value) {
        balanceEnabled = value;
        AudioOutput::setBalance(value);
        persist();
    }

    std::vector<std::string> outputDevices() {
        return AudioOutput::devices();
    }

    const std::string& outputDevice() {
        return outputName;
    }

    void setOutputDevice(const std::string& name) {
        if (name == outputName) {
            return;
        }
        outputName = name;
        AudioOutput::setDevice(name);
        persist();
    }

    void remember() {
        persist();
    }

    Mode mode() {
        return playMode;
    }

    void setMode(Mode value) {
        if (original || value == playMode || (special(value) && !Account::signedIn())) {
            return;
        }
        if (special(playMode)) {
            leave(true);
        } else {
            baseMode = playMode;
        }
        ++revision;
        playMode = value;
        if (special(playMode)) {
            armed = true;
            armAt = std::chrono::steady_clock::now() + std::chrono::milliseconds((long long) (ARM_SECONDS * 1000.0));
        }
        if (playMode == Mode::Shuffle) {
            reshuffle();
        }
        persist();
    }

    Mode nextMode() {
        Mode next = (Mode) (((int) playMode + 1) % MODE_COUNT);
        return special(next) && !Account::signedIn() ? Mode::Order : next;
    }

    Mode previousMode() {
        Mode prev = (Mode) (((int) playMode + MODE_COUNT - 1) % MODE_COUNT);
        return special(prev) && !Account::signedIn() ? Mode::Shuffle : prev;
    }

    void roam() {
        if (original || !Account::signedIn()) {
            return;
        }
        if (playMode == Mode::Roam && !armed) {
            if (status == State::Paused) {
                resume();
            }
            return;
        }
        if (playMode != Mode::Roam) {
            if (special(playMode)) {
                leave(true);
            } else {
                baseMode = playMode;
            }
            ++revision;
            playMode = Mode::Roam;
            persist();
        }
        fresh = true;
        armed = true;
        armAt = std::chrono::steady_clock::now();
    }

    void dislike() {
        if (playMode != Mode::Roam || !engaged || at >= list.size() || list[at].id <= 0) {
            return;
        }
        std::int64_t id = list[at].id;
        int seconds = (int) position();
        MusicApi::request<bool>([id, seconds](MusicApi::Client& client) { return client.fm_trash(id, seconds); },
                                [](MusicApi::Result<bool> result) {
                                    if (!result || !*result) {
                                        Notices::add(Notices::Kind::Failed, "没能记下不喜欢", 3000);
                                    }
                                });
        if (at + 1 < list.size()) {
            list.erase(list.begin() + (std::ptrdiff_t) at);
            reshuffle();
            load(at, 0.0, true);
            return;
        }
        chasing = true;
        retryAt = std::chrono::steady_clock::now();
    }

    Taste taste() {
        return roamTaste;
    }

    void setTaste(Taste value) {
        if (value == roamTaste) {
            return;
        }
        roamTaste = value;
        persist();
        if (playMode == Mode::Roam && engaged && at < list.size()) {
            list.resize(at + 1);
            reshuffle();
            ++sourceTicket;
            fetching = false;
            retryAt = std::chrono::steady_clock::now();
            saveQueue();
        }
    }

    const char* modeName(Mode value) {
        return MODE_NAMES[(int) value];
    }

    Quality quality() {
        return preferred;
    }

    bool canSetQuality(Quality value) {
        return Account::canUseQuality((AudioLevel) value);
    }

    void setQuality(Quality value) {
        if (value == preferred) {
            return;
        }
        preferred = value;
        persist();
        if (!original && current() != nullptr && status != State::Idle) {
            load(at, position(), status == State::Playing || (status == State::Loading && autoplay), true);
        }
    }

    const char* qualityName(Quality value) {
        return QUALITY_NAMES[(int) value];
    }

    const std::string& level() {
        return delivered;
    }

    bool trial() {
        return trialClip;
    }

    bool neteaseAudio() {
        if (at >= list.size() || list[at].id <= 0 || trialClip) {
            return false;
        }
        return official || heardLocal;
    }

    const std::string& likes() {
        return likeLabel;
    }

    LocalHijackMode localHijackMode() {
        return hijackMode;
    }

    void setLocalHijackMode(LocalHijackMode value) {
        if (value == hijackMode) {
            return;
        }
        hijackMode = value;
        persist();
        dropBlend(true);
        blend.stage = Blend::Stage::Idle;
        blend.toId = 0;
        resetBlendLocal();
        ++blend.serial;
    }

    const char* localHijackModeName(LocalHijackMode value) {
        int idx = std::clamp((int) value, 0, LOCAL_HIJACK_MODE_COUNT - 1);
        return LOCAL_HIJACK_MODE_NAMES[idx];
    }

    bool playReport() {
        return playReportEnabled;
    }

    void setPlayReport(bool value) {
        if (value == playReportEnabled) {
            return;
        }
        playReportEnabled = value;
        if (session) {
            (void) session->takePlayedAudio();
        }
        resetHeardState();
        persist();
    }

    bool localHijackReport() {
        return hijackReportEnabled;
    }

    void setLocalHijackReport(bool value) {
        if (value == hijackReportEnabled) {
            return;
        }
        hijackReportEnabled = value;
        if (session) {
            (void) session->takePlayedAudio();
        }
        resetHeardState();
        persist();
    }

    bool hijacked() {
        return hijackedNow;
    }

    const std::string& activeLocalPath() {
        static const std::string EMPTY;
        if (hijackedNow && !hijackedPath.empty()) {
            return hijackedPath;
        }
        if (!activeLocalFile.empty()) {
            return activeLocalFile;
        }
        if (at < list.size()) {
            return list[at].file;
        }
        return EMPTY;
    }
}
