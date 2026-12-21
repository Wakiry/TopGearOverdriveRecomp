// Fabrication complete du pack HD dans userdata : extraction (extract.hpp), agrandissement par IA et assemblage
// (make_pack.hpp), puis remplacement de userdata/textures. Appele par le bouton du launcher et par
// TopGearOverdriveRecomp.exe --make-texture-pack. Les images produites derivent de la ROM : ne pas les publier.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>

namespace tgo::texture_pack {

// Etape en cours, pour un affichage traduit (launcher) ; text : la meme en francais (ligne de commande).
struct BuildStep {
    enum Kind { Preparing, Extracting, Reading, Analysing, PreparingAi, Upscaling, Assembling, Mipmaps, Indexing, Done };
    Kind kind = Preparing;
    int done = 0, total = 0; // Extracting : parties jouees / total ; Upscaling : total = nombre d'images
    std::string text;
};

struct BuildPackResult {
    enum Outcome { Created, Cancelled, ExtractFailed, MakeFailed, ReplaceFailed };
    bool ok = false;
    bool used_ai = false;
    Outcome outcome = MakeFailed;
    int minutes = 0;        // Created
    std::string detail;     // ExtractFailed / MakeFailed : erreur technique (francais) ; ReplaceFailed : chemin du pack fabrique
    std::string message;    // en francais (ligne de commande)
};

// progress(etape, fraction 0..1), appele depuis le thread appelant. Bloquant.
BuildPackResult build_pack(const std::filesystem::path& exe, const std::filesystem::path& rom,
    const std::filesystem::path& userdata, const std::function<void(const BuildStep&, float)>& progress,
    const std::atomic<bool>* cancel);

} // namespace tgo::texture_pack
