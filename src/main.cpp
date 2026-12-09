#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>

#include <algorithm>
#include <memory>

#include "apps/browser.h"
#include "apps/editor.h"
#include "apps/radio.h"
#include "apps/tutor.h"
#include "gfx.h"
#include "pad.h"
#include "platform.h"
#include "shell.h"
#include "skin.h"
#include "version.h"

int main(int argc, char** argv) {
    platform::init();
    SDL_Log("padshell %s, started from %s", PADSHELL_VERSION, argc > 0 && argv[0] ? argv[0] : "?");
    platform::refreshHbmenuCopy();

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0 || TTF_Init() != 0) {
        SDL_Log("init failed: %s", SDL_GetError());
        platform::shutdown();
        return 1;
    }
    IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG | IMG_INIT_WEBP);  // GIF and BMP are built in

    SDL_Window* win = SDL_CreateWindow("padshell", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, Gfx::W,
                                       Gfx::H, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (!ren && win) ren = SDL_CreateRenderer(win, -1, 0);  // software fallback
    Gfx gfx;
    if (!ren || !gfx.init(ren, platform::assetPath("fonts/"))) {
        SDL_Log("renderer/font setup failed: %s", SDL_GetError());
        return 1;
    }
    // Draw in 1280x720 coordinates regardless of the real window size.
    SDL_RenderSetLogicalSize(ren, Gfx::W, Gfx::H);

    skins::loadSettings(platform::dataDir() + "settings.ini");
    Shell shell;
    // No app is open at launch: the home screen shows, and − (or A) opens
    // the launcher to pick one.
    shell.add(std::make_unique<BrowserApp>(platform::dataDir()));
    shell.add(std::make_unique<EditorApp>(platform::dataDir() + "notes.txt"));
    shell.add(std::make_unique<RadioApp>());
    shell.add(std::make_unique<TutorApp>(platform::dataDir(), platform::assetPath("tutor/words.txt")));

    PadTracker tracker;
    while (shell.running()) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
                case SDL_QUIT: shell.quit(); break;
                case SDL_CONTROLLERDEVICEADDED: platform::onControllerAdded(e.cdevice.which); break;
                case SDL_CONTROLLERDEVICEREMOVED: platform::onControllerRemoved(e.cdevice.which); break;
                case SDL_CONTROLLERBUTTONDOWN: platform::onControllerButton(e.cbutton.which); break;
#ifndef __SWITCH__
                case SDL_KEYDOWN:
                    if (e.key.keysym.sym == SDLK_ESCAPE) shell.quit();
                    if (e.key.keysym.sym == SDLK_F11 && !e.key.repeat) {
                        // Borderless fullscreen at the desktop resolution; the
                        // logical size keeps the 1280x720 layout letterboxed.
                        bool full = SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP;
                        SDL_SetWindowFullscreen(win, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                    }
                    break;
#endif
            }
        }
        if (!shell.running()) break;

        uint32_t held;
        float lx, ly, rx, ry;
        platform::samplePad(held, lx, ly, rx, ry);
        shell.update(tracker.update(held, lx, ly, rx, ry, SDL_GetTicks()));

        // Log the real framebuffer size when it changes (e.g. docking).
        static int lastW = 0, lastH = 0;
        int ow = 0, oh = 0;
        SDL_GetRendererOutputSize(ren, &ow, &oh);
        if (ow != lastW || oh != lastH) {
            SDL_Log("render output %dx%d (drawing in %dx%d)", ow, oh, Gfx::W, Gfx::H);
            lastW = ow;
            lastH = oh;
#ifndef __SWITCH__
            // Render text at the real resolution (big, fullscreen or Retina
            // windows) instead of scaling up 1280x720 text.
            float sx = 1, sy = 1;
            SDL_RenderGetScale(ren, &sx, &sy);
            gfx.setScale(std::max(1.0f, std::min(sx, sy)));
#endif
        }

        shell.render(gfx);
        platform::logMemory();
        SDL_RenderPresent(ren);
    }

    // Teardown order matters: everything SDL owns is released before
    // SDL_Quit(); closing controllers after it is a use-after-free that can
    // crash the app on exit.
    platform::closeControllers();
    gfx.shutdown();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    TTF_Quit();
    IMG_Quit();
    SDL_Quit();
    platform::shutdown();
    return 0;
}
