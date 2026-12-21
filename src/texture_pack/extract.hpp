// Extraction des textures de tout le jeu (version EU) sans y jouer, pour fabriquer le pack HD (make_pack.hpp).
// Portage de tools/textures/extract_all.py, sans Python ni pilotage d'un autre processus :
//  - cote enfant : TopGearOverdriveRecomp.exe --extract-task <nom> --dump-textures <dossier> ; un thread du jeu pilote la partie
//    (entrees simulees du joueur 1, ecritures dans la RDRAM : jamais dans la ROM), puis ferme le jeu ;
//  - cote launcher : extract_all lance plusieurs enfants en parallele et reunit leurs textures.
// Les images produites derivent de la ROM : ne pas les publier.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace tgo::texture_pack {

// Noms des taches (menus, demo0..., course<piste>...), d'apres la table des courses de la ROM.
std::vector<std::string> extract_task_names(const std::filesystem::path& rom);

// --- Enfant ---
// Demarre le pilotage (thread) ; false si la tache est inconnue ou la ROM illisible.
bool start_extract_task(const std::string& name, const std::filesystem::path& rom);
// Apres la fin du jeu : arrete et joint le thread, renvoie le code de sortie (0 reussi, 3 echec).
int finish_extract_task();

// --- Launcher ---
struct ExtractOptions {
    std::filesystem::path exe;   // TopGearOverdriveRecomp.exe
    std::filesystem::path rom;
    std::filesystem::path dump;  // textures reunies (PNG + .tile.json + .tmem)
    int jobs = 4;                // instances du jeu en parallele
};
struct ExtractProgress {
    int done = 0, total = 0;
    std::string last;            // derniere tache terminee
};
// Instances en parallele selon le processeur (2 a 6).
int default_jobs();
bool extract_all(const ExtractOptions& options, const std::function<void(const ExtractProgress&)>& progress,
    const std::atomic<bool>* cancel, std::string& error);

} // namespace tgo::texture_pack
