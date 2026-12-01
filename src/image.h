// Images for the browser: read the size from the file header (so huge images
// are refused before decoding), decode with SDL_image and shrink to fit the
// screen. PNG, JPEG, GIF (first frame), WebP and BMP.
#pragma once
#include <SDL.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

struct Image {
    SDL_Surface* surface = nullptr;  // ARGB8888, at most the size asked for
    uint64_t id = 0;                 // unique per decode, for texture caching
    int srcW = 0, srcH = 0;          // size of the original image

    Image() = default;
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    ~Image() { SDL_FreeSurface(surface); }
};

namespace img {

// Largest image decoded, in pixels (4096 x 4096 = 64 MB as RGBA).
constexpr int64_t kMaxPixels = 4096LL * 4096;

// Reads the width and height from the header of a PNG, JPEG, GIF, WebP or
// BMP file. Returns the format name ("png", ...), or nullptr if unknown.
const char* sniff(std::string_view data, int& w, int& h);

// Decodes and shrinks the image to fit maxW x maxH (never enlarges). On
// failure returns nullptr and sets `error` to a sentence for the user.
std::shared_ptr<Image> decode(std::string_view data, int maxW, int maxH, std::string& error);

}  // namespace img
