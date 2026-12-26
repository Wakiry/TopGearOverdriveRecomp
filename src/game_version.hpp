// Description d'une version du jeu. L'executable contient toutes les versions de TGO_VERSIONS (CMakeLists.txt) ; la
// version active est choisie d'apres le SHA-1 de la ROM.
// Chaque version fournit src/versions/<ver>/version_<ver>.cpp, compile avec le prefix.h de son code genere.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "recomp.h"
#include <librecomp/game.hpp>

#include "game_addresses.hpp"

namespace tgo {

struct GameVersion {
    // Identifiant librecomp (nom du fichier ROM stocke : <game_id>.z64, et des sauvegardes).
    std::u8string game_id;
    std::string display_name;
    // Nom de la region, en francais (cle de traduction du launcher).
    std::string region;
    // Code de la cartouche (en-tete 0x3B..0x3E) et revision (0x3F), pour les messages.
    std::string rom_code;
    // SHA-1 de la ROM au format .z64 (big-endian), en minuscules.
    std::string sha1_z64;
    // XXH3-64 de la meme ROM .z64 : c'est le hash que librecomp verifie.
    uint64_t xxh3_z64;
    // Code TV attendu par le jeu (0 = PAL, 1 = NTSC, 2 = MPAL), ecrit en 0x80000300 (osTvType).
    uint32_t tv_type;
    // Cadence VI native (interruptions par seconde) : 50 en PAL, 60 en NTSC/MPAL.
    // Le jeu deduit son pas de temps du nombre de VI par trame (main_game_loop) : une cadence fausse accelere ou
    // ralentit tout le jeu. En course, une image tous les deux VI (25 ou 30 par seconde).
    uint32_t vi_rate_hz;
    recomp::SaveType save_type;
    gpr entrypoint_address;
    recomp_func_t* entrypoint;
    // Enregistre les sections/fonctions recompilees aupres de librecomp.
    void (*register_overlays)();
    const GameAddresses* addresses;

    uint32_t race_rate() const { return vi_rate_hz / 2; }
};

// Versions presentes dans l'executable, par ordre de preference (EU, US, JP).
const std::vector<const GameVersion*>& game_versions();

// Version de la ROM (SHA-1), ou nullptr. verbose : raison du refus dans la console.
const GameVersion* identify_rom(const std::filesystem::path& path, bool verbose);

// Version jouee : a choisir une seule fois, juste avant de demarrer le jeu.
void set_active_version(const GameVersion& version);
const GameVersion& active_version();

} // namespace tgo
