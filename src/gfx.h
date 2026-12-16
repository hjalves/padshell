// Thin drawing layer over SDL_Renderer: shapes, gradients and cached text.
// Skins (src/skins/) draw everything through this.
#pragma once
#include <SDL.h>
#include <SDL_ttf.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Gfx;

struct Color { uint8_t r, g, b, a = 255; };
struct Rect { int x, y, w, h; };

inline Color withAlpha(Color c, uint8_t a) { return {c.r, c.g, c.b, a}; }
inline Color mix(Color a, Color b, float t) {
    auto m = [t](uint8_t x, uint8_t y) { return (uint8_t)(x + (y - x) * t); };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), m(a.a, b.a)};
}

// A font with two texture caches, both rendered white and tinted at draw
// time: per-codepoint glyphs for monospace grids, and whole strings for
// proportional text (cleared when it grows large). "Solid" fonts render
// without anti-aliasing, for pixel fonts.
//
// Sizes and metrics are in the 1280x720 drawing space. When the real output
// is larger (a big or high-DPI window), textures are rendered `scale` times
// bigger and drawn back at the logical size, so text stays sharp while the
// layout is unchanged.
class Font {
public:
    ~Font() { close(); }
    bool open(SDL_Renderer* r, const std::string& path, int px, bool solid = false, float scale = 1);
    void close();
    // Re-renders at a new output scale; cached textures are dropped.
    void setScale(float scale);
    int cellW() const { return cellW_; }  // advance of 'M'
    int lineH() const { return lineH_; }
    TTF_Font* ttf() const { return metrics_; }  // at the logical size, for measuring
    // Glyph from this font, or from the first fallback that has it. The size
    // returned is logical (the texture itself may be larger).
    SDL_Texture* glyph(uint32_t cp, float* w, float* h);
    SDL_Texture* string(std::string_view s, float* w, float* h);
    // A font to try for characters this one lacks. Opened lazily, the first
    // time such a character is drawn (most screens never need it).
    size_t glyphCount() const { return glyphs_.size(); }
    size_t stringCount() const { return strings_.size(); }
    void addFallback(Gfx* g, std::string file, int px, bool solid) {
        fallbacks_.push_back({g, std::move(file), px, solid, nullptr});
    }

private:
    struct Tex { SDL_Texture* tex; float w, h; };
    SDL_Surface* render(const char* s);
    Tex makeTex(SDL_Surface* surf);
    void dropTextures();
    SDL_Renderer* r_ = nullptr;
    TTF_Font* metrics_ = nullptr;  // opened at px
    TTF_Font* font_ = nullptr;     // opened at px * scale_ (same as metrics_ at 1x)
    std::string path_;
    int px_ = 0;
    float scale_ = 1;
    bool solid_ = false;
    int cellW_ = 0, lineH_ = 0;
    std::unordered_map<uint32_t, Tex> glyphs_;
    std::unordered_map<std::string, Tex> strings_;
    struct Fallback {
        Gfx* gfx;
        std::string file;
        int px;
        bool solid;
        Font* font;  // null until first needed
    };
    std::vector<Fallback> fallbacks_;
};

enum class Dir { Up, Down, Left, Right };

class Gfx {
public:
    static constexpr int W = 1280, H = 720;  // Switch native resolution

    bool init(SDL_Renderer* r, const std::string& fontDir);
    void shutdown();
    SDL_Renderer* sdl() const { return r_; }
    // Real output pixels per logical pixel; text is rendered at this scale.
    void setScale(float scale);

    // Any bundled font by file name and pixel size, loaded on first use.
    // Falls back to DejaVu Sans Mono if the file can't be opened. Characters
    // a font lacks are drawn from DejaVu Sans Mono, then Noto Emoji.
    Font& font(const std::string& file, int px, bool solid = false);

    void clear(Color c);
    void fill(Rect rc, Color c);
    void outline(Rect rc, Color c, int thickness = 1);
    void fillRounded(Rect rc, int radius, Color c);
    void fillCircle(float cx, float cy, float radius, Color c);
    void ring(float cx, float cy, float radius, float thickness, Color c);
    // Corner colours: top-left, top-right, bottom-left, bottom-right.
    void gradient(Rect rc, Color tl, Color tr, Color bl, Color br);
    // Soft disc: `inner` at the centre fading to `outer` at the radius.
    void radial(float cx, float cy, float radius, Color inner, Color outer);
    void triangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c);
    // Coloured triangles in one call (indices into the vertices, three per
    // triangle, drawn in order), for wireframes and other many-shape drawing.
    void geometry(const SDL_Vertex* v, int nv, const int* idx, int ni);
    // A solid arrow head of the given size centred on (cx, cy).
    void arrow(float cx, float cy, float size, Dir d, Color c);

    // Monospace grid text: each codepoint advances by cellW. Returns width.
    int print(Font& f, int x, int y, std::string_view s, Color c);
    void printCentered(Font& f, int cx, int y, std::string_view s, Color c);
    // Like print(), but each codepoint takes utf8::width() cells: emoji get
    // two (centred), joiners and variation selectors none. Returns cells used.
    int printWide(Font& f, int x, int y, std::string_view s, Color c);
    static int width(Font& f, std::string_view s);

    // Proportional text. Returns the width drawn.
    int draw(Font& f, int x, int y, std::string_view s, Color c);
    void drawCentered(Font& f, int cx, int y, std::string_view s, Color c);
    void drawRotated(Font& f, int cx, int cy, std::string_view s, Color c, double degrees);
    static int measure(Font& f, std::string_view s);

    // Draws an ARGB8888 surface scaled into dst (linear filtering). The
    // texture for the last `id` drawn is cached; it is released by shutdown().
    void image(Rect dst, SDL_Surface* s, uint64_t id);

    // Draws what `paint` draws into dst, smoothed: painted 4x as large into
    // a texture (paint gets the square to fill, in that texture's pixels),
    // then halved twice with linear filtering, so the edges of shapes drawn
    // with fill(), geometry() and the like come out anti-aliased. Kept by
    // `key`, which must name everything that changes the picture.
    void smooth(Rect dst, const std::string& key, const std::function<void(Rect)>& paint);

    // What's cached, for the stats overlay: fonts (one per file and size),
    // and their glyph and string textures.
    struct CacheStats {
        size_t fonts = 0, glyphs = 0, strings = 0;
    };
    CacheStats cacheStats() const {
        CacheStats c;
        for (const auto& [key, f] : fonts_) c.fonts++, c.glyphs += f->glyphCount(), c.strings += f->stringCount();
        return c;
    }

private:
    // A logical coordinate moved to the nearest real pixel, so text textures
    // (drawn at their native size) aren't resampled half a pixel off.
    float snap(float v) const { return std::round(v * scale_) / scale_; }
    SDL_Renderer* r_ = nullptr;
    SDL_Texture* imageTex_ = nullptr;
    uint64_t imageId_ = 0;
    std::string fontDir_;
    float scale_ = 1;
    std::map<std::string, std::unique_ptr<Font>> fonts_;
    std::map<std::string, SDL_Texture*> smooth_;  // smooth()'s pictures
    void dropSmooth();
};
