#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../ssh/session.h"

// The files app's helpers for remote paths and listings.
namespace files {
std::string parent(const std::string& path);  // "/a/b" -> "/a", "/a" -> "/"
std::string join(const std::string& dir, const std::string& name);
std::string baseName(const std::string& path);
bool isText(std::string_view data);           // valid UTF-8 without NULs
bool isImageName(const std::string& name);    // by extension
std::string formatSize(uint64_t bytes);       // "512 B", "1.5 KB", "23 MB"
bool validName(const std::string& name);      // a single file or folder name
// Folders first, then by name: case ignored, numbers by value.
void sortEntries(std::vector<ssh::Entry>& entries);
// Carries out a request on this device's own files, as the SFTP session
// would on a server's (Home answers `home`).
ssh::FileReply local(const ssh::FileRequest& r, const std::string& home);
}  // namespace files
