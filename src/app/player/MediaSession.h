#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class ByteSource;

class MediaSession {
public:
    struct Frame {
        int width = 0;
        int height = 0;
        double pts = 0.0;
        std::vector<std::uint8_t> rgba;
    };

    struct PlayedTime {
        double realSeconds = 0.0;
        double contentSeconds = 0.0;
    };

    MediaSession(std::string url, std::int64_t size, int sampleRate, bool video, double start, bool analyse = true);
    ~MediaSession();
    MediaSession(const MediaSession&) = delete;
    MediaSession& operator=(const MediaSession&) = delete;

    static std::string local(const std::string& path);
    static bool canDecode(const std::filesystem::path& path);
    static void retire(std::shared_ptr<MediaSession> session);
    static void reap(bool wait);

    int pull(float* output, int frames);
    void recordRendered(int outputFrames, double outputRate, double tempo = 1.0);
    PlayedTime takePlayed();
    void setPaused(bool paused);
    bool paused() const;
    void seek(double seconds);
    double position() const;
    std::uint64_t seeks() const;
    double duration() const;
    bool opened() const;
    bool buffering() const;
    bool ended() const;
    bool failed() const;
    bool fileMissing() const;
    float buffered() const;
    bool hasVideo() const;
    bool takeFrame(Frame& frame);

private:
    struct Decoder;

    void run();
    bool open();
    static bool openDecoder(Decoder& d, bool wantVideo, int threads);
    void applySeek(double target);
    bool writeAudio(const float* samples, int frames);
    bool pushFrame(Frame&& frame);
    bool decodeAudio(bool flushing);
    bool decodeVideo(bool flushing);
    void finish();

    static int readPacket(void* opaque, std::uint8_t* buffer, int size);
    static std::int64_t seekStream(void* opaque, std::int64_t offset, int whence);

    std::string url;
    std::int64_t expected = 0;
    int rate = 48000;
    bool wantVideo = false;
    bool analysed = true;
    double startAt = 0.0;

    std::unique_ptr<ByteSource> stream;
    std::unique_ptr<Decoder> decoder;

    mutable std::mutex ringLock;
    std::condition_variable wake;
    std::vector<float> ring;
    size_t head = 0;
    size_t count = 0;

    mutable std::mutex frameLock;
    std::condition_variable frameWake;
    std::deque<Frame> frames;
    bool firstShown = false;

    std::atomic<bool> stopping{false};
    std::atomic<bool> pausedFlag{false};
    std::atomic<bool> openedFlag{false};
    std::atomic<bool> failedFlag{false};
    std::atomic<bool> missingFileFlag{false};
    std::atomic<bool> drained{false};
    std::atomic<bool> endedFlag{false};
    std::atomic<bool> videoFlag{false};
    std::atomic<bool> seekPending{false};
    std::atomic<std::uint64_t> seekCount{0};
    std::atomic<double> seekTarget{0.0};
    std::atomic<double> clockBase{0.0};
    std::atomic<std::int64_t> played{0};
    std::atomic<std::uint64_t> renderedNs{0};
    std::atomic<std::uint64_t> contentNs{0};
    std::atomic<double> length{0.0};
    double skipUntil = -1.0;
    std::thread worker;
};
