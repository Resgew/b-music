#include "app/system/Zip.h"
#include "app/system/Files.h"

#include <zlib.h>

#include <algorithm>
#include <fstream>

namespace {

    constexpr std::uint32_t END_SIGNATURE = 0x06054B50u;
    constexpr std::uint32_t CENTRAL_SIGNATURE = 0x02014B50u;
    constexpr std::uint32_t LOCAL_SIGNATURE = 0x04034B50u;
    constexpr std::size_t END_SIZE = 22;
    constexpr std::size_t CENTRAL_SIZE = 46;
    constexpr std::size_t LOCAL_SIZE = 30;
    constexpr std::size_t MAX_COMMENT = 0xFFFF;
    constexpr std::uint32_t WIDE = 0xFFFFFFFFu;

    std::uint16_t u16(const unsigned char* p) {
        return (std::uint16_t) (p[0] | (p[1] << 8));
    }

    std::uint32_t u32(const unsigned char* p) {
        return (std::uint32_t) p[0] | ((std::uint32_t) p[1] << 8) | ((std::uint32_t) p[2] << 16) |
                ((std::uint32_t) p[3] << 24);
    }

    bool readAt(std::ifstream& in, std::uint64_t offset, void* out, std::size_t size) {
        in.clear();
        in.seekg((std::streamoff) offset, std::ios::beg);
        if (!in) {
            return false;
        }
        in.read((char*) out, (std::streamsize) size);
        return (std::size_t) in.gcount() == size;
    }
}

std::optional<ZipReader> ZipReader::open(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    in.seekg(0, std::ios::end);
    std::streamoff end = in.tellg();
    if (end < (std::streamoff) END_SIZE) {
        return std::nullopt;
    }
    std::uint64_t length = (std::uint64_t) end;
    std::size_t tail = (std::size_t) std::min<std::uint64_t>(length, END_SIZE + MAX_COMMENT);
    std::vector<unsigned char> buffer(tail);
    if (!readAt(in, length - tail, buffer.data(), tail)) {
        return std::nullopt;
    }
    const unsigned char* record = nullptr;
    for (std::size_t i = tail - END_SIZE + 1; i-- > 0;) {
        if (u32(&buffer[i]) == END_SIGNATURE) {
            record = &buffer[i];
            break;
        }
    }
    if (record == nullptr) {
        return std::nullopt;
    }
    std::uint16_t count = u16(record + 10);
    std::uint32_t directorySize = u32(record + 12);
    std::uint32_t directoryOffset = u32(record + 16);
    std::uint64_t recordOffset = length - tail + (std::uint64_t) (record - buffer.data());
    if (count == 0xFFFF || directorySize == WIDE || directoryOffset == WIDE ||
        (std::uint64_t) directoryOffset + directorySize > recordOffset) {
        return std::nullopt;
    }
    std::uint64_t prefix = recordOffset - directorySize - directoryOffset;
    std::vector<unsigned char> directory(directorySize);
    if (directorySize > 0 && !readAt(in, prefix + directoryOffset, directory.data(), directorySize)) {
        return std::nullopt;
    }
    ZipReader reader;
    reader.file = path;
    reader.items.reserve(count);
    std::size_t pos = 0;
    for (std::uint16_t n = 0; n < count; n++) {
        if (directory.size() - pos < CENTRAL_SIZE || u32(&directory[pos]) != CENTRAL_SIGNATURE) {
            return std::nullopt;
        }
        const unsigned char* header = &directory[pos];
        std::size_t nameLength = u16(header + 28);
        std::size_t total = CENTRAL_SIZE + nameLength + u16(header + 30) + u16(header + 32);
        if (directory.size() - pos < total) {
            return std::nullopt;
        }
        Item item;
        item.flags = u16(header + 8);
        item.method = u16(header + 10);
        item.entry.crc = u32(header + 16);
        item.entry.compressedSize = u32(header + 20);
        item.entry.size = u32(header + 24);
        item.offset = u32(header + 42);
        if (item.entry.compressedSize == WIDE || item.entry.size == WIDE || item.offset == WIDE) {
            return std::nullopt;
        }
        item.offset += prefix;
        item.entry.name.assign((const char*) header + CENTRAL_SIZE, nameLength);
        item.entry.directory = !item.entry.name.empty() && item.entry.name.back() == '/';
        reader.items.push_back(std::move(item));
        pos += total;
    }
    return reader;
}

std::optional<std::vector<ZipReader::Entry>> ZipReader::entries() const {
    std::vector<Entry> out;
    out.reserve(items.size());
    for (const Item& item : items) {
        out.push_back(item.entry);
    }
    return out;
}

bool ZipReader::contains(std::string_view name) const {
    return find(name) != nullptr;
}

const ZipReader::Item* ZipReader::find(std::string_view name) const {
    for (const Item& item : items) {
        if (item.entry.name == name) {
            return &item;
        }
    }
    return nullptr;
}

std::optional<std::string> ZipReader::read(std::string_view name, std::size_t limit) const {
    const Item* item = find(name);
    if (item == nullptr || item->entry.directory || (item->flags & 1) != 0 || item->entry.size > limit ||
        (item->method != 0 && item->method != 8)) {
        return std::nullopt;
    }
    std::ifstream in(file, std::ios::binary);
    unsigned char local[LOCAL_SIZE];
    if (!in || !readAt(in, item->offset, local, LOCAL_SIZE) || u32(local) != LOCAL_SIGNATURE) {
        return std::nullopt;
    }
    std::uint64_t dataOffset = item->offset + LOCAL_SIZE + u16(local + 26) + u16(local + 28);
    std::string packed((std::size_t) item->entry.compressedSize, '\0');
    if (!packed.empty() && !readAt(in, dataOffset, packed.data(), packed.size())) {
        return std::nullopt;
    }
    std::string out;
    if (item->method == 0) {
        if (packed.size() != item->entry.size) {
            return std::nullopt;
        }
        out = std::move(packed);
    } else if (item->entry.size > 0) {
        out.resize((std::size_t) item->entry.size);
        z_stream stream{};
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
            return std::nullopt;
        }
        stream.next_in = (Bytef*) packed.data();
        stream.avail_in = (uInt) packed.size();
        stream.next_out = (Bytef*) out.data();
        stream.avail_out = (uInt) out.size();
        int status = inflate(&stream, Z_FINISH);
        bool complete = status == Z_STREAM_END && stream.total_out == out.size();
        inflateEnd(&stream);
        if (!complete) {
            return std::nullopt;
        }
    }
    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, (const Bytef*) out.data(), (uInt) out.size());
    if ((std::uint32_t) crc != item->entry.crc) {
        return std::nullopt;
    }
    return out;
}

bool ZipReader::extract(std::string_view name, const std::filesystem::path& target) const {
    std::optional<std::string> data = read(name);
    return data && Files::write(target, *data);
}
