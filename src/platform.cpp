#include "platform.h"

#include <sys/stat.h>

#include <algorithm>
#include <csignal>
#include <cmath>
#include <cstdlib>
#include <vector>

#ifdef __SWITCH__
#include <dirent.h>
#include <malloc.h>
#include <switch.h>
#include <unistd.h>

#include <cstdio>
#endif

namespace platform {

namespace {
std::vector<SDL_GameController*> g_pads;
#ifdef __SWITCH__
int g_nxlinkSock = -1;
#endif

void mkdirs(const std::string& path) {
    for (size_t i = 1; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            std::string part = path.substr(0, i);
            if (!part.empty() && part.back() != ':') mkdir(part.c_str(), 0755);
        }
    }
}

float axis(SDL_GameController* c, SDL_GameControllerAxis a) {
    return SDL_GameControllerGetAxis(c, a) / 32767.f;
}
}  // namespace

#ifdef __SWITCH__
// Prints the newest Atmosphere report in `dir` (file names start with a
// timestamp, so the lexically largest is the newest). Debug aid: only used
// when launched with `nxlink -s`, so the output reaches the PC.
void dumpLatestReport(const char* dir) {
    DIR* d = opendir(dir);
    if (!d) return;
    std::string newest;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.size() > 4 && n.compare(n.size() - 4, 4, ".log") == 0 && n > newest) newest = n;
    }
    closedir(d);
    if (newest.empty()) return;
    std::string path = std::string(dir) + "/" + newest;
    std::printf("==== %s ====\n", path.c_str());
    if (FILE* f = std::fopen(path.c_str(), "r")) {
        char line[512];
        for (int n = 0; n < 400 && std::fgets(line, sizeof line, f); ++n) std::fputs(line, stdout);
        std::fclose(f);
    }
    std::printf("==== end ====\n");
    std::fflush(stdout);
}
#endif

void init() {
#ifdef __SWITCH__
    // romfs and sockets are set up in userAppInit() below. Lets `nxlink -s`
    // show printf/SDL_Log output on the PC; harmless when the app wasn't
    // launched via nxlink (the connect just fails).
    g_nxlinkSock = nxlinkStdio();
    if (g_nxlinkSock >= 0) {
        dumpLatestReport("sdmc:/atmosphere/fatal_reports");
        dumpLatestReport("sdmc:/atmosphere/crash_reports");
    }
#else
    // Writing to a socket the peer (or a cancel) closed must fail with EPIPE,
    // not kill the process.
    std::signal(SIGPIPE, SIG_IGN);
    // Positional face buttons on desktop too, even for Nintendo-layout pads.
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
#endif
}

void closeControllers() {
    for (auto* c : g_pads) SDL_GameControllerClose(c);
    g_pads.clear();
}

void logMemory() {
#ifdef __SWITCH__
    static uint64_t next = 0;
    if (g_nxlinkSock < 0) return;
    const uint64_t now = armTicksToNs(armGetSystemTick()) / 1000000;
    if (now < next) return;
    next = now + 5000;
    uint64_t used = 0, total = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    struct mallinfo mi = mallinfo();
    std::printf("memory: process %.1f / %.1f MB, malloc heap %.1f MB in use\n", used / 1048576.0, total / 1048576.0,
                mi.uordblks / 1048576.0);
    std::fflush(stdout);
#endif
}

void shutdown() {
    // Nothing on the Switch: romfs and sockets are torn down in userAppExit().
}

std::string assetPath(const std::string& rel) {
#ifdef __SWITCH__
    return "romfs:/" + rel;
#else
    static std::string base = [] {
        char* p = SDL_GetBasePath();
        std::string s = p ? p : "./";
        SDL_free(p);
        return s + "romfs/";
    }();
    return base + rel;
#endif
}

std::string dataDir() {
#ifdef __SWITCH__
    std::string dir = "sdmc:/switch/padshell/";
#else
    std::string dir;
    if (const char* env = std::getenv("PADSHELL_DATA")) dir = std::string(env) + "/";
    else if (const char* home = std::getenv("HOME")) dir = std::string(home) + "/.local/share/padshell/";
    else dir = "./padshell-data/";
#endif
    mkdirs(dir);
    return dir;
}

namespace {

// Desktop only: Nintendo-made pads (or pads in a Nintendo mode, like 8BitDo's
// Switch mode) print A on the right, so they get Nintendo confirm/back and
// labels. The Switch build keeps its fixed Nintendo layout.
void followLayoutOf(SDL_GameController* c) {
#ifndef __SWITCH__
    PadLayout l = PadLayout::Xbox;
    if (c) {
        switch (SDL_GameControllerGetType(c)) {
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
                l = PadLayout::Nintendo;
                break;
            default: break;
        }
    }
    setDetectedPadLayout(l);
#else
    (void)c;
#endif
}

}  // namespace

void onControllerAdded(int deviceIndex) {
    if (!SDL_IsGameController(deviceIndex)) return;
    if (SDL_GameController* c = SDL_GameControllerOpen(deviceIndex)) {
        SDL_Log("controller: %s", SDL_GameControllerName(c));
        g_pads.push_back(c);
        followLayoutOf(c);
    }
}

void onControllerButton(SDL_JoystickID id) {
    if (SDL_GameController* c = SDL_GameControllerFromInstanceID(id)) followLayoutOf(c);
}

void onControllerRemoved(SDL_JoystickID id) {
    auto it = std::find_if(g_pads.begin(), g_pads.end(), [&](SDL_GameController* c) {
        return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == id;
    });
    if (it != g_pads.end()) {
        SDL_GameControllerClose(*it);
        g_pads.erase(it);
        followLayoutOf(g_pads.empty() ? nullptr : g_pads.back());
    }
}

void samplePad(uint32_t& held, float& lx, float& ly, float& rx, float& ry) {
    held = 0;
    lx = ly = rx = ry = 0;

    // SDL's A/B/X/Y are positional on every platform, Xbox-style: A is the
    // bottom button. That includes the Switch port, whose mapping is
    // "a:b1,b:b0,x:b3,y:b2", i.e. SDL A = Nintendo B.
    const Btn aBtn = South, bBtn = East, xBtn = West, yBtn = North;
    struct Map { SDL_GameControllerButton b; uint32_t bit; };
    const Map map[] = {
        {SDL_CONTROLLER_BUTTON_A, aBtn}, {SDL_CONTROLLER_BUTTON_B, bBtn},
        {SDL_CONTROLLER_BUTTON_X, xBtn}, {SDL_CONTROLLER_BUTTON_Y, yBtn},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, L}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, R},
        {SDL_CONTROLLER_BUTTON_START, Plus}, {SDL_CONTROLLER_BUTTON_BACK, Minus},
        {SDL_CONTROLLER_BUTTON_DPAD_UP, DUp}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, DDown},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, DLeft}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, DRight},
        {SDL_CONTROLLER_BUTTON_LEFTSTICK, LStick}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, RStick},
    };

    // Merge all connected pads (e.g. two detached Joy-Cons count as one).
    for (SDL_GameController* c : g_pads) {
        for (const Map& m : map)
            if (SDL_GameControllerGetButton(c, m.b)) held |= m.bit;
        if (axis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 0.5f) held |= ZL;
        if (axis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 0.5f) held |= ZR;
        float x = axis(c, SDL_CONTROLLER_AXIS_LEFTX), y = axis(c, SDL_CONTROLLER_AXIS_LEFTY);
        if (x * x + y * y > lx * lx + ly * ly) { lx = x; ly = y; }
        x = axis(c, SDL_CONTROLLER_AXIS_RIGHTX); y = axis(c, SDL_CONTROLLER_AXIS_RIGHTY);
        if (x * x + y * y > rx * rx + ry * ry) { rx = x; ry = y; }
    }

#ifndef __SWITCH__
    // Keyboard as a fake gamepad, so the input method can be tried without a
    // controller. It deliberately does NOT type letters directly.
    //   WASD = left stick   I/L/K/J = North/East/South/West
    //   arrows = D-pad      Q/E = L/R   Z/C = ZL/ZR   Return = +   Tab = -
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    struct KMap { SDL_Scancode sc; uint32_t bit; };
    const KMap kmap[] = {
        {SDL_SCANCODE_I, North}, {SDL_SCANCODE_L, East}, {SDL_SCANCODE_K, South}, {SDL_SCANCODE_J, West},
        {SDL_SCANCODE_Q, L}, {SDL_SCANCODE_E, R}, {SDL_SCANCODE_Z, ZL}, {SDL_SCANCODE_C, ZR},
        {SDL_SCANCODE_RETURN, Plus}, {SDL_SCANCODE_TAB, Minus},
        {SDL_SCANCODE_UP, DUp}, {SDL_SCANCODE_DOWN, DDown},
        {SDL_SCANCODE_LEFT, DLeft}, {SDL_SCANCODE_RIGHT, DRight},
    };
    for (const KMap& m : kmap)
        if (k[m.sc]) held |= m.bit;
    float kx = (float)(k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A]);
    float ky = (float)(k[SDL_SCANCODE_S] - k[SDL_SCANCODE_W]);
    if (kx != 0 || ky != 0) {
        float n = std::sqrt(kx * kx + ky * ky);
        lx = kx / n;
        ly = ky / n;
    }
#endif
}

}  // namespace platform

#ifdef __SWITCH__
// libnx hooks. Teardown order matters: newlib closes every still-open stdio
// stream after main() returns, and stdout/stderr may be redirected to the
// nxlink socket (romfs files could be open too). Removing those devices in
// main() made that final close dereference a removed device and crash into
// an Atmosphere fatal screen. userAppExit() runs after the streams are
// closed, so the devices outlive them.
extern "C" void userAppInit(void) {
    romfsInit();
    socketInitializeDefault();
}

extern "C" void userAppExit(void) {
    socketExit();
    romfsExit();
}
#endif
