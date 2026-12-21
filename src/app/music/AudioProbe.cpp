#include "app/music/AudioProbe.h"
#include "app/player/FileStream.h"
#include "app/player/Player.h"
#include "app/system/Text.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
}

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <mutex>

namespace AudioProbe {

    namespace {
        constexpr int IO_BUFFER_SIZE = 32 * 1024;
        std::once_flag logInitOnce;

        std::string lowerAscii(std::string_view text) {
            std::string out(text);
            std::transform(out.begin(), out.end(), out.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return out;
        }

        int readPacket(void* opaque, std::uint8_t* buffer, int size) {
            FileStream* stream = static_cast<FileStream*>(opaque);
            int got = stream->read(buffer, size);
            if (got > 0) {
                return got;
            }
            return got == 0 ? AVERROR_EOF : AVERROR(EIO);
        }

        std::int64_t seekStream(void* opaque, std::int64_t offset, int whence) {
            FileStream* stream = static_cast<FileStream*>(opaque);
            if ((whence & AVSEEK_SIZE) != 0) {
                return stream->size();
            }
            return stream->seek(offset, whence & ~AVSEEK_FORCE);
        }

        bool readExact(FileStream& stream, std::uint8_t* dst, size_t count) {
            size_t total = 0;
            while (total < count) {
                int got = stream.read(dst + total, (int) (count - total));
                if (got <= 0) {
                    return false;
                }
                total += (size_t) got;
            }
            return true;
        }

        std::string mapCodecFormat(AVCodecID codecId, const std::filesystem::path& path) {
            switch (codecId) {
                case AV_CODEC_ID_FLAC:
                    return "flac";
                case AV_CODEC_ID_MP3:
                    return "mp3";
                case AV_CODEC_ID_AAC: {
                    std::string ext = lowerAscii(Text::fromPath(path.extension()));
                    return ext == ".m4a" ? "m4a" : "aac";
                }
                case AV_CODEC_ID_ALAC:
                    return "alac";
                case AV_CODEC_ID_VORBIS:
                    return "ogg";
                case AV_CODEC_ID_OPUS:
                    return "opus";
                case AV_CODEC_ID_APE:
                    return "ape";
                case AV_CODEC_ID_WAVPACK:
                    return "wv";
                case AV_CODEC_ID_DSD_LSBF:
                case AV_CODEC_ID_DSD_MSBF:
                case AV_CODEC_ID_DSD_LSBF_PLANAR:
                case AV_CODEC_ID_DSD_MSBF_PLANAR:
                    return "dsf";
                default:
                    break;
            }
            if (codecId >= AV_CODEC_ID_FIRST_AUDIO && codecId < AV_CODEC_ID_ADPCM_IMA_QT) {
                return "wav";
            }
            const char* name = avcodec_get_name(codecId);
            if (name != nullptr && *name != '\0') {
                return lowerAscii(name);
            }
            std::string ext = lowerAscii(Text::fromPath(path.extension()));
            if (ext.size() > 1 && ext.front() == '.') {
                return ext.substr(1);
            }
            return {};
        }

        struct FfmpegGuard {
            std::uint8_t* ioBuffer = nullptr;
            AVIOContext* io = nullptr;
            AVFormatContext* fmt = nullptr;

            ~FfmpegGuard() {
                if (fmt != nullptr) {
                    avformat_close_input(&fmt);
                }
                if (io != nullptr) {
                    av_freep(&io->buffer);
                    avio_context_free(&io);
                } else if (ioBuffer != nullptr) {
                    av_free(ioBuffer);
                }
            }
        };
    }

    bool isLosslessFormat(std::string_view format) {
        std::string f = lowerAscii(format);
        return f == "flac" || f == "alac" || f == "wav" || f == "ape" || f == "wv" || f == "dsf" || f == "dff";
    }

    int estimateQuality(std::string_view format, int bitrateKbps, int sampleRate, int bitDepth, int channels) {
        std::string f = lowerAscii(format);
        if (isLosslessFormat(f)) {
            if (channels > 2) {
                return (int) Player::Quality::Sky;
            }
            if (sampleRate >= 192000) {
                return (int) Player::Quality::Jymaster;
            }
            if (sampleRate >= 96000 || (bitDepth >= 24 && bitrateKbps >= 1600)) {
                return (int) Player::Quality::Hires;
            }
            return (int) Player::Quality::Lossless;
        }
        bool isM4a = (f == "m4a" || f == "aac");
        if (isM4a ? (bitrateKbps >= 208) : (bitrateKbps >= 256)) {
            return (int) Player::Quality::Exhigh;
        }
        if (isM4a ? (bitrateKbps >= 128) : (bitrateKbps >= 160)) {
            return (int) Player::Quality::Higher;
        }
        return (int) Player::Quality::Standard;
    }

    Info probe(const std::filesystem::path& path) {
        Info out;
        FileStream stream(path);
        std::int64_t totalSize = stream.size();
        if (stream.failed() || totalSize <= 0) {
            return out;
        }

        if (totalSize >= 42) {
            std::uint8_t head[42] = {};
            if (readExact(stream, head, sizeof(head)) && std::memcmp(head, "fLaC", 4) == 0 &&
                (head[4] & 0x7F) == 0) {
                std::int64_t blockLen = ((std::int64_t) head[5] << 16) | ((std::int64_t) head[6] << 8) | head[7];
                if (blockLen >= 18) {
                    const std::uint8_t* info = head + 8;
                    int sampleRate = ((int) info[10] << 12) | ((int) info[11] << 4) | (info[12] >> 4);
                    int channels = ((info[12] >> 1) & 0x07) + 1;
                    int bitDepth = (((info[12] & 0x01) << 4) | (info[13] >> 4)) + 1;
                    std::int64_t totalSamples = ((std::int64_t) (info[13] & 0x0F) << 32) |
                            ((std::int64_t) info[14] << 24) | ((std::int64_t) info[15] << 16) |
                            ((std::int64_t) info[16] << 8) | info[17];
                    if (sampleRate > 0 && totalSamples > 0) {
                        out.format = "flac";
                        out.sampleRate = sampleRate;
                        out.channels = channels;
                        out.bitDepth = bitDepth;
                        out.durationMs = totalSamples * 1000 / sampleRate;
                        out.bitrateKbps = out.durationMs > 0 ? (int) ((totalSize * 8) / out.durationMs) : 0;
                        out.qualityLevel = estimateQuality(out.format, out.bitrateKbps, out.sampleRate, out.bitDepth,
                                                           out.channels);
                        out.valid = true;
                        return out;
                    }
                }
            }
            stream.seek(0, SEEK_SET);
        }

        std::call_once(logInitOnce, [] { av_log_set_level(AV_LOG_QUIET); });

        FfmpegGuard guard;
        guard.ioBuffer = (std::uint8_t*) av_malloc(IO_BUFFER_SIZE);
        if (guard.ioBuffer == nullptr) {
            return out;
        }
        guard.io = avio_alloc_context(guard.ioBuffer, IO_BUFFER_SIZE, 0, &stream, &readPacket, nullptr, &seekStream);
        if (guard.io == nullptr) {
            return out;
        }
        guard.fmt = avformat_alloc_context();
        if (guard.fmt == nullptr) {
            return out;
        }
        guard.fmt->pb = guard.io;
        guard.fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
        guard.fmt->probesize = 256 * 1024;
        guard.fmt->max_analyze_duration = AV_TIME_BASE;

        if (avformat_open_input(&guard.fmt, nullptr, nullptr, nullptr) < 0) {
            return out;
        }
        if (avformat_find_stream_info(guard.fmt, nullptr) < 0) {
            return out;
        }

        int streamIndex = av_find_best_stream(guard.fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (streamIndex < 0) {
            return out;
        }

        const AVStream* st = guard.fmt->streams[streamIndex];
        const AVCodecParameters* par = st->codecpar;
        out.format = mapCodecFormat(par->codec_id, path);
        out.sampleRate = par->sample_rate;
        out.channels = par->ch_layout.nb_channels;
        out.bitDepth = par->bits_per_raw_sample > 0 ? par->bits_per_raw_sample : par->bits_per_coded_sample;
        if (out.bitDepth <= 0 && isLosslessFormat(out.format) && par->format >= 0) {
            int bytes = av_get_bytes_per_sample((AVSampleFormat) par->format);
            if (bytes > 0) {
                out.bitDepth = bytes * 8;
            }
        }

        if (guard.fmt->duration > 0) {
            out.durationMs = (std::int64_t) ((double) guard.fmt->duration * 1000.0 / AV_TIME_BASE);
        } else if (st->duration > 0) {
            out.durationMs = (std::int64_t) ((double) st->duration * av_q2d(st->time_base) * 1000.0);
        }

        if (par->bit_rate > 0) {
            out.bitrateKbps = (int) (par->bit_rate / 1000);
        } else if (guard.fmt->bit_rate > 0) {
            out.bitrateKbps = (int) (guard.fmt->bit_rate / 1000);
        } else if (out.durationMs > 0) {
            out.bitrateKbps = (int) ((totalSize * 8) / out.durationMs);
        }

        out.qualityLevel = estimateQuality(out.format, out.bitrateKbps, out.sampleRate, out.bitDepth, out.channels);
        out.valid = true;
        return out;
    }
}
