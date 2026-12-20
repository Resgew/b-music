#pragma once

#include <cstdint>

class ByteSource {
public:
    virtual ~ByteSource() = default;

    virtual int read(std::uint8_t* buffer, int size) = 0;
    virtual std::int64_t seek(std::int64_t offset, int whence) = 0;
    virtual std::int64_t size() = 0;
    virtual float buffered() = 0;
    virtual bool failed() = 0;
    virtual bool missingFile() { return false; }
    virtual void abort() = 0;
};
