#include "overlay.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>

#include "gfx.h"
#include "platform.h"
#include "skin.h"
#include "stats.h"

namespace {

std::string fmt(const char* f, double a, double b = 0, double c = 0) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

std::string bytes(double b) {
    if (b < 1024) return fmt("%.0f B", b);
    if (b < 1048576) return fmt("%.1f KB", b / 1024);
    if (b < 1073741824.0) return fmt("%.1f MB", b / 1048576);
    return fmt("%.2f GB", b / 1073741824.0);
}

constexpr uint32_t kPeriodMs = 500;

}  // namespace

void StatsOverlay::frame(double updateMs, double renderMs, double intervalMs) {
    ++frames_;
    update_ += updateMs;
    render_ += renderMs;
    worst_ = std::max(worst_, intervalMs);
}

void StatsOverlay::refresh(Gfx& g) {
    const uint64_t now = SDL_GetTicks64();
    const double secs = (now - start_) / 1000.0;
    const uint64_t net = stats::g_netIn.load(std::memory_order_relaxed);
    lines_.clear();
    if (start_ && frames_ > 0) {
        lines_.push_back({"fps", fmt("%.1f", frames_ / secs) + fmt("  worst frame %.1f ms", worst_)});
        lines_.push_back({"cpu", fmt("update %.1f ms  render %.1f ms", update_ / frames_, render_ / frames_)});
    } else {
        lines_.push_back({"fps", "\xE2\x80\xA6"});
    }
    platform::Memory m;
    if (platform::memory(m)) {
        lines_.push_back({"memory", bytes((double)m.used) + (m.limit ? " of " + bytes((double)m.limit) : std::string())});
        if (m.heap) lines_.push_back({"heap", bytes((double)m.heap) + " in malloc"});
    }
    const Gfx::CacheStats c = g.cacheStats();
    lines_.push_back({"text", fmt("%.0f glyphs  %.0f strings  %.0f fonts", (double)c.glyphs, (double)c.strings, (double)c.fonts)});
    if (const int t = platform::threadCount()) lines_.push_back({"threads", std::to_string(t)});
    if (start_) lines_.push_back({"net in", bytes((net - netIn_) / secs) + "/s  " + bytes((double)net) + " total"});
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(g.sdl(), &ow, &oh);
    lines_.push_back({"output", std::to_string(ow) + " \xC3\x97 " + std::to_string(oh)});
    start_ = now;
    netIn_ = net;
    frames_ = 0;
    update_ = render_ = worst_ = 0;
}

void StatsOverlay::draw(Gfx& g) {
    if (!skins::statsOverlay()) {
        start_ = 0;  // a fresh period when it's turned on again
        lines_.clear();
        width_ = 0;
        return;
    }
    if (!start_ || SDL_GetTicks64() - start_ >= kPeriodMs) refresh(g);
    Font& label = g.font("DejaVuSansMono.ttf", 15), &value = g.font("DejaVuSansMono-Bold.ttf", 15);
    const int labelW = label.cellW() * 9, pad = 10, lh = label.lineH() + 2;
    int w = 0;
    for (const auto& [l, v] : lines_) w = std::max(w, labelW + Gfx::measure(value, v));
    width_ = w = std::max(width_, w);  // only grows, so the right-aligned box stays put
    const int bw = w + 2 * pad, bh = (int)lines_.size() * lh + 2 * pad - 2;
    const Rect box{Gfx::W - 12 - bw, Gfx::H - 12 - bh, bw, bh};
    g.fill(box, {0, 0, 0, 215});
    int y = box.y + pad;
    for (const auto& [l, v] : lines_) {
        g.draw(label, box.x + pad, y, l, {170, 170, 170, 255});
        g.draw(value, box.x + pad + labelW, y, v, {240, 240, 240, 255});
        y += lh;
    }
}
