// Images intermediaires de RT64 (reglage framerate) : suspension aux sauts de camera. Hook dans src/frame_interpolation.cpp.
#pragma once

#include <cstdint>

namespace tgo::frame_interpolation {

// A appeler avant le demarrage du jeu. vi_rate_hz : frequence VI de la version (50 ou 60).
void configure(bool enabled, uint32_t vi_rate_hz);

// Apres l'ecriture d'un rectangle de particule (hooks 0x8000E16C et 0x8000E61C, via src/widescreen.cpp). last_command :
// registre a0 du jeu, deplace si une commande est inseree.
void particle_rect(uint8_t* rdram, uint64_t* last_command);

} // namespace tgo::frame_interpolation
