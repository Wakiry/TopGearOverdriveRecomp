// Images intermediaires de RT64 : quand la camera saute d'un endroit a un autre, l'image calculee entre les deux
// melangerait les deux points de vue. L'interpolation est alors suspendue pour cette seule image.
// Chaque matrice recoit aussi un identifiant : sans lui, RT64 devine quels elements se correspondent d'une image a
// l'autre, et se trompe parfois (vue principale et retroviseur, image qui suit un saut de camera).
// Cf. notes/60fps-eu.md.
#include "frame_interpolation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace {

constexpr uint32_t kCommandPointer = 0x8011DCCC; // prochaine commande de la display list
constexpr uint32_t kCameras = 0x801004D8;        // une camera par vue
constexpr uint32_t kCameraSize = 0x90;
constexpr uint32_t kScene = 0x80118524;
constexpr uint32_t kVisPerFrame = 0x800521F4;    // float : 1 dans les menus, 2 en course
constexpr uint32_t kMaxViews = 4;
constexpr uint16_t kRearView = 0x200;
constexpr uint8_t kTracksideCamera = 4;

constexpr uint16_t kNoInterpolation = 0;    // cadence d'origine inconnue : RT64 affiche l'image telle quelle

// Seuils larges : une suspension de trop ne coute qu'une image a la cadence d'origine.
constexpr float kMaxMove = 400.0f;

struct Camera {
    std::array<float, 3> position;
    std::array<float, 3> rotation;
    uint32_t scene;
    uint32_t vehicle;     // vehicule suivi
    uint32_t trackside;   // etat des cameras de bord de piste
    uint8_t type;
    bool rear;
};

// Une matrice de vue est identique pour toute la vue ; un objet a la sienne.
enum class MatrixKind : uint32_t { Track = 1, Lines, Segment, Object, Glyph };

struct Object {
    std::array<float, 3> position;
    uint32_t frame;        // derniere image ou l'objet a ete dessine
    uint32_t generation;   // change quand l'objet reapparait, saute ou que son adresse est reutilisee
};

constexpr uint32_t kMaxObjects = 4096; // au-dela, les objets disparus sont oublies

bool g_enabled = false;
uint32_t g_vi_rate = 60;
uint32_t g_frame = 0;
uint32_t g_view = 0;
uint32_t g_glyph_object = 0;
uint32_t g_glyph_rank = 0;
std::unordered_map<uint32_t, Object> g_objects;

template <typename T>
T read(const uint8_t* rdram, uint32_t address) {
    T value;
    std::memcpy(&value, rdram + (address - 0x80000000u), sizeof(T));
    return value;
}

void write_u32(uint8_t* rdram, uint32_t address, uint32_t value) {
    std::memcpy(rdram + (address - 0x80000000u), &value, sizeof(value));
}

Camera read_camera(const uint8_t* rdram, uint32_t view) {
    const uint32_t a = kCameras + view * kCameraSize;
    Camera camera{};
    for (uint32_t i = 0; i < 3; i++) {
        camera.position[i] = read<float>(rdram, a + i * 4);
        camera.rotation[i] = read<float>(rdram, a + 0x0C + i * 4);
    }
    camera.scene = read<uint32_t>(rdram, kScene);
    camera.vehicle = read<uint32_t>(rdram, a + 0x6C);
    camera.type = rdram[(a + 0x49 - 0x80000000u) ^ 3];
    camera.trackside = camera.type == kTracksideCamera ? read<uint32_t>(rdram, a + 0x50) : 0;
    camera.rear = (read<uint16_t>(rdram, (a + 0x4A) ^ 2) & kRearView) != 0;
    return camera;
}

bool jumped(const Camera& now, const Camera& before) {
    if (now.scene != before.scene || now.vehicle != before.vehicle || now.type != before.type
        || now.trackside != before.trackside || now.rear != before.rear) {
        return true;
    }
    return std::hypot(now.position[0] - before.position[0], now.position[1] - before.position[1],
        now.position[2] - before.position[2]) > kMaxMove;
}

// Images du jeu par seconde. La detection de RT64 suppose 60 VI/s et coupe l'interpolation pendant plusieurs images des
// qu'une image arrive un VI trop tot ou trop tard.
uint32_t game_rate(const uint8_t* rdram) {
    const float vis = read<float>(rdram, kVisPerFrame);
    return vis >= 1.0f && vis <= 10.0f ? static_cast<uint32_t>(std::lround(static_cast<float>(g_vi_rate) / vis)) : g_vi_rate;
}

// Identifiant stable d'une image a l'autre (melange FNV-1a). 0 et 0xFFFFFFFF sont reserves par RT64.
uint32_t matrix_id(MatrixKind kind, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0) {
    uint32_t hash = 0x811C9DC5u;
    for (const uint32_t value : {uint32_t(kind), g_view, a, b, c}) {
        for (uint32_t shift = 0; shift < 32; shift += 8) {
            hash = (hash ^ ((value >> shift) & 0xFF)) * 0x01000193u;
        }
    }
    return hash == 0 || hash == 0xFFFFFFFFu ? 1 : hash;
}

// gEXMatrixGroup sans empilement, pour la prochaine matrice. La position est toujours interpolee : le mode automatique
// de RT64 l'abandonne quand elle change de sens, ce qui arrive des que la camera tourne.
// decompose = false : interpolation simple, obligatoire pour la piste, dont les points sont loin de l'origine.
void write_matrix_group(uint8_t* rdram, uint32_t id, bool decompose) {
    const uint32_t commands = read<uint32_t>(rdram, kCommandPointer);
    write_u32(rdram, commands, 0x6400000Cu);
    write_u32(rdram, commands + 4, id);
    write_u32(rdram, commands + 8, (decompose ? 1u << 2 : 0u)
        | 1u << 3 | 1u << 5 | 1u << 7 | 1u << 9 // position, rotation, echelle, cisaillement : interpoles
        | 2u << 15 | 2u << 24);                 // tuiles et reflets : automatiques ; ordre lineaire
    write_u32(rdram, commands + 12, 0);
    write_u32(rdram, kCommandPointer, commands + 16);
}

uint32_t object_generation(const uint8_t* rdram, uint32_t object) {
    std::array<float, 3> position;
    for (uint32_t i = 0; i < 3; i++) {
        position[i] = read<float>(rdram, object + i * 4);
    }
    const auto [it, added] = g_objects.try_emplace(object, Object{position, g_frame, g_frame});
    Object& known = it->second;
    if (known.frame != g_frame) {
        const bool moved = std::hypot(position[0] - known.position[0], position[1] - known.position[1],
            position[2] - known.position[2]) > kMaxMove;
        if (moved || known.frame + 1 != g_frame) {
            known.generation = g_frame;
        }
        known.position = position;
        known.frame = g_frame;
    }
    return known.generation;
}

} // namespace

namespace tgo::frame_interpolation {

void configure(bool enabled, uint32_t vi_rate_hz) {
    g_enabled = enabled;
    g_vi_rate = vi_rate_hz;
}

} // namespace tgo::frame_interpolation

// Avant le dessin de chaque vue. Ajoute gEXEnable et gEXSetRefreshRate a la display list.
extern "C" void tgo_interpolation_view(uint8_t* rdram, uint32_t view) {
    static std::array<Camera, kMaxViews> previous{};
    if (!g_enabled || view >= kMaxViews) {
        return;
    }
    g_view = view;
    g_glyph_object = 0;
    if (view == 0) {
        g_frame++;
        if (g_objects.size() > kMaxObjects) {
            std::erase_if(g_objects, [](const auto& entry) { return entry.second.frame + 1 < g_frame; });
        }
    }
    const Camera camera = read_camera(rdram, view);
    const bool cut = jumped(camera, previous[view]);
    previous[view] = camera;
    if (view != 0 && !cut) {
        return; // la premiere vue a deja choisi la cadence de l'image
    }
    const uint32_t commands = read<uint32_t>(rdram, kCommandPointer);
    write_u32(rdram, commands, 0xE0525464u); // gEXEnable, code 0x64
    write_u32(rdram, commands + 4, 0x10000064u);
    write_u32(rdram, commands + 8, 0x64000009u); // gEXSetRefreshRate
    write_u32(rdram, commands + 12, cut ? kNoInterpolation : game_rate(rdram));
    write_u32(rdram, kCommandPointer, commands + 16);
}

// Avant chaque matrice de la piste ou des lignes (kind : 1 piste, 2 lignes).
extern "C" void tgo_interpolation_view_matrix(uint8_t* rdram, uint32_t kind) {
    if (g_enabled) {
        write_matrix_group(rdram, matrix_id(MatrixKind(kind)), false);
    }
}

// Avant la matrice d'un troncon de piste mobile.
extern "C" void tgo_interpolation_segment(uint8_t* rdram, uint32_t segment) {
    if (g_enabled) {
        write_matrix_group(rdram, matrix_id(MatrixKind::Segment, segment), false);
    }
}

// Avant la matrice d'un objet (voiture, roue, decor, element du compteur).
extern "C" void tgo_interpolation_object(uint8_t* rdram, uint32_t object) {
    if (g_enabled) {
        write_matrix_group(rdram, matrix_id(MatrixKind::Object, object, object_generation(rdram, object)), true);
    }
}

// Avant la matrice de chaque caractere d'un texte.
extern "C" void tgo_interpolation_glyph(uint8_t* rdram, uint32_t object) {
    if (!g_enabled) {
        return;
    }
    g_glyph_rank = object == g_glyph_object ? g_glyph_rank + 1 : 0;
    g_glyph_object = object;
    write_matrix_group(rdram, matrix_id(MatrixKind::Glyph, object, object_generation(rdram, object), g_glyph_rank), true);
}
