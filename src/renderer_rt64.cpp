// Contexte de rendu RT64 pour ultramodern (code hote du projet).
// RT64 en premier : dxcapi.h a besoin de <Windows.h> complet (IUnknown, IStream),
// or ultramodern/renderer_context.hpp definit WIN32_LEAN_AND_MEAN avant de
// l'inclure.
#include "hle/rt64_application.h"
#include "hle/rt64_interpreter.h"
#include "rhi/rt64_render_hooks.h"
#include "gbi/rt64_gbi_rdp.h"
#if defined(_WIN32)
#   include "plume_d3d12.h"
#endif

#include "renderer.hpp"
#include "widescreen.hpp"
#include "platform_sdl.hpp"
#include "game_menu.hpp"
#include "latency_probe.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace tgo::renderer {

namespace {

using UmApi = ultramodern::renderer::GraphicsApi;
using UmSetup = ultramodern::renderer::SetupResult;

// Registres materiels exposes a RT64. Le jeu n'y accede pas directement : RT64 y
// ecrit les interruptions DP/SP, que ultramodern gere par ailleurs (sp_complete /
// dp_complete), d'ou un checkInterrupts vide.
struct FakeHardware {
    std::array<uint8_t, 0x40> header{};
    std::array<uint8_t, 0x1000> dmem{};
    std::array<uint8_t, 0x1000> imem{};
    uint32_t mi_intr = 0;
    uint32_t dpc_start = 0, dpc_end = 0, dpc_current = 0, dpc_status = 0, dpc_clock = 0;
    uint32_t dpc_bufbusy = 0, dpc_pipebusy = 0, dpc_tmem = 0;
};

void check_interrupts_noop() {}

// --- Bascules de microcode en cours de liste (notes/crash-collision-eu.md) -------------
// Le jeu bascule vers L3DEX2 fifo 2.06 (func_8000E638 de ren_n64) puis revient a F3DEX2
// (func_8000ECA8). Ce microcode et G_LINE3D sont desormais geres nativement par notre
// fork RT64 (branche tgo-fixes, notes/rt64-line3d-impl.md). Il reste un garde-fou : pour
// un microcode absent de la base, Interpreter::loadUCodeGBI laisse hleGBI nul et
// Interpreter::processDisplayLists le dereference a la commande suivante (crash). On
// conserve alors le GBI courant.
constexpr uint8_t kLoadUcodeOp = 0xDD;   // F3DEX2_G_LOAD_UCODE
constexpr uint8_t kLine3dOp = 0x08;      // L3DEX2_G_LINE3D
constexpr uint32_t kUcodeAddressMask = 0xFFFFF8;  // identique a Interpreter::loadUCodeGBI

std::atomic<bool> g_unknown_ucode_logged{false};
std::atomic<bool> g_full_texture_detail{false};
std::atomic<int> g_latency{1}; // tgo::Latency
// Ecrits avant le demarrage du jeu, lus a la creation du contexte.
std::filesystem::path g_texture_pack;
std::filesystem::path g_texture_dump_directory;

void load_ucode_guard(RT64::State* state, RT64::DisplayList** dl);

// --- Mesure de latence (TGO_LATENCY_LOG, notes/input-latency.md) ----------------------------------------------------
#if defined(_WIN32)
IDXGISwapChain3* g_latency_swap_chain = nullptr; // lu par le seul thread de presentation de RT64
#endif

// Apres chaque present() : workload affiche et, en D3D12, numero DXGI du present et instant d'affichage du dernier
// present effectivement montre a l'ecran (statistiques DXGI, meme horloge QueryPerformanceCounter).
void latency_present_hook(uint64_t workload_id, uint32_t frame_index, uint32_t frame_count) {
    const int64_t t = tgo::latency::now_us();
    UINT present_count = 0;
#if defined(_WIN32)
    if (g_latency_swap_chain != nullptr) {
        g_latency_swap_chain->GetLastPresentCount(&present_count);
        static UINT last_synced = 0;
        DXGI_FRAME_STATISTICS stats{};
        if (SUCCEEDED(g_latency_swap_chain->GetFrameStatistics(&stats)) && stats.PresentCount != last_synced && stats.SyncQPCTime.QuadPart != 0) {
            last_synced = stats.PresentCount;
            tgo::latency::event_at("sync", tgo::latency::qpc_to_us(stats.SyncQPCTime.QuadPart), stats.PresentCount, stats.SyncRefreshCount);
        }
    }
#endif
    tgo::latency::event_at("pr", t, static_cast<int64_t>(workload_id), frame_index, frame_count, present_count);
}

// Essais de presentation (variables d'environnement, mesures de latence) : TGO_RT64_PRESENT=console|skip|early,
// TGO_RT64_PRESENT_WAIT=auto|on|off, TGO_RT64_BUFFERING=double|triple, TGO_INTERP_RESERVE=<n> (-1 : moitie du groupe).
void apply_test_overrides(RT64::Application& app) {
    if (const char* v = std::getenv("TGO_RT64_PRESENT")) {
        using Mode = RT64::EnhancementConfiguration::Presentation::Mode;
        if (std::strcmp(v, "console") == 0) app.enhancementConfig.presentation.mode = Mode::Console;
        else if (std::strcmp(v, "skip") == 0) app.enhancementConfig.presentation.mode = Mode::SkipBuffering;
        else if (std::strcmp(v, "early") == 0) app.enhancementConfig.presentation.mode = Mode::PresentEarly;
        std::printf("[tgo] Presentation RT64 : %s\n", v);
    }
    if (const char* v = std::getenv("TGO_INTERP_RESERVE")) {
        app.enhancementConfig.presentation.interpolationReserve = std::atoi(v);
        std::printf("[tgo] Reserve d'images intermediaires RT64 : %s\n", v);
    }
    if (const char* v = std::getenv("TGO_RT64_PRESENT_WAIT")) {
        using PW = RT64::UserConfiguration::PresentWait;
        app.userConfig.presentWait = std::strcmp(v, "on") == 0 ? PW::Enabled : std::strcmp(v, "off") == 0 ? PW::Disabled : PW::Automatic;
        std::printf("[tgo] presentWait RT64 : %s\n", v);
    }
    if (const char* v = std::getenv("TGO_RT64_BUFFERING")) {
        using DB = RT64::UserConfiguration::DisplayBuffering;
        app.userConfig.displayBuffering = std::strcmp(v, "triple") == 0 ? DB::Triple : DB::Double;
        std::printf("[tgo] Tampons d'affichage RT64 : %s\n", v);
    }
}
void line3d_counter(RT64::State* state, RT64::DisplayList** dl);
RT64::GBIFunction g_rt64_line3d = nullptr;

// Sonde --timing-log : lignes G_LINE3D recues et lignes effectivement dessinees (2 triangles
// ajoutes au workload, soit 6 index ; une ligne rejetee par le clipping n'en ajoute aucun).
void line3d_counter(RT64::State* state, RT64::DisplayList** dl) {
    const auto& workload = state->ext.workloadQueue->workloads[state->ext.workloadQueue->writeCursor];
    const size_t before = workload.drawData.faceIndices.size();
    g_rt64_line3d(state, dl);
    const size_t after = workload.drawData.faceIndices.size();
    tgo::platform::count_l3d_line(after >= before + 6);
}

void install_hooks(RT64::Interpreter* interp, RT64::GBI* gbi) {
    if (gbi != nullptr && gbi->map[kLoadUcodeOp] != &load_ucode_guard) {
        gbi->map[kLoadUcodeOp] = &load_ucode_guard;
    }
    // Compteur de lignes : uniquement sur le GBI L3DEX2 (cree par RT64 a la premiere bascule).
    RT64::GBI& l3dex2 = interp->gbiManager.gbiCache[static_cast<uint32_t>(RT64::GBIUCode::L3DEX2)];
    if (l3dex2.ucode == RT64::GBIUCode::L3DEX2 && l3dex2.map[kLine3dOp] != &line3d_counter) {
        g_rt64_line3d = l3dex2.map[kLine3dOp];
        l3dex2.map[kLine3dOp] = &line3d_counter;
    }
}

void load_ucode_guard(RT64::State* state, RT64::DisplayList** dl) {
    RT64::Interpreter* interp = state->ext.interpreter;
    const uint32_t text_raw = (*dl)->w1;
    const uint32_t data_raw = state->microcode.half1;
    RT64::GBI* prev_gbi = interp->hleGBI;
    const auto prev_ucode = interp->UCode;
    interp->loadUCodeGBI(text_raw, data_raw, false);
    if (interp->hleGBI == nullptr) {
        if (!g_unknown_ucode_logged.exchange(true)) {
            std::fprintf(stderr, "[tgo] RT64 : microcode inconnu (texte 0x%06X, data 0x%06X), GBI courant conserve\n",
                text_raw & kUcodeAddressMask, data_raw & kUcodeAddressMask);
        }
        interp->hleGBI = prev_gbi;
        interp->UCode = prev_ucode;
        if (prev_gbi != nullptr) {
            state->rsp->setGBI(prev_gbi);
        }
        return;
    }
    install_hooks(interp, interp->hleGBI);
}

RT64::UserConfiguration::GraphicsAPI to_rt64_api(UmApi api) {
    switch (api) {
        case UmApi::D3D12:  return RT64::UserConfiguration::GraphicsAPI::D3D12;
        case UmApi::Vulkan: return RT64::UserConfiguration::GraphicsAPI::Vulkan;
        case UmApi::Metal:  return RT64::UserConfiguration::GraphicsAPI::Metal;
        default:            return RT64::UserConfiguration::GraphicsAPI::Automatic;
    }
}

UmApi to_um_api(RT64::UserConfiguration::GraphicsAPI api) {
    switch (api) {
        case RT64::UserConfiguration::GraphicsAPI::D3D12:  return UmApi::D3D12;
        case RT64::UserConfiguration::GraphicsAPI::Vulkan: return UmApi::Vulkan;
        case RT64::UserConfiguration::GraphicsAPI::Metal:  return UmApi::Metal;
        default:                                           return UmApi::Auto;
    }
}

UmSetup to_um_setup(RT64::Application::SetupResult r) {
    switch (r) {
        case RT64::Application::SetupResult::Success:                  return UmSetup::Success;
        case RT64::Application::SetupResult::DynamicLibrariesNotFound: return UmSetup::DynamicLibrariesNotFound;
        case RT64::Application::SetupResult::InvalidGraphicsAPI:       return UmSetup::InvalidGraphicsAPI;
        case RT64::Application::SetupResult::GraphicsAPINotFound:      return UmSetup::GraphicsAPINotFound;
        case RT64::Application::SetupResult::GraphicsDeviceNotFound:   return UmSetup::GraphicsDeviceNotFound;
    }
    return UmSetup::GraphicsDeviceNotFound;
}

RT64::UserConfiguration::Antialiasing to_rt64_msaa(ultramodern::renderer::Antialiasing aa) {
    switch (aa) {
        case ultramodern::renderer::Antialiasing::MSAA2X: return RT64::UserConfiguration::Antialiasing::MSAA2X;
        case ultramodern::renderer::Antialiasing::MSAA4X: return RT64::UserConfiguration::Antialiasing::MSAA4X;
        case ultramodern::renderer::Antialiasing::MSAA8X: return RT64::UserConfiguration::Antialiasing::MSAA8X;
        default:                                          return RT64::UserConfiguration::Antialiasing::None;
    }
}

int g_resolution_scale = 1; // set_resolution_scale

constexpr int kNativeHeight = 240;
// 3840x2880 pour une image 320x240. Mesure RTX 4080, course a 240 images/s visees : x10 tient 170 a 200 images/s,
// x18 100 a 125, x20 60 a 75 (saccades). Au-dela de x12, le surechantillonnage est abaisse.
constexpr int kMaxRenderScale = 12;

// Plus petit multiple entier de 320x240 qui couvre la hauteur de la fenetre (regle de WindowIntegerScale).
int window_scale(uint32_t window_height) {
    return std::max(static_cast<int>((window_height + kNativeHeight - 1) / kNativeHeight), 1);
}

void apply_resolution(RT64::UserConfiguration& uc, const ultramodern::renderer::GraphicsConfig& cfg, uint32_t window_height) {
    int scale = 1;
    switch (cfg.res_option) {
        case ultramodern::renderer::Resolution::Original:   scale = std::max(g_resolution_scale, 1); break; // x1 a x8
        case ultramodern::renderer::Resolution::Original2x: scale = 2; break;
        default:                                            scale = window_scale(window_height); break;
    }
    // Surechantillonnage : RT64 rend a scale * N puis reduit d'un facteur N. N est abaisse si le
    // total depasse kMaxRenderScale (cout GPU, voir plus haut).
    int supersampling = std::max(cfg.ds_option, 1);
    while (supersampling > 1 && scale * supersampling > kMaxRenderScale) {
        supersampling /= 2;
    }
    // WindowIntegerScale : RT64 calcule l'echelle de chaque image selon sa hauteur (course 320x240, menus
    // 640x480) et la multiplie par le surechantillonnage (fork tgo-fixes).
    uc.resolution = (cfg.res_option == ultramodern::renderer::Resolution::Auto)
        ? RT64::UserConfiguration::Resolution::WindowIntegerScale
        : RT64::UserConfiguration::Resolution::Manual;
    uc.resolutionMultiplier = scale * supersampling;
    uc.downsampleMultiplier = supersampling;
}

// Latence (notes/input-latency.md). Normale : RT64 d'origine. Reduite : l'image est presentee des la fin de son calcul
// (PresentEarly, sans attendre le VI de osViSwapBuffer) et une seule image intermediaire reste en reserve. Minimale : sans
// reserve. Mesure (course, appui -> affichage) : -14 ms en cadence d'origine, -14 a -17 ms a 60/240 i/s (reduite), -27 a -29 ms
// (minimale) ; menus -19 ms.
void apply_latency(RT64::EnhancementConfiguration& ec, int mode) {
    using Mode = RT64::EnhancementConfiguration::Presentation::Mode;
    ec.presentation.mode = mode == 0 ? Mode::SkipBuffering : Mode::PresentEarly;
    ec.presentation.interpolationReserve = mode == 0 ? -1 : mode == 1 ? 1 : 0;
}

void apply_config(RT64::UserConfiguration& uc, const ultramodern::renderer::GraphicsConfig& cfg, uint32_t window_height) {
    uc.graphicsAPI = to_rt64_api(cfg.api_option);
    uc.developerMode = cfg.developer_mode;
    uc.aspectRatio = (cfg.ar_option == ultramodern::renderer::AspectRatio::Expand)
        ? RT64::UserConfiguration::AspectRatio::Expand
        : RT64::UserConfiguration::AspectRatio::Original;
    uc.antialiasing = to_rt64_msaa(cfg.msaa_option);
    uc.refreshRate = cfg.rr_option == ultramodern::renderer::RefreshRate::Display ? RT64::UserConfiguration::RefreshRate::Display
        : cfg.rr_option == ultramodern::renderer::RefreshRate::Manual ? RT64::UserConfiguration::RefreshRate::Manual
        : RT64::UserConfiguration::RefreshRate::Original;
    uc.refreshRateTarget = cfg.rr_manual_value;
    apply_resolution(uc, cfg, window_height);
}

class Rt64RendererContext final : public ultramodern::renderer::RendererContext {
public:
    Rt64RendererContext(uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
        auto* vi = ultramodern::renderer::get_vi_regs();

        RT64::Application::Core core{};
#if defined(_WIN32)
        core.window = window_handle.window;
#else
        core.window = window_handle;
#endif
        core.HEADER = hw_.header.data();
        core.RDRAM = rdram;
        core.DMEM = hw_.dmem.data();
        core.IMEM = hw_.imem.data();
        core.MI_INTR_REG = &hw_.mi_intr;
        core.DPC_START_REG = &hw_.dpc_start;
        core.DPC_END_REG = &hw_.dpc_end;
        core.DPC_CURRENT_REG = &hw_.dpc_current;
        core.DPC_STATUS_REG = &hw_.dpc_status;
        core.DPC_CLOCK_REG = &hw_.dpc_clock;
        core.DPC_BUFBUSY_REG = &hw_.dpc_bufbusy;
        core.DPC_PIPEBUSY_REG = &hw_.dpc_pipebusy;
        core.DPC_TMEM_REG = &hw_.dpc_tmem;
        core.VI_STATUS_REG = &vi->VI_STATUS_REG;
        core.VI_ORIGIN_REG = &vi->VI_ORIGIN_REG;
        core.VI_WIDTH_REG = &vi->VI_WIDTH_REG;
        core.VI_INTR_REG = &vi->VI_INTR_REG;
        core.VI_V_CURRENT_LINE_REG = &vi->VI_V_CURRENT_LINE_REG;
        core.VI_TIMING_REG = &vi->VI_TIMING_REG;
        core.VI_V_SYNC_REG = &vi->VI_V_SYNC_REG;
        core.VI_H_SYNC_REG = &vi->VI_H_SYNC_REG;
        core.VI_LEAP_REG = &vi->VI_LEAP_REG;
        core.VI_H_START_REG = &vi->VI_H_START_REG;
        core.VI_V_START_REG = &vi->VI_V_START_REG;
        core.VI_V_BURST_REG = &vi->VI_V_BURST_REG;
        core.VI_X_SCALE_REG = &vi->VI_X_SCALE_REG;
        core.VI_Y_SCALE_REG = &vi->VI_Y_SCALE_REG;
        core.checkInterrupts = check_interrupts_noop;

        // Pas de fichier de configuration RT64 : la configuration vient d'ultramodern.
        RT64::ApplicationConfiguration app_config;
        app_config.appId = "TopGearOverdriveRecomp";
        app_config.detectDataPath = false;
        app_config.useConfigurationFile = false;

        // Appele pour chaque image affichee : compteur de --timing-log et menu en jeu par-dessus l'image.
        RT64::SetRenderHooks(nullptr, [](RenderCommandList* list, RenderFramebuffer*) {
            tgo::platform::count_presented_frame();
            tgo::game_menu::draw(list);
        }, [] { tgo::game_menu::detach(); });
        app_ = std::make_unique<RT64::Application>(core, app_config);
        config_ = ultramodern::renderer::get_graphics_config();
        apply_config(app_->userConfig, config_, window_height_);
        app_->userConfig.developerMode = developer_mode;
        app_->enhancementConfig.textureLOD.scale = g_full_texture_detail;
        apply_latency(app_->enhancementConfig, g_latency);
        apply_test_overrides(*app_);
        if (tgo::latency::g_enabled) {
            RT64::SetRenderHookPresent(&latency_present_hook);
        }

#if defined(_WIN32)
        const uint32_t thread_id = window_handle.thread_id;
#else
        const uint32_t thread_id = 0;
#endif
        const auto result = app_->setup(thread_id);
        setup_result = to_um_setup(result);
        chosen_api = to_um_api(app_->chosenGraphicsAPI);
        valid_ = (result == RT64::Application::SetupResult::Success);
        if (!valid_) {
            std::fprintf(stderr, "[tgo] RT64 : echec de l'initialisation (code %d)\n", static_cast<int>(result));
        }
        else {
            std::printf("[tgo] RT64 initialise (API %s)\n",
                chosen_api == UmApi::D3D12 ? "D3D12" : chosen_api == UmApi::Vulkan ? "Vulkan" : "autre");
            // RT64 desactive le MSAA si la carte graphique ne gere pas le nombre d'echantillons demande, et
            // l'ignore sans modifier userConfig si elle ne gere pas les positions d'echantillons.
            disable_unsupported_msaa();
#if defined(_WIN32)
            if (tgo::latency::g_enabled && chosen_api == UmApi::D3D12) {
                g_latency_swap_chain = static_cast<plume::D3D12SwapChain*>(app_->swapChain.get())->d3d;
            }
#endif
            if (app_->userConfig.antialiasing != to_rt64_msaa(config_.msaa_option)) {
                std::fprintf(stderr, "[tgo] MSAA demande non gere par la carte graphique : desactive\n");
            }
            applied_resolution_scale_ = g_resolution_scale;
            applied_texture_detail_ = g_full_texture_detail;
            applied_latency_ = g_latency;
            tgo::game_menu::attach(app_->device.get(), app_->swapChain.get(),
                chosen_api == UmApi::D3D12 ? 0 : chosen_api == UmApi::Vulkan ? 1 : -1, tgo::platform::sdl_window());
            if (!g_texture_dump_directory.empty()) {
                app_->state->dumpingTexturesDirectory = g_texture_dump_directory;
                std::printf("[tgo] Extraction des textures active\n");
            }
            if (!g_texture_pack.empty()) {
                const bool loaded = app_->textureCache->loadReplacementDirectory(RT64::ReplacementDirectory(g_texture_pack));
                std::printf("[tgo] Pack de textures : %s\n", loaded ? "charge" : "echec du chargement");
            }
        }
    }

    ~Rt64RendererContext() override = default;

    bool valid() override { return valid_; }

    bool update_config(const ultramodern::renderer::GraphicsConfig& old_config,
                       const ultramodern::renderer::GraphicsConfig& new_config) override {
        // Multiple de resolution fixe et nettete des textures : hors de GraphicsConfig (menu en jeu).
        const bool extras_changed = applied_resolution_scale_ != g_resolution_scale || applied_texture_detail_ != g_full_texture_detail
            || applied_latency_ != g_latency;
        if (old_config == new_config && !extras_changed) {
            return false;
        }
        applied_resolution_scale_ = g_resolution_scale;
        if (applied_texture_detail_ != g_full_texture_detail) {
            applied_texture_detail_ = g_full_texture_detail;
            app_->enhancementConfig.textureLOD.scale = applied_texture_detail_;
            app_->updateEnhancementConfig();
        }
        if (applied_latency_ != g_latency) {
            applied_latency_ = g_latency;
            apply_latency(app_->enhancementConfig, applied_latency_);
            app_->updateEnhancementConfig();
        }
        // Le changement d'API graphique exige de recreer le contexte : non gere ici.
        const auto old_msaa = app_->userConfig.antialiasing;
        config_ = new_config;
        apply_config(app_->userConfig, config_, window_height_);
        disable_unsupported_msaa();
        app_->updateUserConfig(true);
        if (app_->userConfig.antialiasing != old_msaa) {
            app_->updateMultisampling();
        }
        return true;
    }

    void enable_instant_present() override {
        // Non utilise par ce projet pour l'instant.
    }

    void send_dl(const OSTask* task) override {
        tgo::platform::count_display_list();
        const uint32_t ucode = static_cast<uint32_t>(task->t.ucode) & 0x3FFFFFF;
        const uint32_t ucode_data = static_cast<uint32_t>(task->t.ucode_data) & 0x3FFFFFF;
        const uint32_t dl = static_cast<uint32_t>(task->t.data_ptr) & 0x3FFFFFF;
        // Identification du microcode (F3DEX2/L3DEX2 fifo 2.06) par hash du texte en RDRAM.
        app_->interpreter->loadUCodeGBI(ucode, ucode_data, true);
        RT64::GBI* gbi = app_->interpreter->hleGBI;
        if (gbi == nullptr) {
            // Microcode de tache non reconnu : RT64 crasherait (hleGBI nul). Tache ignoree.
            if (!g_unknown_ucode_logged.exchange(true)) {
                std::fprintf(stderr, "[tgo] RT64 : microcode de tache inconnu (0x%06X / 0x%06X), display list ignoree\n",
                    ucode, ucode_data);
            }
            return;
        }
        // Bascules de microcode en cours de liste (L3DEX2 fifo 2.06) : voir load_ucode_guard.
        install_hooks(app_->interpreter.get(), gbi);
        if (tgo::latency::g_enabled) {
            static uint64_t seq = 0;
            tgo::platform::latency_display_list(++seq);
            app_->processDisplayLists(app_->core.RDRAM, dl, 0, true);
            tgo::latency::event("wl", static_cast<int64_t>(seq), static_cast<int64_t>(app_->state->workloadId));
            return;
        }
        app_->processDisplayLists(app_->core.RDRAM, dl, 0, true);
    }

    void send_dummy_workload(uint32_t) override {
        // Pas de workload factice : RT64 n'en a pas besoin pour ce jeu a ce stade.
    }

    void update_screen() override {
        tgo::platform::log_vi_regs_if_changed();
        if (tgo::latency::g_enabled) {
            tgo::latency::event("vi", ultramodern::renderer::get_vi_regs()->VI_ORIGIN_REG);
        }
        update_window_size();
        app_->updateScreen();
    }

    void shutdown() override {
        if (app_ != nullptr) {
            app_->end();
        }
    }

    uint32_t get_display_framerate() const override {
        const uint32_t rate = app_->appWindow ? app_->appWindow->getRefreshRate() : 0;
        return rate != 0 ? rate : 60;
    }

    float get_resolution_scale() const override { return 1.0f; }

private:
    void disable_unsupported_msaa() {
        if (!app_->device->getCapabilities().sampleLocations) {
            app_->userConfig.antialiasing = RT64::UserConfiguration::Antialiasing::None;
        }
    }

    // Adapte les reglages quand la fenetre change de taille (appele sur le thread graphique).
    void update_window_size() {
        uint32_t width, height;
        {
            std::scoped_lock lock{ app_->sharedQueueResources->configurationMutex };
            width = app_->sharedQueueResources->swapChainWidth;
            height = app_->sharedQueueResources->swapChainHeight;
        }
        if (height != 0) {
            const bool wide = config_.ar_option == ultramodern::renderer::AspectRatio::Expand;
            tgo::widescreen::set_aspect(wide ? static_cast<float>(width) / static_cast<float>(height) : 0.0f);
        }
        if (height == 0 || height == window_height_) {
            return;
        }
        window_height_ = height;
        const int old_supersampling = app_->userConfig.downsampleMultiplier;
        apply_resolution(app_->userConfig, config_, window_height_);
        if (app_->userConfig.downsampleMultiplier != old_supersampling) {
            app_->updateUserConfig(true);
        }
        std::printf("[tgo] Fenetre %ux%u : rendu x%d (%dx%d en course), surechantillonnage x%d, MSAA x%u\n", width, height,
            static_cast<int>(app_->userConfig.resolutionMultiplier),
            320 * static_cast<int>(app_->userConfig.resolutionMultiplier),
            kNativeHeight * static_cast<int>(app_->userConfig.resolutionMultiplier),
            app_->userConfig.downsampleMultiplier, app_->userConfig.msaaSampleCount());
    }

    FakeHardware hw_{};
    ultramodern::renderer::GraphicsConfig config_{};
    uint32_t window_height_ = 720; // remplace par la taille reelle a la premiere image
    std::unique_ptr<RT64::Application> app_;
    bool valid_ = false;
    int applied_resolution_scale_ = 0;
    bool applied_texture_detail_ = false;
    int applied_latency_ = 1;
};

} // namespace

void set_resolution_scale(int scale) {
    g_resolution_scale = scale;
}

void set_full_texture_detail(bool enabled) {
    g_full_texture_detail = enabled;
}

void set_latency(int mode) {
    g_latency = mode;
}

void set_texture_pack(const std::filesystem::path& path) {
    g_texture_pack = path;
}

void set_texture_dump_directory(const std::filesystem::path& path) {
    g_texture_dump_directory = path;
}

std::unique_ptr<ultramodern::renderer::RendererContext> create_rt64_context(
    uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
    return std::make_unique<Rt64RendererContext>(rdram, window_handle, developer_mode);
}

} // namespace tgo::renderer
