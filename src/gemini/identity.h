// Client certificates ("identities") for Gemini.
//
// An identity is a self-signed ECDSA P-256 certificate and its key, made on
// the device and stored as <dir>/<name>.crt and <dir>/<name>.key (PEM). It
// is used for a scope: a URL prefix made of the host, port and the directory
// of the page that asked for it, so it is sent to that directory and below,
// never to another host. Scopes are kept in <dir>/scopes.txt, one
// "<scope> <name>" per line.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "url.h"

namespace gem {

struct ClientCert {
    std::string certPem, keyPem;
};

class Identities {
public:
    explicit Identities(std::string dir);

    // Identity names (from the .crt files), sorted.
    std::vector<std::string> names() const;
    // Name of the identity for a URL (longest matching scope), or "".
    std::string forUrl(const Url& url) const;
    // That scope, or "" if no identity applies to the URL.
    std::string matchingScope(const Url& url) const;
    // The scope a page's identity applies to: "gemini://host:port/dir/".
    static std::string scopeOf(const Url& url);
    // Uses `name` for `scope` ("" stops using one there); saved at once.
    void use(const std::string& scope, const std::string& name);

    // Makes a new identity. `name` is cleaned up to letters, digits, - and _
    // (returned in `name`). On failure returns false and sets `error` to a
    // short lowercase message (shown as a toast).
    bool create(std::string& name, std::string& error);
    // Renames an identity's files and every scope that uses it. The
    // certificate itself is unchanged (its CN keeps the old name), so sites
    // that know it still recognise it. `to` is cleaned up like create().
    bool rename(const std::string& from, std::string& to, std::string& error);
    // Deletes an identity's files and scopes.
    bool remove(const std::string& name, std::string& error);
    // Reads an identity's certificate and key.
    bool load(const std::string& name, ClientCert& out) const;
    // SHA-256 of an identity's certificate (hex), or "".
    std::string fingerprint(const std::string& name) const;

    static std::string cleanName(const std::string& name);

private:
    void loadScopes();
    void saveScopes() const;

    std::string dir_;
    std::vector<std::pair<std::string, std::string>> scopes_;  // scope, name
};

}  // namespace gem
