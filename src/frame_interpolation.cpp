// Images intermediaires de RT64 : quand la camera saute d'un endroit a un autre, l'image calculee entre les deux
// melangerait les deux points de vue. L'interpolation est alors suspendue pour cette seule image.
// Chaque matrice recoit aussi un identifiant : sans lui, RT64 devine quels elements se correspondent d'une image a
// l'autre, et se trompe parfois (vue principale et retroviseur, image qui suit un saut de camera).
// Les particules (rectangles places a l'ecran par le jeu, lignes des etincelles) n'ont pas de matrice propre : leur
// position de l'image precedente est donnee a RT64. Cf. notes/60fps-eu.md et notes/particles-interpolation.md.
#include "frame_interpolation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

// Particules. Identite d'une image a l'autre : noeud du pool (fumee, poussiere, gerbes, etincelles), rang dans la boucle
// de la neige (graine fixe a chaque image), objet et numero du feu pour les halos.
// Pools des particules : noeuds de 0x24 octets (position 0x0, duree de vie 0x20). En course, tableau fixe (func_8003E5F8) ;
// ailleurs, zone donnee a func_8003E58C.
constexpr uint32_t kRacePool = 0x800F9110;
constexpr uint32_t kRacePoolEnd = 0x800FC92C;
constexpr uint32_t kParticleLife = 0x20;         // float croissant ; plus petit qu'avant : noeud reutilise
constexpr uint32_t kHalos = 0x800EB110;          // halos des feux de la vue : 64 x 0x18 octets, position en tete
constexpr uint32_t kHaloCount = 0x8005B5EC;
constexpr uint32_t kMaxHalos = 0x40;
constexpr uint32_t kHaloSize = 0x18;
constexpr uint32_t kDisplayLists = 0x80103300;   // 2 x 40 000 octets
constexpr uint32_t kDisplayListSize = 40000;
constexpr uint32_t kDisplayListIndex = 0x8006B344;
constexpr uint32_t kDisplayListReserve = 0x1000; // marge laissee au reste de l'image
constexpr uint32_t kLineVertices = 0x800CFF90;   // lignes : 2 x 400 sommets de 16 octets
constexpr uint32_t kLineVertexCount = 800;
constexpr uint32_t kLineVelocities = 0x80C00000; // 3 floats par sommet, au-dela des 8 Mo du jeu (RDRAM de 512 Mo)
constexpr int32_t kMaxRectMove = 128 * 4;        // quarts de pixel : au-dela, mauvaise correspondance probable

enum class ParticleKind : uint64_t { Pool = 1, Snow, Halo, Line };

struct Particle {
    uint32_t frame = 0;
    float life = 0.0f;
    std::array<float, 3> position{};
    std::array<int32_t, 6> coords{}; // rectangle (ulx, uly, lrx, lry) ou ligne (deux sommets)
};

struct CurrentParticle {
    bool valid = false;
    uint64_t key = 0;
    float life = 0.0f;
    std::array<float, 3> position{};
};

bool g_enabled = false;
uint32_t g_vi_rate = 60;
uint32_t g_frame = 0;
uint32_t g_view = 0;
uint32_t g_glyph_object = 0;
uint32_t g_glyph_rank = 0;
std::unordered_map<uint32_t, Object> g_objects;
std::array<bool, kMaxViews> g_cut{};
uint32_t g_pool = 0;
uint32_t g_pool_end = 0;

bool in_pool(uint32_t address) {
    return (address >= kRacePool && address < kRacePoolEnd) || (address >= g_pool && address < g_pool_end);
}
uint32_t g_pass = 0;          // appels du dessin des particules dans la vue
uint32_t g_snow_position = 0; // position (pile) passee pour chaque flocon
uint32_t g_snow_rank = 0;
std::array<uint32_t, kMaxHalos> g_halo_sources{};
CurrentParticle g_particle;
std::unordered_map<uint64_t, Particle> g_rects;
std::unordered_map<uint64_t, Particle> g_lines;

// Diagnostic (TGO_PARTICLE_LOG=1) : toutes les 125 images du jeu, nombre de rectangles et de lignes, et combien ont
// recu leur position precedente, par sorte de particule.
struct ParticleStats {
    std::array<uint32_t, 5> rects{};
    std::array<uint32_t, 5> moved{};
    uint32_t lines = 0;
    uint32_t sparks = 0;
    uint32_t sparks_moved = 0;
    uint32_t other = 0;
    uint32_t weather = 0;
    uint32_t rain = 0;     // lignes de pluie recevant une vitesse
    int64_t rain_dy = 0;   // somme de (y fin - y debut) des gouttes (controle du sens)
    std::array<uint32_t, 4> refused{}; // pas a l'image precedente, duree de vie, saut, rectangle trop deplace
};
ParticleStats g_stats;

// Variable d'environnement : -1 absente, sinon son premier caractere vaut '0' (0) ou non (1).
int env_flag(const char* name) {
#if defined(_WIN32)
    char* v = nullptr;
    size_t size = 0;
    const int flag = (_dupenv_s(&v, &size, name) == 0 && v != nullptr) ? (*v != '0' ? 1 : 0) : -1;
    std::free(v);
    return flag;
#else
    const char* v = std::getenv(name);
    return v == nullptr ? -1 : (*v != '0' ? 1 : 0);
#endif
}
const bool g_log = env_flag("TGO_PARTICLE_LOG") == 1;
const bool g_particles = env_flag("TGO_PARTICLE_INTERP") != 0; // essais : 0 coupe les particules seules

void log_stats() {
    if (!g_log || g_frame % 125 != 0) {
        return;
    }
    const ParticleStats& t = g_stats;
    std::fprintf(stderr, "[particules] rect fumee %u/%u neige %u/%u halos %u/%u ; lignes %u, etincelles %u/%u ; sans identite %u ; refus nouv. %u vie %u saut %u ecran %u ; meteo %u\n",
        t.moved[1], t.rects[1], t.moved[2], t.rects[2], t.moved[3], t.rects[3], t.lines, t.sparks_moved, t.sparks,
        t.other, t.refused[0], t.refused[1], t.refused[2], t.refused[3], t.weather);
    if (t.rain > 0) {
        std::fprintf(stderr, "[particules] pluie : %u gouttes, dy moyen fin-debut %.1f\n", t.rain, double(t.rain_dy) / t.rain);
    }
    g_stats = {};
}

template <typename T>
T read(const uint8_t* rdram, uint32_t address) {
    T value;
    std::memcpy(&value, rdram + (address - 0x80000000u), sizeof(T));
    return value;
}

void write_u32(uint8_t* rdram, uint32_t address, uint32_t value) {
    std::memcpy(rdram + (address - 0x80000000u), &value, sizeof(value));
}

void write_f32(uint8_t* rdram, uint32_t address, float value) {
    std::memcpy(rdram + (address - 0x80000000u), &value, sizeof(value));
}

int16_t read_s16(const uint8_t* rdram, uint32_t address) {
    return read<int16_t>(rdram, address ^ 2);
}

std::array<float, 3> read_position(const uint8_t* rdram, uint32_t address) {
    return { read<float>(rdram, address), read<float>(rdram, address + 4), read<float>(rdram, address + 8) };
}

float distance(const std::array<float, 3>& a, const std::array<float, 3>& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

uint64_t particle_key(ParticleKind kind, uint32_t id) {
    return uint64_t(kind) << 48 | uint64_t(g_view) << 44 | uint64_t(g_pass & 0xFFF) << 32 | id;
}

// Meme particule qu'a l'image precedente du jeu, dans la meme vue, sans saut ?
bool continuous(const Particle& before, float life, const std::array<float, 3>& position) {
    return before.frame + 1 == g_frame && !g_cut[g_view] && life >= before.life
        && distance(position, before.position) <= kMaxMove;
}

void forget_old(std::unordered_map<uint64_t, Particle>& particles) {
    if (particles.size() > kMaxObjects) {
        std::erase_if(particles, [](const auto& entry) { return entry.second.frame + 1 < g_frame; });
    }
}

// Place pour n octets de plus dans la display list en cours ?
bool display_list_room(const uint8_t* rdram, uint32_t bytes) {
    const uint32_t index = read<uint32_t>(rdram, kDisplayListIndex);
    const uint32_t commands = read<uint32_t>(rdram, kCommandPointer);
    return index < 2 && commands + bytes + kDisplayListReserve <= kDisplayLists + (index + 1) * kDisplayListSize;
}

// gEXSetVertexSegment : vitesse des sommets des lignes lue dans kLineVelocities.
void write_line_velocities(uint8_t* rdram, bool enabled) {
    const uint32_t commands = read<uint32_t>(rdram, kCommandPointer);
    write_u32(rdram, commands, 0x64000031u);
    write_u32(rdram, commands + 4, (enabled ? 1u : 0u) | 1u << 1); // G_EX_VERTEX_VELOCITY
    write_u32(rdram, commands + 8, enabled ? kLineVelocities : 0);
    write_u32(rdram, commands + 12, enabled ? kLineVertices : 0);
    write_u32(rdram, kCommandPointer, commands + 16);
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

// Rectangle de particule ecrit (3 commandes, la derniere sans son second mot) : sa position a l'image precedente est
// inseree devant (gEXSetRectPrevious du fork RT64), et le registre du jeu qui pointe sur la derniere commande suit.
void particle_rect(uint8_t* rdram, uint64_t* last_command) {
    if (!g_enabled || !g_particles || !g_particle.valid) {
        return;
    }
    g_particle.valid = false;
    const uint32_t commands = static_cast<uint32_t>(*last_command) - 0x10;
    const uint32_t w0 = read<uint32_t>(rdram, commands);
    const uint32_t w1 = read<uint32_t>(rdram, commands + 4);
    std::array<int32_t, 6> rect{};
    if ((w0 >> 24) == 0xE4) { // G_TEXRECT : 10.2 non signes
        rect = { int32_t(w1 >> 12 & 0xFFF), int32_t(w1 & 0xFFF), int32_t(w0 >> 12 & 0xFFF), int32_t(w0 & 0xFFF), 0, 0 };
    }
    else if (w0 == 0x64000002u) { // gEXTextureRectangle (ecran large) : 16 bits signes
        const uint32_t ul = read<uint32_t>(rdram, commands + 8);
        const uint32_t lr = read<uint32_t>(rdram, commands + 12);
        rect = { int16_t(ul >> 16), int16_t(ul & 0xFFFF), int16_t(lr >> 16), int16_t(lr & 0xFFFF), 0, 0 };
    }
    else {
        return;
    }

    const uint32_t kind = uint32_t(g_particle.key >> 48);
    g_stats.rects[kind]++;
    Particle& known = g_rects[g_particle.key];
    const bool same = continuous(known, g_particle.life, g_particle.position);
    const std::array<int32_t, 6> before = known.coords;
    const uint32_t before_frame = known.frame;
    const float before_life = known.life;
    known = Particle{ g_frame, g_particle.life, g_particle.position, rect };
    if (!same) {
        g_stats.refused[before_frame + 1 != g_frame ? 0 : (g_particle.life < before_life ? 1 : 2)]++;
        return;
    }
    if (before == rect) {
        return;
    }
    for (int i = 0; i < 4; i++) {
        if (std::abs(rect[i] - before[i]) > kMaxRectMove) {
            g_stats.refused[3]++;
            return;
        }
    }
    if (!display_list_room(rdram, 16)) {
        return;
    }
    for (int i = 4; i >= 0; i--) { // le sixieme mot est ecrit par le jeu apres le hook
        write_u32(rdram, commands + 16 + i * 4, read<uint32_t>(rdram, commands + i * 4));
    }
    const auto pack = [](int32_t a, int32_t b) { return uint32_t(uint16_t(a)) << 16 | uint16_t(b); };
    write_u32(rdram, commands, 0x64000035u); // gEXSetRectPrevious
    write_u32(rdram, commands + 4, 0);
    write_u32(rdram, commands + 8, pack(before[0], before[1]));
    write_u32(rdram, commands + 12, pack(before[2], before[3]));
    *last_command = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(commands + 0x20)));
    write_u32(rdram, kCommandPointer, read<uint32_t>(rdram, kCommandPointer) + 16);
    g_stats.moved[kind]++;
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
    g_pass = 0;
    if (view == 0) {
        g_frame++;
        if (g_objects.size() > kMaxObjects) {
            std::erase_if(g_objects, [](const auto& entry) { return entry.second.frame + 1 < g_frame; });
        }
        forget_old(g_rects);
        forget_old(g_lines);
        log_stats();
    }
    const Camera camera = read_camera(rdram, view);
    const bool cut = jumped(camera, previous[view]);
    previous[view] = camera;
    g_cut[view] = cut;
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

// Avant chaque matrice de la piste ou des lignes (kind : 1 piste, 2 lignes). Les lignes lisent aussi la vitesse de
// leurs sommets (tgo_interpolation_line), jusqu'a tgo_interpolation_lines_end.
extern "C" void tgo_interpolation_view_matrix(uint8_t* rdram, uint32_t kind) {
    if (g_enabled) {
        write_matrix_group(rdram, matrix_id(MatrixKind(kind)), false);
        if (MatrixKind(kind) == MatrixKind::Lines && g_particles) {
            write_line_velocities(rdram, true);
        }
    }
}

// Fin des lignes (les dernieres viennent d'etre envoyees) : les sommets suivants n'ont plus de vitesse.
extern "C" void tgo_interpolation_lines_end(uint8_t* rdram) {
    if (g_enabled && g_particles) {
        write_line_velocities(rdram, false);
    }
}

// Ligne ecrite (vertex : second sommet ; start : position passee par le jeu). Une etincelle part de la position de sa
// particule : deplacement depuis l'image precedente. La pluie, tiree au hasard a chaque image, n'a pas d'identite.
extern "C" void tgo_interpolation_line(uint8_t* rdram, uint32_t vertex, uint32_t start) {
    if (!g_enabled || !g_particles || vertex < kLineVertices + 16) {
        return;
    }
    const uint32_t index = (vertex - kLineVertices) / 16;
    if (index >= kLineVertexCount) {
        return;
    }
    std::array<int32_t, 6> line{};
    for (int i = 0; i < 3; i++) {
        line[i] = read_s16(rdram, vertex - 16 + i * 2);
        line[3 + i] = read_s16(rdram, vertex + i * 2);
    }
    std::array<float, 6> velocity{};
    g_stats.lines++;
    if (in_pool(start)) {
        const float life = read<float>(rdram, start + kParticleLife);
        const std::array<float, 3> position = read_position(rdram, start);
        Particle& known = g_lines[particle_key(ParticleKind::Line, start)];
        g_stats.sparks++;
        if (continuous(known, life, position)) {
            for (int i = 0; i < 6; i++) {
                velocity[i] = float(line[i] - known.coords[i]);
            }
            g_stats.sparks_moved++;
        }
        known = Particle{ g_frame, life, position, line };
    }
    else if (read<uint32_t>(rdram, 0x8005B5E4) == 2) {
        // Pluie : la goutte va de sa tete a sa queue (trainee de 3 pas, func_8003EF38) ; elle avance d'un tiers de
        // la trainee par image du jeu. Les gouttes n'ont pas d'identite (nouveau tirage a chaque image) : on les
        // fait glisser vers leur place pendant les images intermediaires, vers le bas du monde (y vers le haut).
        std::array<float, 3> step{};
        for (int i = 0; i < 3; i++) {
            step[i] = float(line[3 + i] - line[i]) / 3.0f; // debut -> fin
        }
        g_stats.rain++;
        g_stats.rain_dy += line[4] - line[1];
        if (step[1] > 0.0f) {
            for (float& s : step) {
                s = -s; // la tete est du cote bas : le deplacement va de la queue vers la tete
            }
        }
        for (int i = 0; i < 3; i++) {
            velocity[i] = step[i];
            velocity[3 + i] = step[i];
        }
    }
    const uint32_t out = kLineVelocities + (index - 1) * 12;
    for (int i = 0; i < 6; i++) {
        write_f32(rdram, out + i * 4, velocity[i]);
    }
}

// Creation du pool des particules (a0 : debut, aligne sur 8 par le jeu ; a1 : taille).
extern "C" void tgo_interpolation_particle_pool(uint8_t*, uint32_t start, uint32_t size) {
    g_pool = (start + 7) & ~7u;
    g_pool_end = start + size;
}

// Debut du dessin des particules d'une vue.
extern "C" void tgo_interpolation_particles_pass(uint8_t* rdram) {
    g_stats.weather = read<uint32_t>(rdram, 0x8005B5E4);
    g_pass++;
    g_snow_position = 0;
}

// Debut de la neige (sp a l'entree) : chaque flocon passe la meme position en pile, a sp - 0x68 + 0x18.
extern "C" void tgo_interpolation_snow(uint8_t*, uint32_t stack) {
    g_snow_position = stack - 0x50;
    g_snow_rank = 0;
}

// Halo d'un feu enregistre pour la vue (objet, numero du feu) : origine de la case suivante de la table.
extern "C" void tgo_interpolation_halo_source(uint8_t* rdram, uint32_t object, uint32_t light) {
    const uint32_t slot = read<uint32_t>(rdram, kHaloCount);
    if (g_enabled && slot < kMaxHalos) {
        g_halo_sources[slot] = matrix_id(MatrixKind::Object, object, light, 0x48414C4Fu);
    }
}

// Entree du dessin d'une particule (position : a0). Le rectangle eventuel suit (tgo::frame_interpolation::particle_rect).
extern "C" void tgo_interpolation_particle(uint8_t* rdram, uint32_t position) {
    g_particle.valid = false;
    if (!g_enabled) {
        return;
    }
    uint64_t key;
    float life = 0.0f;
    if (in_pool(position)) {
        key = particle_key(ParticleKind::Pool, position);
        life = read<float>(rdram, position + kParticleLife);
    }
    else if (position >= kHalos && position < kHalos + kMaxHalos * kHaloSize && (position - kHalos) % kHaloSize == 0) {
        key = particle_key(ParticleKind::Halo, g_halo_sources[(position - kHalos) / kHaloSize]);
    }
    else if (position != 0 && position == g_snow_position) {
        key = particle_key(ParticleKind::Snow, g_snow_rank++);
    }
    else {
        g_stats.other++;
        return;
    }
    g_particle = CurrentParticle{ true, key, life, read_position(rdram, position) };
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
