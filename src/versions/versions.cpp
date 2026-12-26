// Registre des versions contenues dans l'executable et choix de la version active.
#include "game_version.hpp"

#include <cstdio>

#include "rom_id.hpp"

namespace tgo {

// TGO_VERSION_LIST vient de CMake (TGO_VERSIONS) : V(eu) V(us) V(jp).
#define V(ver) const GameVersion& version_##ver();
TGO_VERSION_LIST
#undef V

namespace {

const GameVersion* g_active = nullptr;

std::string path_text(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

} // namespace

const std::vector<const GameVersion*>& game_versions() {
#define V(ver) &version_##ver(),
    static const std::vector<const GameVersion*> versions{ TGO_VERSION_LIST };
#undef V
    return versions;
}

const GameVersion* identify_rom(const std::filesystem::path& path, bool verbose) {
    std::vector<uint8_t> rom = read_whole_file(path);
    if (rom.empty()) {
        if (verbose) std::fprintf(stderr, "[tgo] Lecture impossible : %s\n", path_text(path).c_str());
        return nullptr;
    }
    if (!normalize_to_z64(rom)) {
        if (verbose) std::fprintf(stderr, "[tgo] Pas une ROM N64 : %s\n", path_text(path).c_str());
        return nullptr;
    }
    const auto sha1 = sha1_hex(rom);
    if (!sha1) {
        std::fprintf(stderr, "[tgo] Calcul SHA-1 impossible\n");
        return nullptr;
    }
    for (const GameVersion* v : game_versions()) {
        if (*sha1 == v->sha1_z64) {
            return v;
        }
    }
    if (verbose) {
        std::fprintf(stderr, "[tgo] ROM non reconnue : %s\n  SHA-1 (z64) %s\n", path_text(path).c_str(), sha1->c_str());
        for (const GameVersion* v : game_versions()) {
            std::fprintf(stderr, "  attendu     %s (%s, %s)\n", v->sha1_z64.c_str(), v->display_name.c_str(), v->rom_code.c_str());
        }
    }
    return nullptr;
}

void set_active_version(const GameVersion& version) {
    g_active = &version;
    g_active_addresses = version.addresses;
}

const GameVersion& active_version() {
    return *g_active;
}

} // namespace tgo
