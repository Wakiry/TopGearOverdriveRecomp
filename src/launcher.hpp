// Launcher : petite fenetre affichee avant le jeu (lancement sans option, ou --launcher). Choix de la ROM, des
// reglages graphiques, du pack de textures et du joueur au clavier ; les choix sont enregistres dans graphics.json.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "graphics_settings.hpp"

namespace tgo::launcher {

struct Context {
    std::string game_name;                                   // "Top Gear Overdrive (Europe)"
    std::filesystem::path userdata;                          // dossier des reglages et du pack par defaut
    std::filesystem::path settings_file;                     // userdata/graphics.json
    std::optional<std::filesystem::path> detected_rom;       // ROM trouvee dans baserom/
    std::function<bool(const std::filesystem::path&)> rom_ok; // verification SHA-1 d'une ROM choisie
    std::filesystem::path executable;                        // TopGearOverdriveRecomp.exe (relance pour l'extraction des textures)
};

enum class Result { Play, Quit };

// Affiche le launcher jusqu'a « Jouer » ou « Quitter ». settings est modifie et enregistre a « Jouer ».
Result run(GraphicsSettings& settings, const Context& context);

// Chemins enregistres en UTF-8 dans graphics.json.
inline std::filesystem::path path_from_utf8(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
inline std::string path_to_utf8(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

} // namespace tgo::launcher
