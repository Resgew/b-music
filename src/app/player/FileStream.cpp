#include "app/player/FileStream.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <system_error>

namespace {
    bool seekTo(std::FILE* file, std::int64_t offset) {
#ifdef _WIN32
        return _fseeki64(file, offset, SEEK_SET) == 0;
#else
        return fseeko(file, (off_t) offset, SEEK_SET) == 0;
#endif
    }

    std::string lower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char) std::tolower(c); });
        return text;
    }
}

FileStream::FileStream(const std::filesystem::path& path) : path(path) {}

FileStream::~FileStream() {
    if (file != nullptr) {
        std::fclose(file);
    }
}

void FileStream::ensureOpen() {
    if (initialized) {
        return;
    }
    initialized = true;
    std::error_code error;
    if (path.empty() || !std::filesystem::is_regular_file(path, error) || error) {
        missing.store(true);
        failure.store(true);
        return;
    }
    std::int64_t total = (std::int64_t) std::filesystem::file_size(path, error);
    if (error) {
        if (!std::filesystem::is_regular_file(path, error)) {
            missing.store(true);
        }
        failure.store(true);
        return;
    }
    if (lower(path.extension().string()) == ".ncm") {
        ncm = NcmFile::read(path);
        if (!ncm || ncm->audio >= total) {
            failure.store(true);
            return;
        }
        base = ncm->audio;
    }
    length = total - base;
#ifdef _WIN32
    file = _wfopen(path.wstring().c_str(), L"rb");
#else
    file = std::fopen(path.string().c_str(), "rb");
#endif
    if (file == nullptr) {
        std::error_code checkErr;
        if (!std::filesystem::is_regular_file(path, checkErr)) {
            missing.store(true);
        }
        failure.store(true);
    }
}

int FileStream::read(std::uint8_t* buffer, int size) {
    ensureOpen();
    if (failure.load() || file == nullptr) {
        return -1;
    }
    std::int64_t left = length - position;
    if (left <= 0 || size <= 0) {
        return 0;
    }
    int wanted = (int) std::min<std::int64_t>(size, left);
    if (!seekTo(file, base + position)) {
        failure.store(true);
        return -1;
    }
    size_t got = std::fread(buffer, 1, (size_t) wanted, file);
    if (got == 0) {
        if (std::ferror(file) != 0) {
            failure.store(true);
            return -1;
        }
        return 0;
    }
    if (ncm) {
        NcmFile::decrypt(*ncm, position, buffer, got);
    }
    position += (std::int64_t) got;
    return (int) got;
}

std::int64_t FileStream::seek(std::int64_t offset, int whence) {
    ensureOpen();
    if (failure.load()) {
        return -1;
    }
    std::int64_t target = offset;
    if (whence == SEEK_CUR) {
        target = position + offset;
    } else if (whence == SEEK_END) {
        target = length + offset;
    } else if (whence != SEEK_SET) {
        return -1;
    }
    if (target < 0) {
        return -1;
    }
    position = std::min(target, length);
    return position;
}

std::int64_t FileStream::size() {
    ensureOpen();
    if (failure.load()) {
        return -1;
    }
    return length;
}

float FileStream::buffered() {
    return failure.load() ? 0.0f : 1.0f;
}

bool FileStream::failed() {
    return failure.load();
}

bool FileStream::missingFile() {
    return missing.load();
}

void FileStream::abort() {}
