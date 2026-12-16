#include "gfx.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "utf8.h"

// --- Font -------------------------------------------------------------------

bool Font::open(SDL_Renderer* r, const std::string& path, int px, bool solid, float scale) {
    r_ = r;
    solid_ = solid;
    path_ = path;
    px_ = px;
    metrics_ = TTF_OpenFont(path.c_str(), px);
    if (!metrics_) {
        SDL_Log("TTF_OpenFont(%s): %s", path.c_str(), TTF_GetError());
        return false;
    }
    int adv = 0;
    TTF_GlyphMetrics(metrics_, 'M', nullptr, nullptr, nullptr, nullptr, &adv);
    cellW_ = adv;
    lineH_ = TTF_FontLineSkip(metrics_);
    font_ = metrics_;
    setScale(scale);
    return true;
}

void Font::setScale(float scale) {
    if (!metrics_) return;
    int px = std::max(1, (int)std::lround(px_ * scale));
    int cur = std::max(1, (int)std::lround(px_ * scale_));
    if (font_ && px == cur) {
        scale_ = scale;
        return;
    }
    dropTextures();
    if (font_ && font_ != metrics_) TTF_CloseFont(font_);
    font_ = px == px_ ? metrics_ : TTF_OpenFont(path_.c_str(), px);
    // Textures are drawn at size / scale_ logical pixels, i.e. exactly one
    // texel per output pixel (the font size itself is rounded to whole px).
    scale_ = scale;
    if (!font_) {
        font_ = metrics_;
        scale_ = 1;
    }
}

void Font::dropTextures() {
    for (auto& [cp, t] : glyphs_) SDL_DestroyTexture(t.tex);
    glyphs_.clear();
    for (auto& [s, t] : strings_) SDL_DestroyTexture(t.tex);
    strings_.clear();
}

void Font::close() {
    dropTextures();
    if (font_ && font_ != metrics_) TTF_CloseFont(font_);
    if (metrics_) TTF_CloseFont(metrics_);
    font_ = metrics_ = nullptr;
}

SDL_Surface* Font::render(const char* s) {
    SDL_Color white{255, 255, 255, 255};
    return solid_ ? TTF_RenderUTF8_Solid(font_, s, white) : TTF_RenderUTF8_Blended(font_, s, white);
}

Font::Tex Font::makeTex(SDL_Surface* surf) {
    Tex t{SDL_CreateTextureFromSurface(r_, surf), surf->w / scale_, surf->h / scale_};
    SDL_FreeSurface(surf);
    return t;
}

SDL_Texture* Font::glyph(uint32_t cp, float* w, float* h) {
    if (cp > ' ' && !TTF_GlyphIsProvided32(font_, cp))
        for (Fallback& fb : fallbacks_) {
            if (!fb.font) fb.font = &fb.gfx->font(fb.file, fb.px, fb.solid);
            if (fb.font->font_ && TTF_GlyphIsProvided32(fb.font->font_, cp)) return fb.font->glyph(cp, w, h);
        }
    auto it = glyphs_.find(cp);
    if (it == glyphs_.end()) {
        Tex t{nullptr, 0, 0};
        std::string s = utf8::encode(cp);
        if (SDL_Surface* surf = render(s.c_str())) t = makeTex(surf);
        it = glyphs_.emplace(cp, t).first;
    }
    *w = it->second.w;
    *h = it->second.h;
    return it->second.tex;
}

SDL_Texture* Font::string(std::string_view s, float* w, float* h) {
    std::string key(s);
    auto it = strings_.find(key);
    if (it == strings_.end()) {
        if (strings_.size() > 512) {  // crude bound; a screen reuses a few dozen
            for (auto& [k, t] : strings_) SDL_DestroyTexture(t.tex);
            strings_.clear();
        }
        Tex t{nullptr, 0, 0};
        if (SDL_Surface* surf = render(key.c_str())) t = makeTex(surf);
        it = strings_.emplace(std::move(key), t).first;
    }
    *w = it->second.w;
    *h = it->second.h;
    return it->second.tex;
}

// --- Gfx --------------------------------------------------------------------

bool Gfx::init(SDL_Renderer* r, const std::string& fontDir) {
    r_ = r;
    fontDir_ = fontDir;
    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
    return font("DejaVuSansMono.ttf", 24).ttf() != nullptr;  // the fallback font must exist
}

void Gfx::setScale(float scale) {
    if (scale <= 0 || std::fabs(scale - scale_) < 0.01f) return;
    scale_ = scale;
    for (auto& [key, f] : fonts_) f->setScale(scale);  // Font objects (and references to them) stay
}

void Gfx::shutdown() {
    dropSmooth();
    fonts_.clear();
    if (imageTex_) SDL_DestroyTexture(imageTex_);
    imageTex_ = nullptr;
}

void Gfx::image(Rect dst, SDL_Surface* s, uint64_t id) {
    if (!s) return;
    if (id != imageId_ || !imageTex_) {
        if (imageTex_) SDL_DestroyTexture(imageTex_);
        imageTex_ = SDL_CreateTextureFromSurface(r_, s);
        imageId_ = id;
        if (!imageTex_) return;
        SDL_SetTextureScaleMode(imageTex_, SDL_ScaleModeLinear);
        SDL_SetTextureBlendMode(imageTex_, SDL_BLENDMODE_BLEND);
    }
    SDL_Rect d{dst.x, dst.y, dst.w, dst.h};
    SDL_RenderCopy(r_, imageTex_, nullptr, &d);
}

Font& Gfx::font(const std::string& file, int px, bool solid) {
    std::string key = file + "@" + std::to_string(px) + (solid ? "s" : "");
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return *it->second;
    auto f = std::make_unique<Font>();
    if (!f->open(r_, fontDir_ + file, px, solid, scale_)) f->open(r_, fontDir_ + "DejaVuSansMono.ttf", px, solid, scale_);
    Font& font = *fonts_.emplace(key, std::move(f)).first->second;  // map nodes are stable
    // Fallback chain for missing characters: box drawing and the like, emoji,
    // then symbols cut from Noto (tools/subset-symbol-fonts.py: ⏵, Braille, ⎿...).
    static const char* const chain[] = {"DejaVuSansMono.ttf", "NotoEmoji.ttf", "NotoSymbols-padshell.ttf",
                                        "NotoSymbols-padshell2.ttf", "NotoSymbols-padshell3.ttf"};
    bool inChain = false;
    for (const char* c : chain) inChain = inChain || file == c;
    if (!inChain || file == chain[0])
        for (const char* c : chain)
            if (file != c) font.addFallback(this, c, px, solid);
    return font;
}

void Gfx::clear(Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    SDL_RenderClear(r_);
}

void Gfx::fill(Rect rc, Color c) {
    SDL_SetRenderDrawColor(r_, c.r, c.g, c.b, c.a);
    SDL_Rect sr{rc.x, rc.y, rc.w, rc.h};
    SDL_RenderFillRect(r_, &sr);
}

void Gfx::outline(Rect rc, Color c, int t) {
    fill({rc.x, rc.y, rc.w, t}, c);
    fill({rc.x, rc.y + rc.h - t, rc.w, t}, c);
    fill({rc.x, rc.y + t, t, rc.h - 2 * t}, c);
    fill({rc.x + rc.w - t, rc.y + t, t, rc.h - 2 * t}, c);
}

void Gfx::fillRounded(Rect rc, int radius, Color c) {
    radius = std::min({radius, rc.w / 2, rc.h / 2});
    if (radius <= 0) { fill(rc, c); return; }
    // Centre column plus two side columns, then a quarter fan in each corner,
    // as one triangle list so translucent fills don't overlap.
    std::vector<SDL_Vertex> v;
    SDL_Color col{c.r, c.g, c.b, c.a};
    auto quad = [&](float x0, float y0, float x1, float y1) {
        SDL_FPoint p[4] = {{x0, y0}, {x1, y0}, {x0, y1}, {x1, y1}};
        for (int i : {0, 1, 2, 2, 1, 3}) v.push_back({p[i], col, {0, 0}});
    };
    const float x = rc.x, y = rc.y, w = rc.w, h = rc.h, r = radius;
    quad(x + r, y, x + w - r, y + h);
    quad(x, y + r, x + r, y + h - r);
    quad(x + w - r, y + r, x + w, y + h - r);
    const int seg = 8;
    const float cx[4] = {x + r, x + w - r, x + w - r, x + r}, cy[4] = {y + r, y + r, y + h - r, y + h - r};
    for (int k = 0; k < 4; ++k) {
        float a0 = (float)M_PI * (1.0f + 0.5f * k);
        for (int i = 0; i < seg; ++i) {
            float a = a0 + (float)M_PI / 2 * i / seg, b = a0 + (float)M_PI / 2 * (i + 1) / seg;
            v.push_back({{cx[k], cy[k]}, col, {0, 0}});
            v.push_back({{cx[k] + r * std::cos(a), cy[k] + r * std::sin(a)}, col, {0, 0}});
            v.push_back({{cx[k] + r * std::cos(b), cy[k] + r * std::sin(b)}, col, {0, 0}});
        }
    }
    SDL_RenderGeometry(r_, nullptr, v.data(), (int)v.size(), nullptr, 0);
}

void Gfx::fillCircle(float cx, float cy, float radius, Color c) { ring(cx, cy, radius, radius, c); }

void Gfx::ring(float cx, float cy, float radius, float thickness, Color c) {
    const int seg = std::clamp((int)(radius * 0.8f), 24, 96);
    float inner = std::max(0.f, radius - thickness);
    SDL_Color col{c.r, c.g, c.b, c.a};
    std::vector<SDL_Vertex> v;
    v.reserve(seg * 6);
    for (int i = 0; i < seg; ++i) {
        float a0 = 2 * (float)M_PI * i / seg, a1 = 2 * (float)M_PI * (i + 1) / seg;
        SDL_FPoint o0{cx + radius * std::cos(a0), cy + radius * std::sin(a0)};
        SDL_FPoint o1{cx + radius * std::cos(a1), cy + radius * std::sin(a1)};
        SDL_FPoint i0{cx + inner * std::cos(a0), cy + inner * std::sin(a0)};
        SDL_FPoint i1{cx + inner * std::cos(a1), cy + inner * std::sin(a1)};
        if (inner <= 0) {
            for (SDL_FPoint p : {SDL_FPoint{cx, cy}, o0, o1}) v.push_back({p, col, {0, 0}});
        } else {
            for (SDL_FPoint p : {o0, o1, i0, i0, o1, i1}) v.push_back({p, col, {0, 0}});
        }
    }
    SDL_RenderGeometry(r_, nullptr, v.data(), (int)v.size(), nullptr, 0);
}

void Gfx::gradient(Rect rc, Color tl, Color tr, Color bl, Color br) {
    auto sc = [](Color c) { return SDL_Color{c.r, c.g, c.b, c.a}; };
    float x0 = rc.x, y0 = rc.y, x1 = rc.x + rc.w, y1 = rc.y + rc.h;
    SDL_Vertex v[4] = {{{x0, y0}, sc(tl), {0, 0}}, {{x1, y0}, sc(tr), {0, 0}},
                       {{x0, y1}, sc(bl), {0, 0}}, {{x1, y1}, sc(br), {0, 0}}};
    int idx[6] = {0, 1, 2, 2, 1, 3};
    SDL_RenderGeometry(r_, nullptr, v, 4, idx, 6);
}

void Gfx::radial(float cx, float cy, float radius, Color inner, Color outer) {
    const int seg = 64;
    SDL_Color ci{inner.r, inner.g, inner.b, inner.a}, co{outer.r, outer.g, outer.b, outer.a};
    std::vector<SDL_Vertex> v;
    v.reserve(seg * 3);
    for (int i = 0; i < seg; ++i) {
        float a0 = 2 * (float)M_PI * i / seg, a1 = 2 * (float)M_PI * (i + 1) / seg;
        v.push_back({{cx, cy}, ci, {0, 0}});
        v.push_back({{cx + radius * std::cos(a0), cy + radius * std::sin(a0)}, co, {0, 0}});
        v.push_back({{cx + radius * std::cos(a1), cy + radius * std::sin(a1)}, co, {0, 0}});
    }
    SDL_RenderGeometry(r_, nullptr, v.data(), (int)v.size(), nullptr, 0);
}

void Gfx::triangle(float x0, float y0, float x1, float y1, float x2, float y2, Color c) {
    SDL_Color col{c.r, c.g, c.b, c.a};
    SDL_Vertex v[3] = {{{x0, y0}, col, {0, 0}}, {{x1, y1}, col, {0, 0}}, {{x2, y2}, col, {0, 0}}};
    SDL_RenderGeometry(r_, nullptr, v, 3, nullptr, 0);
}

void Gfx::dropSmooth() {
    for (auto& [key, t] : smooth_) SDL_DestroyTexture(t);
    smooth_.clear();
}

void Gfx::smooth(Rect dst, const std::string& key, const std::function<void(Rect)>& paint) {
    // The size in real pixels, in steps of 4 so a tile that grows or shrinks
    // (the carousel) reuses a few pictures, drawn a little scaled.
    const int px = std::max(4, (int)std::lround(std::max(dst.w, dst.h) * scale_ / 4.0f) * 4);
    const std::string k = key + "@" + std::to_string(px);
    auto it = smooth_.find(k);
    if (it == smooth_.end()) {
        if (smooth_.size() >= 96) dropSmooth();  // a theme or skin change leaves old ones behind
        SDL_Texture* prev = SDL_GetRenderTarget(r_);
        auto target = [&](int n) {
            SDL_Texture* t = SDL_CreateTexture(r_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, n, n);
            if (t) SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
            return t;
        };
        SDL_Texture* big = target(px * 4);
        SDL_Texture* mid = target(px * 2);
        SDL_Texture* out = target(px);
        if (big && mid && out && SDL_SetRenderTarget(r_, big) == 0) {
            SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(r_, 0, 0, 0, 0);
            SDL_RenderClear(r_);
            SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
            paint({0, 0, px * 4, px * 4});
            // Each halving averages 2x2 pixels: the copy is taken as it is.
            SDL_SetTextureBlendMode(big, SDL_BLENDMODE_NONE);
            SDL_SetRenderTarget(r_, mid);
            SDL_RenderCopy(r_, big, nullptr, nullptr);
            SDL_SetTextureBlendMode(mid, SDL_BLENDMODE_NONE);
            SDL_SetRenderTarget(r_, out);
            SDL_RenderCopy(r_, mid, nullptr, nullptr);
            SDL_SetTextureBlendMode(out, SDL_BLENDMODE_BLEND);
        } else if (out) {
            SDL_DestroyTexture(out);
            out = nullptr;
        }
        SDL_SetRenderTarget(r_, prev);
        if (big) SDL_DestroyTexture(big);
        if (mid) SDL_DestroyTexture(mid);
        if (!out) return;
        it = smooth_.emplace(k, out).first;
    }
    const float side = (float)std::max(dst.w, dst.h);
    const SDL_FRect d{dst.x + (dst.w - side) / 2, dst.y + (dst.h - side) / 2, side, side};
    SDL_RenderCopyF(r_, it->second, nullptr, &d);
}

void Gfx::geometry(const SDL_Vertex* v, int nv, const int* idx, int ni) {
    if (nv > 0 && ni > 0) SDL_RenderGeometry(r_, nullptr, v, nv, idx, ni);
}

void Gfx::arrow(float cx, float cy, float s, Dir d, Color c) {
    float h = s / 2;
    switch (d) {
        case Dir::Up: triangle(cx, cy - h, cx + h, cy + h * 0.6f, cx - h, cy + h * 0.6f, c); break;
        case Dir::Down: triangle(cx, cy + h, cx - h, cy - h * 0.6f, cx + h, cy - h * 0.6f, c); break;
        case Dir::Left: triangle(cx - h, cy, cx + h * 0.6f, cy - h, cx + h * 0.6f, cy + h, c); break;
        case Dir::Right: triangle(cx + h, cy, cx - h * 0.6f, cy + h, cx - h * 0.6f, cy - h, c); break;
    }
}

int Gfx::print(Font& f, int x, int y, std::string_view s, Color c) {
    int x0 = x;
    for (size_t i = 0; i < s.size(); i = utf8::next(s, i)) {
        uint32_t cp = utf8::decode(s, i);
        float w, h;
        if (cp != ' ') {
            if (SDL_Texture* t = f.glyph(cp, &w, &h)) {
                SDL_SetTextureColorMod(t, c.r, c.g, c.b);
                SDL_SetTextureAlphaMod(t, c.a);
                SDL_FRect dst{snap((float)x), snap((float)y), w, h};
                SDL_RenderCopyF(r_, t, nullptr, &dst);
            }
        }
        x += f.cellW();
    }
    return x - x0;
}

void Gfx::printCentered(Font& f, int cx, int y, std::string_view s, Color c) {
    print(f, cx - width(f, s) / 2, y, s, c);
}

int Gfx::printWide(Font& f, int x, int y, std::string_view s, Color c) {
    int cells = 0;
    for (size_t i = 0; i < s.size(); i = utf8::next(s, i)) {
        uint32_t cp = utf8::decode(s, i);
        int wcells = utf8::width(cp);
        if (wcells == 0) continue;
        float w, h;
        if (cp != ' ')
            if (SDL_Texture* t = f.glyph(cp, &w, &h)) {
                SDL_SetTextureColorMod(t, c.r, c.g, c.b);
                SDL_SetTextureAlphaMod(t, c.a);
                float left = (float)(x + cells * f.cellW());
                // A glyph wider than its cells (a symbol from a proportional
                // fallback font) is scaled down to fit them, centred.
                const float room = (float)(wcells * f.cellW());
                float dy = 0;
                if (w > room + 1) {
                    const float k = room / w;
                    dy = h * (1 - k) / 2;
                    w *= k, h *= k;
                }
                float cx = left + (room - w) / 2;
                SDL_FRect dst{snap(wcells > 1 || dy > 0 ? cx : left), snap((float)y + dy), w, h};
                SDL_RenderCopyF(r_, t, nullptr, &dst);
            }
        cells += wcells;
    }
    return cells;
}

int Gfx::width(Font& f, std::string_view s) { return (int)utf8::length(s) * f.cellW(); }

int Gfx::draw(Font& f, int x, int y, std::string_view s, Color c) {
    if (s.empty()) return 0;
    float w, h;
    SDL_Texture* t = f.string(s, &w, &h);
    if (!t) return 0;
    SDL_SetTextureColorMod(t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(t, c.a);
    SDL_FRect dst{snap((float)x), snap((float)y), w, h};
    SDL_RenderCopyF(r_, t, nullptr, &dst);
    return (int)std::lround(w);
}

void Gfx::drawCentered(Font& f, int cx, int y, std::string_view s, Color c) {
    draw(f, cx - measure(f, s) / 2, y, s, c);
}

void Gfx::drawRotated(Font& f, int cx, int cy, std::string_view s, Color c, double degrees) {
    if (s.empty()) return;
    float w, h;
    SDL_Texture* t = f.string(s, &w, &h);
    if (!t) return;
    SDL_SetTextureColorMod(t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(t, c.a);
    SDL_FRect dst{snap(cx - w / 2), snap(cy - h / 2), w, h};
    SDL_RenderCopyExF(r_, t, nullptr, &dst, degrees, nullptr, SDL_FLIP_NONE);
}

int Gfx::measure(Font& f, std::string_view s) {
    int w = 0;
    TTF_SizeUTF8(f.ttf(), std::string(s).c_str(), &w, nullptr);
    return w;
}
