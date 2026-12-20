// Images intermediaires de RT64 (reglage framerate) : suspension aux sauts de camera. Hook dans src/frame_interpolation.cpp.
#pragma once

#include <cstdint>

namespace tgo::frame_interpolation {

// A appeler avant le demarrage du jeu. vi_rate_hz : frequence VI de la version (50 ou 60).
void configure(bool enabled, uint32_t vi_rate_hz);

} // namespace tgo::frame_interpolation
