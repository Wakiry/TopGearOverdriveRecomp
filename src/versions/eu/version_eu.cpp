// Top Gear Overdrive - Europe (NRCP), revision 0.
// Compile avec le prefix.h du code genere (/FI) : recomp_entrypoint, section_table... sont ceux de cette version.
#include "game_version.hpp"

#include <librecomp/overlays.hpp>

#include "funcs.h"
// Tables generees par N64Recomp (section_table, num_sections, overlay_sections_by_index).
#include "recomp_overlays.inl"

// Definie dans generated/lookup.cpp.
gpr get_entrypoint_address();

namespace tgo {
const GameVersion& version_eu();
}

namespace {

void register_overlays_eu() {
    const recomp::overlays::overlay_section_table_data_t sections{
        .code_sections = section_table,
        .num_code_sections = ARRLEN(section_table),
        .total_num_sections = num_sections,
    };
    const recomp::overlays::overlays_by_index_t overlays{
        .table = overlay_sections_by_index,
        .len = ARRLEN(overlay_sections_by_index),
    };
    recomp::overlays::register_overlays(sections, overlays);
}

} // namespace

const tgo::GameVersion& tgo::version_eu() {
    static const GameVersion version{
        .game_id = u8"tgo.eu",
        .display_name = "Top Gear Overdrive (Europe)",
        .region = "Europe",
        .rom_code = "NRCP rev 0",
        .sha1_z64 = "bad781b7a3fe73a0127223cd807fafbc4007dccf",
        .xxh3_z64 = 0x6889A83F674DE068ULL,
        .tv_type = 0, // PAL
        // Modes VI PAL (osViModeTable : PAL_HAN1 / FPAL_LAN1, vSync 624/625) : 50 Hz.
        // A 60 Hz le jeu tourne 1,2x trop vite (pas de temps = VI/trame x 6/5).
        .vi_rate_hz = 50,
        // EEPROM 4 Kbit (osEepromProbe/Read/Write presents) : taille a confirmer
        // sur materiel ; AllowAll en repli si le jeu sonde 16 Kbit.
        .save_type = recomp::SaveType::Eep4k,
        .entrypoint_address = get_entrypoint_address(),
        .entrypoint = recomp_entrypoint,
        .register_overlays = register_overlays_eu,
        .addresses = &kAddressesEu,
    };
    return version;
}
