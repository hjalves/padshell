#include "identity.h"
#include "../fsutil.h"

#include <dirent.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <mbedtls/x509_crt.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace gem {
namespace {

bool readFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

// Writes via a temporary file so a crash never leaves half a key behind.
bool writeFile(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || !(out << data) || !out.flush()) return false;
    }
    if (replaceFile(tmp, path)) return true;
    std::remove(tmp.c_str());
    return false;
}

std::string mbedError(int ret) {
    char buf[128];
    mbedtls_strerror(ret, buf, sizeof buf);
    return buf;
}

// "YYYYMMDDhhmmss" in UTC, `years` from now.
std::string certTime(int years) {
    std::time_t now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    gmtime_s(&t, &now);
#else
    gmtime_r(&now, &t);
#endif
    char buf[64];
    std::snprintf(buf, sizeof buf, "%04d%02d%02d%02d%02d%02d", std::min(9999, t.tm_year + 1900 + years), t.tm_mon + 1,
                  t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    return buf;
}

// Everything mbedtls needs to make a key and certificate.
struct Gen {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_pk_context key;
    mbedtls_x509write_cert crt;
    mbedtls_mpi serial;
    Gen() {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        mbedtls_pk_init(&key);
        mbedtls_x509write_crt_init(&crt);
        mbedtls_mpi_init(&serial);
    }
    ~Gen() {
        mbedtls_mpi_free(&serial);
        mbedtls_x509write_crt_free(&crt);
        mbedtls_pk_free(&key);
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }
};

}  // namespace

Identities::Identities(std::string dir) : dir_(std::move(dir)) { loadScopes(); }

std::string Identities::cleanName(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if (std::isalnum(c) || c == '-' || c == '_') out += (char)c;
        else if (c == ' ' && !out.empty() && out.back() != '-') out += '-';
        if (out.size() >= 32) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

std::vector<std::string> Identities::names() const {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir_.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string f = e->d_name;
            if (f.size() > 4 && f.compare(f.size() - 4, 4, ".crt") == 0) out.push_back(f.substr(0, f.size() - 4));
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string Identities::scopeOf(const Url& url) {
    std::string path = url.path.empty() ? "/" : url.path;
    path.erase(path.rfind('/') + 1);  // the page's directory
    return url.scheme + "://" + url.hostPort() + path;
}

namespace {
// Longest scope that is a prefix of the URL (without its query).
const std::pair<std::string, std::string>* bestScope(const std::vector<std::pair<std::string, std::string>>& scopes,
                                                     const Url& url) {
    if (url.scheme != "gemini") return nullptr;
    const std::string key = url.scheme + "://" + url.hostPort() + (url.path.empty() ? "/" : url.path);
    const std::pair<std::string, std::string>* best = nullptr;
    for (const auto& s : scopes)
        if (key.compare(0, s.first.size(), s.first) == 0 && (!best || s.first.size() > best->first.size())) best = &s;
    return best;
}
}  // namespace

std::string Identities::forUrl(const Url& url) const {
    const auto* s = bestScope(scopes_, url);
    return s ? s->second : "";
}

std::string Identities::matchingScope(const Url& url) const {
    const auto* s = bestScope(scopes_, url);
    return s ? s->first : "";
}

void Identities::use(const std::string& scope, const std::string& name) {
    scopes_.erase(std::remove_if(scopes_.begin(), scopes_.end(), [&](auto& s) { return s.first == scope; }),
                  scopes_.end());
    if (!name.empty()) scopes_.emplace_back(scope, name);
    saveScopes();
}

void Identities::loadScopes() {
    scopes_.clear();
    std::ifstream in(dir_ + "scopes.txt");
    std::string line;
    while (std::getline(in, line)) {
        const size_t sp = line.find(' ');
        if (sp == std::string::npos || sp == 0 || sp + 1 >= line.size()) continue;
        scopes_.emplace_back(line.substr(0, sp), line.substr(sp + 1));
    }
}

void Identities::saveScopes() const {
    ::mkdir(dir_.c_str(), 0700);
    std::string data;
    for (const auto& [scope, name] : scopes_) data += scope + " " + name + "\n";
    writeFile(dir_ + "scopes.txt", data);
}

bool Identities::rename(const std::string& from, std::string& to, std::string& error) {
    to = cleanName(to);
    if (to.empty()) {
        error = "give it a name: letters, digits, - and _";
        return false;
    }
    if (to == from) return true;
    const auto existing = names();
    if (std::find(existing.begin(), existing.end(), to) != existing.end()) {
        error = "there is already an identity called " + to;
        return false;
    }
    const std::string a = dir_ + from, b = dir_ + to;
    if (std::rename((a + ".key").c_str(), (b + ".key").c_str()) != 0) {
        error = "could not rename " + from;
        return false;
    }
    if (std::rename((a + ".crt").c_str(), (b + ".crt").c_str()) != 0) {
        std::rename((b + ".key").c_str(), (a + ".key").c_str());  // put the key back
        error = "could not rename " + from;
        return false;
    }
    for (auto& s : scopes_)
        if (s.second == from) s.second = to;
    saveScopes();
    return true;
}

bool Identities::remove(const std::string& name, std::string& error) {
    // Certificate first, so a failure never leaves a listed identity without its key.
    if (std::remove((dir_ + name + ".crt").c_str()) != 0) {
        error = "could not delete " + name;
        return false;
    }
    std::remove((dir_ + name + ".key").c_str());
    scopes_.erase(std::remove_if(scopes_.begin(), scopes_.end(), [&](auto& s) { return s.second == name; }),
                  scopes_.end());
    saveScopes();
    return true;
}

bool Identities::load(const std::string& name, ClientCert& out) const {
    return readFile(dir_ + name + ".crt", out.certPem) && readFile(dir_ + name + ".key", out.keyPem);
}

std::string Identities::fingerprint(const std::string& name) const {
    ClientCert c;
    if (!load(name, c)) return "";
    mbedtls_x509_crt crt;
    mbedtls_x509_crt_init(&crt);
    std::string out;
    if (mbedtls_x509_crt_parse(&crt, (const unsigned char*)c.certPem.c_str(), c.certPem.size() + 1) == 0) {
        unsigned char d[32];
        mbedtls_sha256_ret(crt.raw.p, crt.raw.len, d, 0);
        static const char* hex = "0123456789abcdef";
        for (unsigned char b : d) {
            out += hex[b >> 4];
            out += hex[b & 15];
        }
    }
    mbedtls_x509_crt_free(&crt);
    return out;
}

bool Identities::create(std::string& name, std::string& error) {
    name = cleanName(name);
    if (name.empty()) {
        error = "give it a name: letters, digits, - and _";
        return false;
    }
    const auto existing = names();
    if (std::find(existing.begin(), existing.end(), name) != existing.end()) {
        error = "there is already an identity called " + name;
        return false;
    }

    Gen g;
    const char* pers = "padshell-identity";
    int ret = mbedtls_ctr_drbg_seed(&g.drbg, mbedtls_entropy_func, &g.entropy, (const unsigned char*)pers,
                                    std::strlen(pers));
    if (ret == 0) ret = mbedtls_pk_setup(&g.key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    if (ret == 0)
        ret = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(g.key), mbedtls_ctr_drbg_random, &g.drbg);
    if (ret == 0) ret = mbedtls_mpi_fill_random(&g.serial, 16, mbedtls_ctr_drbg_random, &g.drbg);
    if (ret == 0) ret = mbedtls_mpi_set_bit(&g.serial, 127, 0);  // keep the serial positive
    const std::string subject = "CN=" + name;
    if (ret == 0) {
        mbedtls_x509write_crt_set_version(&g.crt, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_md_alg(&g.crt, MBEDTLS_MD_SHA256);
        mbedtls_x509write_crt_set_subject_key(&g.crt, &g.key);
        mbedtls_x509write_crt_set_issuer_key(&g.crt, &g.key);
        ret = mbedtls_x509write_crt_set_subject_name(&g.crt, subject.c_str());
    }
    if (ret == 0) ret = mbedtls_x509write_crt_set_issuer_name(&g.crt, subject.c_str());
    if (ret == 0) ret = mbedtls_x509write_crt_set_serial(&g.crt, &g.serial);
    // Identities don't expire in practice: valid from now for 100 years.
    if (ret == 0) ret = mbedtls_x509write_crt_set_validity(&g.crt, certTime(0).c_str(), certTime(100).c_str());
    if (ret == 0) ret = mbedtls_x509write_crt_set_basic_constraints(&g.crt, 0, -1);
    std::string certPem(4096, '\0'), keyPem(1024, '\0');
    if (ret == 0)
        ret = mbedtls_x509write_crt_pem(&g.crt, (unsigned char*)certPem.data(), certPem.size(), mbedtls_ctr_drbg_random,
                                        &g.drbg);
    if (ret == 0) ret = mbedtls_pk_write_key_pem(&g.key, (unsigned char*)keyPem.data(), keyPem.size());
    if (ret != 0) {
        error = "could not make the certificate: " + mbedError(ret);
        return false;
    }
    certPem.resize(std::strlen(certPem.c_str()));
    keyPem.resize(std::strlen(keyPem.c_str()));

    ::mkdir(dir_.c_str(), 0700);
    // Key first: a .crt without its key would be listed but unusable.
    if (!writeFile(dir_ + name + ".key", keyPem) || !writeFile(dir_ + name + ".crt", certPem)) {
        std::remove((dir_ + name + ".key").c_str());
        error = "could not save it in " + dir_;
        return false;
    }
    return true;
}

}  // namespace gem
