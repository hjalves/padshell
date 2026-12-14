// Replacing a file safely with one written next to it.
#pragma once
#include <cstdio>
#include <string>

// Moves `tmp` onto `path`. A plain rename replaces the file in one step
// where the system allows it (the desktop); the Switch's file system won't
// rename onto an existing file, so there the old one is moved aside first
// and put back if the new one can't take its place. On failure `path` is
// as it was and `tmp` is left for the caller to remove (or keep).
inline bool replaceFile(const std::string& tmp, const std::string& path) {
    if (std::rename(tmp.c_str(), path.c_str()) == 0) return true;
    const std::string old = path + ".old";
    std::remove(old.c_str());
    const bool moved = std::rename(path.c_str(), old.c_str()) == 0;
    if (std::rename(tmp.c_str(), path.c_str()) == 0) {
        if (moved) std::remove(old.c_str());
        return true;
    }
    if (moved) std::rename(old.c_str(), path.c_str());
    return false;
}
