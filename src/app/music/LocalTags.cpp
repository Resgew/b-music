#include "app/music/LocalTags.h"
#include "app/music/NcmFile.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace LocalTags {

    namespace {
        constexpr std::int64_t FRAME_LIMIT = 1024 * 1024;
        constexpr std::int64_t BLOCK_LIMIT = 4 * 1024 * 1024;
        constexpr std::int64_t MOOV_LIMIT = 32 * 1024 * 1024;
        constexpr std::string_view KEY_MARK = "163 key";

        struct Fields {
            std::string title;
            std::vector<std::string> artists;
            std::string album;
            std::string meta;
            std::int64_t duration = 0;
            int sampleRate = 0;
            int bitDepth = 0;
            int channels = 0;
            int bitrateKbps = 0;
        };

        void append(std::string& out, std::uint32_t code) {
            if (code < 0x80) {
                out += (char) code;
            } else if (code < 0x800) {
                out += (char) (0xC0 | (code >> 6));
                out += (char) (0x80 | (code & 0x3F));
            } else if (code < 0x10000) {
                out += (char) (0xE0 | (code >> 12));
                out += (char) (0x80 | ((code >> 6) & 0x3F));
                out += (char) (0x80 | (code & 0x3F));
            } else {
                out += (char) (0xF0 | (code >> 18));
                out += (char) (0x80 | ((code >> 12) & 0x3F));
                out += (char) (0x80 | ((code >> 6) & 0x3F));
                out += (char) (0x80 | (code & 0x3F));
            }
        }

        std::string latin1(const std::uint8_t* data, size_t size) {
            std::string out;
            for (size_t i = 0; i < size; i++) {
                append(out, data[i] == 0 ? (std::uint32_t) '/' : data[i]);
            }
            return out;
        }

        std::string utf16(const std::uint8_t* data, size_t size, bool big) {
            std::string out;
            size_t i = 0;
            if (size >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
                big = false;
                i = 2;
            } else if (size >= 2 && data[0] == 0xFE && data[1] == 0xFF) {
                big = true;
                i = 2;
            }
            while (i + 1 < size) {
                std::uint32_t unit = big ? (std::uint32_t) ((data[i] << 8) | data[i + 1])
                                         : (std::uint32_t) ((data[i + 1] << 8) | data[i]);
                i += 2;
                if (unit >= 0xD800 && unit < 0xDC00 && i + 1 < size) {
                    std::uint32_t low = big ? (std::uint32_t) ((data[i] << 8) | data[i + 1])
                                            : (std::uint32_t) ((data[i + 1] << 8) | data[i]);
                    if (low >= 0xDC00 && low < 0xE000) {
                        i += 2;
                        unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                    }
                }
                if (unit == 0) {
                    if (i + 1 < size && data[i] == 0xFF && data[i + 1] == 0xFE) {
                        big = false;
                        i += 2;
                    } else if (i + 1 < size && data[i] == 0xFE && data[i + 1] == 0xFF) {
                        big = true;
                        i += 2;
                    }
                    out += '/';
                    continue;
                }
                append(out, unit);
            }
            return out;
        }

        std::string trimmed(std::string text) {
            while (!text.empty() && (text.back() == '/' || text.back() == ' ' || text.back() == '\0')) {
                text.pop_back();
            }
            size_t start = 0;
            while (start < text.size() && (text[start] == ' ' || text[start] == '/')) {
                start++;
            }
            return text.substr(start);
        }

        std::string decoded(const std::uint8_t* data, size_t size, int encoding) {
            std::string out;
            if (encoding == 1) {
                out = utf16(data, size, false);
            } else if (encoding == 2) {
                out = utf16(data, size, true);
            } else if (encoding == 3) {
                out.assign((const char*) data, size);
                std::replace(out.begin(), out.end(), '\0', '/');
            } else {
                out = latin1(data, size);
            }
            return trimmed(out);
        }

        std::vector<std::string> split(const std::string& text) {
            std::vector<std::string> out;
            size_t start = 0;
            while (start <= text.size()) {
                size_t end = text.find('/', start);
                std::string part =
                        trimmed(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
                if (!part.empty()) {
                    out.push_back(part);
                }
                if (end == std::string::npos) {
                    break;
                }
                start = end + 1;
            }
            return out;
        }

        std::uint32_t big32(const std::uint8_t* b) {
            return ((std::uint32_t) b[0] << 24) | ((std::uint32_t) b[1] << 16) | ((std::uint32_t) b[2] << 8) | b[3];
        }

        std::uint32_t little32(const std::uint8_t* b) {
            return ((std::uint32_t) b[3] << 24) | ((std::uint32_t) b[2] << 16) | ((std::uint32_t) b[1] << 8) | b[0];
        }

        std::uint32_t synchsafe(const std::uint8_t* b) {
            return ((std::uint32_t) (b[0] & 0x7F) << 21) | ((std::uint32_t) (b[1] & 0x7F) << 14) |
                    ((std::uint32_t) (b[2] & 0x7F) << 7) | (std::uint32_t) (b[3] & 0x7F);
        }

        bool bytesAt(std::ifstream& in, std::int64_t offset, std::uint8_t* out, size_t size) {
            in.clear();
            in.seekg(offset);
            return (bool) in.read((char*) out, (std::streamsize) size);
        }

        std::vector<std::uint8_t> blockAt(std::ifstream& in, std::int64_t offset, std::int64_t size) {
            std::vector<std::uint8_t> out((size_t) std::max<std::int64_t>(0, size));
            if (out.empty() || !bytesAt(in, offset, out.data(), out.size())) {
                out.clear();
            }
            return out;
        }

        void keyFrom(const std::string& text, Fields& fields) {
            if (fields.meta.empty() && text.find(KEY_MARK) != std::string::npos) {
                fields.meta = NcmFile::meta(text);
            }
        }

        void frame(const std::string& id, const std::vector<std::uint8_t>& body, Fields& fields) {
            if (body.empty()) {
                return;
            }
            int encoding = body[0];
            if (id == "TIT2" || id == "TT2") {
                fields.title = decoded(body.data() + 1, body.size() - 1, encoding);
            } else if (id == "TPE1" || id == "TP1") {
                fields.artists = split(decoded(body.data() + 1, body.size() - 1, encoding));
            } else if (id == "TALB" || id == "TAL") {
                fields.album = decoded(body.data() + 1, body.size() - 1, encoding);
            } else if (id == "TLEN" || id == "TLE") {
                std::string text = decoded(body.data() + 1, body.size() - 1, encoding);
                if (!text.empty() &&
                    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                    fields.duration = std::stoll(text.substr(0, 12));
                }
            } else if (id == "COMM" || id == "COM") {
                if (body.size() > 4) {
                    keyFrom(decoded(body.data() + 4, body.size() - 4, encoding), fields);
                }
            } else if (id == "TXXX" || id == "TXX") {
                keyFrom(decoded(body.data() + 1, body.size() - 1, encoding), fields);
            }
        }

        bool wanted(const std::string& id) {
            static const char* const IDS[] = {"TIT2", "TPE1", "TALB", "TLEN", "COMM", "TXXX",
                                              "TT2",  "TP1",  "TAL",  "TLE",  "COM",  "TXX"};
            return std::any_of(std::begin(IDS), std::end(IDS), [&](const char* known) { return id == known; });
        }

        std::int64_t id3(std::ifstream& in, Fields& fields) {
            std::uint8_t head[10] = {};
            if (!bytesAt(in, 0, head, 10) || head[0] != 'I' || head[1] != 'D' || head[2] != '3') {
                return 0;
            }
            int version = head[3];
            std::int64_t size = synchsafe(head + 6);
            std::int64_t end = 10 + size;
            std::int64_t pos = 10;
            if ((head[5] & 0x40) != 0 && version >= 3) {
                std::uint8_t extended[4] = {};
                if (bytesAt(in, 10, extended, 4)) {
                    pos += version == 4 ? (std::int64_t) synchsafe(extended) : 4 + (std::int64_t) big32(extended);
                }
            }
            int headerSize = version == 2 ? 6 : 10;
            while (pos + headerSize <= end) {
                std::uint8_t frameHead[10] = {};
                if (!bytesAt(in, pos, frameHead, (size_t) headerSize) || frameHead[0] == 0) {
                    break;
                }
                std::string id;
                std::int64_t length = 0;
                if (version == 2) {
                    id.assign((const char*) frameHead, 3);
                    length = ((std::int64_t) frameHead[3] << 16) | ((std::int64_t) frameHead[4] << 8) | frameHead[5];
                } else {
                    id.assign((const char*) frameHead, 4);
                    length = version == 4 ? (std::int64_t) synchsafe(frameHead + 4)
                                          : (std::int64_t) big32(frameHead + 4);
                }
                if (length <= 0 || pos + headerSize + length > end) {
                    break;
                }
                if (wanted(id) && length <= FRAME_LIMIT) {
                    frame(id, blockAt(in, pos + headerSize, length), fields);
                }
                pos += headerSize + length;
            }
            return end + ((head[5] & 0x10) != 0 ? 10 : 0);
        }

        std::int64_t mpegLength(std::ifstream& in, std::int64_t start, std::int64_t total, Fields& fields) {
            std::vector<std::uint8_t> data = blockAt(in, start, std::min<std::int64_t>(65536, total - start));
            static const int RATES_V1[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
            static const int RATES_V2[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
            static const int SAMPLES[3][3] = {{44100, 48000, 32000}, {22050, 24000, 16000}, {11025, 12000, 8000}};
            for (size_t i = 0; i + 4 <= data.size(); i++) {
                if (data[i] != 0xFF || (data[i + 1] & 0xE0) != 0xE0) {
                    continue;
                }
                int version = (data[i + 1] >> 3) & 3;
                int layer = (data[i + 1] >> 1) & 3;
                int rateIndex = data[i + 2] >> 4;
                int sampleIndex = (data[i + 2] >> 2) & 3;
                if (version == 1 || layer != 1 || rateIndex == 0 || rateIndex == 15 || sampleIndex == 3) {
                    continue;
                }
                int family = version == 3 ? 0 : version == 2 ? 1 : 2;
                int rate = SAMPLES[family][sampleIndex];
                int perFrame = version == 3 ? 1152 : 576;
                int kbps = version == 3 ? RATES_V1[rateIndex] : RATES_V2[rateIndex];
                bool mono = (data[i + 3] >> 6) == 3;
                fields.sampleRate = rate;
                fields.channels = mono ? 1 : 2;
                fields.bitrateKbps = kbps;
                size_t side = version == 3 ? (mono ? 21 : 36) : (mono ? 13 : 21);
                auto frames = [&](size_t at, size_t field) -> std::int64_t {
                    if (at + field + 4 > data.size()) {
                        return 0;
                    }
                    return big32(data.data() + at + field);
                };
                std::int64_t count = 0;
                if (i + side + 12 <= data.size()) {
                    const std::uint8_t* tag = data.data() + i + side;
                    bool xing = std::string_view((const char*) tag, 4) == "Xing" ||
                            std::string_view((const char*) tag, 4) == "Info";
                    if (xing && (big32(tag + 4) & 1) != 0) {
                        count = frames(i + side, 8);
                    }
                }
                if (count == 0 && i + 36 + 18 <= data.size() &&
                    std::string_view((const char*) data.data() + i + 36, 4) == "VBRI") {
                    count = frames(i + 36, 14);
                }
                if (count > 0) {
                    std::int64_t ms = count * perFrame * 1000 / rate;
                    std::int64_t bytes = total - start - (std::int64_t) i;
                    if (ms > 0 && bytes > 0) {
                        fields.bitrateKbps = (int) (bytes * 8 / ms);
                    }
                    return ms;
                }
                return (total - start - (std::int64_t) i) * 8 / kbps;
            }
            return 0;
        }

        bool flac(std::ifstream& in, std::int64_t start, Fields& fields) {
            std::uint8_t magic[4] = {};
            if (!bytesAt(in, start, magic, 4) || std::string_view((const char*) magic, 4) != "fLaC") {
                return false;
            }
            std::int64_t pos = start + 4;
            for (int guard = 0; guard < 128; guard++) {
                std::uint8_t head[4] = {};
                if (!bytesAt(in, pos, head, 4)) {
                    break;
                }
                bool last = (head[0] & 0x80) != 0;
                int type = head[0] & 0x7F;
                std::int64_t length = ((std::int64_t) head[1] << 16) | ((std::int64_t) head[2] << 8) | head[3];
                if (type == 0 && length >= 18) {
                    std::vector<std::uint8_t> info = blockAt(in, pos + 4, length);
                    if (info.size() >= 18) {
                        std::int64_t rate =
                                ((std::int64_t) info[10] << 12) | ((std::int64_t) info[11] << 4) | (info[12] >> 4);
                        std::int64_t samples = ((std::int64_t) (info[13] & 0x0F) << 32) |
                                ((std::int64_t) info[14] << 24) | ((std::int64_t) info[15] << 16) |
                                ((std::int64_t) info[16] << 8) | info[17];
                        if (rate > 0) {
                            fields.sampleRate = (int) rate;
                            fields.channels = ((info[12] >> 1) & 0x07) + 1;
                            fields.bitDepth = (((info[12] & 0x01) << 4) | (info[13] >> 4)) + 1;
                            fields.duration = samples * 1000 / rate;
                        }
                    }
                } else if (type == 4 && length <= BLOCK_LIMIT) {
                    std::vector<std::uint8_t> block = blockAt(in, pos + 4, length);
                    size_t at = 0;
                    auto take = [&](std::uint32_t& value) {
                        if (at + 4 > block.size()) {
                            return false;
                        }
                        value = little32(block.data() + at);
                        at += 4;
                        return true;
                    };
                    std::uint32_t vendor = 0;
                    std::uint32_t count = 0;
                    if (take(vendor) && (at += vendor) <= block.size() && take(count)) {
                        for (std::uint32_t i = 0; i < count; i++) {
                            std::uint32_t size = 0;
                            if (!take(size) || at + size > block.size()) {
                                break;
                            }
                            std::string entry((const char*) block.data() + at, size);
                            at += size;
                            size_t equals = entry.find('=');
                            if (equals == std::string::npos) {
                                continue;
                            }
                            std::string key = entry.substr(0, equals);
                            std::transform(key.begin(), key.end(), key.begin(),
                                           [](unsigned char c) { return (char) std::toupper(c); });
                            std::string value = entry.substr(equals + 1);
                            if (key == "TITLE") {
                                fields.title = value;
                            } else if (key == "ARTIST") {
                                for (const std::string& name : split(value)) {
                                    fields.artists.push_back(name);
                                }
                            } else if (key == "ALBUM") {
                                fields.album = value;
                            } else {
                                keyFrom(value, fields);
                            }
                        }
                    }
                }
                pos += 4 + length;
                if (last) {
                    break;
                }
            }
            return true;
        }

        void atoms(const std::uint8_t* data, size_t size, Fields& fields, std::int64_t& scale, int depth) {
            size_t at = 0;
            while (depth < 8 && at + 8 <= size) {
                std::uint64_t length = big32(data + at);
                std::string type((const char*) data + at + 4, 4);
                size_t header = 8;
                if (length == 1 && at + 16 <= size) {
                    length = ((std::uint64_t) big32(data + at + 8) << 32) | big32(data + at + 12);
                    header = 16;
                } else if (length == 0) {
                    length = size - at;
                }
                if (length < header || at + length > size) {
                    break;
                }
                const std::uint8_t* body = data + at + header;
                size_t bodySize = (size_t) length - header;
                if (type == "mvhd" && bodySize >= 20) {
                    if (body[0] == 1 && bodySize >= 32) {
                        scale = big32(body + 20);
                        std::int64_t units = ((std::int64_t) big32(body + 24) << 32) | big32(body + 28);
                        fields.duration = scale > 0 ? units * 1000 / scale : 0;
                    } else {
                        scale = big32(body + 12);
                        fields.duration = scale > 0 ? (std::int64_t) big32(body + 16) * 1000 / scale : 0;
                    }
                } else if (type == "moov" || type == "udta" || type == "ilst") {
                    atoms(body, bodySize, fields, scale, depth + 1);
                } else if (type == "meta" && bodySize > 4) {
                    atoms(body + 4, bodySize - 4, fields, scale, depth + 1);
                } else if (type ==
                                   "\xA9"
                                   "nam" ||
                           type ==
                                   "\xA9"
                                   "ART" ||
                           type ==
                                   "\xA9"
                                   "alb" ||
                           type ==
                                   "\xA9"
                                   "cmt") {
                    if (bodySize >= 16 && std::string_view((const char*) body + 4, 4) == "data") {
                        std::uint64_t dataLength = big32(body);
                        if (dataLength >= 16 && dataLength <= bodySize) {
                            std::string value((const char*) body + 16, (size_t) dataLength - 16);
                            if (type ==
                                "\xA9"
                                "nam") {
                                fields.title = value;
                            } else if (type ==
                                       "\xA9"
                                       "ART") {
                                fields.artists = split(value);
                            } else if (type ==
                                       "\xA9"
                                       "alb") {
                                fields.album = value;
                            } else {
                                keyFrom(value, fields);
                            }
                        }
                    }
                }
                at += (size_t) length;
            }
        }

        void mp4(std::ifstream& in, std::int64_t total, Fields& fields) {
            std::int64_t pos = 0;
            for (int guard = 0; guard < 64 && pos + 8 <= total; guard++) {
                std::uint8_t head[16] = {};
                if (!bytesAt(in, pos, head, 8)) {
                    return;
                }
                std::int64_t length = big32(head);
                std::string type((const char*) head + 4, 4);
                if (length == 1 && bytesAt(in, pos + 8, head + 8, 8)) {
                    length = (std::int64_t) (((std::uint64_t) big32(head + 8) << 32) | big32(head + 12));
                } else if (length == 0) {
                    length = total - pos;
                }
                if (length < 8) {
                    return;
                }
                if (type == "moov") {
                    if (length <= MOOV_LIMIT) {
                        std::vector<std::uint8_t> moov = blockAt(in, pos, length);
                        std::int64_t scale = 0;
                        atoms(moov.data(), moov.size(), fields, scale, 0);
                    }
                    return;
                }
                pos += length;
            }
        }

        std::int64_t number(const nlohmann::json& value) {
            if (value.is_number_integer()) {
                return value.get<std::int64_t>();
            }
            if (value.is_number()) {
                return (std::int64_t) value.get<double>();
            }
            if (value.is_string()) {
                const std::string& text = value.get_ref<const std::string&>();
                if (!text.empty() && text.size() < 19 &&
                    std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                    return std::stoll(text);
                }
            }
            return 0;
        }

        std::string word(const nlohmann::json& data, const char* key) {
            auto found = data.find(key);
            return found != data.end() && found->is_string() ? found->get<std::string>() : std::string();
        }

        std::string lower(std::string text) {
            std::transform(text.begin(), text.end(), text.begin(),
                           [](unsigned char c) { return (char) std::tolower(c); });
            return text;
        }

        void fromMeta(const std::string& text, ProbeResult& out) {
            nlohmann::json data = nlohmann::json::parse(text, nullptr, false);
            if (!data.is_object()) {
                return;
            }
            std::int64_t id = data.contains("musicId") ? number(data["musicId"]) : 0;
            if (id <= 0) {
                return;
            }
            out.has163Key = true;
            out.embeddedSongId = id;
            if (data.contains("bitrate")) {
                std::int64_t br = number(data["bitrate"]);
                if (br > 0) {
                    out.metaBitrateKbps = br > 10000 ? (int) (br / 1000) : (int) br;
                }
            }
            std::string fmt = lower(word(data, "format"));
            if (!fmt.empty()) {
                out.metaFormat = std::move(fmt);
            }
            MusicSearch::Song& song = out.song;
            song.id = id;
            std::string name = word(data, "musicName");
            if (!name.empty()) {
                song.name = name;
            }
            if (data.contains("artist") && data["artist"].is_array() && !data["artist"].empty()) {
                song.artistNames.clear();
                song.artistIds.clear();
                for (const nlohmann::json& artist : data["artist"]) {
                    if (!artist.is_array() || artist.empty() || !artist[0].is_string()) {
                        continue;
                    }
                    song.artistNames.push_back(artist[0].get<std::string>());
                    song.artistIds.push_back(artist.size() > 1 ? number(artist[1]) : 0);
                }
            }
            std::string album = word(data, "album");
            if (!album.empty()) {
                song.album = album;
            }
            if (data.contains("albumId")) {
                song.albumId = number(data["albumId"]);
            }
            if (data.contains("mvId")) {
                song.mvId = number(data["mvId"]);
            }
            std::string cover = word(data, "albumPic");
            if (cover.rfind("http://", 0) == 0) {
                cover = "https://" + cover.substr(7);
            }
            if (!cover.empty()) {
                song.cover = cover;
            }
            if (data.contains("duration") && number(data["duration"]) > 0) {
                song.durationMs = number(data["duration"]);
            }
            for (const char* key : {"transNames", "alias"}) {
                if (song.translation.empty() && data.contains(key) && data[key].is_array() && !data[key].empty() &&
                    data[key][0].is_string()) {
                    song.translation = data[key][0].get<std::string>();
                }
            }
        }

        std::string joined(const std::vector<std::string>& names) {
            std::string out;
            for (const std::string& name : names) {
                if (!out.empty()) {
                    out += " / ";
                }
                out += name;
            }
            return out;
        }
    }

    ProbeResult probe(const std::filesystem::path& path) {
        ProbeResult out;
        Fields fields;
        std::string extension = lower(path.extension().string());
        std::error_code error;
        std::int64_t total = (std::int64_t) std::filesystem::file_size(path, error);
        if (extension == ".ncm") {
            std::optional<NcmFile::Header> header = NcmFile::read(path);
            if (header) {
                fields.meta = header->meta;
            }
        } else if (!error) {
            std::ifstream in(path, std::ios::binary);
            if (in) {
                if (extension == ".m4a") {
                    mp4(in, total, fields);
                } else {
                    std::int64_t start = id3(in, fields);
                    if (!flac(in, start, fields) && extension == ".mp3") {
                        std::int64_t mpegDuration = mpegLength(in, start, total, fields);
                        if (fields.duration <= 0) {
                            fields.duration = mpegDuration;
                        }
                    }
                }
            }
        }
        std::u8string stemText = path.stem().u8string();
        std::string stem(stemText.begin(), stemText.end());
        std::string stemArtist;
        std::string stemTitle = stem;
        size_t dash = stem.find(" - ");
        if (dash != std::string::npos) {
            stemArtist = stem.substr(0, dash);
            stemTitle = stem.substr(dash + 3);
        }
        MusicSearch::Song& song = out.song;
        song.name = fields.title.empty() ? stemTitle : fields.title;
        song.artistNames = fields.artists;
        if (song.artistNames.empty() && !stemArtist.empty()) {
            song.artistNames.push_back(stemArtist);
        }
        song.artistIds.assign(song.artistNames.size(), 0);
        song.album = fields.album;
        song.durationMs = std::max<std::int64_t>(0, fields.duration);
        if (!fields.meta.empty()) {
            fromMeta(fields.meta, out);
        }
        song.artists = joined(song.artistNames);
        out.sampleRate = fields.sampleRate;
        out.bitDepth = fields.bitDepth;
        out.channels = fields.channels;
        out.streamBitrateKbps = fields.bitrateKbps;
        return out;
    }

    MusicSearch::Song read(const std::filesystem::path& path) {
        return probe(path).song;
    }
}
