// Fabrication complete du pack HD dans userdata : extraction (extract.hpp), agrandissement par IA et assemblage
// (make_pack.hpp), puis remplacement de userdata/textures. Appele par le bouton du launcher et par
// TopGearOverdriveRecomp.exe --make-texture-pack. Les images produites derivent de la ROM : ne pas les publier.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>

namespace tgo::texture_pack {

struct BuildPackResult {
    bool ok = false;
    bool used_ai = false;
    std::string message; // en francais, pour l'utilisateur
};

// progress(etape, fraction 0..1), appele depuis le thread appelant. Bloquant.
BuildPackResult build_pack(const std::filesystem::path& exe, const std::filesystem::path& rom,
    const std::filesystem::path& userdata, const std::function<void(const std::string&, float)>& progress,
    const std::atomic<bool>* cancel);

} // namespace tgo::texture_pack
