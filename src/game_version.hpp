// Description d'une version du jeu (une seule version par executable).
// Chaque version fournit src/versions/<ver>/version_<ver>.cpp, compile dans
// l'executable tgo_<ver> avec la bibliotheque tgo_recomp_<ver>.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "recomp.h"
#include <librecomp/game.hpp>

namespace tgo {

struct GameVersion {
    // Identifiant librecomp (nom du fichier ROM stocke : <game_id>.z64).
    std::u8string game_id;
    std::string display_name;
    // Code de la cartouche (en-tete 0x3B..0x3E) et revision (0x3F), pour les messages.
    std::string rom_code;
    // SHA-1 de la ROM au format .z64 (big-endian), en minuscules.
    std::string sha1_z64;
    // XXH3-64 de la meme ROM .z64 : c'est le hash que librecomp verifie.
    uint64_t xxh3_z64;
    // Code TV attendu par le jeu (0 = PAL, 1 = NTSC, 2 = MPAL), ecrit en 0x80000300.
    uint32_t tv_type;
    // Cadence VI native (interruptions par seconde) : 50 en PAL, 60 en NTSC/MPAL.
    // Le jeu deduit son pas de temps du nombre de VI par trame (func_800018D4 ->
    // D_800F8EA4 -> D_801021D0) : une cadence fausse accelere ou ralentit tout le jeu.
    uint32_t vi_rate_hz;
    recomp::SaveType save_type;
    gpr entrypoint_address;
    recomp_func_t* entrypoint;
    // Enregistre les sections/fonctions recompilees aupres de librecomp.
    void (*register_overlays)();
};

const GameVersion& game_version();

} // namespace tgo
