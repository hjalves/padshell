#include "platform.h"
#include "fsutil.h"

#include <sys/stat.h>

#include <algorithm>
#include <csignal>
#include <cctype>
#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <vector>

#ifdef __SWITCH__
extern "C" {
extern int __system_argc;
extern char** __system_argv;
}
#include <arpa/inet.h>
#include <dirent.h>
#include <strings.h>
#include <malloc.h>
#include <switch.h>
#include <unistd.h>

#include <cstdio>
#else
#include <unistd.h>

#include <cstdio>
#include <cstring>
#if defined(__GLIBC__)
#include <malloc.h>
#endif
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
    Memory m;
    memory(m);
    std::printf("memory: process %.1f / %.1f MB, malloc heap %.1f MB in use\n", m.used / 1048576.0,
                m.limit / 1048576.0, m.heap / 1048576.0);
    std::fflush(stdout);
#endif
}

bool memory(Memory& m) {
#ifdef __SWITCH__
    if (R_FAILED(svcGetInfo(&m.used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0))) return false;
    svcGetInfo(&m.limit, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    m.heap = (uint64_t)mallinfo().uordblks;
    return true;
#else
    m = {};
    FILE* f = std::fopen("/proc/self/statm", "r");
    if (!f) return false;
    unsigned long long size = 0, resident = 0;
    const bool ok = std::fscanf(f, "%llu %llu", &size, &resident) == 2;
    std::fclose(f);
    if (!ok) return false;
    m.used = resident * (uint64_t)sysconf(_SC_PAGESIZE);
#if defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
    m.heap = (uint64_t)mallinfo2().uordblks;
#endif
    return true;
#endif
}

int threadCount() {
#ifdef __SWITCH__
    // Unknown: svcGetThreadList lists the whole console's threads without a
    // debug handle, and refuses the current-process pseudo-handle.
    return 0;
#else
    FILE* f = std::fopen("/proc/self/status", "r");
    if (!f) return 0;
    char line[256];
    int n = 0;
    while (std::fgets(line, sizeof line, f))
        if (std::strncmp(line, "Threads:", 8) == 0) n = std::atoi(line + 8);
    std::fclose(f);
    return n;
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

#ifdef __SWITCH__
namespace {
// "sdmc:/switch/a.nro" and "/switch/A.nro" are the same file (FAT ignores case).
std::string fileKey(std::string p) {
    if (p.compare(0, 5, "sdmc:") == 0) p.erase(0, 5);
    for (char& c : p) c = (char)std::tolower((unsigned char)c);
    return p;
}
}  // namespace
#endif

std::string netloadPath(const std::string& name) {
#ifdef __SWITCH__
    if (name.size() < 5 || strcasecmp(name.c_str() + name.size() - 4, ".nro") != 0) return "";
    std::string path = "sdmc:/switch/" + name;
    const std::string self = __system_argc > 0 && __system_argv[0] ? __system_argv[0] : "";
    if (fileKey(path) == fileKey(self)) {
        mkdirs("sdmc:/switch/padshell/netload/");
        path = "sdmc:/switch/padshell/netload/" + name;
    }
    return path;
#else
    const std::string dir = dataDir() + "netload/";
    mkdirs(dir);
    return dir + name;
#endif
}

void refreshHbmenuCopy() {
#ifdef __SWITCH__
    const std::string self = __system_argc > 0 && __system_argv[0] ? __system_argv[0] : "";
    const std::string slot = "/switch/padshell/netload/";
    if (fileKey(self).compare(0, slot.size(), slot) != 0) return;
    const std::string dst = "sdmc:/switch/" + self.substr(self.find_last_of('/') + 1);
    const std::string part = dst + ".part";
    FILE* in = std::fopen(self.c_str(), "rb");
    FILE* out = in ? std::fopen(part.c_str(), "wb") : nullptr;
    bool ok = in && out;
    std::vector<char> buf(512 * 1024);
    while (ok) {
        const size_t n = std::fread(buf.data(), 1, buf.size(), in);
        if (n == 0) {
            ok = !std::ferror(in);
            break;
        }
        ok = std::fwrite(buf.data(), 1, n, out) == n;
    }
    if (in) std::fclose(in);
    if (out && std::fclose(out) != 0) ok = false;
    if (ok) {
        ok = replaceFile(part, dst);
    }
    if (!ok) std::remove(part.c_str());
    SDL_Log("netload: %s %s", ok ? "updated" : "couldn't update", dst.c_str());
#endif
}

bool launchNext(const std::string& path, const std::vector<std::string>& args, uint32_t host) {
#ifdef __SWITCH__
    if (!envHasNextLoad()) return false;
    // Quoted arguments, like hbmenu: the path, nxlink's command line, then
    // the host for nxlinkStdio() in the next program.
    char hostArg[24] = "";
    if (host) std::snprintf(hostArg, sizeof hostArg, "%08" PRIx32 "_NXLINK_", host);
    const size_t limit = 1000;  // hbloader keeps the command line in a 1 KiB page
    std::string line = "\"" + path + "\"";
    for (const std::string& a : args) {
        if (line.size() + a.size() + 3 + sizeof hostArg + 3 > limit) break;
        line += " \"" + a + "\"";
    }
    if (host) line += std::string(" \"") + hostArg + "\"";
    return R_SUCCEEDED(envSetNextLoad(path.c_str(), line.c_str()));
#else
    (void)path;
    (void)args;
    (void)host;
    return false;
#endif
}

bool battery(int& percent, bool& charging) {
    static uint32_t next = 0;
    static int pct = -1;
    static bool chg = false;
    const uint32_t now = SDL_GetTicks();
    if (pct == -1 || now >= next) {
        next = now + 30000;
#ifdef __SWITCH__
        u32 p = 0;
        PsmChargerType type = PsmChargerType_Unconnected;
        if (R_SUCCEEDED(psmGetBatteryChargePercentage(&p))) {
            pct = (int)p;
            chg = R_SUCCEEDED(psmGetChargerType(&type)) && type != PsmChargerType_Unconnected;
        } else {
            pct = -2;  // no answer: don't ask every frame
        }
#else
        int p = -1;
        const SDL_PowerState st = SDL_GetPowerInfo(nullptr, &p);
        const bool has = st == SDL_POWERSTATE_ON_BATTERY || st == SDL_POWERSTATE_CHARGING || st == SDL_POWERSTATE_CHARGED;
        pct = has && p >= 0 ? p : -2;
        chg = st == SDL_POWERSTATE_CHARGING || st == SDL_POWERSTATE_CHARGED;
#endif
    }
    if (pct < 0) return false;
    percent = pct;
    charging = chg;
    return true;
}

std::string localAddress() {
#ifdef __SWITCH__
    in_addr a;
    a.s_addr = (in_addr_t)gethostid();  // libnx: the current IP, network order
    return a.s_addr ? inet_ntoa(a) : "";
#else
    return "";
#endif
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
        {SDL_SCANCODE_RETURN, Plus}, {SDL_SCANCODE_TAB, Minus}, {SDL_SCANCODE_F, LStick},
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
    psmInitialize();  // battery level
}

extern "C" void userAppExit(void) {
    psmExit();
    socketExit();
    romfsExit();
}
#endif
