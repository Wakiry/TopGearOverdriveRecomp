// Fabrication du pack de textures RT64 a partir d'une extraction du jeu (extract.hpp), sans Python.
// Portage de tools/textures/make_pack.py : memes constantes et memes etapes (bords selon le mode de repetition,
// raccords entre tuiles, mipmaps reduits, retour a l'original apres l'IA, rt64.json, references de recoloration).
// Les redimensionnements reproduisent ceux de Pillow (Lanczos, bilineaire, bicubique) ; l'IA est Real-ESRGAN
// (realesrgan-ncnn-vulkan.exe), lance comme processus enfant.
// Les images produites derivent de la ROM : ne pas les publier ni les committer.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace tgo::texture_pack {

struct MakePackOptions {
    std::filesystem::path dump;                         // <empreinte>.v<n>.png + .tile.json + .tmem
    std::filesystem::path pack;                         // dossier de sortie (cree si besoin)
    std::optional<std::filesystem::path> upscaler;      // realesrgan-ncnn-vulkan.exe ; absent : Lanczos seul
    std::string model = "realesrgan-x4plus";
    float strength = 0.85f;                             // part de l'IA dans les couleurs (0 a 1)
    float fidelity = 1.0f;                              // retour a la texture d'origine apres l'IA (0 a 1)
    bool fast = false;                                  // une passe d'IA au lieu de 8 orientations (-x)
    // Essais : dossier des sorties de l'IA, reutilisees si elles sont toutes presentes, sinon produites et gardees.
    std::optional<std::filesystem::path> ai_outputs;
    // Textures a traiter ("<empreinte>.v<n>") ; vide : toute l'extraction. L'analyse (raccords, mipmaps) se limite a cette
    // liste : le resultat d'une region ne depend pas des autres regions presentes dans le dossier.
    std::vector<std::string> only;
    // Complete le pack existant : seules les textures absentes de son rt64.json sont fabriquees, ses fichiers et ses
    // entrees sont gardes tels quels. Rien n'y est ecrit avant la fin des calculs ; rt64.json est remplace en une fois.
    bool merge = false;
};

struct MakePackStats {
    size_t seen = 0;     // textures de l'extraction (ou de la liste)
    size_t present = 0;  // deja dans le pack
    size_t added = 0;    // fabriquees
    size_t ai = 0;       // dont passees a l'IA
    size_t before = 0, after = 0; // entrees de rt64.json
};

struct Progress {
    std::string step;
    float fraction;  // 0..1, avancement global
    int stage = -1;  // etape 0 a 6 (lecture, analyse, preparation, IA, assemblage, niveaux reduits, index), 7 : fin
    size_t count = 0; // etape 3 : nombre d'images envoyees a l'IA
};

// Bloquant ; progress est appele depuis le thread appelant. Annulation : *cancel passe a true (l'IA est arretee).
bool make_pack(const MakePackOptions& options, const std::function<void(const Progress&)>& progress,
    const std::atomic<bool>* cancel, std::string& error, MakePackStats* stats = nullptr);

// Real-ESRGAN a cote de l'executable (<dossier de l'exe>/realesrgan/realesrgan-ncnn-vulkan.exe), s'il existe.
std::optional<std::filesystem::path> find_upscaler();

} // namespace tgo::texture_pack
