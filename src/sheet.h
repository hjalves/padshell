// The contact sheet: every app (and the menu its + opens), the home screen
// and the launcher, in every skin, at the default settings and at the
// extreme ones (the widest margins and the widest font), each picture with
// a caption naming it and the layout notes it made (skins::layoutNote).
// One PNG per skin and setting, so a change to the skins can be checked at a
// glance instead of app by app. Desktop only; run by tools/contact-sheet.sh,
// which gives padshell a scratch data folder (the settings are changed).
#pragma once
#include <SDL.h>

#include <string>

class Gfx;
class Shell;

// Writes the sheets into `dir`; returns the process exit code.
int runContactSheet(Shell& shell, Gfx& gfx, SDL_Renderer* ren, const std::string& dir);
