// Counters for the stats overlay (settings › system › stats overlay),
// updated from any thread.
#pragma once
#include <atomic>
#include <cstdint>

namespace stats {

// Bytes received from the network: counted at each raw recv() (radio,
// HTTPS, IRC, Gemini, nxlink), TLS records included. SSH isn't counted
// (libssh2 reads its socket itself).
inline std::atomic<uint64_t> g_netIn{0};
inline void netIn(long long n) {
    if (n > 0) g_netIn.fetch_add((uint64_t)n, std::memory_order_relaxed);
}

}  // namespace stats
