#include "app/player/MediaSession.h"
#include "app/player/AudioPitch.h"
#include "app/player/FileStream.h"
#include "app/player/HttpStream.h"

extern "C" {
#include <filesystem>
#include <string_view>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace {
    constexpr const char* LOCAL_PREFIX = "file:";
    constexpr int IO_BUFFER = 64 * 1024;
    constexpr double RING_SECONDS = 4.0;
    constexpr size_t MAX_FRAMES = 6;

    std::uint8_t clampByte(int value) {
        return (std::uint8_t) (value < 0 ? 0 : value > 255 ? 255 : value);
    }

    void convertFrame(const AVFrame* source, std::vector<std::uint8_t>& out) {
        int width = source->width;
        int height = source->height;
        out.resize((size_t) width * (size_t) height * 4);
        bool full = source->color_range == AVCOL_RANGE_JPEG || source->format == AV_PIX_FMT_YUVJ420P;
        bool hd =
                source->colorspace == AVCOL_SPC_BT709 || (source->colorspace == AVCOL_SPC_UNSPECIFIED && height >= 720);
        double scale = full ? 1.0 : 255.0 / 219.0;
        double chroma = full ? 1.0 : 255.0 / 224.0;
        double kr = hd ? 0.2126 : 0.299;
        double kb = hd ? 0.0722 : 0.114;
        double kg = 1.0 - kr - kb;
        int y = (int) std::lround(scale * 65536.0);
        int rv = (int) std::lround(2.0 * (1.0 - kr) * chroma * 65536.0);
        int bu = (int) std::lround(2.0 * (1.0 - kb) * chroma * 65536.0);
        int gu = (int) std::lround(2.0 * (1.0 - kb) * kb / kg * chroma * 65536.0);
        int gv = (int) std::lround(2.0 * (1.0 - kr) * kr / kg * chroma * 65536.0);
        int offset = full ? 0 : 16;
        for (int row = 0; row < height; row++) {
            const std::uint8_t* lumaRow = source->data[0] + (size_t) row * source->linesize[0];
            const std::uint8_t* uRow = source->data[1] + (size_t) (row / 2) * source->linesize[1];
            const std::uint8_t* vRow = source->data[2] + (size_t) (row / 2) * source->linesize[2];
            std::uint8_t* target = out.data() + (size_t) row * (size_t) width * 4;
            for (int column = 0; column < width; column++) {
                int luma = (lumaRow[column] - offset) * y;
                int u = uRow[column / 2] - 128;
                int v = vRow[column / 2] - 128;
                target[0] = clampByte((luma + rv * v + 32768) >> 16);
                target[1] = clampByte((luma - gu * u - gv * v + 32768) >> 16);
                target[2] = clampByte((luma + bu * u + 32768) >> 16);
                target[3] = 255;
                target += 4;
            }
        }
    }
}

namespace {
    struct Retired {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };

    std::mutex retiredLock;
    std::vector<Retired> retired;
}

void MediaSession::retire(std::shared_ptr<MediaSession> session) {
    if (!session) {
        return;
    }
    auto done = std::make_shared<std::atomic<bool>>(false);
    std::thread thread([session = std::move(session), done]() mutable {
        session.reset();
        *done = true;
    });
    std::lock_guard<std::mutex> guard(retiredLock);
    retired.push_back({std::move(thread), done});
}

void MediaSession::reap(bool wait) {
    std::vector<Retired> finished;
    {
        std::lock_guard<std::mutex> guard(retiredLock);
        for (auto it = retired.begin(); it != retired.end();) {
            if (wait || it->done->load()) {
                finished.push_back(std::move(*it));
                it = retired.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (Retired& item : finished) {
        if (item.thread.joinable()) {
            item.thread.join();
        }
    }
}

struct MediaSession::Decoder {
    explicit Decoder(ByteSource& source, const std::atomic<bool>* stop = nullptr) : stream(source), stopping(stop) {}
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;
    ~Decoder();

    ByteSource& stream;
    const std::atomic<bool>* stopping;
    AVIOContext* io = nullptr;
    AVFormatContext* format = nullptr;
    AVCodecContext* audio = nullptr;
    AVCodecContext* video = nullptr;
    SwrContext* resampler = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    int audioStream = -1;
    int videoStream = -1;
    std::vector<float> scratch;
};

static void quiet() {
    static std::once_flag once;
    std::call_once(once, [] { av_log_set_level(AV_LOG_QUIET); });
}

std::string MediaSession::local(const std::string& path) {
    return LOCAL_PREFIX + path;
}

bool MediaSession::canDecode(const std::filesystem::path& path) {
    quiet();
    FileStream stream(path);
    Decoder d(stream);
    if (stream.failed() || !openDecoder(d, false, 1)) {
        return false;
    }
    for (int i = 0; i < 64; i++) {
        int result = av_read_frame(d.format, d.packet);
        if (result == AVERROR_EOF) {
            avcodec_send_packet(d.audio, nullptr);
        } else if (result < 0) {
            break;
        } else if (d.packet->stream_index == d.audioStream) {
            avcodec_send_packet(d.audio, d.packet);
        }
        av_packet_unref(d.packet);
        if (avcodec_receive_frame(d.audio, d.frame) == 0 && d.frame->nb_samples > 0) {
            return true;
        }
        if (result == AVERROR_EOF) {
            break;
        }
    }
    return false;
}

MediaSession::MediaSession(std::string url, std::int64_t size, int sampleRate, bool video, double start, bool analyse)
    : url(std::move(url)),
      expected(size),
      rate(sampleRate > 0 ? sampleRate : 48000),
      wantVideo(video),
      analysed(analyse && !video),
      startAt(std::max(0.0, start)) {
    quiet();
    ring.assign((size_t) (rate * RING_SECONDS) * 2, 0.0f);
    clockBase = startAt;
    if (analysed) {
        AudioPitch::begin(this);
    }
    if (this->url.rfind(LOCAL_PREFIX, 0) == 0) {
        std::string local = this->url.substr(std::string_view(LOCAL_PREFIX).size());
        stream = std::make_unique<FileStream>(std::filesystem::path(std::u8string(local.begin(), local.end())));
    } else {
        stream = std::make_unique<HttpStream>(this->url, expected);
    }
    worker = std::thread([this] { run(); });
}

MediaSession::~MediaSession() {
    stopping = true;
    if (stream) {
        stream->abort();
    }
    wake.notify_all();
    frameWake.notify_all();
    if (worker.joinable()) {
        worker.join();
    }
    decoder.reset();
}

int MediaSession::readPacket(void* opaque, std::uint8_t* buffer, int size) {
    auto& d = *static_cast<Decoder*>(opaque);
    if (d.stopping && *d.stopping) {
        return AVERROR_EXIT;
    }
    int read = d.stream.read(buffer, size);
    if (read > 0) {
        return read;
    }
    return read == 0 ? AVERROR_EOF : AVERROR(EIO);
}

std::int64_t MediaSession::seekStream(void* opaque, std::int64_t offset, int whence) {
    auto& d = *static_cast<Decoder*>(opaque);
    if ((whence & AVSEEK_SIZE) != 0) {
        return d.stream.size();
    }
    return d.stream.seek(offset, whence & ~AVSEEK_FORCE);
}

bool MediaSession::openDecoder(Decoder& d, bool wantVideo, int threads) {
    auto* buffer = (std::uint8_t*) av_malloc(IO_BUFFER);
    if (!buffer) {
        return false;
    }
    d.io = avio_alloc_context(buffer, IO_BUFFER, 0, &d, &MediaSession::readPacket, nullptr, &MediaSession::seekStream);
    if (d.io == nullptr) {
        av_free(buffer);
        return false;
    }
    d.format = avformat_alloc_context();
    if (!d.format) {
        return false;
    }
    d.format->pb = d.io;
    d.format->flags |= AVFMT_FLAG_CUSTOM_IO;
    if (avformat_open_input(&d.format, nullptr, nullptr, nullptr) < 0) {
        return false;
    }
    if (avformat_find_stream_info(d.format, nullptr) < 0) {
        return false;
    }
    d.audioStream = av_find_best_stream(d.format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (wantVideo) {
        d.videoStream = av_find_best_stream(d.format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    }
    auto openCodec = [&](int index) -> AVCodecContext* {
        const AVCodecParameters* parameters = d.format->streams[index]->codecpar;
        const AVCodec* codec = avcodec_find_decoder(parameters->codec_id);
        if (codec == nullptr) {
            return nullptr;
        }
        AVCodecContext* context = avcodec_alloc_context3(codec);
        if (context == nullptr || avcodec_parameters_to_context(context, parameters) < 0) {
            avcodec_free_context(&context);
            return nullptr;
        }
        context->thread_count = threads;
        context->pkt_timebase = d.format->streams[index]->time_base;
        if (avcodec_open2(context, codec, nullptr) < 0) {
            avcodec_free_context(&context);
            return nullptr;
        }
        return context;
    };
    if (d.audioStream >= 0) {
        d.audio = openCodec(d.audioStream);
    }
    if (d.videoStream >= 0) {
        d.video = openCodec(d.videoStream);
    }
    if (d.audio == nullptr) {
        return false;
    }
    d.packet = av_packet_alloc();
    d.frame = av_frame_alloc();
    return d.packet && d.frame;
}

bool MediaSession::open() {
    decoder = std::make_unique<Decoder>(*stream, &stopping);
    Decoder& d = *decoder;
    if (!openDecoder(d, wantVideo, 0)) {
        return false;
    }
    AVChannelLayout layout = d.audio->ch_layout;
    if (layout.order == AV_CHANNEL_ORDER_UNSPEC) {
        av_channel_layout_default(&layout, layout.nb_channels > 0 ? layout.nb_channels : 2);
    }
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    if (swr_alloc_set_opts2(&d.resampler, &stereo, AV_SAMPLE_FMT_FLT, rate, &layout, d.audio->sample_fmt,
                            d.audio->sample_rate, 0, nullptr) < 0 ||
        swr_init(d.resampler) < 0) {
        return false;
    }
    double seconds = d.format->duration > 0 ? (double) d.format->duration / AV_TIME_BASE : 0.0;
    if (seconds <= 0.0) {
        const AVStream* audioStream = d.format->streams[d.audioStream];
        if (audioStream->duration > 0) {
            seconds = (double) audioStream->duration * av_q2d(audioStream->time_base);
        }
    }
    length = seconds;
    videoFlag = d.video != nullptr;
    return true;
}

MediaSession::Decoder::~Decoder() {
    av_frame_free(&frame);
    av_packet_free(&packet);
    swr_free(&resampler);
    avcodec_free_context(&audio);
    avcodec_free_context(&video);
    if (format != nullptr) {
        avformat_close_input(&format);
    }
    if (io != nullptr) {
        av_freep(&io->buffer);
        avio_context_free(&io);
    }
}

void MediaSession::applySeek(double target) {
    Decoder& d = *decoder;
    double clamped = std::max(0.0, length > 0.0 ? std::min(target, length.load()) : target);
    std::int64_t timestamp = (std::int64_t) (clamped * AV_TIME_BASE);
    if (avformat_seek_file(d.format, -1, INT64_MIN, timestamp, timestamp, 0) < 0) {
        av_seek_frame(d.format, -1, timestamp, AVSEEK_FLAG_BACKWARD);
    }
    avcodec_flush_buffers(d.audio);
    if (d.video != nullptr) {
        avcodec_flush_buffers(d.video);
    }
    swr_close(d.resampler);
    swr_init(d.resampler);
    {
        std::lock_guard<std::mutex> guard(ringLock);
        head = 0;
        count = 0;
        clockBase = clamped;
        played = 0;
    }
    {
        std::lock_guard<std::mutex> guard(frameLock);
        frames.clear();
        firstShown = false;
    }
    skipUntil = clamped;
    drained = false;
    endedFlag = false;
}

bool MediaSession::writeAudio(const float* samples, int frameCount) {
    size_t capacity = ring.size() / 2;
    int offset = 0;
    while (offset < frameCount) {
        std::unique_lock<std::mutex> guard(ringLock);
        wake.wait(guard, [&] { return stopping || seekPending || count < capacity; });
        if (stopping || seekPending) {
            return false;
        }
        size_t room = capacity - count;
        size_t take = std::min<size_t>(room, (size_t) (frameCount - offset));
        size_t tail = (head + count) % capacity;
        double at = clockBase + (double) (played + (std::int64_t) count) / rate;
        for (size_t i = 0; i < take; i++) {
            size_t slot = (tail + i) % capacity;
            ring[slot * 2] = samples[(offset + i) * 2];
            ring[slot * 2 + 1] = samples[(offset + i) * 2 + 1];
        }
        count += take;
        guard.unlock();
        if (analysed) {
            AudioPitch::feed(this, samples + (size_t) offset * 2, (int) take, rate, at);
        }
        offset += (int) take;
    }
    return true;
}

bool MediaSession::pushFrame(Frame&& frame) {
    std::unique_lock<std::mutex> guard(frameLock);
    while (!stopping && !seekPending && frames.size() >= MAX_FRAMES) {
        if (frames.front().pts < position() - 0.05) {
            frames.pop_front();
            continue;
        }
        frameWake.wait_for(guard, std::chrono::milliseconds(20));
    }
    if (stopping || seekPending) {
        return false;
    }
    frames.push_back(std::move(frame));
    return true;
}

bool MediaSession::decodeAudio(bool flushing) {
    Decoder& d = *decoder;
    AVRational base = d.format->streams[d.audioStream]->time_base;
    while (avcodec_receive_frame(d.audio, d.frame) == 0) {
        double pts = d.frame->pts != AV_NOPTS_VALUE ? d.frame->pts * av_q2d(base) : -1.0;
        int capacity = swr_get_out_samples(d.resampler, d.frame->nb_samples);
        d.scratch.resize((size_t) std::max(capacity, 1) * 2);
        std::uint8_t* planes[1] = {(std::uint8_t*) d.scratch.data()};
        int produced = swr_convert(d.resampler, planes, capacity, (const std::uint8_t**) d.frame->extended_data,
                                   d.frame->nb_samples);
        av_frame_unref(d.frame);
        if (produced <= 0) {
            continue;
        }
        int skip = 0;
        if (skipUntil >= 0.0 && pts >= 0.0) {
            double end = pts + (double) produced / rate;
            if (end <= skipUntil) {
                continue;
            }
            if (pts < skipUntil) {
                skip = std::clamp((int) std::lround((skipUntil - pts) * rate), 0, produced);
            }
            skipUntil = -1.0;
        }
        if (!writeAudio(d.scratch.data() + skip * 2, produced - skip)) {
            return false;
        }
    }
    if (flushing) {
        int capacity = 8192;
        d.scratch.resize((size_t) capacity * 2);
        std::uint8_t* planes[1] = {(std::uint8_t*) d.scratch.data()};
        int produced = swr_convert(d.resampler, planes, capacity, nullptr, 0);
        if (produced > 0 && !writeAudio(d.scratch.data(), produced)) {
            return false;
        }
    }
    return true;
}

bool MediaSession::decodeVideo(bool) {
    Decoder& d = *decoder;
    AVRational base = d.format->streams[d.videoStream]->time_base;
    while (avcodec_receive_frame(d.video, d.frame) == 0) {
        bool supported = d.frame->format == AV_PIX_FMT_YUV420P || d.frame->format == AV_PIX_FMT_YUVJ420P;
        std::int64_t stamp =
                d.frame->best_effort_timestamp != AV_NOPTS_VALUE ? d.frame->best_effort_timestamp : d.frame->pts;
        double pts = stamp != AV_NOPTS_VALUE ? stamp * av_q2d(base) : 0.0;
        if (!supported || (skipUntil >= 0.0 && pts + 0.04 < skipUntil)) {
            av_frame_unref(d.frame);
            continue;
        }
        Frame frame;
        frame.width = d.frame->width;
        frame.height = d.frame->height;
        frame.pts = pts;
        convertFrame(d.frame, frame.rgba);
        av_frame_unref(d.frame);
        if (!pushFrame(std::move(frame))) {
            return false;
        }
    }
    return true;
}

void MediaSession::finish() {
    drained = true;
    std::unique_lock<std::mutex> guard(ringLock);
    wake.wait(guard, [&] { return stopping || seekPending; });
}

void MediaSession::run() {
    if (!open()) {
        if (stream && stream->missingFile()) {
            missingFileFlag = true;
        }
        failedFlag = true;
        return;
    }
    openedFlag = true;
    if (startAt > 0.0) {
        applySeek(startAt);
    }
    Decoder& d = *decoder;
    while (!stopping) {
        if (seekPending.exchange(false)) {
            applySeek(seekTarget);
        }
        int result = av_read_frame(d.format, d.packet);
        if (result < 0) {
            if (stopping) {
                break;
            }
            if (result != AVERROR_EOF && stream->failed()) {
                failedFlag = true;
                break;
            }
            avcodec_send_packet(d.audio, nullptr);
            bool flushed = decodeAudio(true);
            if (d.video != nullptr) {
                avcodec_send_packet(d.video, nullptr);
                flushed = decodeVideo(true) && flushed;
            }
            if (flushed) {
                finish();
            }
            continue;
        }
        if (d.packet->stream_index == d.audioStream) {
            avcodec_send_packet(d.audio, d.packet);
            decodeAudio(false);
        } else if (d.video != nullptr && d.packet->stream_index == d.videoStream) {
            avcodec_send_packet(d.video, d.packet);
            decodeVideo(false);
        }
        av_packet_unref(d.packet);
    }
}

int MediaSession::pull(float* output, int frameCount) {
    std::unique_lock<std::mutex> guard(ringLock);
    size_t capacity = ring.size() / 2;
    size_t take = std::min<size_t>(count, (size_t) frameCount);
    for (size_t i = 0; i < take; i++) {
        size_t slot = (head + i) % capacity;
        output[i * 2] = ring[slot * 2];
        output[i * 2 + 1] = ring[slot * 2 + 1];
    }
    head = (head + take) % capacity;
    count -= take;
    played += (std::int64_t) take;
    bool empty = count == 0;
    guard.unlock();
    if (take > 0) {
        wake.notify_all();
    }
    if (empty && drained) {
        endedFlag = true;
    }
    return (int) take;
}

void MediaSession::recordRendered(int outputFrames, double outputRate, double tempo) {
    if (outputFrames <= 0 || outputRate <= 0.0) {
        return;
    }
    double realSec = (double) outputFrames / outputRate;
    double pace = std::isfinite(tempo) && tempo > 0.0 ? tempo : 1.0;
    auto addReal = (std::uint64_t) std::llround(realSec * 1000000000.0);
    auto addContent = (std::uint64_t) std::llround(realSec * pace * 1000000000.0);
    renderedNs.fetch_add(addReal, std::memory_order_relaxed);
    contentNs.fetch_add(addContent, std::memory_order_relaxed);
}

MediaSession::PlayedTime MediaSession::takePlayed() {
    std::uint64_t real = renderedNs.exchange(0, std::memory_order_relaxed);
    std::uint64_t content = contentNs.exchange(0, std::memory_order_relaxed);
    return {(double) real * 1e-9, (double) content * 1e-9};
}

void MediaSession::setPaused(bool value) {
    pausedFlag = value;
}

bool MediaSession::paused() const {
    return pausedFlag;
}

void MediaSession::seek(double seconds) {
    seekTarget = std::max(0.0, seconds);
    {
        std::lock_guard<std::mutex> guard(ringLock);
        clockBase = seekTarget.load();
        played = 0;
        head = 0;
        count = 0;
    }
    endedFlag = false;
    drained = false;
    seekCount++;
    seekPending = true;
    wake.notify_all();
    frameWake.notify_all();
}

double MediaSession::position() const {
    double value = clockBase + (double) played / rate;
    double total = length;
    return total > 0.0 ? std::min(value, total) : value;
}

std::uint64_t MediaSession::seeks() const {
    return seekCount;
}

double MediaSession::duration() const {
    return length;
}

bool MediaSession::opened() const {
    return openedFlag;
}

bool MediaSession::buffering() const {
    if (!openedFlag) {
        return !failedFlag;
    }
    if (seekPending) {
        return true;
    }
    std::lock_guard<std::mutex> guard(ringLock);
    return count == 0 && !drained;
}

bool MediaSession::ended() const {
    return endedFlag;
}

bool MediaSession::failed() const {
    return failedFlag;
}

bool MediaSession::fileMissing() const {
    return missingFileFlag;
}

float MediaSession::buffered() const {
    return openedFlag && stream ? stream->buffered() : 0.0f;
}

bool MediaSession::hasVideo() const {
    return videoFlag;
}

bool MediaSession::takeFrame(Frame& frame) {
    double clock = position();
    std::unique_lock<std::mutex> guard(frameLock);
    if (frames.empty()) {
        return false;
    }
    if (!firstShown) {
        firstShown = true;
        frame = std::move(frames.front());
        frames.pop_front();
        guard.unlock();
        frameWake.notify_all();
        return true;
    }
    if (frames.front().pts > clock + 0.005) {
        return false;
    }
    while (frames.size() > 1 && frames[1].pts <= clock + 0.005) {
        frames.pop_front();
    }
    frame = std::move(frames.front());
    frames.pop_front();
    guard.unlock();
    frameWake.notify_all();
    return true;
}
