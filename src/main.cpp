// Top Gear Overdrive - point d'entree PC (librecomp + ultramodern).
//
// Usage : TopGearOverdriveRecomp [rom | --game <rom>] [--null-renderer] [--api auto|d3d12|vulkan]
//                   [--quit-after <ms>] [--userdata <dossier>] [--no-dialogs] [--timing-log]
//                   [--resolution auto|original|2x|3x|4x|6x|8x] [--supersampling 1|2|4] [--msaa off|2|4|8]
//                   [--texture-detail original|full] [--texture-pack <dossier|fichier.rtz>|off]
//                   [--aspect original|expand] [--dump-textures <dossier>] [--keyboard-player 1|2|3|4]
//                   [--fullscreen|--windowed] [--launcher|--no-launcher]
//
// Pack de textures : sans option, userdata/textures/ (avec rt64.json) ou userdata/textures.rtz s'il existe.
//
// Les reglages graphiques viennent de userdata/graphics.json ; les options ci-dessus les
// remplacent pour un lancement, sans modifier le fichier.
//
// Launcher (src/launcher.cpp) : affiche quand le jeu est lance sans option (double-clic), si "launcher" vaut
// true dans graphics.json, si Maj est enfoncee au lancement, ou si aucune ROM n'est trouvee ; --launcher le force,
// --no-launcher l'empeche.
//
// RecompLauncher : --game <ROM> (le launcher s'ouvre comme au double-clic) ; donnees dans RECOMPLAUNCHER_DATA
// au lieu de userdata/ a cote de l'exe. Application fenetree : pas de console, sauf lancee depuis un terminal.
//
// ROM acceptees : Europe, USA, Japon. La region (code recompile, cadence, adresses) suit le SHA-1 de la ROM.
// Sans chemin de ROM, prend la ROM choisie dans le launcher, sinon cherche dans baserom/ (dossier courant puis
// dossiers parents de l'executable) : Europe, puis USA, puis Japon.

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "recomp.h"
#include <librecomp/game.hpp>
#include <librecomp/rsp.hpp>
#include <ultramodern/ultramodern.hpp>
#include <ultramodern/renderer_context.hpp>
#include <ultramodern/error_handling.hpp>
#include <ultramodern/events.hpp>
#include <ultramodern/threads.hpp>
#include <ultramodern/config.hpp>

#include "game_version.hpp"
#include "launcher.hpp"
#include "texture_pack/extract.hpp"
#include "texture_pack/build_pack.hpp"
#include "frame_interpolation.hpp"
#include "graphics_settings.hpp"
#include "platform_sdl.hpp"
#include "renderer.hpp"
#if defined(TGO_HAS_RT64)
#include "game_menu.hpp"
#include "settings_ui.hpp"
#endif
#include "rom_id.hpp"

#if defined(_WIN32)
#   include <Windows.h>
#   include <shellapi.h>
#endif

namespace fs = std::filesystem;

// Chemin en UTF-8 pour les messages (path::string() leve une exception hors de la page de code ANSI).
static std::string path_text(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace {

struct Options {
    std::optional<fs::path> rom_path;
    std::optional<fs::path> userdata_dir;
    bool null_renderer = false;
    bool dialogs = true;
    bool timing_log = false;
    uint32_t quit_after_ms = 0;
    ultramodern::renderer::GraphicsApi api = ultramodern::renderer::GraphicsApi::Auto;
    std::optional<int> resolution;
    std::optional<int> supersampling;
    std::optional<ultramodern::renderer::Antialiasing> msaa;
    std::optional<tgo::TextureDetail> texture_detail;
    std::optional<ultramodern::renderer::AspectRatio> aspect;
    std::optional<int> framerate;
    std::optional<tgo::Latency> latency;
    std::optional<std::string> texture_pack; // "off" ou un chemin
    std::optional<fs::path> texture_dump_dir;
    std::optional<int> keyboard_player; // joueur commande par le clavier
    std::optional<bool> fullscreen;
    std::optional<bool> launcher;       // --launcher / --no-launcher
    std::optional<std::string> extract_task; // --extract-task <nom> (lance par le launcher, voir texture_pack/extract.hpp)
    bool hidden = false;                // --hidden : fenetre invisible (extraction des textures)
    std::optional<fs::path> extract_all; // --extract-all <dossier> : extraction complete puis sortie
    int jobs = 0;                        // --jobs <n> (0 = automatique)
    bool only_rom = true;                // aucune option hors de la ROM (double-clic, RecompLauncher) : launcher possible
    bool make_texture_pack = false;      // --make-texture-pack : pack HD complet dans userdata, puis sortie
};

Options g_options{};

void print_usage(const char* argv0) {
    std::printf("Usage : %s [rom] [--null-renderer] [--api auto|d3d12|vulkan] [--quit-after <ms>] "
                "[--game <rom>] [--userdata <dossier>] [--no-dialogs] [--timing-log] "
                "[--resolution auto|original|2x|3x|4x|6x|8x] [--supersampling 1|2|4] [--msaa off|2|4|8] "
                "[--texture-detail original|full] [--texture-pack <dossier|fichier.rtz>|off] "
                "[--aspect original|expand] [--framerate original|display|<n>] [--latency normal|reduced|minimal] "
                "[--dump-textures <dossier>] "
                "[--keyboard-player 1|2|3|4] [--fullscreen|--windowed] [--launcher|--no-launcher]\n", argv0);
}

// Lit la valeur d'une option graphique. Renvoie false (avec un message) si elle manque ou est invalide.
template <typename T>
bool parse_graphics_option(const char* name, const char* value, bool (*parse)(const char*, T&), std::optional<T>& out) {
    T parsed{};
    if (value == nullptr) {
        return false;
    }
    if (!parse(value, parsed)) {
        std::fprintf(stderr, "Valeur invalide pour %s : %s\n", name, value);
        return false;
    }
    out = parsed;
    return true;
}

// Chemin passe en argument. Windows : relu en UTF-16 depuis la ligne de commande (argv est dans la page de code
// ANSI, qui perd les caracteres hors de cette page : dossiers accentues ou non latins).
fs::path arg_path(char** argv, int i) {
#if defined(_WIN32)
    static const std::vector<std::wstring> wide = [] {
        std::vector<std::wstring> v;
        int n = 0;
        if (LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n)) {
            for (int k = 0; k < n; k++) v.emplace_back(w[k]);
            LocalFree(w);
        }
        return v;
    }();
    if (i < static_cast<int>(wide.size())) {
        return fs::path(wide[i]);
    }
#endif
    return fs::path(argv[i]);
}

bool parse_args(int argc, char** argv, Options& out) {
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (a[0] == '-' && std::strcmp(a, "--game") != 0) {
            out.only_rom = false;
        }
        auto need_value = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Valeur manquante pour %s\n", name);
                return nullptr;
            }
            return argv[++i];
        };
        if (std::strcmp(a, "--null-renderer") == 0) {
            out.null_renderer = true;
        }
        else if (std::strcmp(a, "--timing-log") == 0) {
            out.timing_log = true;
        }
        else if (std::strcmp(a, "--no-dialogs") == 0) {
            out.dialogs = false;
        }
        else if (std::strcmp(a, "--quit-after") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.quit_after_ms = static_cast<uint32_t>(std::strtoul(v, nullptr, 10));
        }
        else if (std::strcmp(a, "--userdata") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.userdata_dir = arg_path(argv, i);
        }
        else if (std::strcmp(a, "--api") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            if (std::strcmp(v, "d3d12") == 0)       out.api = ultramodern::renderer::GraphicsApi::D3D12;
            else if (std::strcmp(v, "vulkan") == 0) out.api = ultramodern::renderer::GraphicsApi::Vulkan;
            else if (std::strcmp(v, "auto") == 0)   out.api = ultramodern::renderer::GraphicsApi::Auto;
            else { std::fprintf(stderr, "API inconnue : %s\n", v); return false; }
        }
        else if (std::strcmp(a, "--resolution") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_resolution, out.resolution)) return false;
        }
        else if (std::strcmp(a, "--supersampling") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_supersampling, out.supersampling)) return false;
        }
        else if (std::strcmp(a, "--msaa") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_msaa, out.msaa)) return false;
        }
        else if (std::strcmp(a, "--texture-detail") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_texture_detail, out.texture_detail)) return false;
        }
        else if (std::strcmp(a, "--aspect") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_aspect, out.aspect)) return false;
        }
        else if (std::strcmp(a, "--framerate") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_framerate, out.framerate)) return false;
        }
        else if (std::strcmp(a, "--latency") == 0) {
            if (!parse_graphics_option(a, need_value(a), tgo::parse_latency, out.latency)) return false;
        }
        else if (std::strcmp(a, "--texture-pack") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.texture_pack = v;
        }
        else if (std::strcmp(a, "--dump-textures") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.texture_dump_dir = arg_path(argv, i);
        }
        else if (std::strcmp(a, "--keyboard-player") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            if (v[0] < '1' || v[0] > '4' || v[1] != '\0') {
                std::fprintf(stderr, "Valeur invalide pour %s : %s (1 a 4)\n", a, v);
                return false;
            }
            out.keyboard_player = v[0] - '0';
        }
        else if (std::strcmp(a, "--fullscreen") == 0) {
            out.fullscreen = true;
        }
        else if (std::strcmp(a, "--windowed") == 0) {
            out.fullscreen = false;
        }
        else if (std::strcmp(a, "--launcher") == 0) {
            out.launcher = true;
        }
        else if (std::strcmp(a, "--no-launcher") == 0) {
            out.launcher = false;
        }
        else if (std::strcmp(a, "--extract-task") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.extract_task = v;
        }
        else if (std::strcmp(a, "--extract-all") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.extract_all = arg_path(argv, i);
        }
        else if (std::strcmp(a, "--game") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.rom_path = arg_path(argv, i);
        }
        else if (std::strcmp(a, "--make-texture-pack") == 0) {
            out.make_texture_pack = true;
        }
        else if (std::strcmp(a, "--jobs") == 0) {
            const char* v = need_value(a);
            if (!v) return false;
            out.jobs = std::atoi(v);
        }
        else if (std::strcmp(a, "--hidden") == 0) {
            out.hidden = true;
        }
        else if (std::strcmp(a, "--help") == 0 || std::strcmp(a, "-h") == 0) {
            print_usage(argv[0]);
            std::exit(0);
        }
        else if (a[0] == '-' && a[1] == '-') {
            std::fprintf(stderr, "Option inconnue : %s\n", a);
            return false;
        }
        else {
            out.rom_path = arg_path(argv, i);
        }
    }
    return true;
}

fs::path executable_dir();

fs::path executable_path() {
#if defined(_WIN32)
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n < buf.size()) {
            buf.resize(n);
            break;
        }
        buf.resize(buf.size() * 2);
    }
    return fs::path(buf);
#else
    return executable_dir() / "TopGearOverdriveRecomp";
#endif
}

fs::path executable_dir() {
#if defined(_WIN32)
    std::wstring buf(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n < buf.size()) {
            buf.resize(n);
            break;
        }
        buf.resize(buf.size() * 2);
    }
    return fs::path(buf).parent_path();
#else
    return fs::current_path();
#endif
}

// --- Recherche des ROM ------------------------------------------------------
// Premiere ROM de chaque version trouvee dans baserom/ (dossier courant puis dossiers parents de l'executable), dans
// l'ordre de preference des versions (EU, US, JP).
std::vector<fs::path> find_roms() {
    std::vector<fs::path> dirs;
    dirs.push_back(fs::current_path() / "baserom");
    for (fs::path d = executable_dir(); !d.empty(); d = d.parent_path()) {
        dirs.push_back(d / "baserom");
        if (d == d.root_path()) break;
    }
    const auto& versions = tgo::game_versions();
    std::vector<fs::path> found(versions.size());
    std::set<fs::path> seen;
    for (const auto& dir : dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec) || !seen.insert(fs::weakly_canonical(dir, ec)).second) continue;
        for (const auto& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file()) continue;
            auto ext = entry.path().extension().u8string();
            for (auto& c : ext) c = static_cast<char8_t>(std::tolower(static_cast<unsigned char>(c)));
            if (ext != u8".z64" && ext != u8".n64" && ext != u8".v64") continue;
            const tgo::GameVersion* v = tgo::identify_rom(entry.path(), false);
            for (size_t i = 0; i < versions.size(); i++) {
                if (v == versions[i] && found[i].empty()) found[i] = entry.path();
            }
        }
    }
    std::erase_if(found, [](const fs::path& p) { return p.empty(); });
    return found;
}

// --- Callbacks ---------------------------------------------------------------
void message_box(const char* msg) {
    std::fprintf(stderr, "[tgo] %s\n", msg);
    if (g_options.dialogs && g_options.quit_after_ms == 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Top Gear Overdrive", msg, nullptr);
    }
}

RspUcodeFunc* get_rsp_microcode(const OSTask* task) {
    // Le jeu n'envoie que des taches graphiques (M_GFXTASK, F3DEX2/L3DEX2),
    // traitees par le renderer. Aucun microcode audio : mixage MP3 sur CPU.
    std::fprintf(stderr, "[tgo] Tache RSP inattendue (type %u)\n", static_cast<unsigned>(task->t.type));
    return nullptr;
}

std::unique_ptr<ultramodern::renderer::RendererContext> create_render_context(
    uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
#if TGO_HAS_RT64
    if (!g_options.null_renderer) {
        return tgo::renderer::create_rt64_context(rdram, window_handle, developer_mode);
    }
#endif
    return tgo::renderer::create_null_context(rdram, window_handle, developer_mode);
}

// Appele par librecomp juste avant l'entrypoint du jeu (apres l'emulation d'IPL3).
void on_game_init(uint8_t* rdram, recomp_context* ctx) {
    (void)ctx;
    // librecomp initialise osTvType a NTSC (1) ; la version PAL attend 0. Meme adresse dans toutes les versions.
    // Adresse en int32_t : MEM_W attend une adresse KSEG0 etendue en signe.
    constexpr int32_t osTvType = static_cast<int32_t>(0x80000300u);
    MEM_W(osTvType, 0) = static_cast<int32_t>(tgo::active_version().tv_type);
    tgo::platform::set_probe_rdram(rdram);
}

void start_game_when_vi_ready() {
    std::printf("[tgo] Demarrage du jeu\n");
    recomp::start_game(tgo::active_version().game_id, std::string{});
}

} // namespace

#if defined(_WIN32)
// L'exe est une application fenetree (pas de console noire au double-clic). Lance depuis un terminal sans
// redirection, il ecrit dans la console de ce terminal ; avec une redirection, les poignees recues servent telles quelles.
void attach_parent_console() {
    const auto usable = [](DWORD id) {
        const HANDLE h = GetStdHandle(id);
        return h != nullptr && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN;
    };
    const bool out_ok = usable(STD_OUTPUT_HANDLE);
    const bool err_ok = usable(STD_ERROR_HANDLE);
    if ((out_ok && err_ok) || !AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;
    }
    FILE* f = nullptr;
    if (!out_ok) freopen_s(&f, "CONOUT$", "w", stdout);
    if (!err_ok) freopen_s(&f, "CONOUT$", "w", stderr);
}
#endif

int main(int argc, char** argv) {
#if defined(_WIN32)
    attach_parent_console();
#endif
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);

    if (!parse_args(argc, argv, g_options)) {
        print_usage(argv[0]);
        return 2;
    }

    // 1. Dossier des donnees utilisateur (copie de la ROM, sauvegardes, reglages) et reglages enregistres.
    // Lance par RecompLauncher : dossier de donnees impose (RECOMPLAUNCHER_DATA, {install}/recompdata).
    fs::path default_userdata = executable_dir() / "userdata";
#if defined(_WIN32)
    if (!g_options.userdata_dir) {
        wchar_t* env = nullptr;
        size_t len = 0;
        if (_wdupenv_s(&env, &len, L"RECOMPLAUNCHER_DATA") == 0 && env != nullptr) {
            if (env[0] != L'\0') default_userdata = fs::path(env);
            free(env);
        }
    }
#endif
    const fs::path userdata = g_options.userdata_dir.value_or(default_userdata);
    std::error_code ec;
    fs::create_directories(userdata, ec);
    const fs::path settings_file = userdata / "graphics.json";
    tgo::GraphicsSettings settings = tgo::load_graphics_settings(settings_file);

    // 2. ROM : ligne de commande, sinon ROM choisie dans le launcher, sinon recherche dans baserom/ (EU, puis US, puis JP).
    // La version du jeu (region) est celle de la ROM ; elle n'est fixee qu'apres le launcher, qui peut changer de ROM.
    std::optional<fs::path> rom;
    std::optional<std::vector<fs::path>> found_roms;
    if (g_options.rom_path) {
        if (tgo::identify_rom(*g_options.rom_path, true) == nullptr) {
            return 1;
        }
        rom = *g_options.rom_path;
    }
    else if (!settings.rom.empty() && tgo::identify_rom(tgo::launcher::path_from_utf8(settings.rom), true) != nullptr) {
        rom = tgo::launcher::path_from_utf8(settings.rom);
    }
    else {
        found_roms = find_roms();
        if (!found_roms->empty()) rom = found_roms->front();
    }

    // Extraction complete des textures (meme travail que le bouton du launcher, sans fabriquer le pack).
    if (g_options.extract_all) {
        if (!rom) {
            std::fprintf(stderr, "[tgo] Aucune ROM pour l'extraction\n");
            return 1;
        }
        tgo::texture_pack::ExtractOptions eo;
        eo.exe = executable_path();
        eo.rom = *rom;
        eo.dump = *g_options.extract_all;
        eo.jobs = g_options.jobs > 0 ? g_options.jobs : tgo::texture_pack::default_jobs();
        std::string error;
        const bool ok = tgo::texture_pack::extract_all(eo, [](const tgo::texture_pack::ExtractProgress& p) {
            std::printf("[extract] %d/%d %s\n", p.done, p.total, p.last.c_str());
            std::fflush(stdout);
        }, nullptr, error);
        if (!ok) std::fprintf(stderr, "[extract] echec : %s\n", error.c_str());
        return ok ? 0 : 1;
    }

    // Pack HD complet (meme travail que le bouton du launcher).
    if (g_options.make_texture_pack) {
        if (!rom) {
            std::fprintf(stderr, "[tgo] Aucune ROM pour fabriquer le pack\n");
            return 1;
        }
        int last = -1;
        const auto r = tgo::texture_pack::build_pack(executable_path(), *rom, userdata, [&last](const tgo::texture_pack::BuildStep& step, float f) {
            const int percent = static_cast<int>(f * 100.0f);
            if (percent != last) {
                last = percent;
                std::printf("[pack] %3d %% %s\n", percent, step.text.c_str());
                std::fflush(stdout);
            }
        }, nullptr);
        std::printf("[pack] %s\n", r.message.c_str());
        return r.ok ? 0 : 1;
    }

    // 3. Launcher.
    // Sans option (double-clic) ou avec la ROM seule (RecompLauncher : --game <ROM>).
    bool show_launcher = g_options.only_rom && settings.launcher;
#if defined(_WIN32)
    show_launcher = show_launcher || (g_options.only_rom && (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0);
#endif
    show_launcher = show_launcher || !rom; // aucune ROM : le launcher permet de la choisir
    show_launcher = g_options.launcher.value_or(show_launcher);
#if TGO_HAS_RT64
    if (show_launcher) {
        tgo::launcher::Context context;
        context.userdata = userdata;
        context.settings_file = settings_file;
        context.found_roms = found_roms ? *found_roms : find_roms();
        context.command_line_rom = g_options.rom_path;
        context.identify = [](const fs::path& p) -> std::optional<tgo::launcher::RomInfo> {
            const tgo::GameVersion* v = tgo::identify_rom(p, true);
            if (v == nullptr) return std::nullopt;
            return tgo::launcher::RomInfo{ v->region, v->race_rate() };
        };
        context.executable = executable_path();
        if (tgo::launcher::run(settings, context, rom) == tgo::launcher::Result::Quit) {
            std::printf("[tgo] Launcher ferme\n");
            return 0;
        }
    }
#endif
    if (!rom) {
        std::fprintf(stderr, "[tgo] Aucune ROM reconnue dans baserom/. Passer le chemin de la ROM en argument. ROM acceptees :\n");
        for (const tgo::GameVersion* v : tgo::game_versions()) {
            std::fprintf(stderr, "  %s, SHA-1 %s\n", v->display_name.c_str(), v->sha1_z64.c_str());
        }
        return 1;
    }
    const fs::path rom_path = *rom;
    const tgo::GameVersion* identified = tgo::identify_rom(rom_path, true);
    if (identified == nullptr) {
        return 1;
    }
    tgo::set_active_version(*identified);
    const tgo::GameVersion& version = tgo::active_version();
    std::printf("[tgo] ROM : %s (SHA-1 OK)\n", path_text(rom_path).c_str());
    std::printf("[tgo] %s (%s)\n", version.display_name.c_str(), version.rom_code.c_str());
    recomp::register_config_path(userdata);

    // 4. Enregistrement du jeu aupres de librecomp.
    recomp::GameEntry entry{};
    entry.rom_hash = version.xxh3_z64;
    entry.internal_name = "TOP GEAR OVERDRIVE";
    entry.display_name = version.display_name;
    entry.game_id = version.game_id;
    entry.mod_game_id = ""; // mods desactives
    entry.save_type = version.save_type;
    entry.is_enabled = true;
    entry.has_compressed_code = false;
    entry.entrypoint_address = version.entrypoint_address;
    entry.entrypoint = version.entrypoint;
    entry.on_init_callback = on_game_init;
    recomp::register_game(entry);
    version.register_overlays();

    const auto rom_status = recomp::select_rom(rom_path, version.game_id);
    if (rom_status != recomp::RomValidationError::Good) {
        std::fprintf(stderr, "[tgo] librecomp a refuse la ROM (code %d)\n", static_cast<int>(rom_status));
        return 1;
    }

    // 5. Configuration graphique (fichier ou launcher, puis surcharges de la ligne de commande).
    settings.resolution = g_options.resolution.value_or(settings.resolution);
    settings.supersampling = g_options.supersampling.value_or(settings.supersampling);
    settings.msaa = g_options.msaa.value_or(settings.msaa);
    settings.texture_detail = g_options.texture_detail.value_or(settings.texture_detail);
    settings.aspect = g_options.aspect.value_or(settings.aspect);
    settings.framerate = g_options.framerate.value_or(settings.framerate);
    settings.latency = g_options.latency.value_or(settings.latency);
#if TGO_HAS_RT64
    const bool pack_from_settings = !g_options.texture_pack && settings.texture_pack != "auto";
    if (pack_from_settings) {
        g_options.texture_pack = settings.texture_pack; // "off" ou chemin choisi dans le launcher (UTF-8)
    }
    if (!g_options.texture_pack) {
        for (const fs::path& candidate : { userdata / "textures" / "rt64.json", userdata / "textures.rtz" }) {
            if (fs::is_regular_file(candidate, ec)) {
                tgo::renderer::set_texture_pack(candidate.extension() == ".rtz" ? candidate : candidate.parent_path());
                break;
            }
        }
    }
    else if (*g_options.texture_pack != "off") {
        const fs::path pack = pack_from_settings ? tgo::launcher::path_from_utf8(*g_options.texture_pack) : fs::path(*g_options.texture_pack);
        if (fs::exists(pack, ec)) {
            tgo::renderer::set_texture_pack(pack);
        }
        else {
            std::fprintf(stderr, "[tgo] Pack de textures introuvable : %s\n", g_options.texture_pack->c_str());
        }
    }
    if (g_options.texture_dump_dir) {
        fs::create_directories(*g_options.texture_dump_dir, ec);
        tgo::renderer::set_texture_dump_directory(*g_options.texture_dump_dir);
    }
#endif
    // Reglages graphiques vers ultramodern et RT64 : au demarrage, puis a chaque changement dans le menu en jeu.
    const auto api_option = g_options.api;
    const uint32_t vi_rate_hz = version.vi_rate_hz;
    auto apply_graphics = [api_option, vi_rate_hz](const tgo::GraphicsSettings& s) {
        tgo::renderer::set_resolution_scale(s.resolution);
        tgo::renderer::set_full_texture_detail(s.texture_detail == tgo::TextureDetail::Full);
        tgo::renderer::set_latency(static_cast<int>(s.latency));
        ultramodern::renderer::GraphicsConfig gfx{};
        gfx.developer_mode = false;
        // Multiple fixe : passe par Original, multiplicateur transmis au renderer (set_resolution_scale).
        gfx.res_option = s.resolution == 0 ? ultramodern::renderer::Resolution::Auto : ultramodern::renderer::Resolution::Original;
        gfx.wm_option = ultramodern::renderer::WindowMode::Windowed;
        gfx.hr_option = ultramodern::renderer::HUDRatioMode::Original;
        gfx.api_option = api_option;
        gfx.ar_option = s.aspect;
        gfx.msaa_option = s.msaa;
        tgo::frame_interpolation::configure(s.framerate != 0, vi_rate_hz);
        gfx.rr_option = s.framerate == 0 ? ultramodern::renderer::RefreshRate::Original
            : s.framerate < 0 ? ultramodern::renderer::RefreshRate::Display : ultramodern::renderer::RefreshRate::Manual;
        gfx.hpfb_option = ultramodern::renderer::HighPrecisionFramebuffer::Auto;
        gfx.rr_manual_value = s.framerate > 0 ? s.framerate : 60;
        gfx.ds_option = s.supersampling;
        ultramodern::renderer::set_graphics_config(gfx);
    };
    apply_graphics(settings);

    // 6. Cadence VI de la version (PAL 50 Hz, NTSC 60 Hz), avant le demarrage du thread VI.
    ultramodern::set_native_vi_rate(version.vi_rate_hz);
    std::printf("[tgo] Cadence VI : %u Hz\n", ultramodern::get_native_vi_rate());

    // 7. Callbacks et lancement.
    static const std::string window_title = version.display_name + " - Recomp";
    tgo::platform::set_window_options({ .title = window_title.c_str(),
        .fullscreen = g_options.fullscreen.value_or(settings.fullscreen) && !g_options.hidden,
        .hidden = g_options.hidden });
    tgo::platform::set_auto_quit_ms(g_options.quit_after_ms);
    tgo::platform::set_keyboard_player(g_options.keyboard_player.value_or(settings.keyboard_player));
    tgo::platform::set_bindings(settings.controls);
    tgo::platform::set_volume(settings.volume);
#if defined(TGO_HAS_RT64)
    {
        // Menu en jeu (Echap / Back) : reglages enregistres a sa fermeture, sauf extraction des textures.
        tgo::GraphicsSettings menu_settings = settings;
        menu_settings.keyboard_player = g_options.keyboard_player.value_or(settings.keyboard_player);
        tgo::settings_ui::set_race_rate(version.race_rate());
        tgo::game_menu::configure({ menu_settings, g_options.hidden ? fs::path{} : settings_file, apply_graphics });
    }
#endif
    tgo::platform::enable_timing_probe(g_options.timing_log);
    tgo::platform::set_start_hook(start_game_when_vi_ready, 2);

    recomp::Configuration cfg{};
    cfg.argc = 0; // les options de librecomp (--game) ne sont pas exposees
    cfg.argv = nullptr;
    cfg.project_version = recomp::Version{ 0, 1, 0, "-dev" };
    cfg.window_handle = {};
    cfg.rsp_callbacks = { .get_rsp_microcode = get_rsp_microcode };
    cfg.renderer_callbacks = { .create_render_context = create_render_context };
    cfg.audio_callbacks = tgo::platform::audio_callbacks();
    cfg.input_callbacks = tgo::platform::input_callbacks();
    cfg.gfx_callbacks = tgo::platform::gfx_callbacks();
    cfg.events_callbacks = { .vi_callback = tgo::platform::on_vi, .gfx_init_callback = nullptr };
    cfg.error_handling_callbacks = { .message_box = message_box };
    cfg.threads_callbacks = { .get_game_thread_name = nullptr };
    cfg.message_queue_control = {};

    if (g_options.extract_task && !tgo::texture_pack::start_extract_task(*g_options.extract_task, rom_path)) {
        return 2;
    }

    recomp::start(cfg); // bloquant jusqu'a ultramodern::quit()

    const int exit_code = g_options.extract_task ? tgo::texture_pack::finish_extract_task() : 0;
    tgo::platform::shutdown();
    std::printf("[tgo] Fin\n");
    return exit_code;
}
