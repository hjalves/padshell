#include "image.h"

#include <SDL_image.h>

#include <algorithm>
#include <atomic>
#include <cstring>

namespace img {
namespace {

uint32_t be16(std::string_view d, size_t i) { return (uint8_t)d[i] << 8 | (uint8_t)d[i + 1]; }
uint32_t be32(std::string_view d, size_t i) { return be16(d, i) << 16 | be16(d, i + 2); }
uint32_t le16(std::string_view d, size_t i) { return (uint8_t)d[i] | (uint8_t)d[i + 1] << 8; }
uint32_t le24(std::string_view d, size_t i) { return le16(d, i) | (uint8_t)d[i + 2] << 16; }
uint32_t le32(std::string_view d, size_t i) { return le16(d, i) | le16(d, i + 2) << 16; }

bool starts(std::string_view d, std::string_view prefix, size_t at = 0) {
    return d.size() >= at + prefix.size() && d.substr(at, prefix.size()) == prefix;
}

bool jpegSize(std::string_view d, int& w, int& h) {
    size_t i = 2;
    while (i + 4 <= d.size()) {
        if ((uint8_t)d[i] != 0xFF) return false;
        uint8_t m = (uint8_t)d[i + 1];
        if (m == 0xFF) {  // fill byte
            ++i;
            continue;
        }
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) {  // markers without a length
            i += 2;
            continue;
        }
        const size_t len = be16(d, i + 2);
        if (len < 2) return false;
        // Start-of-frame markers carry the size (C4, C8 and CC are other things).
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            if (i + 9 > d.size()) return false;
            h = (int)be16(d, i + 5);
            w = (int)be16(d, i + 7);
            return true;
        }
        i += 2 + len;
    }
    return false;
}

// Halves both sides, averaging 2x2 blocks (ARGB8888).
SDL_Surface* halve(SDL_Surface* s) {
    const int w = std::max(1, s->w / 2), h = std::max(1, s->h / 2);
    SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!o) return nullptr;
    for (int y = 0; y < h; ++y) {
        const int y0 = std::min(2 * y, s->h - 1), y1 = std::min(2 * y + 1, s->h - 1);
        const uint32_t* r0 = (const uint32_t*)((const uint8_t*)s->pixels + y0 * s->pitch);
        const uint32_t* r1 = (const uint32_t*)((const uint8_t*)s->pixels + y1 * s->pitch);
        uint32_t* out = (uint32_t*)((uint8_t*)o->pixels + y * o->pitch);
        for (int x = 0; x < w; ++x) {
            const int x0 = std::min(2 * x, s->w - 1), x1 = std::min(2 * x + 1, s->w - 1);
            const uint32_t p[4] = {r0[x0], r0[x1], r1[x0], r1[x1]};
            uint32_t v = 0;
            for (int sh = 0; sh < 32; sh += 8) {
                uint32_t sum = 2;  // rounding
                for (uint32_t q : p) sum += (q >> sh) & 0xFF;
                v |= (sum / 4) << sh;
            }
            out[x] = v;
        }
    }
    return o;
}

// Bilinear resample to w x h (used for the last step, less than 2x).
SDL_Surface* resample(SDL_Surface* s, int w, int h) {
    SDL_Surface* o = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!o) return nullptr;
    const float sx = (float)s->w / w, sy = (float)s->h / h;
    for (int y = 0; y < h; ++y) {
        const float fy = std::max(0.0f, (y + 0.5f) * sy - 0.5f);
        const int y0 = std::min((int)fy, s->h - 1), y1 = std::min(y0 + 1, s->h - 1);
        const float ty = fy - y0;
        const uint32_t* r0 = (const uint32_t*)((const uint8_t*)s->pixels + y0 * s->pitch);
        const uint32_t* r1 = (const uint32_t*)((const uint8_t*)s->pixels + y1 * s->pitch);
        uint32_t* out = (uint32_t*)((uint8_t*)o->pixels + y * o->pitch);
        for (int x = 0; x < w; ++x) {
            const float fx = std::max(0.0f, (x + 0.5f) * sx - 0.5f);
            const int x0 = std::min((int)fx, s->w - 1), x1 = std::min(x0 + 1, s->w - 1);
            const float tx = fx - x0;
            uint32_t v = 0;
            for (int sh = 0; sh < 32; sh += 8) {
                auto c = [&](uint32_t q) { return (float)((q >> sh) & 0xFF); };
                const float top = c(r0[x0]) + (c(r0[x1]) - c(r0[x0])) * tx;
                const float bot = c(r1[x0]) + (c(r1[x1]) - c(r1[x0])) * tx;
                v |= (uint32_t)(top + (bot - top) * ty + 0.5f) << sh;
            }
            out[x] = v;
        }
    }
    return o;
}

}  // namespace

const char* sniff(std::string_view d, int& w, int& h) {
    w = h = 0;
    if (starts(d, "\x89PNG\r\n\x1a\n") && starts(d, "IHDR", 12) && d.size() >= 24) {
        w = (int)std::min<uint32_t>(be32(d, 16), INT32_MAX);
        h = (int)std::min<uint32_t>(be32(d, 20), INT32_MAX);
        return "png";
    }
    if (starts(d, "\xFF\xD8\xFF")) return jpegSize(d, w, h) ? "jpeg" : nullptr;
    if ((starts(d, "GIF87a") || starts(d, "GIF89a")) && d.size() >= 10) {
        w = (int)le16(d, 6);
        h = (int)le16(d, 8);
        return "gif";
    }
    if (starts(d, "RIFF") && starts(d, "WEBP", 8) && d.size() >= 30) {
        if (starts(d, "VP8 ", 12)) {
            w = (int)(le16(d, 26) & 0x3FFF);
            h = (int)(le16(d, 28) & 0x3FFF);
        } else if (starts(d, "VP8L", 12) && (uint8_t)d[20] == 0x2F) {
            const uint32_t b = le32(d, 21);
            w = (int)(b & 0x3FFF) + 1;
            h = (int)((b >> 14) & 0x3FFF) + 1;
        } else if (starts(d, "VP8X", 12)) {
            w = (int)le24(d, 24) + 1;
            h = (int)le24(d, 27) + 1;
        } else {
            return nullptr;
        }
        return "webp";
    }
    if (starts(d, "BM") && d.size() >= 26) {
        if (le32(d, 14) == 12) {  // OS/2 header
            w = (int)le16(d, 18);
            h = (int)le16(d, 20);
        } else {
            w = (int)le32(d, 18);
            h = std::abs((int)le32(d, 22));  // negative = top-down
        }
        return "bmp";
    }
    return nullptr;
}

std::shared_ptr<Image> decode(std::string_view data, int maxW, int maxH, std::string& error) {
    int w, h;
    const char* fmt = sniff(data, w, h);
    if (!fmt) {
        error = "The image format isn't supported (PNG, JPEG, GIF, WebP and BMP are).";
        return nullptr;
    }
    if (w <= 0 || h <= 0 || (int64_t)w * h > kMaxPixels) {
        error = "The image is too large to show (" + std::to_string(w) + " \xC3\x97 " + std::to_string(h) + " pixels).";
        return nullptr;
    }
    SDL_RWops* rw = SDL_RWFromConstMem(data.data(), (int)data.size());
    SDL_Surface* raw = rw ? IMG_Load_RW(rw, 1) : nullptr;
    if (!raw) {
        error = std::string("The image could not be decoded: ") + IMG_GetError();
        return nullptr;
    }
    SDL_Surface* s = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(raw);
    // Halve while more than twice too big, then one bilinear step to fit.
    while (s && (s->w > 2 * maxW || s->h > 2 * maxH)) {
        SDL_Surface* o = halve(s);
        SDL_FreeSurface(s);
        s = o;
    }
    if (s && (s->w > maxW || s->h > maxH)) {
        const double k = std::min((double)maxW / s->w, (double)maxH / s->h);
        SDL_Surface* o = resample(s, std::max(1, (int)(s->w * k + 0.5)), std::max(1, (int)(s->h * k + 0.5)));
        SDL_FreeSurface(s);
        s = o;
    }
    if (!s) {
        error = "There isn't enough memory to show the image.";
        return nullptr;
    }
    static std::atomic<uint64_t> nextId{1};
    auto im = std::make_shared<Image>();
    im->surface = s;
    im->id = nextId++;
    im->srcW = w;
    im->srcH = h;
    return im;
}

}  // namespace img
