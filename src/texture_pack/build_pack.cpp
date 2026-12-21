#include "build_pack.hpp"

#include <chrono>

#include "extract.hpp"
#include "make_pack.hpp"

namespace tgo::texture_pack {

namespace fs = std::filesystem;

namespace {

std::string utf8(const fs::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

constexpr float kExtractShare = 0.7f; // part de l'extraction dans la progression (environ 15 min sur 21)

} // namespace

BuildPackResult build_pack(const fs::path& exe, const fs::path& rom, const fs::path& userdata,
    const std::function<void(const std::string&, float)>& progress, const std::atomic<bool>* cancel) {
    const auto start = std::chrono::steady_clock::now();
    const fs::path dump = userdata / "textures-extraites";
    const fs::path fresh = userdata / "textures.nouveau";
    const fs::path pack = userdata / "textures";
    auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };
    BuildPackResult result;
    std::string error;
    std::error_code ec;

    // 1. Extraction (inutile si une extraction complete existe deja).
    if (!fs::exists(dump / "complete.txt", ec)) {
        ExtractOptions eo;
        eo.exe = exe;
        eo.rom = rom;
        eo.dump = dump;
        eo.jobs = default_jobs();
        const bool ok = extract_all(eo, [&progress](const ExtractProgress& p) {
            progress("Extraction des textures : " + std::to_string(p.done) + " / " + std::to_string(p.total) + " parties jouées",
                p.total > 0 ? kExtractShare * p.done / p.total : 0.0f);
        }, cancel, error);
        if (!ok) {
            result.message = cancelled() ? "Fabrication arrêtée." : "Extraction impossible : " + error;
            return result;
        }
    }
    fs::remove_all(dump / "parts", ec); // dossiers par instance, deja reunis

    // 2. Agrandissement et assemblage, dans un dossier a part : le pack actuel reste utilisable en cas d'echec.
    fs::remove_all(fresh, ec);
    MakePackOptions mo;
    mo.dump = dump;
    mo.pack = fresh;
    const fs::path upscaler = exe.parent_path() / "realesrgan" / "realesrgan-ncnn-vulkan.exe";
    if (fs::is_regular_file(upscaler, ec)) {
        mo.upscaler = upscaler;
    }
    result.used_ai = mo.upscaler.has_value();
    const bool ok = make_pack(mo, [&progress](const Progress& p) {
        progress(p.step, kExtractShare + (1.0f - kExtractShare) * p.fraction);
    }, cancel, error);
    if (!ok) {
        fs::remove_all(fresh, ec);
        result.message = cancelled() ? "Fabrication arrêtée." : "Fabrication impossible : " + error;
        return result;
    }

    // 3. Remplacement du pack.
    fs::remove_all(pack, ec);
    fs::rename(fresh, pack, ec);
    if (ec) {
        result.message = "Pack fabriqué dans " + utf8(fresh) + " mais impossible de remplacer " + utf8(pack) + " (" + ec.message() + ").";
        return result;
    }
    const auto minutes = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start).count() / 60.0;
    result.ok = true;
    result.message = "Pack HD créé en " + std::to_string(static_cast<int>(minutes + 0.5)) + " min" +
        (result.used_ai ? "." : " (sans IA : outil realesrgan absent, agrandissement simple).");
    progress("Terminé", 1.0f);
    return result;
}

} // namespace tgo::texture_pack
