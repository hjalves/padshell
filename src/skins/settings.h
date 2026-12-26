// Settings that only the skins read (the rest of the app uses skin.h).
#pragma once

namespace fam {
// Moving background behind any theme.
enum class Background { None, Starfield, Constellations, Fireflies, Meteors, Snow, Tunnel, Aurora, Orbits, Grid };
Background background();
}  // namespace fam

class Skin;
// Defined in src/skins/<name>.cpp.
Skin* makeFlat();
Skin* makeHud();
Skin* makeBlock();
Skin* makeWindow();
Skin* makeRail();
Skin* makePebble();
Skin* makeTui();
Skin* makePixel();
Skin* makePaper();
Skin* makeDeck();
Skin* makeGlow();
