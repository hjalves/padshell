#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>

#include <algorithm>
#include <cstring>
#include <memory>

#include "apps/browser.h"
#include "apps/files.h"
#include "apps/radio.h"
#include "apps/weather.h"
#include "apps/ssh.h"
#include "apps/irc.h"
#include "apps/tutor.h"
#include "apps/words.h"
#include "apps/game.h"
#include "gfx.h"
#include "overlay.h"
#include "sheet.h"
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
#ifdef __APPLE__
    if (win) {
        const std::string iconPath = platform::assetPath("dock.png");
        if (SDL_Surface* icon = IMG_Load(iconPath.c_str())) {
            SDL_SetWindowIcon(win, icon);
            SDL_FreeSurface(icon);
        } else {
            SDL_Log("could not load icon %s: %s", iconPath.c_str(), IMG_GetError());
        }
    }
#endif
    SDL_Renderer* ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (!ren && win) ren = SDL_CreateRenderer(win, -1, 0);  // software fallback
    Gfx gfx;
    if (!ren || !gfx.init(ren, platform::assetPath("fonts/"))) {
        SDL_Log("renderer/font setup failed: %s", SDL_GetError());
        return 1;
    }
    // Draw in 1280x720 coordinates regardless of the real window size.
    SDL_RenderSetLogicalSize(ren, Gfx::W, Gfx::H);
    {
        SDL_RendererInfo info;
        if (SDL_GetRendererInfo(ren, &info) == 0)
            SDL_Log("renderer %s%s", info.name, info.flags & SDL_RENDERER_PRESENTVSYNC ? " (vsync)" : "");
    }
    // PADSHELL_FPS=1: log frame rate and where frame time goes every 2 s.
    const bool logFps = SDL_getenv("PADSHELL_FPS") != nullptr;
    const double tickMs = 1000.0 / (double)SDL_GetPerformanceFrequency();
    uint64_t fpsStart = SDL_GetPerformanceCounter(), tUpdate = 0, tRender = 0, tPresent = 0, tWorst = 0;
    int frames = 0;
    [[maybe_unused]] bool shot = false;

    skins::loadSettings(platform::dataDir() + "settings.ini");
    Shell shell;
    // No app is open at launch: the launcher shows, to pick one; B closes
    // it to the home screen (padshell and its version).
    shell.add(std::make_unique<FilesApp>(platform::dataDir()));
    shell.add(std::make_unique<BrowserApp>(platform::dataDir()));
    shell.add(std::make_unique<SshApp>(platform::dataDir()));
    shell.add(std::make_unique<IrcApp>(platform::dataDir()));
    shell.add(std::make_unique<RadioApp>(platform::dataDir()));
    shell.add(std::make_unique<WeatherApp>(platform::dataDir()));
    // Games: falling words is made first, to take its best score over from
    // tutor.ini (before 0.0.6) before the tutor rewrites that file.
    auto words = std::make_unique<WordsApp>(platform::dataDir(), platform::assetPath("tutor/words.txt"));
    shell.add(std::make_unique<TutorApp>(platform::dataDir(), platform::assetPath("tutor/words.txt")));
    shell.add(std::move(words));
    GameApp::loadWords(platform::assetPath("tutor/words.txt"));
    for (auto make : {makeCountdown, makeHidden, makeLanes, makeSpellbook})
        shell.add(make(platform::dataDir()));

    int exitCode = 0;
#ifndef __SWITCH__
    // --contact-sheet DIR: every app in every skin into DIR, then exit
    // (tools/contact-sheet.sh).
    for (int i = 1; i + 1 < argc; ++i)
        if (std::strcmp(argv[i], "--contact-sheet") == 0) {
            exitCode = runContactSheet(shell, gfx, ren, argv[i + 1]);
            shell.quit();
        }
#endif

    PadTracker tracker;
    StatsOverlay overlay;
    uint64_t lastFrame = 0;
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
                    if (e.key.keysym.sym == SDLK_F12 && logFps) shot = true;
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

        const uint64_t t0 = SDL_GetPerformanceCounter();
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

        const uint64_t t1 = SDL_GetPerformanceCounter();
        shell.render(gfx);
        platform::logMemory();
        const uint64_t t2 = SDL_GetPerformanceCounter();
        overlay.frame((t1 - t0) * tickMs, (t2 - t1) * tickMs, lastFrame ? (t0 - lastFrame) * tickMs : 0);
        lastFrame = t0;
        overlay.draw(gfx);
#ifndef __SWITCH__
        if (shot) {  // F12 with PADSHELL_FPS: the frame to padshell-shot.bmp
            shot = false;
            int sw = 0, sh = 0;
            SDL_GetRendererOutputSize(ren, &sw, &sh);
            if (SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, sw, sh, 32, SDL_PIXELFORMAT_ARGB8888)) {
                SDL_Rect vp;
                SDL_RenderGetViewport(ren, &vp);
                SDL_RenderSetViewport(ren, nullptr);
                SDL_RenderSetLogicalSize(ren, 0, 0);
                if (SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ARGB8888, s->pixels, s->pitch) == 0)
                    SDL_SaveBMP(s, "padshell-shot.bmp");
                SDL_RenderSetLogicalSize(ren, Gfx::W, Gfx::H);
                SDL_FreeSurface(s);
            }
        }
#endif
        SDL_RenderPresent(ren);
        if (logFps) {
            const uint64_t t3 = SDL_GetPerformanceCounter();
            tUpdate += t1 - t0;
            tRender += t2 - t1;
            tPresent += t3 - t2;
            tWorst = std::max(tWorst, t2 - t0);
            ++frames;
            if ((t3 - fpsStart) * tickMs >= 2000) {
                SDL_Log("fps %.1f  update %.1f ms  render %.1f ms  present %.1f ms  worst update+render %.1f ms",
                        frames * 1000.0 / ((t3 - fpsStart) * tickMs), tUpdate * tickMs / frames,
                        tRender * tickMs / frames, tPresent * tickMs / frames, tWorst * tickMs);
                fpsStart = t3;
                frames = 0;
                tUpdate = tRender = tPresent = tWorst = 0;
            }
        }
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
    return exitCode;
}
