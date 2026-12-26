#include "build_pack.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "../game_version.hpp"
#include "extract.hpp"
#include "make_pack.hpp"

namespace tgo::texture_pack {

namespace fs = std::filesystem;

namespace {

constexpr float kExtractPart = 0.7f; // part de l'extraction dans la progression (environ 15 min sur 21)

} // namespace

BuildPackResult build_pack(const fs::path& exe, const fs::path& rom, const fs::path& userdata,
    const std::function<void(const BuildStep&, float)>& progress, const std::atomic<bool>* cancel) {
    const auto start = std::chrono::steady_clock::now();
    const fs::path dump = userdata / "textures-extraites";
    const fs::path pack = userdata / "textures";
    auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };
    BuildPackResult result;
    std::string error;
    std::error_code ec;

    // Restes d'une fabrication arretee brutalement (images provisoires).
    for (const auto& entry : fs::directory_iterator(userdata, ec)) {
        if (entry.path().filename().native().starts_with(fs::path("tgo_make_pack_").native())) {
            std::error_code ignored;
            fs::remove_all(entry.path(), ignored);
        }
    }

    // 1. Extraction de la region de la ROM (inutile si elle est deja faite).
    const GameVersion* version = identify_rom(rom, true);
    if (version == nullptr) {
        result.outcome = BuildPackResult::ExtractFailed;
        result.detail = "ROM non reconnue";
        result.message = "Extraction impossible : " + result.detail;
        return result;
    }
    const std::string region(version->game_id.begin(), version->game_id.end());
    std::vector<std::string> regions = extracted_regions(dump);
    float extract_share = 0.0f;
    if (std::find(regions.begin(), regions.end(), region) == regions.end()) {
        extract_share = kExtractPart;
        ExtractOptions eo;
        eo.exe = exe;
        eo.rom = rom;
        eo.dump = dump;
        eo.jobs = default_jobs();
        const bool ok = extract_all(eo, [&progress](const ExtractProgress& p) {
            progress({ BuildStep::Extracting, p.done, p.total,
                "Extraction des textures : " + std::to_string(p.done) + " / " + std::to_string(p.total) + " parties jouées" },
                p.total > 0 ? kExtractPart * p.done / p.total : 0.0f);
        }, cancel, error);
        if (!ok) {
            result.outcome = cancelled() ? BuildPackResult::Cancelled : BuildPackResult::ExtractFailed;
            result.detail = error;
            result.message = cancelled() ? "Fabrication arrêtée." : "Extraction impossible : " + error;
            return result;
        }
        regions = extracted_regions(dump);
    }

    // 2. Agrandissement et assemblage. Toutes les regions deja extraites, dans un ordre fixe (EU, US, JP) : si le pack a
    // ete supprime, il redevient complet. Une region deja dans le pack ne coute que quelques secondes, sans IA.
    MakePackOptions mo;
    mo.dump = dump;
    mo.pack = pack;
    mo.merge = true;
    const fs::path upscaler = exe.parent_path() / "realesrgan" / "realesrgan-ncnn-vulkan.exe";
    if (fs::is_regular_file(upscaler, ec)) {
        mo.upscaler = upscaler;
    }
    result.used_ai = mo.upscaler.has_value();
    const bool existed = fs::is_regular_file(pack / "rt64.json", ec);
    for (size_t r = 0; r < regions.size(); r++) {
        mo.only = region_textures(dump, regions[r]);
        if (mo.only.empty()) {
            continue;
        }
        MakePackStats stats;
        const bool ok = make_pack(mo, [&](const Progress& p) {
            static const BuildStep::Kind kinds[] = { BuildStep::Reading, BuildStep::Analysing, BuildStep::PreparingAi,
                BuildStep::Upscaling, BuildStep::Assembling, BuildStep::Mipmaps, BuildStep::Indexing, BuildStep::Done };
            const BuildStep::Kind kind = (p.stage >= 0 && p.stage <= 7) ? kinds[p.stage] : BuildStep::Preparing;
            progress({ kind, 0, static_cast<int>(p.count), p.step },
                extract_share + (1.0f - extract_share) * (static_cast<float>(r) + p.fraction) / static_cast<float>(regions.size()));
        }, cancel, error, &stats);
        if (!ok) {
            result.outcome = cancelled() ? BuildPackResult::Cancelled : BuildPackResult::MakeFailed;
            result.detail = error;
            result.message = cancelled() ? "Fabrication arrêtée." : "Fabrication impossible : " + error;
            return result;
        }
        std::printf("[pack] %s : %zu textures, %zu déjà présentes, %zu nouvelles (%zu par IA) ; pack : %zu -> %zu entrées\n",
            regions[r].c_str(), stats.seen, stats.present, stats.added, stats.ai, stats.before, stats.after);
        result.added += static_cast<int>(stats.added);
        if (regions[r] == region) {
            result.present = static_cast<int>(stats.present);
        }
    }

    const auto minutes = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count() / 60.0;
    result.ok = true;
    result.minutes = static_cast<int>(minutes + 0.5);
    const std::string no_ai = result.used_ai ? "." : " (sans IA : outil realesrgan absent, agrandissement simple).";
    if (!existed) {
        result.outcome = BuildPackResult::Created;
        result.message = "Pack HD créé en " + std::to_string(result.minutes) + " min" + no_ai;
    }
    else if (result.added > 0) {
        result.outcome = BuildPackResult::Completed;
        result.message = "Pack HD complété en " + std::to_string(result.minutes) + " min : " + std::to_string(result.added) +
            " textures ajoutées, " + std::to_string(result.present) + " déjà présentes" + no_ai;
    }
    else {
        result.outcome = BuildPackResult::UpToDate;
        result.message = "Pack HD déjà complet pour cette ROM (" + std::to_string(result.present) + " textures).";
    }
    progress({ BuildStep::Done, 0, 0, "Terminé" }, 1.0f);
    return result;
}

} // namespace tgo::texture_pack
