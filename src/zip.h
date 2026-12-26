// Reading ZIP archives held in memory (for Gempub books): the central
// directory, stored and deflated files. No ZIP64, encryption or writing.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

class ZipReader {
public:
    // Largest file unpacked, so a small archive can't fill the memory.
    static constexpr uint32_t kMaxFile = 16u << 20;

    // Takes the archive and reads its directory. False if it isn't a ZIP
    // file or it's damaged.
    bool open(std::string data);
    // Names use '/' and don't start with it; folders aren't listed.
    bool has(const std::string& name) const { return files_.count(name) != 0; }
    // Unpacks a file. On failure returns false and sets `error` to a
    // sentence for the user.
    bool read(const std::string& name, std::string& out, std::string& error) const;

private:
    struct File {
        uint32_t offset, packed, size, crc;
        uint16_t method, flags;
    };
    std::string data_;
    std::map<std::string, File> files_;
};
