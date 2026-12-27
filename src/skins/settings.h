// Settings that only the skins read (the rest of the app uses skin.h).
#pragma once

namespace fam {
// Moving background behind any theme.
enum class Background {
    None, Starfield, Warp, Asteroids, Galaxy, Planet, Constellations, Fireflies, Meteors, Snow, Grid, City, Ridges,
    Waves, Circuit
};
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
Skin* makePaper();
Skin* makeDeck();
