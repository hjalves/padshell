#include "fileutil.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../utf8.h"
#include "../fsutil.h"

namespace {
const char* const kImageExts[] = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp"};
}  // namespace

namespace files {

std::string parent(const std::string& path) {
    if (path.empty() || path == "/") return "/";
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    const size_t slash = p.rfind('/');
    if (slash == std::string::npos) return ".";
    return slash == 0 ? "/" : p.substr(0, slash);
}

std::string join(const std::string& dir, const std::string& name) {
    return dir.empty() || dir.back() == '/' ? dir + name : dir + "/" + name;
}

std::string baseName(const std::string& path) {
    std::string p = path;
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    const size_t slash = p.rfind('/');
    return slash == std::string::npos ? p : p.substr(slash + 1);
}

bool isText(std::string_view d) {
    for (size_t i = 0; i < d.size();) {
        const unsigned char c = (unsigned char)d[i];
        if (c == 0) return false;
        const int n = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (n < 0 || i + n >= d.size()) return false;  // not a lead byte, or cut short
        for (int k = 1; k <= n; ++k)
            if (!utf8::isCont((unsigned char)d[i + k])) return false;
        i += n + 1;
    }
    return true;
}

bool isImageName(const std::string& name) {
    std::string lower = name;
    for (char& c : lower) c = (char)std::tolower((unsigned char)c);
    for (const char* ext : kImageExts) {
        const size_t n = std::strlen(ext);
        if (lower.size() > n && lower.compare(lower.size() - n, n, ext) == 0) return true;
    }
    return false;
}

std::string formatSize(uint64_t b) {
    if (b < 1024) return std::to_string(b) + " B";
    const char* units[] = {"KB", "MB", "GB", "TB"};
    double v = (double)b;
    int u = -1;
    do {
        v /= 1024;
        ++u;
    } while (v >= 1024 && u < 3);
    char buf[32];
    std::snprintf(buf, sizeof buf, v < 10 ? "%.1f %s" : "%.0f %s", v, units[u]);
    return buf;
}

bool validName(const std::string& n) {
    return !n.empty() && n != "." && n != ".." && n.find('/') == std::string::npos;
}

// Folders first, then by name: case ignored, and numbers by their value
// (f2 before f10).
void sortEntries(std::vector<ssh::Entry>& e) {
    auto less = [](const std::string& a, const std::string& b) {
        size_t i = 0, j = 0;
        while (i < a.size() && j < b.size()) {
            const unsigned char x = (unsigned char)a[i], y = (unsigned char)b[j];
            if (std::isdigit(x) && std::isdigit(y)) {
                size_t i2 = i, j2 = j;
                while (i2 < a.size() && a[i2] == '0') ++i2;
                while (j2 < b.size() && b[j2] == '0') ++j2;
                size_t ie = i2, je = j2;
                while (ie < a.size() && std::isdigit((unsigned char)a[ie])) ++ie;
                while (je < b.size() && std::isdigit((unsigned char)b[je])) ++je;
                if (ie - i2 != je - j2) return ie - i2 < je - j2;
                const int c = a.compare(i2, ie - i2, b, j2, je - j2);
                if (c != 0) return c < 0;
                i = ie, j = je;
                continue;
            }
            const int lx = std::tolower(x), ly = std::tolower(y);
            if (lx != ly) return lx < ly;
            ++i, ++j;
        }
        if (a.size() - i != b.size() - j) return a.size() - i < b.size() - j;
        return a < b;  // the same but for case or zeros: a stable order
    };
    std::sort(e.begin(), e.end(), [&](const ssh::Entry& a, const ssh::Entry& b) {
        if (a.dir != b.dir) return a.dir;
        return less(a.name, b.name);
    });
}

}  // namespace files

// --- this device's own files ---------------------------------------------------------

namespace files {

namespace {

std::string localError(int err, ssh::FileOp op) {
    switch (err) {
        case ENOENT: return "There's no such file or folder.";
        case EACCES:
        case EPERM:
        case EROFS: return "Permission denied.";
        case EEXIST: return op == ssh::FileOp::Rmdir ? "The folder isn't empty." : "That name is already taken.";
        case ENOTEMPTY: return "The folder isn't empty.";
        case ENOSPC: return "The card is full.";
        default: return std::strerror(err);
    }
}

// Deletes a folder and everything in it, never following links (a link
// is deleted, not what it points to). 0, or the errno of what failed.
int removeTree(const std::string& path, int depth = 0) {
    if (depth > 64) return ELOOP;
    DIR* d = opendir(path.c_str());
    if (!d) return errno;
    std::vector<std::string> names;
    while (const dirent* de = readdir(d)) {
        const std::string n = de->d_name;
        if (n != "." && n != "..") names.push_back(n);
    }
    closedir(d);
    for (const std::string& n : names) {
        const std::string p = join(path, n);
        struct stat st{};
        if (lstat(p.c_str(), &st) != 0) return errno;
        if (S_ISDIR(st.st_mode)) {
            if (const int err = removeTree(p, depth + 1)) return err;
        } else if (unlink(p.c_str()) != 0) {
            return errno;
        }
    }
    return rmdir(path.c_str()) == 0 ? 0 : errno;
}

}  // namespace

ssh::FileReply local(const ssh::FileRequest& r, const std::string& home) {
    using ssh::FileOp;
    ssh::FileReply rep;
    rep.op = r.op;
    rep.id = r.id;
    rep.path = r.path;
    rep.to = r.to;
    auto fail = [&](int err) {
        rep.ok = false;
        rep.error = localError(err, r.op);
        return rep;
    };
    struct stat st{};
    switch (r.op) {
        case FileOp::Home: rep.path = home; break;
        case FileOp::List: {
            DIR* d = opendir(r.path.c_str());
            if (!d) return fail(errno);
            while (const dirent* de = readdir(d)) {
                ssh::Entry e;
                e.name = de->d_name;
                if (e.name == "." || e.name == "..") continue;
                const std::string p = join(r.path, e.name);
                if (lstat(p.c_str(), &st) == 0) {
                    e.link = S_ISLNK(st.st_mode);
                    if (e.link) stat(p.c_str(), &st);  // what it points to
                    e.dir = S_ISDIR(st.st_mode);
                    e.size = (uint64_t)st.st_size;
                    e.mtime = (int64_t)st.st_mtime;
                    e.perms = (unsigned)st.st_mode;
                }
                rep.entries.push_back(std::move(e));
            }
            closedir(d);
            break;
        }
        case FileOp::Read: {
            if (stat(r.path.c_str(), &st) != 0) return fail(errno);
            if ((uint64_t)st.st_size > ssh::kMaxReadBytes) {
                rep.error = "It's too large to open here (" + std::to_string((uint64_t)st.st_size >> 20) +
                            " MB; up to " + std::to_string(ssh::kMaxReadBytes >> 20) + " MB).";
                return rep;
            }
            FILE* f = std::fopen(r.path.c_str(), "rb");
            if (!f) return fail(errno);
            char buf[32768];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) rep.data.append(buf, n);
            const bool bad = std::ferror(f);
            std::fclose(f);
            if (bad) return fail(EIO);
            break;
        }
        case FileOp::Write: {
            // A temp file first, so a failed write can't eat the old file.
            const std::string tmp = r.path + ".tmp";
            FILE* f = std::fopen(tmp.c_str(), "wb");
            if (!f) return fail(errno);
            bool ok = std::fwrite(r.data.data(), 1, r.data.size(), f) == r.data.size();
            const int err = errno;
            ok = std::fclose(f) == 0 && ok;
            if (!ok) {
                std::remove(tmp.c_str());
                return fail(err ? err : EIO);
            }
            if (!replaceFile(tmp, r.path)) {  // the old file is still there
                const int e = errno;
                std::remove(tmp.c_str());
                return fail(e ? e : EIO);
            }
            break;
        }
        case FileOp::Mkdir:
            if (mkdir(r.path.c_str(), 0755) != 0) return fail(errno);
            break;
        case FileOp::Rename:
            if (lstat(r.to.c_str(), &st) == 0) return fail(EEXIST);
            if (std::rename(r.path.c_str(), r.to.c_str()) != 0) return fail(errno);
            break;
        case FileOp::Remove:
            if (unlink(r.path.c_str()) != 0) return fail(errno);
            break;
        case FileOp::Rmdir:
            if (const int err = removeTree(r.path)) return fail(err == EEXIST ? ENOTEMPTY : err);
            break;
    }
    rep.ok = true;
    return rep;
}

}  // namespace files
