// Launcher : petite fenetre affichee avant le jeu (lancement sans option, ou --launcher). Choix de la ROM, des
// reglages graphiques, du pack de textures et du joueur au clavier ; les choix sont enregistres dans graphics.json.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "graphics_settings.hpp"

namespace tgo::launcher {

struct RomInfo {
    std::string region;    // en francais (cle de traduction) : "Europe", "États-Unis", "Japon"
    uint32_t race_rate;    // images par seconde du jeu en course : 25 ou 30
};

struct Context {
    std::filesystem::path userdata;                          // dossier des reglages et du pack par defaut
    std::filesystem::path settings_file;                     // userdata/graphics.json
    std::vector<std::filesystem::path> found_roms;           // ROM trouvees dans baserom/, par ordre de preference
    std::optional<std::filesystem::path> command_line_rom;   // ROM imposee pour ce lancement : pas enregistree
    std::function<std::optional<RomInfo>(const std::filesystem::path&)> identify; // region d'une ROM (SHA-1), sinon rien
    std::filesystem::path executable;                        // TopGearOverdriveRecomp.exe (relance pour l'extraction des textures)
};

enum class Result { Play, Quit };

// Affiche le launcher jusqu'a « Jouer » ou « Quitter ». settings est modifie et enregistre a « Jouer ». rom : ROM
// proposee a l'ouverture (vide : aucune), puis ROM choisie.
Result run(GraphicsSettings& settings, const Context& context, std::optional<std::filesystem::path>& rom);

// Chemins enregistres en UTF-8 dans graphics.json.
inline std::filesystem::path path_from_utf8(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
inline std::string path_to_utf8(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

} // namespace tgo::launcher
