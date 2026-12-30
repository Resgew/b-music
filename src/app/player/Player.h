#pragma once

#include "app/music/MusicSearch.h"
#include "app/music/PlaybackSource.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Player {

    enum class State { Idle, Loading, Playing, Paused };
    enum class Mode { Order, Loop, Single, Shuffle, Heart, Roam };
    enum class Taste { Default, Familiar, Explore };
    enum class Quality { Standard, Higher, Exhigh, Lossless, Hires, Jyeffect, Sky, Jymaster, Vivid };
    enum class PreviousAction { Restart, Previous };
    enum class LocalHijackMode { Always, QualityMatch, FallbackOnly, Off };

    constexpr int MODE_COUNT = 6;
    constexpr int TASTE_COUNT = 3;
    constexpr int QUALITY_COUNT = 9;
    constexpr int PREVIOUS_ACTION_COUNT = 2;
    constexpr int LOCAL_HIJACK_MODE_COUNT = 4;

    void start();
    void poll();
    void stop();

    bool copyrightMissing(const MusicSearch::Song& song);
    bool copyrightLocked(const MusicSearch::Song& song);
    void playAll(const std::vector<MusicSearch::Song>& songs);
    void play(const std::vector<MusicSearch::Song>& songs, size_t index);
    void replaceQueue(const std::vector<MusicSearch::Song>& songs, size_t index, bool start);
    void jump(size_t index);
    void playNext(const std::vector<MusicSearch::Song>& songs);
    void appendQueue(const std::vector<MusicSearch::Song>& songs);
    void removeQueueItems(const std::vector<size_t>& indices);
    void playNow(const MusicSearch::Song& song);
    bool temporary();
    void playTemporary(std::vector<MusicSearch::Song> songs);
    void returnFromTemporary();
    bool canReorderQueue();
    void moveQueueItem(size_t fromPlace, size_t toPlace);
    std::uint64_t queueRevision();
    unsigned selectionRevision();
    void remove(size_t index);
    void clear();
    bool willPause();
    bool toggleLocked(bool knownLocked = false);
    void toggle();
    void pause();
    void resume();
    void next();
    void previous();
    void seek(double seconds);
    void suspend();
    void reclaim();

    State state();
    bool waiting();
    std::uint64_t seeks();
    double seekedTo();
    const MusicSearch::Song* current();
    const std::vector<MusicSearch::Song>& queue();
    size_t index();
    size_t place();
    size_t slot(size_t place);
    double position();
    double duration();
    float buffered();

    float volume();
    void setVolume(float value);
    bool muted();
    void setMuted(bool value);
    bool fade();
    void setFade(bool value);
    bool automix();
    void setAutomix(bool value);
    PreviousAction previousAction();
    void setPreviousAction(PreviousAction value);
    double speed();
    bool unblock();
    void setUnblock(bool value);
    void setSourceEnabled(PlaybackSource::Provider provider, bool enabled);
    void moveSource(size_t from, size_t to);
    bool allowTrial();
    void setAllowTrial(bool value);
    const PlaybackSource::Options& sourceOptions();
    void setSpeed(double value);
    bool volumeBalance();
    void setVolumeBalance(bool value);
    std::vector<std::string> outputDevices();
    const std::string& outputDevice();
    void setOutputDevice(const std::string& name);
    void remember();

    Mode mode();
    void setMode(Mode value);
    Mode nextMode();
    Mode previousMode();
    const char* modeName(Mode value);
    void roam();
    void dislike();
    Taste taste();
    void setTaste(Taste value);

    Quality quality();
    void setQuality(Quality value);
    bool canSetQuality(Quality value);
    const char* qualityName(Quality value);
    const std::string& level();
    bool trial();
    bool neteaseAudio();
    const std::string& likes();

    bool playReport();
    void setPlayReport(bool value);
    LocalHijackMode localHijackMode();
    void setLocalHijackMode(LocalHijackMode value);
    const char* localHijackModeName(LocalHijackMode value);
    bool localHijackReport();
    void setLocalHijackReport(bool value);
    bool hijacked();
    const std::string& activeLocalPath();
}
