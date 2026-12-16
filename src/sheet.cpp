#include "sheet.h"

#include <SDL_image.h>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <vector>

#include "gfx.h"
#include "pad.h"
#include "shell.h"
#include "skin.h"
#include "skins/common.h"

namespace {

constexpr int kCols = 3;
constexpr int kCaptionH = 96;  // over each picture, at full size
constexpr int kScale = 2;      // pictures at half size

Gamepad pad(uint32_t buttons = 0) {
    Gamepad p;
    p.held = p.pressed = p.repeat = buttons;
    p.ms = SDL_GetTicks();
    return p;
}

// Runs the shell for `n` frames with nothing pressed, `ms` apart, the last
// one rendered (not presented: it's read back).
void settle(Shell& shell, Gfx& gfx, SDL_Renderer* ren, int n, int ms) {
    for (int i = 0; i < n; ++i) {
        shell.update(pad());
        shell.render(gfx);
        if (i + 1 < n) SDL_RenderPresent(ren);
        if (ms) SDL_Delay((Uint32)ms);
    }
}

// The frame just rendered, at its real size.
SDL_Surface* grab(SDL_Renderer* ren) {
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(ren, &w, &h);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return nullptr;
    SDL_RenderSetViewport(ren, nullptr);
    SDL_RenderSetLogicalSize(ren, 0, 0);
    SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch);
    SDL_RenderSetLogicalSize(ren, Gfx::W, Gfx::H);
    return s;
}

class Sheet {
public:
    Sheet(Gfx& gfx, SDL_Renderer* ren) : gfx_(gfx), ren_(ren) {}

    // Adds the frame just rendered, captioned.
    void add(const std::string& title) {
        SDL_Surface* frame = grab(ren_);
        if (!frame) return;
        const std::vector<std::string> notes = skins::takeLayoutNotes();
        // The caption, drawn by the renderer like everything else.
        gfx_.clear({24, 24, 24, 255});
        Font& tf = gfx_.font("DejaVuSansMono-Bold.ttf", 30), &nf = gfx_.font("DejaVuSansMono.ttf", 22);
        gfx_.draw(tf, 12, 8, title, {240, 240, 240, 255});
        int y = 8 + tf.lineH();
        for (size_t i = 0; i < notes.size() && i < 2; ++i, y += nf.lineH())
            gfx_.draw(nf, 12, y, (i == 1 && notes.size() > 2 ? "\xE2\x80\xA6 " : "\xE2\x9A\xA0 ") + notes[i],
                      {255, 190, 80, 255});
        SDL_Surface* caption = grab(ren_);
        SDL_Surface* tile = SDL_CreateRGBSurfaceWithFormat(0, frame->w, frame->h + kCaptionH, 32, SDL_PIXELFORMAT_ARGB8888);
        if (caption && tile) {
            SDL_Rect src{0, 0, caption->w, kCaptionH}, dst{0, 0, 0, 0};
            SDL_BlitSurface(caption, &src, tile, &dst);
            dst = {0, kCaptionH, 0, 0};
            SDL_BlitSurface(frame, nullptr, tile, &dst);
            tiles_.push_back(tile);
            tile = nullptr;
        }
        for (const std::string& n : notes) allNotes_.push_back(title + ": " + n);
        SDL_FreeSurface(tile);
        SDL_FreeSurface(caption);
        SDL_FreeSurface(frame);
    }

    // Writes the tiles as one PNG and starts a new sheet.
    bool save(const std::string& path) {
        if (tiles_.empty()) return false;
        const int tw = tiles_[0]->w / kScale, th = tiles_[0]->h / kScale, gap = 8;
        const int rows = ((int)tiles_.size() + kCols - 1) / kCols;
        SDL_Surface* sheet = SDL_CreateRGBSurfaceWithFormat(0, kCols * tw + (kCols + 1) * gap, rows * th + (rows + 1) * gap, 32,
                                                            SDL_PIXELFORMAT_ARGB8888);
        bool ok = sheet != nullptr;
        if (ok) {
            SDL_FillRect(sheet, nullptr, SDL_MapRGB(sheet->format, 60, 60, 60));
            for (size_t i = 0; i < tiles_.size(); ++i) {
                SDL_Rect dst{gap + (int)(i % kCols) * (tw + gap), gap + (int)(i / kCols) * (th + gap), tw, th};
                SDL_BlitScaled(tiles_[i], nullptr, sheet, &dst);
            }
            ok = IMG_SavePNG(sheet, path.c_str()) == 0;
            SDL_FreeSurface(sheet);
        }
        for (SDL_Surface* t : tiles_) SDL_FreeSurface(t);
        tiles_.clear();
        return ok;
    }

    std::vector<std::string> takeNotes() {
        std::vector<std::string> out;
        out.swap(allNotes_);
        return out;
    }

private:
    Gfx& gfx_;
    SDL_Renderer* ren_;
    std::vector<SDL_Surface*> tiles_;
    std::vector<std::string> allNotes_;
};

// Steps a setting with `cycle` until `name()` is `want` (at most `limit` steps).
void cycleTo(const std::function<void(int)>& cycle, const std::function<std::string()>& name, const std::string& want,
             int limit = 32) {
    for (int i = 0; i < limit && name() != want; ++i) cycle(1);
}

// Every value a cycled setting takes, starting from the current one.
std::vector<std::string> choices(const std::function<void(int)>& cycle, const std::function<std::string()>& name) {
    std::vector<std::string> out{name()};
    for (int i = 0; i < 32; ++i) {
        cycle(1);
        if (name() == out[0]) break;
        out.push_back(name());
    }
    return out;
}

// The largest of choices like "64 px".
std::string widest(const std::vector<std::string>& cs) {
    return *std::max_element(cs.begin(), cs.end(),
                             [](const std::string& a, const std::string& b) { return std::atoi(a.c_str()) < std::atoi(b.c_str()); });
}

}  // namespace

int runContactSheet(Shell& shell, Gfx& gfx, SDL_Renderer* ren, const std::string& dirIn) {
    const std::string dir = dirIn.empty() || dirIn.back() == '/' ? dirIn : dirIn + "/";
    Sheet sheet(gfx, ren);
    skins::takeLayoutNotes();

    // The settings to go through, and the extremes.
    const std::vector<std::string> skinNames = choices(skins::cycleSkin, skins::skinName);
    const std::string side0 = skins::sideMarginName(), top0 = skins::topMarginName();
    const int font0 = skins::fontIndex();
    const std::string sideMax = widest(choices(skins::cycleSideMargin, skins::sideMarginName));
    const std::string topMax = widest(choices(skins::cycleTopMargin, skins::topMarginName));
    int wideFont = font0, wideW = 0;
    for (int i = 0; i < skins::fontCount(); ++i) {
        skins::selectFont(i);
        const int w = Gfx::measure(gfx.font(fam::palette().mono, 20), "MMMMMMMMMM");
        if (w > wideW) wideW = w, wideFont = i;
    }
    skins::selectFont(font0);

    struct Variant {
        const char* name;
        std::string side, top;
        int font;
    };
    const Variant variants[] = {{"default", side0, top0, font0}, {"extreme", sideMax, topMax, wideFont}};

    std::vector<bool> seen(shell.appCount(), false);
    int failures = 0;
    for (const std::string& skin : skinNames) {
        cycleTo(skins::cycleSkin, skins::skinName, skin);
        for (const Variant& var : variants) {
            cycleTo(skins::cycleSideMargin, skins::sideMarginName, var.side);
            cycleTo(skins::cycleTopMargin, skins::topMarginName, var.top);
            skins::selectFont(var.font);
            const std::string what = skin + " \xC2\xB7 " + var.name + " (" + var.side + " / " + var.top + ", " +
                                     skins::fontName(var.font) + ")";

            shell.openApp(-1);
            settle(shell, gfx, ren, 4, 0);
            skins::takeLayoutNotes();
            settle(shell, gfx, ren, 2, 0);
            sheet.add("home \xC2\xB7 " + what);
            shell.update(pad(Minus));  // the launcher
            settle(shell, gfx, ren, 12, 0);
            sheet.add("launcher \xC2\xB7 " + what);
            shell.openGames();
            settle(shell, gfx, ren, 12, 0);
            sheet.add("launcher games \xC2\xB7 " + what);

            for (int i = 0; i < shell.appCount(); ++i) {
                shell.openApp(i);
                // The first time, a moment for what an app loads (a forecast
                // from the cache, a page...); after that, a few frames.
                settle(shell, gfx, ren, seen[i] ? 6 : 120, seen[i] ? 0 : 12);
                seen[i] = true;
                skins::takeLayoutNotes();  // only what the pictured frame says
                settle(shell, gfx, ren, 2, 0);
                const std::string app = shell.appHeading(i);
                sheet.add(app + " \xC2\xB7 " + what);
                shell.update(pad(Plus));
                settle(shell, gfx, ren, 8, 0);
                sheet.add(app + " + \xC2\xB7 " + what);
                shell.update(pad(backBtn()));  // closes the menu (or whatever + opened)
                settle(shell, gfx, ren, 3, 0);
                shell.openApp(-1);
            }
            const std::string path = dir + "sheet-" + skin + "-" + var.name + ".png";
            if (!sheet.save(path)) {
                SDL_Log("contact sheet: couldn't write %s", path.c_str());
                ++failures;
                continue;
            }
            SDL_Log("contact sheet: %s", path.c_str());
            for (const std::string& n : sheet.takeNotes()) SDL_Log("  layout: %s", n.c_str());
        }
    }
    // The settings as they were.
    cycleTo(skins::cycleSkin, skins::skinName, skinNames[0]);
    cycleTo(skins::cycleSideMargin, skins::sideMarginName, side0);
    cycleTo(skins::cycleTopMargin, skins::topMarginName, top0);
    skins::selectFont(font0);
    return failures ? 1 : 0;
}
