// Everything that differs between the Switch and a desktop build lives behind
// this interface (paths, service init, controller mapping).
#pragma once
#include <SDL.h>

#include <cstdint>
#include <string>
#include <vector>

#include "pad.h"

namespace platform {

void init();              // nxlink stdio on Switch (romfs/sockets: userAppInit); hints on desktop
void closeControllers();  // must run before SDL_Quit()
void shutdown();          // after SDL_Quit() (Switch teardown is in userAppExit)
// Debug aid: on the Switch, when launched with `nxlink -s`, logs memory use
// every few seconds. Call once per frame; does nothing otherwise.
void logMemory();
// Memory use, for the stats overlay: the process's (resident, on the
// desktop), what it may use (0 when there's no set limit, on the desktop)
// and malloc's heap in use. False when it can't be read.
struct Memory {
    uint64_t used = 0, limit = 0, heap = 0;
};
bool memory(Memory& m);
// The process's threads; 0 when unknown (always, on the Switch).
int threadCount();

std::string assetPath(const std::string& rel);  // read-only bundled files
std::string dataDir();                          // writable, created on demand

// Builds received over nxlink (see netload.h). Where a sent file is saved:
// on the Switch sdmc:/switch/<name> like hbmenu does, unless that is the
// running .nro, whose RomFS is still open; then sdmc:/switch/padshell/netload/.
// Only .nro files are accepted there ("" refuses). On desktop: dataDir()/netload/.
std::string netloadPath(const std::string& name);
// Switch: when started from the netload copy, copies it over the file hbmenu
// lists (sdmc:/switch/<name>), so launching from hbmenu gets the newest build
// too. Call once at startup; does nothing otherwise.
void refreshHbmenuCopy();
// Has hbloader run `path` once padshell exits, with nxlink's command line and,
// for `nxlink -s`, the sender's address. False when that isn't possible
// (desktop, or a loader without next-load support).
bool launchNext(const std::string& path, const std::vector<std::string>& args, uint32_t host);
// Battery charge in percent and whether it's charging; false when there is
// no battery (or it can't be read). Cheap to call every frame: it's re-read
// every 30 seconds.
bool battery(int& percent, bool& charging);
// This console's IPv4 address, e.g. "192.168.0.30"; "" when unknown.
std::string localAddress();

// Samples every connected controller (and, on desktop, the keyboard as a
// stand-in pad) and returns which logical buttons are held plus stick axes.
void samplePad(uint32_t& held, float& lx, float& ly, float& rx, float& ry);
void onControllerAdded(int deviceIndex);
void onControllerRemoved(SDL_JoystickID id);
// A pad's button went down: the confirm/back layout and button labels follow
// the controller in use (see PadLayout in pad.h).
void onControllerButton(SDL_JoystickID id);

}  // namespace platform
