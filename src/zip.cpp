#include "zip.h"

#include <zlib.h>

#include <algorithm>

namespace {
// Little-endian fields; the callers check the range.
uint16_t u16(const std::string& d, size_t at) { return (uint16_t)((uint8_t)d[at] | (uint8_t)d[at + 1] << 8); }
uint32_t u32(const std::string& d, size_t at) { return u16(d, at) | (uint32_t)u16(d, at + 2) << 16; }

constexpr uint32_t kLocal = 0x04034b50, kCentral = 0x02014b50, kEnd = 0x06054b50;
constexpr size_t kLocalSize = 30, kCentralSize = 46, kEndSize = 22;
}  // namespace

bool ZipReader::open(std::string data) {
    data_ = std::move(data);
    files_.clear();
    if (data_.size() < kEndSize) return false;
    // The end record is last, but for a comment of up to 64 KB.
    size_t end = data_.size() - kEndSize;
    const size_t stop = end > 0xFFFF ? end - 0xFFFF : 0;
    while (u32(data_, end) != kEnd) {
        if (end == stop) return false;
        --end;
    }
    const int count = u16(data_, end + 10);
    size_t at = u32(data_, end + 16);
    for (int i = 0; i < count; ++i) {
        if (at > end || end - at < kCentralSize || u32(data_, at) != kCentral) return false;
        const size_t nameLen = u16(data_, at + 28);
        const size_t next = at + kCentralSize + nameLen + u16(data_, at + 30) + u16(data_, at + 32);
        if (next > end) return false;
        std::string name = data_.substr(at + kCentralSize, nameLen);
        std::replace(name.begin(), name.end(), '\\', '/');  // from some Windows tools
        name.erase(0, name.find_first_not_of('/'));
        if (name.rfind("./", 0) == 0) name.erase(0, 2);
        if (!name.empty() && name.back() != '/')
            files_.emplace(name, File{u32(data_, at + 42), u32(data_, at + 20), u32(data_, at + 24), u32(data_, at + 16),
                                      u16(data_, at + 10), u16(data_, at + 8)});
        at = next;
    }
    return true;
}

bool ZipReader::read(const std::string& name, std::string& out, std::string& error) const {
    out.clear();
    const auto it = files_.find(name);
    if (it == files_.end()) {
        error = "There's no " + name + " in the archive.";
        return false;
    }
    const File& f = it->second;
    if (f.flags & 1) {
        error = name + " is encrypted.";
        return false;
    }
    if (f.method != 0 && f.method != 8) {
        error = name + " is packed in a way padshell can't read (ZIP method " + std::to_string(f.method) + ").";
        return false;
    }
    if (f.size > kMaxFile) {
        error = name + " is too large to open here (" + std::to_string(f.size >> 20) + " MB; up to " +
                std::to_string(kMaxFile >> 20) + " MB).";
        return false;
    }
    error = name + " is damaged.";
    const size_t size = data_.size(), at = f.offset;
    if (at > size || size - at < kLocalSize || u32(data_, at) != kLocal) return false;
    const size_t start = at + kLocalSize + u16(data_, at + 26) + u16(data_, at + 28);
    if (start > size || size - start < f.packed) return false;
    if (f.method == 0) {
        if (f.packed != f.size) return false;
        out = data_.substr(start, f.size);
    } else {
        // One byte more than the size given, to notice a file that's longer.
        std::string buf(f.size + 1, '\0');
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return false;
        z.next_in = (Bytef*)data_.data() + start;
        z.avail_in = f.packed;
        z.next_out = (Bytef*)buf.data();
        z.avail_out = (uInt)buf.size();
        const int r = inflate(&z, Z_FINISH);
        const size_t got = z.total_out;
        inflateEnd(&z);
        if (r != Z_STREAM_END || got != f.size) return false;
        buf.resize(f.size);
        out = std::move(buf);
    }
    if (crc32(crc32(0, nullptr, 0), (const Bytef*)out.data(), (uInt)out.size()) != f.crc) {
        out.clear();
        return false;
    }
    error.clear();
    return true;
}
