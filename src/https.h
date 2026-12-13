// A small HTTPS client for web APIs: one GET at a time, the server's
// certificate checked against a CA bundle (Mozilla's, from curl.se, in
// romfs:/certs/cacert.pem). Blocking, so it runs on a worker thread; it
// gives up at the timeout, or soon after `stop` turns true.
//
// Requests are HTTP/1.0, so the answer comes whole (no chunks) and the
// connection closes after it.
#pragma once
#include <atomic>
#include <string>
#include <utility>
#include <vector>

namespace https {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct Response {
    int status = 0;     // 0: no answer (see error)
    Headers headers;    // names in lower case
    std::string body;
    std::string error;  // why there's no answer, for people
    std::string header(const std::string& lowerName) const;
};

Response get(const std::string& host, const std::string& path, const Headers& headers, const std::string& caFile,
             const std::atomic<bool>* stop = nullptr, int timeoutSec = 20, size_t maxBody = 4 << 20);

// Splits a raw answer (status line, headers, body) into `r`; false when it
// isn't HTTP. Separate for tests.
bool parseResponse(const std::string& raw, Response& r);

// An HTTP date ("Sun, 13 Dec 2026 19:08:43 GMT") as Unix time; 0 when it isn't one.
long long parseDate(const std::string& s);
// A UTC date and time as Unix time (timegm, which the Switch lacks).
long long unixTime(int year, int month, int day, int hour, int minute, int second);

}  // namespace https
