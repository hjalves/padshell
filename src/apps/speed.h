// The games' speed setting (falling words, lanes): how fast things come,
// as a factor on the game's own pace. Each speed keeps its own best score.
#pragma once
#include <cstring>

namespace speeds {
constexpr int kCount = 4, kNormal = 1;
inline const char* name(int i) {
    static const char* const n[kCount] = {"slow", "normal", "fast", "very fast"};
    return n[i];
}
// In the .ini files: "fall_best_slow=", "speed=veryfast".
inline const char* key(int i) {
    static const char* const k[kCount] = {"slow", "normal", "fast", "veryfast"};
    return k[i];
}
inline float scale(int i) {
    static const float s[kCount] = {0.6f, 1.0f, 1.5f, 2.2f};
    return s[i];
}
inline int fromKey(const char* k, int fallback = kNormal) {
    for (int i = 0; i < kCount; ++i)
        if (std::strcmp(k, key(i)) == 0) return i;
    return fallback;
}
}  // namespace speeds
