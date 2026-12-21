// Ecran large : patches du jeu appeles par les hooks du TOML, actifs avec le reglage aspect = expand.
//
// En course, le jeu dessine dans un cadre de 290x220 (ou deux de 290x110) entoure de bordures noires. RT64
// n'elargit que les vues qui couvrent toute la largeur de l'image : le cadre passe a 320x240 (meme format, donc meme
// champ de vision) et les bordures ne sont plus dessinees. RT64 elargit ensuite la projection au format de la
// fenetre ; elimination hors champ, particules et compteurs doivent suivre. A 3 ou 4 joueurs, image d'origine.
// Cf. notes/widescreen-eu.md.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "widescreen.hpp"
#include "frame_interpolation.hpp"

namespace {

constexpr float kOriginalAspect = 4.0f / 3.0f;
constexpr float kDegrees = 57.29577951f;

// Adresses de la version EU (D_xxxxxxxx).
constexpr uint32_t kViewportPointer = 0x800F7014;
constexpr uint32_t kScreenWidth = 0x80118494;
constexpr uint32_t kScreenHeight = 0x8011DCD8;
constexpr uint32_t kPlayerCount = 0x801008C0;
constexpr uint32_t kScene = 0x80118524;       // 2 : course
constexpr uint32_t kCommandPointer = 0x8011DCCC;
constexpr uint32_t kFov = 0x801000D0;           // demi-angles par vue, pas 0x24
constexpr uint32_t kWorldPlanes = 0x801003E4;   // 5 normales par vue : 2 cotes, haut, bas, axe ; pas 0x3C
constexpr uint32_t kRaceViewport = 0x80052468;
constexpr uint32_t kSplitViewport = 0x800524E8;
constexpr uint32_t kFrameBuffer = 0x8006B344;   // 0 ou 1
constexpr uint32_t kMatrixPool = 0x8006B360;    // 2 x 384 matrices
constexpr uint32_t kMatrixCount = 0x801185BC;
constexpr uint32_t kMatrixLimit = 0x160;        // le jeu s'arrete a 0x180

std::atomic<float> g_aspect{ 0.0f }; // 0 : desactive

bool enabled() {
    return g_aspect.load(std::memory_order_relaxed) > 0.0f;
}

// Elargissement par rapport au 4:3 (1 si la fenetre est plus etroite : RT64 n'elargit pas).
float widening() {
    return std::max(g_aspect.load(std::memory_order_relaxed) / kOriginalAspect, 1.0f);
}

uint32_t read_u32(const uint8_t* rdram, uint32_t address) {
    uint32_t value;
    std::memcpy(&value, rdram + (address - 0x80000000u), sizeof(value));
    return value;
}

float read_f32(const uint8_t* rdram, uint32_t address) {
    float value;
    std::memcpy(&value, rdram + (address - 0x80000000u), sizeof(value));
    return value;
}

void write_u32(uint8_t* rdram, uint32_t address, uint32_t value) {
    std::memcpy(rdram + (address - 0x80000000u), &value, sizeof(value));
}

// Viewports (demi-tailles puis centre, en quarts de pixel) et scissors (x0, y0, x1, y1) de course.
struct FrameTable {
    uint32_t address;
    uint32_t words[4];
};
constexpr FrameTable kWideFrames[] = {
    { kRaceViewport, { 0x028001E0, 0x01FF0000, 0x028001E0, 0x01FF0000 } },
    { kSplitViewport, { 0x028000F0, 0x01FF0000, 0x028000F0, 0x01FF0000 } },
    { kSplitViewport + 0x10, { 0x028000F0, 0x01FF0000, 0x028002D0, 0x01FF0000 } },
    { 0x800522A8, { 0, 0, 320, 240 } },
    { 0x80052308, { 0, 0, 320, 120 } },
    { 0x80052318, { 0, 120, 320, 240 } },
    { 0x80052438, { 0, 0, 320, 240 } }, // compteurs a 1 et 2 joueurs
};

// Course a 3 ou 4 joueurs (image d'origine en 4:3).
bool split4_race(const uint8_t* rdram) {
    return read_u32(rdram, kScene) == 2 && read_u32(rdram, kPlayerCount) >= 3;
}

bool wide_race_view(const uint8_t* rdram) {
    const uint32_t viewport = read_u32(rdram, kViewportPointer);
    return enabled() && (viewport == kRaceViewport || viewport == kSplitViewport);
}

} // namespace

void tgo::widescreen::set_aspect(float aspect) {
    g_aspect.store(aspect, std::memory_order_relaxed);
}

// Choix du mode video (debut de func_80006AC0). Les tables d'origine sont remises a 3 ou 4 joueurs, dont les
// compteurs utilisent aussi le viewport plein cadre.
extern "C" void tgo_wide_mode(uint8_t* rdram) {
    // Test de l'arret : TGO_TEST_SPIN_THREAD=<n> bloque ce thread du jeu, a son n-ieme appel, dans une boucle
    // sans appel libultra (verifie que la fermeture ne reste pas bloquee).
    static const char* spin_env = std::getenv("TGO_TEST_SPIN_THREAD");
    static const int spin_at = spin_env ? std::atoi(spin_env) : 0;
    static int calls = 0;
    if (spin_at > 0 && ++calls == spin_at) {
        std::fprintf(stderr, "[tgo] test : thread du jeu bloque volontairement\n");
        std::fflush(stderr);
        for (volatile uint64_t i = 0;; i = i + 1) {
        }
    }
    else if (spin_at > 0) {
        std::fprintf(stderr, "[tgo] test : appel %d de tgo_wide_mode\n", calls);
    }
    static uint32_t original[std::size(kWideFrames)][4];
    static bool saved = false;
    if (!enabled()) {
        return; // reglage fixe au lancement : rien n'a ete modifie
    }
    if (!saved) {
        for (size_t i = 0; i < std::size(kWideFrames); i++) {
            std::memcpy(original[i], rdram + (kWideFrames[i].address - 0x80000000u), sizeof(original[i]));
        }
        saved = true;
    }
    const bool wide = read_u32(rdram, kPlayerCount) <= 2;
    for (size_t i = 0; i < std::size(kWideFrames); i++) {
        std::memcpy(rdram + (kWideFrames[i].address - 0x80000000u), wide ? kWideFrames[i].words : original[i], sizeof(original[i]));
    }
}

// Effacement de l'image en noir en debut d'image, prevu par le jeu mais desactive (D_800521F9 = 0). A 3 ou 4 joueurs,
// rien n'est dessine hors des vues : sans lui, les bordures (et, en ecran large, les cotes) gardent l'image precedente,
// par exemple le texte de Track Select. Active dans ce cas, aussi en 4:3 ; le scissor est corrige avant (depth_clear).
extern "C" int tgo_wide_frame_clear(const uint8_t* rdram, int flag) {
    return split4_race(rdram) ? 1 : flag;
}

// Marges du fond uni des pistes sans ciel (pluie, brouillard).
extern "C" void tgo_wide_background(const uint8_t* rdram, uint64_t* margin_x, uint64_t* margin_y) {
    if (wide_race_view(rdram)) {
        *margin_x = 0;
        *margin_y = 0;
    }
}

// Effacement de la profondeur : sans marges. Le scissor ecrit juste avant (0x38 octets avant la prochaine
// commande) vaut toujours 640x480 ; plus large que l'image, il empeche RT64 d'effacer les cotes.
extern "C" void tgo_wide_depth_clear(uint8_t* rdram, uint32_t commands, uint64_t* margin_x, uint64_t* margin_y) {
    const bool split4 = enabled() && split4_race(rdram); // 3-4 joueurs : scissor seul, pour l'effacement de l'image
    if (!wide_race_view(rdram) && !split4) {
        return;
    }
    if (!split4) {
        *margin_x = 0;
        *margin_y = 0;
    }
    const uint32_t scissor = commands - 0x30;
    if (read_u32(rdram, scissor) == 0xED000000u) {
        write_u32(rdram, scissor + 4, read_u32(rdram, kScreenWidth) << 14 | read_u32(rdram, kScreenHeight) << 2);
    }
}

// Les 4 rectangles de bordure (12 commandes) viennent d'etre ecrits : remplaces par des commandes vides.
extern "C" void tgo_wide_borders(uint8_t* rdram, uint32_t commands) {
    if (wide_race_view(rdram)) {
        std::memset(rdram + (commands - 0x80000000u), 0, 0x58); // le dernier mot, sans effet seul, est ecrit apres le hook
    }
}

// Demi-angle horizontal (degres) utilise pour eliminer les objets et la piste hors champ. Le jeu prend 4/3 du
// demi-angle vertical ; sa marge par rapport a l'angle reel est conservee.
extern "C" float tgo_wide_cull_angle(float half_fov_y, float original) {
    if (!enabled()) {
        return original;
    }
    const float tangent = std::tan(half_fov_y / kDegrees);
    const float margin = std::max(original - std::atan(tangent * kOriginalAspect) * kDegrees, 1.0f);
    const float wide = std::atan(tangent * kOriginalAspect * widening()) * kDegrees + margin;
    return std::clamp(wide, original, std::max(original, 85.0f));
}

// Projection d'un objet de l'interface (dessine a plat devant la camera). Les compteurs de course (drapeau 0x4000,
// absent des menus et de la pause) sont decales vers le bord de l'ecran le plus proche ; RT64 elargit deja la
// projection, il suffit d'ajouter un decalage proportionnel a w. La matrice decalee vient de la reserve du jeu.
extern "C" void tgo_wide_hud_projection(uint8_t* rdram, uint32_t object, uint64_t* projection) {
    if (!wide_race_view(rdram) || (read_u32(rdram, object + 0x20) & 0x4000) == 0) {
        return;
    }
    const float x = read_f32(rdram, object);
    const float z = read_f32(rdram, object + 8);
    const float edge = -z * std::tan(35.0f / kDegrees) * kOriginalAspect; // bord de l'image 4:3 a cette distance
    const uint32_t index = read_u32(rdram, kMatrixCount);
    if (edge <= 0.0f || std::abs(x) < edge * 0.35f || index >= kMatrixLimit) {
        return;
    }
    const uint32_t source = static_cast<uint32_t>(*projection);
    const uint32_t copy = kMatrixPool + read_u32(rdram, kFrameBuffer) * 0x6000 + index * 0x40;
    write_u32(rdram, kMatrixCount, index + 1);
    std::memcpy(rdram + (copy - 0x80000000u), rdram + (source - 0x80000000u), 0x40);

    // Element [2][0], en virgule fixe 16.16 : partie entiere dans le mot 4, fraction dans le mot 12.
    const float shift = std::copysign(widening() - 1.0f, x);
    const uint32_t integer = read_u32(rdram, copy + 0x10);
    const uint32_t fraction = read_u32(rdram, copy + 0x30);
    const uint32_t value = ((integer & 0xFFFF0000u) | (fraction >> 16)) - static_cast<uint32_t>(static_cast<int32_t>(shift * 65536.0f));
    write_u32(rdram, copy + 0x10, (value & 0xFFFF0000u) | (integer & 0xFFFFu));
    write_u32(rdram, copy + 0x30, (value << 16) | (fraction & 0xFFFFu));
    *projection = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(copy)));
}

// Particules (etincelles, fumee, pluie, neige) : rectangles textures places a l'ecran par le jeu, en 12 bits non
// signes. Avant celles de chaque vue, les commandes etendues de RT64 sont activees : coordonnees signees, et scissor
// etendu a toute la largeur.
extern "C" void tgo_wide_particles_begin(uint8_t* rdram) {
    if (!wide_race_view(rdram)) {
        return;
    }
    const uint32_t commands = read_u32(rdram, kCommandPointer);
    write_u32(rdram, commands, 0xE0525464u);     // gEXEnable, code 0x64
    write_u32(rdram, commands + 4, 0x10000064u);
    write_u32(rdram, commands + 8, 0x64000034u); // gEXSetScissorAspect(STRETCH)
    write_u32(rdram, commands + 12, 1u);
    write_u32(rdram, kCommandPointer, commands + 16);
}

// Limite laterale |x/z| au-dela de laquelle une particule est ignoree.
extern "C" float tgo_wide_particle_limit(const uint8_t* rdram, float original) {
    return wide_race_view(rdram) ? original * widening() : original;
}

// Rectangle deja ecrit (3 commandes) : remplace par un rectangle etendu de meme taille. La position a l'ecran est
// dans la pile de la fonction ; half_x et half_y : demi-tailles en quarts de pixel. Puis images intermediaires
// (src/frame_interpolation.cpp) : last_command est le registre a0 du jeu, qu'elles peuvent deplacer.
static void wide_particle_rect(uint8_t* rdram, uint32_t stack, uint32_t last_command, float half_x, float half_y);

extern "C" void tgo_wide_particle_rect(uint8_t* rdram, uint32_t stack, uint64_t* last_command_register, float half_x, float half_y) {
    wide_particle_rect(rdram, stack, static_cast<uint32_t>(*last_command_register), half_x, half_y);
    tgo::frame_interpolation::particle_rect(rdram, last_command_register);
}

static void wide_particle_rect(uint8_t* rdram, uint32_t stack, uint32_t last_command, float half_x, float half_y) {
    if (!wide_race_view(rdram)) {
        return;
    }
    const float x = read_f32(rdram, stack + 0x10) * 4.0f;
    const float y = read_f32(rdram, stack + 0x14) * 4.0f;
    const auto pack = [](float a, float b) {
        return static_cast<uint32_t>(static_cast<int32_t>(a)) << 16 | (static_cast<uint32_t>(static_cast<int32_t>(b)) & 0xFFFFu);
    };
    const uint32_t commands = last_command - 0x10;
    write_u32(rdram, commands, 0x64000002u); // gEXTextureRectangle
    write_u32(rdram, commands + 0x04, 0x04004000u);
    write_u32(rdram, commands + 0x08, pack(x - half_x, y - half_y));
    write_u32(rdram, commands + 0x0C, pack(x + half_x, y + half_y));
    write_u32(rdram, commands + 0x10, 0);
}

// Adversaires : le jeu les traite autrement quand aucune vue ne les voit. Ce test garde l'angle de vue d'origine
// pour ne pas changer leur comportement ; les normales elargies sont remises juste apres.
extern "C" void tgo_wide_ai_planes(uint8_t* rdram, uint32_t view, int restore) {
    static thread_local float saved[6];
    if (!enabled()) {
        return;
    }
    const uint32_t planes = kWorldPlanes + view * 0x3C;
    uint8_t* memory = rdram + (planes - 0x80000000u);
    if (restore) {
        std::memcpy(memory, saved, sizeof(saved));
        return;
    }
    std::memcpy(saved, memory, sizeof(saved));
    const float half = read_f32(rdram, kFov + view * 0x24) * 0.5f * kOriginalAspect / kDegrees;
    const float axis[3] = { read_f32(rdram, planes + 0x30), read_f32(rdram, planes + 0x34), read_f32(rdram, planes + 0x38) };
    for (int side = 0; side < 2; side++) {
        const float* n = saved + side * 3;
        const float sine = -(n[0] * axis[0] + n[1] * axis[1] + n[2] * axis[2]);
        const float cosine = std::sqrt(std::max(1.0f - sine * sine, 1e-6f));
        float narrow[3];
        for (int i = 0; i < 3; i++) {
            narrow[i] = std::cos(half) / cosine * (n[i] + sine * axis[i]) - std::sin(half) * axis[i];
        }
        std::memcpy(memory + side * 12, narrow, sizeof(narrow));
    }
}
