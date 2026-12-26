#include "platform_sdl.hpp"
#include "latency_probe.hpp"
#include "game_addresses.hpp"
#if defined(TGO_HAS_RT64)
#include "game_menu.hpp"
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <mutex>
#include <vector>

#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_syswm.h>

namespace tgo::platform {

namespace {

WindowOptions g_window_options{};
SDL_Window* g_window = nullptr;
void (*g_start_hook)() = nullptr;
uint32_t g_start_min_vis = 2;
bool g_start_done = false;
std::atomic<uint32_t> g_vi_count{0};
uint32_t g_auto_quit_ms = 0;
std::chrono::steady_clock::time_point g_start_time{};
bool g_quit_requested = false;

// --- Sonde de cadence (--timing-log) ------------------------------------------
// Une ligne par seconde reelle, ecrite depuis le thread VI : VI, display lists,
// echantillons audio et compteurs de temps du jeu lus en RDRAM (unite 1/30 s).
std::atomic<uint8_t*> g_probe_rdram{nullptr};
bool g_probe_enabled = false;
std::atomic<uint64_t> g_dl_count{0};
std::atomic<uint32_t> g_presented{0};        // images affichees depuis la ligne precedente
std::atomic<int64_t> g_present_gap_us{0};    // plus long ecart entre deux images affichees, idem
// Lignes L3DEX2 : cumuls (recues / dessinees) et maximum de lignes dessinees par display list
// (une display list par image), remis a zero a chaque ligne de journal.
std::atomic<uint64_t> g_l3d_emitted{0};
std::atomic<uint64_t> g_l3d_drawn{0};
std::atomic<uint32_t> g_l3d_drawn_cur_dl{0};
std::atomic<uint32_t> g_l3d_drawn_max_dl{0};
std::chrono::steady_clock::time_point g_probe_t0{};
std::chrono::steady_clock::time_point g_probe_next{};

// --- Entrees -----------------------------------------------------------------
// Boutons N64 (masques de OSContPad.button).
enum : uint16_t {
    N64_A = 0x8000, N64_B = 0x4000, N64_Z = 0x2000, N64_START = 0x1000,
    N64_DU = 0x0800, N64_DD = 0x0400, N64_DL = 0x0200, N64_DR = 0x0100,
    N64_L = 0x0020, N64_R = 0x0010,
    N64_CU = 0x0008, N64_CD = 0x0004, N64_CL = 0x0002, N64_CR = 0x0001,
};

struct PadState {
    uint16_t buttons = 0;
    float x = 0.0f;
    float y = 0.0f;
};

// Jusqu'a 4 joueurs. Chaque manette SDL prend la premiere place libre, dans l'ordre de
// branchement, et la garde jusqu'a son debranchement. Le clavier commande toujours le joueur 1.
constexpr int kMaxPlayers = 4;

// Ecrit par le thread principal (update_gfx), lu par le thread du jeu (osContGetReadData).
std::mutex g_pad_mutex;
PadState g_pads[kMaxPlayers]{};
// Manettes par joueur : modifiees par le thread principal seulement. Le thread du jeu
// (set_rumble) les lit sous g_controller_mutex.
std::mutex g_controller_mutex;
SDL_GameController* g_controllers[kMaxPlayers]{};
int g_keyboard_slot = 0; // --keyboard-player, 0 = joueur 1
bool g_test_pads_active = false; // TGO_TEST_PADS
std::atomic<uint32_t> g_scripted_buttons{0};          // set_scripted_input : boutons du joueur 1
std::atomic<uint64_t> g_scripted_axes{0};             // x et y (float) du joueur 1
std::atomic<bool> g_quit_from_thread{false};          // request_quit

float axis_to_float(Sint16 v) {
    const float f = (v < 0) ? (v / 32768.0f) : (v / 32767.0f);
    return (f > -0.15f && f < 0.15f) ? 0.0f : f; // zone morte
}

bool controller_is_open(SDL_JoystickID id) {
    for (SDL_GameController* c : g_controllers) {
        if (c != nullptr && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == id) {
            return true;
        }
    }
    return false;
}

// Ouvre les manettes branchees qui n'ont pas encore de joueur.
void open_controllers() {
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i) || controller_is_open(SDL_JoystickGetDeviceInstanceID(i))) {
            continue;
        }
        if (g_test_pads_active && !SDL_JoystickIsVirtual(i)) {
            continue; // mode test : vraies manettes ignorees, la manette virtuelle n est le joueur n
        }
        int slot = 0;
        while (slot < kMaxPlayers && g_controllers[slot] != nullptr) {
            slot++;
        }
        if (slot == kMaxPlayers) {
            return;
        }
        SDL_GameController* c = SDL_GameControllerOpen(i);
        if (c == nullptr) {
            continue;
        }
        {
            std::lock_guard lock{ g_controller_mutex };
            g_controllers[slot] = c;
        }
        SDL_GameControllerSetPlayerIndex(c, slot);
        std::printf("[tgo] Manette du joueur %d : %s\n", slot + 1, SDL_GameControllerName(c));
    }
}

void close_controller(SDL_JoystickID id) {
    for (int slot = 0; slot < kMaxPlayers; slot++) {
        SDL_GameController* c = g_controllers[slot];
        if (c != nullptr && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == id) {
            {
                std::lock_guard lock{ g_controller_mutex };
                g_controllers[slot] = nullptr;
            }
            SDL_GameControllerClose(c);
            std::printf("[tgo] Manette du joueur %d debranchee\n", slot + 1);
        }
    }
}

std::mutex g_bindings_mutex;
tgo::input::Bindings g_bindings = tgo::input::default_bindings();
std::atomic<int> g_volume{ 100 };
std::atomic<int> g_fullscreen_request{ -1 }; // -1 : rien ; 0 fenetre ; 1 plein ecran
bool g_menu_was_open = false;
bool g_inputs_latched = false; // apres le menu : entrees ignorees jusqu'au relachement de tout

void add_input(const tgo::input::PadInput& in, PadState& s) {
    s.buttons |= in.buttons;
    s.x = std::clamp(s.x + in.x, -1.0f, 1.0f);
    s.y = std::clamp(s.y + in.y, -1.0f, 1.0f);
}

void sample_inputs() {
    PadState s[kMaxPlayers]{};
    tgo::input::Bindings bindings;
    {
        std::lock_guard lock{ g_bindings_mutex };
        bindings = g_bindings;
    }
    {
        tgo::input::PadInput in;
        tgo::input::read_keyboard(bindings, SDL_GetKeyboardState(nullptr), in);
        add_input(in, s[g_keyboard_slot]);
    }
    for (int slot = 0; slot < kMaxPlayers; slot++) {
        if (g_controllers[slot] != nullptr) {
            tgo::input::PadInput in;
            tgo::input::read_controller(bindings, g_controllers[slot], in);
            add_input(in, s[slot]);
        }
    }
#if defined(TGO_HAS_RT64)
    // Menu en jeu : le jeu ne recoit rien ; a la fermeture, rien tant qu'une touche ou un bouton reste enfonce
    // (le A ou l'Entree qui a ferme le menu ne doit pas arriver au jeu).
    if (tgo::game_menu::is_open()) {
        g_inputs_latched = true;
    }
    if (g_inputs_latched) {
        bool any = false;
        for (const PadState& p : s) any |= p.buttons != 0 || p.x != 0.0f || p.y != 0.0f;
        if (any || tgo::game_menu::is_open()) {
            for (PadState& p : s) p = {};
        }
        else {
            g_inputs_latched = false;
        }
    }
#endif
    if (const uint32_t scripted = g_scripted_buttons.load(); scripted != 0 || g_scripted_axes.load() != 0) {
        const uint64_t axes = g_scripted_axes.load();
        float x, y;
        const uint32_t xb = static_cast<uint32_t>(axes), yb = static_cast<uint32_t>(axes >> 32);
        std::memcpy(&x, &xb, 4);
        std::memcpy(&y, &yb, 4);
        s[0].buttons |= static_cast<uint16_t>(scripted);
        s[0].x = std::clamp(s[0].x + x, -1.0f, 1.0f);
        s[0].y = std::clamp(s[0].y + y, -1.0f, 1.0f);
    }
    if (tgo::latency::g_enabled) {
        static PadState last{};
        if (s[0].buttons != last.buttons || s[0].x != last.x || s[0].y != last.y) {
            last = s[0];
            tgo::latency::event("in", s[0].buttons, static_cast<int64_t>(s[0].x * 100.0f), static_cast<int64_t>(s[0].y * 100.0f));
        }
    }
    std::lock_guard lock{ g_pad_mutex };
    for (int slot = 0; slot < kMaxPlayers; slot++) {
        g_pads[slot] = s[slot];
    }
}

void poll_input() {
    // L'etat est echantillonne par le thread principal a chaque iteration de update_gfx.
}

bool get_input(int controller_num, uint16_t* buttons, float* x, float* y) {
    if (controller_num < 0 || controller_num >= kMaxPlayers) {
        return false;
    }
    std::lock_guard lock{ g_pad_mutex };
    if (g_test_pads_active) {
        // Mode test : chaque changement des boutons lus par le jeu est journalise.
        static uint16_t seen[kMaxPlayers]{};
        if (seen[controller_num] != g_pads[controller_num].buttons) {
            seen[controller_num] = g_pads[controller_num].buttons;
            std::printf("[test-pads] joueur %d lit %04X\n", controller_num + 1, seen[controller_num]);
        }
    }
    *buttons = g_pads[controller_num].buttons;
    *x = g_pads[controller_num].x;
    *y = g_pads[controller_num].y;
    if (tgo::latency::g_enabled && controller_num == 0) {
        tgo::latency::event("rd", *buttons, static_cast<int64_t>(*x * 100.0f), static_cast<int64_t>(*y * 100.0f));
    }
    return true;
}

void set_rumble(int controller_num, bool rumble) {
    if (controller_num < 0 || controller_num >= kMaxPlayers) {
        return;
    }
    std::lock_guard lock{ g_controller_mutex };
    if (g_controllers[controller_num] != nullptr) {
        SDL_GameControllerRumble(g_controllers[controller_num], rumble ? 0xC000 : 0, rumble ? 0xC000 : 0, rumble ? 1000 : 0);
    }
}

// Le jeu n'interroge les ports qu'une fois, au demarrage (osContInit, func_80008654), et ne lit
// ensuite que les ports trouves. Les 4 ports sont donc annonces branches, avec un Rumble Pak :
// une manette branchee apres le lancement fonctionne, et un port sans manette donne un joueur
// immobile.
ultramodern::input::connected_device_info_t get_connected_device_info(int controller_num) {
    if (controller_num >= 0 && controller_num < kMaxPlayers) {
        return { ultramodern::input::Device::Controller, ultramodern::input::Pak::RumblePak };
    }
    return { ultramodern::input::Device::None, ultramodern::input::Pak::None };
}

// --- Manettes virtuelles de test (variable d'environnement TGO_TEST_PADS) ----------
// TGO_TEST_PADS=<fichier> : le jeu lit les lignes ajoutees a ce fichier et pilote des manettes
// SDL virtuelles, qui passent par le meme chemin que de vraies manettes (attribution des joueurs,
// branchement, lecture, vibration). Sans la variable, rien n'est actif. Commandes, une par ligne :
//   attach                      branche une manette virtuelle (numerotee 1, 2, 3... a sa creation)
//   detach <n>                  la debranche
//   button <n> <nom> 0|1        a b x y start back lb rb up down left right
//   axis <n> <nom> <valeur>     lx ly rx ry lt rt, de -32768 a 32767 (ly : bas positif, comme SDL)
// Les vraies manettes sont alors ignorees. Journal : vibrations ([test-pads] vibration <n> : <force>) et
// boutons lus par le jeu ([test-pads] joueur <n> lit <boutons>).
struct TestPad {
    SDL_Joystick* joystick = nullptr;
    int number = 0;
    Uint16 last_rumble = 0;
};
std::string g_test_pads_file;
std::uintmax_t g_test_pads_offset = 0;
std::vector<TestPad*> g_test_pads;

int SDLCALL test_pad_rumble(void* userdata, Uint16 low, Uint16 high) {
    TestPad* pad = static_cast<TestPad*>(userdata);
    const Uint16 force = low > high ? low : high;
    if (force != pad->last_rumble) {
        pad->last_rumble = force;
        std::printf("[test-pads] vibration %d : %u\n", pad->number, force);
    }
    return 0;
}

TestPad* find_test_pad(int number) {
    for (TestPad* pad : g_test_pads) {
        if (pad->number == number) {
            return pad;
        }
    }
    return nullptr;
}

int test_pad_button(const std::string& name) {
    static const char* names[] = { "a", "b", "x", "y", "back", "guide", "start", "ls", "rs", "lb", "rb", "up", "down", "left", "right" };
    for (int i = 0; i < static_cast<int>(sizeof(names) / sizeof(names[0])); i++) {
        if (name == names[i]) {
            return i; // meme ordre que SDL_GameControllerButton
        }
    }
    return -1;
}

int test_pad_axis(const std::string& name) {
    static const char* names[] = { "lx", "ly", "rx", "ry", "lt", "rt" };
    for (int i = 0; i < 6; i++) {
        if (name == names[i]) {
            return i; // meme ordre que SDL_GameControllerAxis
        }
    }
    return -1;
}

void run_test_pad_command(const std::string& line) {
    std::istringstream in{ line };
    std::string cmd, name;
    int number = 0;
    in >> cmd;
    if (cmd == "attach") {
        static int next_number = 1;
        TestPad* pad = new TestPad{};
        pad->number = next_number++;
        SDL_VirtualJoystickDesc desc{};
        desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        desc.naxes = SDL_CONTROLLER_AXIS_MAX;
        desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        desc.name = "TGO test pad";
        desc.userdata = pad;
        desc.Rumble = test_pad_rumble;
        const int index = SDL_JoystickAttachVirtualEx(&desc);
        pad->joystick = index >= 0 ? SDL_JoystickOpen(index) : nullptr;
        if (pad->joystick == nullptr) {
            std::printf("[test-pads] attach : %s\n", SDL_GetError());
            delete pad;
            return;
        }
        g_test_pads.push_back(pad);
        std::printf("[test-pads] manette virtuelle %d branchee\n", pad->number);
        return;
    }
    in >> number;
    TestPad* pad = find_test_pad(number);
    if (pad == nullptr) {
        std::printf("[test-pads] manette virtuelle %d inconnue : %s\n", number, line.c_str());
        return;
    }
    if (cmd == "detach") {
        const SDL_JoystickID id = SDL_JoystickInstanceID(pad->joystick);
        SDL_JoystickClose(pad->joystick);
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (SDL_JoystickGetDeviceInstanceID(i) == id) {
                SDL_JoystickDetachVirtual(i);
                break;
            }
        }
        std::erase(g_test_pads, pad);
        std::printf("[test-pads] manette virtuelle %d debranchee\n", number);
        delete pad;
        return;
    }
    int value = 0;
    in >> name >> value;
    if (cmd == "button" && test_pad_button(name) >= 0) {
        SDL_JoystickSetVirtualButton(pad->joystick, test_pad_button(name), value != 0);
    }
    else if (cmd == "axis" && test_pad_axis(name) >= 0) {
        SDL_JoystickSetVirtualAxis(pad->joystick, test_pad_axis(name), static_cast<Sint16>(value));
    }
    else {
        std::printf("[test-pads] commande inconnue : %s\n", line.c_str());
    }
}

// Appele a chaque iteration de update_gfx, avant le traitement des evenements SDL.
void poll_test_pads() {
    if (g_test_pads_file.empty()) {
        return;
    }
    std::error_code ec;
    const std::uintmax_t size = std::filesystem::file_size(g_test_pads_file, ec);
    if (ec || size <= g_test_pads_offset) {
        return;
    }
    std::ifstream f{ g_test_pads_file, std::ios::binary };
    f.seekg(static_cast<std::streamoff>(g_test_pads_offset));
    std::string chunk(static_cast<size_t>(size - g_test_pads_offset), '\0');
    f.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    const size_t last_newline = chunk.rfind('\n');
    if (last_newline == std::string::npos) {
        return; // ligne incomplete : attendre la suite
    }
    g_test_pads_offset += last_newline + 1;
    std::istringstream lines{ chunk.substr(0, last_newline) };
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (!line.empty()) {
            run_test_pad_command(line);
        }
    }
}

void init_test_pads() {
    const char* file = std::getenv("TGO_TEST_PADS");
    if (file == nullptr || file[0] == '\0') {
        return;
    }
    g_test_pads_file = file;
    g_test_pads_active = true;
    std::error_code ec;
    g_test_pads_offset = std::filesystem::file_size(g_test_pads_file, ec); // commandes futures seulement
    if (ec) {
        g_test_pads_offset = 0;
    }
    std::printf("[test-pads] commandes lues dans %s\n", file);
}

// --- Audio -------------------------------------------------------------------
SDL_AudioDeviceID g_audio_device = 0;
uint32_t g_audio_frequency = 0;
std::mutex g_audio_mutex;
std::vector<int16_t> g_audio_swap;
uint64_t g_audio_samples_queued = 0;

void set_frequency(uint32_t freq) {
    std::lock_guard lock{ g_audio_mutex };
    if (freq == 0 || freq == g_audio_frequency) {
        return;
    }
    if (g_audio_device != 0) {
        SDL_CloseAudioDevice(g_audio_device);
        g_audio_device = 0;
    }
    SDL_AudioSpec want{};
    want.freq = static_cast<int>(freq);
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = nullptr; // file d'attente SDL_QueueAudio
    g_audio_device = SDL_OpenAudioDevice(nullptr, 0, &want, nullptr, 0);
    if (g_audio_device == 0) {
        std::fprintf(stderr, "[tgo] SDL_OpenAudioDevice(%u Hz) : %s\n", freq, SDL_GetError());
        return;
    }
    g_audio_frequency = freq;
    SDL_PauseAudioDevice(g_audio_device, 0);
    std::printf("[tgo] Audio : %u Hz stereo s16\n", freq);
}

void queue_samples(int16_t* samples, size_t sample_count) {
    std::lock_guard lock{ g_audio_mutex };
    if (g_audio_device == 0) {
        return;
    }
    // La RDRAM recompilee stocke chaque mot de 32 bits en ordre hote : la paire
    // (G, D) big-endian se lit (D, G) en int16. On remet l'ordre gauche/droite.
    g_audio_swap.resize(sample_count);
    const int volume = g_volume.load();
    for (size_t i = 0; i + 1 < sample_count; i += 2) {
        g_audio_swap[i] = samples[i + 1];
        g_audio_swap[i + 1] = samples[i];
    }
    if (volume < 100) {
        for (int16_t& v : g_audio_swap) v = static_cast<int16_t>(v * volume / 100);
    }
    SDL_QueueAudio(g_audio_device, g_audio_swap.data(), static_cast<Uint32>(sample_count * sizeof(int16_t)));
    g_audio_samples_queued += sample_count;
}

size_t get_frames_remaining() {
    std::lock_guard lock{ g_audio_mutex };
    if (g_audio_device == 0) {
        return 0;
    }
    return SDL_GetQueuedAudioSize(g_audio_device) / (2 * sizeof(int16_t));
}

// --- Fenetre / boucle principale ---------------------------------------------
ultramodern::gfx_callbacks_t::gfx_data_t create_gfx() {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Processus compatible DPI : sans cela, Windows etire une image rendue en 1280x720 quand
    // l'affichage est mis a l'echelle (125 %, 150 %...). Les tailles SDL restent en points, la
    // fenetre garde donc la meme taille apparente.
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "[tgo] SDL_Init : %s\n", SDL_GetError());
        return nullptr;
    }
    init_test_pads();
    tgo::latency::init();
    open_controllers();
    g_start_time = std::chrono::steady_clock::now();
    return nullptr;
}

ultramodern::renderer::WindowHandle create_window(ultramodern::gfx_callbacks_t::gfx_data_t) {
    g_window = SDL_CreateWindow(g_window_options.title,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        g_window_options.width, g_window_options.height,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (g_window_options.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) |
        (g_window_options.hidden ? SDL_WINDOW_HIDDEN : 0));
    if (g_window == nullptr) {
        std::fprintf(stderr, "[tgo] SDL_CreateWindow : %s\n", SDL_GetError());
        return {};
    }
#if defined(_WIN32)
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(g_window, &info)) {
        std::fprintf(stderr, "[tgo] SDL_GetWindowWMInfo : %s\n", SDL_GetError());
        return {};
    }
    return ultramodern::renderer::WindowHandle{ info.info.win.window, GetCurrentThreadId() };
#else
    return g_window;
#endif
}

void update_gfx(ultramodern::gfx_callbacks_t::gfx_data_t) {
    if (tgo::latency::g_enabled) {
        tgo::latency::main_loop_tick();
    }
    if (!g_start_done && g_vi_count.load() >= g_start_min_vis) {
        g_start_done = true;
        if (g_start_hook != nullptr) {
            g_start_hook();
        }
    }

    poll_test_pads();
    if (const int full = g_fullscreen_request.exchange(-1); full >= 0 && g_window != nullptr) {
        SDL_SetWindowFullscreen(g_window, full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
#if defined(TGO_HAS_RT64)
        // Menu en jeu : Echap ou Back/Guide l'ouvre ; ouvert, il recoit les evenements (le jeu est en pause).
        if (tgo::game_menu::is_open()) {
            tgo::game_menu::handle_event(ev);
        }
        else if (tgo::input::is_menu_event(ev) && !g_window_options.hidden) {
            tgo::game_menu::open();
            continue;
        }
#endif
        switch (ev.type) {
            case SDL_QUIT:
                g_quit_requested = true;
                break;
            case SDL_KEYDOWN:
                if (ev.key.repeat == 0 && ev.key.keysym.scancode == SDL_SCANCODE_F11 && g_window != nullptr) {
                    const bool full = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
                    SDL_SetWindowFullscreen(g_window, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                }
                // F5 a F8 : le clavier commande le joueur 1 a 4 (par exemple pour regler la
                // voiture du joueur 2 au clavier, la manette restant au joueur 1 dans les menus).
                if (ev.key.repeat == 0 && ev.key.keysym.scancode >= SDL_SCANCODE_F5 && ev.key.keysym.scancode <= SDL_SCANCODE_F8) {
                    g_keyboard_slot = ev.key.keysym.scancode - SDL_SCANCODE_F5;
                    std::printf("[tgo] Clavier : joueur %d\n", g_keyboard_slot + 1);
                }
                break;
            case SDL_CONTROLLERDEVICEADDED:
                open_controllers();
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                close_controller(ev.cdevice.which);
                open_controllers(); // une manette en surnombre peut prendre la place liberee
                break;
            default:
                break;
        }
    }
#if defined(TGO_HAS_RT64)
    // Pause : plus de VI envoye au jeu, son suspendu (la file SDL ne se vide plus, donc plus d'evenement AI),
    // vibrations coupees.
    if (const bool menu_open = tgo::game_menu::is_open(); menu_open != g_menu_was_open) {
        g_menu_was_open = menu_open;
        ultramodern::set_vi_paused(menu_open);
        {
            std::lock_guard lock{ g_audio_mutex };
            if (g_audio_device != 0) SDL_PauseAudioDevice(g_audio_device, menu_open ? 1 : 0);
        }
        if (menu_open) {
            std::lock_guard lock{ g_controller_mutex };
            for (SDL_GameController* c : g_controllers) {
                if (c != nullptr) SDL_GameControllerRumble(c, 0, 0, 0);
            }
        }
        std::printf("[tgo] %s\n", menu_open ? "Pause (menu)" : "Reprise");
    }
#endif
    sample_inputs();

    if (g_quit_from_thread.exchange(false)) {
        g_quit_requested = true;
    }
    if (g_auto_quit_ms != 0 && !g_quit_requested) {
        const auto elapsed = std::chrono::steady_clock::now() - g_start_time;
        if (elapsed >= std::chrono::milliseconds(g_auto_quit_ms)) {
            std::printf("[tgo] Arret automatique apres %u ms\n", g_auto_quit_ms);
            g_quit_requested = true;
        }
    }

    if (g_quit_requested) {
        {
            // Affiche ici (et pas seulement dans shutdown) : la fermeture
            // d'ultramodern peut planter avant le retour de recomp::start.
            std::lock_guard lock{ g_audio_mutex };
            std::printf("[tgo] Audio : %llu echantillons envoyes a SDL (%u Hz), VI vus : %u, trames en attente SDL : %u, driver : %s\n",
                static_cast<unsigned long long>(g_audio_samples_queued), g_audio_frequency, g_vi_count.load(),
                g_audio_device ? SDL_GetQueuedAudioSize(g_audio_device) / 4u : 0u, SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "aucun");
        }
        g_quit_requested = false;
        g_auto_quit_ms = 0;
        tgo::latency::finish();
        ultramodern::quit();
    }
}

} // namespace

void set_window_options(const WindowOptions& options) { g_window_options = options; }
void set_keyboard_player(int player) { g_keyboard_slot = (player >= 1 && player <= kMaxPlayers) ? player - 1 : 0; }
int keyboard_player() { return g_keyboard_slot + 1; }
void set_bindings(const input::Bindings& bindings) {
    std::lock_guard lock{ g_bindings_mutex };
    g_bindings = bindings;
}
void set_volume(int percent) { g_volume = std::clamp(percent, 0, 100); }
bool is_fullscreen() {
    return g_window != nullptr && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
}
void request_fullscreen(bool fullscreen) { g_fullscreen_request = fullscreen ? 1 : 0; }
SDL_Window* sdl_window() { return g_window; }
void set_start_hook(void (*hook)(), uint32_t min_vis) { g_start_hook = hook; g_start_min_vis = min_vis; }
void on_vi() {
    const uint32_t vis = g_vi_count.fetch_add(1) + 1;
    if (!g_probe_enabled) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (g_probe_t0 == std::chrono::steady_clock::time_point{}) {
        g_probe_t0 = now;
        g_probe_next = now + std::chrono::seconds(1);
        return;
    }
    if (now < g_probe_next) {
        return;
    }
    g_probe_next += std::chrono::seconds(1);
    uint8_t* rdram = g_probe_rdram.load();
    // Lecture d'un mot aligne : la RDRAM recompilee stocke les mots en ordre hote.
    auto rd_u32 = [rdram](uint32_t vaddr) -> uint32_t {
        return rdram ? *reinterpret_cast<const uint32_t*>(rdram + (vaddr - 0x80000000u)) : 0u;
    };
    auto rd_f32 = [&](uint32_t vaddr) -> float {
        const uint32_t w = rd_u32(vaddr);
        float f;
        std::memcpy(&f, &w, sizeof(f));
        return f;
    };
    uint64_t samples;
    uint32_t sdl_queued_frames;
    {
        std::lock_guard lock{ g_audio_mutex };
        samples = g_audio_samples_queued;
        sdl_queued_frames = g_audio_device ? SDL_GetQueuedAudioSize(g_audio_device) / 4u : 0u;
    }
    const uint32_t ai_status = ultramodern::get_ai_status();
    const double t = std::chrono::duration<double>(now - g_probe_t0).count();
    // since_finish : temps ecoule depuis l'arrivee, nul pendant la course.
    // scene_timer : minuterie generique de scene, pas un chrono de course. Unite 1/30 s.
    // vis_per_frame : VI comptes pour la derniere trame. dt : pas de temps.
    // l3d=dessinees/recues (cumuls), l3d_max=maximum dessine par image depuis la ligne precedente.
    // sdlq = trames stereo en attente dans la file SDL (latence audio hors tampon du peripherique),
    // ai = AI_STATUS simule par ultramodern (8 = FIFO pleine, 4 = un seul tampon, 0 = vide).
    // img = images affichees depuis la ligne precedente, ecart_max = plus long ecart entre deux d'entre elles (ms).
    std::printf("[timing] t=%.3f vi=%u dl=%llu samples=%llu sdlq=%u ai=%X since_finish=%.3f scene_timer=%.3f vis_per_frame=%u dt=%.3f l3d=%llu/%llu l3d_max=%u img=%u ecart_max=%.1f\n",
        t, vis, static_cast<unsigned long long>(g_dl_count.load()), static_cast<unsigned long long>(samples),
        sdl_queued_frames, ai_status >> 28,
        rd_f32(addresses().since_finish) / 30.0f, rd_f32(addresses().scene_timer) / 30.0f,
        rd_u32(addresses().last_frame_vis), rd_f32(addresses().time_step),
        static_cast<unsigned long long>(g_l3d_drawn.load()), static_cast<unsigned long long>(g_l3d_emitted.load()),
        g_l3d_drawn_max_dl.exchange(0), g_presented.exchange(0), g_present_gap_us.exchange(0) / 1000.0);
}
void enable_timing_probe(bool enabled) { g_probe_enabled = enabled; }
void set_probe_rdram(uint8_t* rdram) { g_probe_rdram.store(rdram); }
void count_presented_frame() {
    // Appele par le seul thread de presentation de RT64.
    static std::chrono::steady_clock::time_point previous{};
    const auto now = std::chrono::steady_clock::now();
    if (previous != std::chrono::steady_clock::time_point{}) {
        const int64_t gap = std::chrono::duration_cast<std::chrono::microseconds>(now - previous).count();
        if (gap > g_present_gap_us.load()) {
            g_present_gap_us.store(gap);
        }
    }
    previous = now;
    g_presented.fetch_add(1, std::memory_order_relaxed);
}
// Mesure de latence : position du curseur de menu au changement de selection, puis premiere display list ou il a bouge.
std::atomic<uint32_t> g_cursor_obj{0};
uint32_t g_cursor_pos[2]{};
std::mutex g_cursor_mutex;
void latency_cursor_changed(uint8_t* rdram, uint32_t obj) {
    std::lock_guard lock{ g_cursor_mutex };
    std::memcpy(&g_cursor_pos[0], rdram + (obj - 0x80000000u), 4);
    std::memcpy(&g_cursor_pos[1], rdram + (obj + 4 - 0x80000000u), 4);
    g_cursor_obj.store(obj);
    tgo::latency::event("cur", obj);
}
void latency_display_list(uint64_t seq) {
    tgo::latency::event("dl", static_cast<int64_t>(seq));
    const uint32_t obj = g_cursor_obj.load();
    uint8_t* rdram = g_probe_rdram.load();
    if (rdram != nullptr) {
        // Scene du jeu (0 logos, 1 menus, 2 course) et images par VI (1 menus, 2 course) : reperes pour l'analyse.
        static uint32_t last_scene = 0xFFFFFFFFu;
        uint32_t scene;
        float vis;
        std::memcpy(&scene, rdram + (addresses().scene - 0x80000000u), 4);
        std::memcpy(&vis, rdram + (addresses().vis_per_frame - 0x80000000u), 4);
        if (scene == 2) {
            // Course : rotation de la camera du joueur 1 (reaction au volant, analyse hors ligne).
            float cam[6];
            uint32_t starting;
            std::memcpy(cam, rdram + (addresses().cameras - 0x80000000u), sizeof(cam));
            std::memcpy(&starting, rdram + (addresses().scene_starting - 0x80000000u), 4);
            tgo::latency::event("cam", static_cast<int64_t>(seq), static_cast<int64_t>(cam[4] * 1e6f),
                static_cast<int64_t>(cam[0] * 1e3f), static_cast<int64_t>(cam[2] * 1e3f));
            if (starting != 0) {
                tgo::latency::event("start", static_cast<int64_t>(seq), starting);
            }
        }
        if (scene != last_scene) {
            last_scene = scene;
            tgo::latency::event("scn", scene, static_cast<int64_t>(vis));
            std::printf("[latence] scene %u\n", scene);
            std::fflush(stdout);
        }
    }
    if (obj == 0 || rdram == nullptr) {
        return;
    }
    std::lock_guard lock{ g_cursor_mutex };
    uint32_t pos[2];
    std::memcpy(&pos[0], rdram + (obj - 0x80000000u), 4);
    std::memcpy(&pos[1], rdram + (obj + 4 - 0x80000000u), 4);
    if (pos[0] != g_cursor_pos[0] || pos[1] != g_cursor_pos[1]) {
        g_cursor_obj.store(0);
        tgo::latency::event("cmv", static_cast<int64_t>(seq));
    }
}
void count_display_list() {
    g_dl_count.fetch_add(1, std::memory_order_relaxed);
    // Appele par le thread graphique avant chaque display list : cloture le compte de l'image precedente.
    const uint32_t cur = g_l3d_drawn_cur_dl.exchange(0);
    uint32_t prev_max = g_l3d_drawn_max_dl.load();
    while (cur > prev_max && !g_l3d_drawn_max_dl.compare_exchange_weak(prev_max, cur)) {
    }
}

void count_l3d_line(bool drawn) {
    g_l3d_emitted.fetch_add(1, std::memory_order_relaxed);
    if (drawn) {
        g_l3d_drawn.fetch_add(1, std::memory_order_relaxed);
        g_l3d_drawn_cur_dl.fetch_add(1, std::memory_order_relaxed);
    }
}

void log_vi_regs_if_changed() {
    if (!g_probe_enabled) {
        return;
    }
    // Appele depuis un seul thread (thread graphique) : etat statique sans verrou.
    static ultramodern::renderer::ViRegs last{};
    static bool has_last = false;
    const ultramodern::renderer::ViRegs* r = ultramodern::renderer::get_vi_regs();
    if (r == nullptr || (has_last && std::memcmp(&last, r, sizeof(last)) == 0)) {
        return;
    }
    last = *r;
    has_last = true;
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start_time).count();
    std::printf("[vi] t=%8.3f origin=%08X width=%u xScale=%03X yScale=%03X hStart=%08X vStart=%08X status=%08X\n",
        t, r->VI_ORIGIN_REG, r->VI_WIDTH_REG, r->VI_X_SCALE_REG, r->VI_Y_SCALE_REG,
        r->VI_H_START_REG, r->VI_V_START_REG, r->VI_STATUS_REG);
    std::fflush(stdout);
}
void set_auto_quit_ms(uint32_t ms) { g_auto_quit_ms = ms; }
void set_scripted_input(uint16_t buttons, float x, float y) {
    uint32_t xb, yb;
    std::memcpy(&xb, &x, 4);
    std::memcpy(&yb, &y, 4);
    g_scripted_axes.store(static_cast<uint64_t>(yb) << 32 | xb);
    g_scripted_buttons.store(buttons);
}
void request_quit() { g_quit_from_thread.store(true); }
uint8_t* game_rdram() { return g_probe_rdram.load(); }

ultramodern::gfx_callbacks_t gfx_callbacks() {
    return { .create_gfx = create_gfx, .create_window = create_window, .update_gfx = update_gfx };
}

ultramodern::input::callbacks_t input_callbacks() {
    return {
        .poll_input = poll_input,
        .get_input = get_input,
        .set_rumble = set_rumble,
        .get_connected_device_info = get_connected_device_info,
    };
}

ultramodern::audio_callbacks_t audio_callbacks() {
    return {
        .queue_samples = queue_samples,
        .get_frames_remaining = get_frames_remaining,
        .set_frequency = set_frequency,
    };
}

void shutdown() {
    {
        std::lock_guard lock{ g_audio_mutex };
        if (g_audio_device != 0) {
            SDL_CloseAudioDevice(g_audio_device);
            g_audio_device = 0;
        }
    }
    for (int slot = 0; slot < kMaxPlayers; slot++) {
        SDL_GameController* c = g_controllers[slot];
        if (c != nullptr) {
            {
                std::lock_guard lock{ g_controller_mutex };
                g_controllers[slot] = nullptr;
            }
            SDL_GameControllerClose(c);
        }
    }
    if (g_window != nullptr) {
        SDL_DestroyWindow(g_window);
        g_window = nullptr;
    }
    SDL_Quit();
}

} // namespace tgo::platform

// Diagnostic : appele par le hook N64Recomp au debut de assert (0x800093E0,
// cf. recomp/versions/eu/tgo_eu.toml). Le jeu se bloque ensuite (boucle infinie).
extern "C" void tgo_game_assert(uint32_t line, uint32_t caller) {
    std::fprintf(stderr, "[tgo] assert du jeu : ligne 0x%X, appelant 0x%08X\n", line, caller);
    std::fflush(stderr);
}

namespace {
float read_f32(const uint8_t* rdram, uint32_t vram) {
    float f;
    std::memcpy(&f, rdram + (vram - 0x80000000u), sizeof(f)); // mots de 32 bits deja dans l'ordre de l'hote
    return f;
}
} // namespace

// Correction d'un defaut du jeu : appele par le hook 0x8001F2AC (func_8001F1DC) quand la selection d'un
// menu change. La fleche va de la ligne 0x7C (flottant) a la ligne 0x70 selon t (0x68, de 0 a 1), mais le
// jeu ne met 0x7C a jour qu'en fin d'animation : un appui avant la fin la renvoyait a la ligne de depart.
// Position : x = 0x80 + 0x74 * ligne, y = 0x84 - 0x78 * ligne.
extern "C" void tgo_menu_cursor_retarget(uint8_t* rdram, uint32_t obj) {
    if (tgo::latency::g_enabled) {
        tgo::platform::latency_cursor_changed(rdram, obj);
    }
    if (read_f32(rdram, obj + 0x68) >= 1.0f) {
        return; // animation terminee : comportement d'origine
    }
    const float step_x = read_f32(rdram, obj + 0x74);
    const float step_y = read_f32(rdram, obj + 0x78);
    float line;
    if (step_y != 0.0f) {
        line = (read_f32(rdram, obj + 0x84) - read_f32(rdram, obj + 0x4)) / step_y;
    } else if (step_x != 0.0f) {
        line = (read_f32(rdram, obj + 0x0) - read_f32(rdram, obj + 0x80)) / step_x;
    } else {
        return;
    }
    std::memcpy(rdram + (obj + 0x7C - 0x80000000u), &line, sizeof(line));
}

// Transition entre ecrans (hooks de set_video_mode et vi_retrace_update, cf. recomp/versions/<ver>/tgo_<ver>.toml).
// transition_out : 1 si l'image est sortie ou en train de sortir. transition_target : decalage final du mouvement en
// cours (640 = sortie, 0 = entree). L'image reste masquee du changement de mode video au debut de l'entree.
namespace {
std::atomic<bool> g_transition_hidden{ false };
}

extern "C" void tgo_transition_mode_set(uint8_t* rdram) {
    const uint8_t slid_out = rdram[(tgo::addresses().transition_out - 0x80000000u) ^ 3];
    g_transition_hidden.store(slid_out != 0);
    if (slid_out != 0) {
        // hStart/hEnd des deux modes VI du jeu : le premier VI du nouveau mode precede le passage du thread VI.
        for (const uint32_t vram : { tgo::addresses().vi_race_hstart, tgo::addresses().vi_menu_hstart }) {
            uint32_t hregion;
            std::memcpy(&hregion, rdram + (vram - 0x80000000u), sizeof(hregion));
            const uint32_t end = hregion & 0xFFFFu;
            hregion = (end << 16) | end;
            std::memcpy(rdram + (vram - 0x80000000u), &hregion, sizeof(hregion));
        }
    }
}

extern "C" uint32_t tgo_transition_hregion(uint8_t* rdram, uint32_t hregion) {
    if (!g_transition_hidden.load()) {
        return hregion;
    }
    if (read_f32(rdram, tgo::addresses().transition_target) < 640.0f) {
        g_transition_hidden.store(false);
        return hregion;
    }
    const uint32_t end = hregion & 0xFFFFu;
    return (end << 16) | end; // debut = fin : aucune colonne affichee
}

// Diagnostic : appele par le hook 0x8000615C (entree de res_load). TGO_RES_LOG=1 journalise chaque chargement de
// ressource (groupe, index, destination, appelant) ; sans la variable, ne fait rien.
extern "C" void tgo_res_load_log(uint32_t group, uint32_t index, uint32_t dest, uint32_t caller) {
    static const bool enabled = std::getenv("TGO_RES_LOG") != nullptr;
    if (enabled) {
        std::fprintf(stderr, "[res] groupe %u index %u dest 0x%08X appelant 0x%08X\n", group, index, dest, caller);
        std::fflush(stderr);
    }
}
