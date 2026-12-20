// Images intermediaires de RT64 (reglage framerate) : suspension aux sauts de camera. Hook dans src/frame_interpolation.cpp.
#pragma once

namespace tgo::frame_interpolation {

// A appeler avant le demarrage du jeu.
void set_enabled(bool value);

} // namespace tgo::frame_interpolation
