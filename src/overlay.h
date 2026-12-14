// The stats overlay (settings › system › stats overlay): a small panel over
// everything, in the bottom-right corner, like a video player's "stats for
// nerds". Frame rate and times, memory, the text caches, threads and
// network traffic, refreshed twice a second. It looks the same in every
// skin and theme.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

class Gfx;

class StatsOverlay {
public:
    // Every frame, with how long the update and render took and the time
    // since the last frame started (all in ms).
    void frame(double updateMs, double renderMs, double intervalMs);
    // Draws it (when the setting is on) at the end of the frame.
    void draw(Gfx& g);

private:
    void refresh(Gfx& g);

    // This period's frames, since start_ (ms).
    int frames_ = 0;
    double update_ = 0, render_ = 0, worst_ = 0;
    uint64_t start_ = 0;
    uint64_t netIn_ = 0;  // the counter at start_
    int width_ = 0;       // the widest the text has been
    std::vector<std::pair<std::string, std::string>> lines_;
};
