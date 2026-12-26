// Top Gear Overdrive - USA (NRCE), revision 0.
// Compile avec le prefix.h du code genere (/FI) : recomp_entrypoint, section_table... sont ceux de cette version.
#include "game_version.hpp"

#include <librecomp/overlays.hpp>

#include "funcs.h"
// Tables generees par N64Recomp (section_table, num_sections, overlay_sections_by_index).
#include "recomp_overlays.inl"

// Definie dans generated/lookup.cpp.
gpr get_entrypoint_address();

namespace tgo {
const GameVersion& version_us();
}

namespace {

void register_overlays_us() {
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

const tgo::GameVersion& tgo::version_us() {
    static const GameVersion version{
        .game_id = u8"tgo.us",
        .display_name = "Top Gear Overdrive (USA)",
        .region = "États-Unis",
        .rom_code = "NRCE rev 0",
        .sha1_z64 = "75ebbe451906ce68b0dd43eef9ee44416452a4f1",
        .xxh3_z64 = 0xA98BE836A8B1845DULL,
        .tv_type = 1, // NTSC
        // Modes VI NTSC (NTSC_HAN1 / NTSC_LAN1) : 60 Hz.
        .vi_rate_hz = 60,
        // EEPROM 4 Kbit (osEepromProbe/Read/Write presents) : taille a confirmer
        // sur materiel ; AllowAll en repli si le jeu sonde 16 Kbit.
        .save_type = recomp::SaveType::Eep4k,
        .entrypoint_address = get_entrypoint_address(),
        .entrypoint = recomp_entrypoint,
        .register_overlays = register_overlays_us,
        .addresses = &kAddressesUs,
    };
    return version;
}
