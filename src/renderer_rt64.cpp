// Contexte de rendu RT64 pour ultramodern (code hote du projet).
// RT64 en premier : dxcapi.h a besoin de <Windows.h> complet (IUnknown, IStream),
// or ultramodern/renderer_context.hpp definit WIN32_LEAN_AND_MEAN avant de
// l'inclure.
#include "hle/rt64_application.h"
#include "hle/rt64_interpreter.h"
#include "gbi/rt64_gbi_rdp.h"
#include "gbi/rt64_gbi_l3dex2.h"

#include "renderer.hpp"
#include "platform_sdl.hpp"

#include <array>
#include <atomic>
#include <cstdio>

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

// --- Microcode L3DEX2 fifo 2.06 (notes/crash-collision-eu.md) ---------------------
// Le jeu bascule en cours de display list vers L3DEX2 (gSPLoadUcode, func_8000E638
// de ren_n64) puis revient a F3DEX2 (func_8000ECA8). La base de microcodes de RT64
// connait le texte de ce L3DEX2 (meme hash que "L3DEX2.fifo 2.05") mais pas son
// segment data 2.06 : getGBIForUCode renvoie nullptr et Interpreter::processDisplayLists
// dereference hleGBI nul a la commande suivante (crash 0xC0000005, 1re collision).
// Sans toucher au sous-module RT64, on remplace le handler G_LOAD_UCODE des GBI
// actifs : le L3DEX2 2.06 est reconnu par hash et route vers le GBI L3DEX2 de RT64 ;
// tout autre microcode inconnu est ignore (on garde le GBI courant) au lieu de crasher.
constexpr uint8_t kLoadUcodeOp = 0xDD;            // F3DEX2_G_LOAD_UCODE
constexpr uint32_t kUcodeAddressMask = 0xFFFFF8;  // identique a Interpreter::loadUCodeGBI
constexpr uint32_t kRdramSize = 0x800000;
constexpr uint32_t kL3dex2TextSize = 0x1190;
constexpr uint32_t kL3dex2DataSize = 0x3F0;
constexpr uint64_t kL3dex2TextHash = 0xA2F9906594260FD4ULL;     // = L3DEX2.fifo 2.05 (base RT64)
constexpr uint64_t kL3dex2Fifo206DataHash = 0x56A837AB6D5BB446ULL; // absent de la base RT64

std::atomic<bool> g_unknown_ucode_logged{false};

bool is_l3dex2_fifo_206(const uint8_t* rdram, uint32_t text, uint32_t data) {
    if (text + kL3dex2TextSize > kRdramSize || data + kL3dex2DataSize > kRdramSize) {
        return false;
    }
    // Meme convention que GBIManager::getGBIForUCode : hash des octets bruts de la RDRAM hote.
    return XXH3_64bits(rdram + data, kL3dex2DataSize) == kL3dex2Fifo206DataHash &&
           XXH3_64bits(rdram + text, kL3dex2TextSize) == kL3dex2TextHash;
}

void load_ucode_hook(RT64::State* state, RT64::DisplayList** dl);

void install_load_ucode_hook(RT64::GBI* gbi) {
    if (gbi != nullptr && gbi->map[kLoadUcodeOp] != &load_ucode_hook) {
        gbi->map[kLoadUcodeOp] = &load_ucode_hook;
    }
}

RT64::GBI* get_l3dex2_gbi(RT64::Interpreter* interp) {
    // Meme construction que GBIManager::getGBIForUCode pour GBIUCode::L3DEX2.
    RT64::GBI& gbi = interp->gbiManager.gbiCache[static_cast<uint32_t>(RT64::GBIUCode::L3DEX2)];
    if (gbi.ucode == RT64::GBIUCode::Unknown) {
        gbi.ucode = RT64::GBIUCode::L3DEX2;
        RT64::GBI_RDP::setup(&gbi, true);
        RT64::GBI_L3DEX2::setup(&gbi);
    }
    gbi.flags = RT64::GBIFlags{};
    install_load_ucode_hook(&gbi);
    return &gbi;
}

void load_ucode_hook(RT64::State* state, RT64::DisplayList** dl) {
    RT64::Interpreter* interp = state->ext.interpreter;
    const uint32_t text_raw = (*dl)->w1;
    const uint32_t data_raw = state->microcode.half1;
    const uint32_t text = text_raw & kUcodeAddressMask;
    const uint32_t data = data_raw & kUcodeAddressMask;

    if (is_l3dex2_fifo_206(state->RDRAM, text, data)) {
        // Equivalent de Interpreter::loadUCodeGBI(text, data, false) avec le GBI L3DEX2.
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) {
            std::printf("[tgo] RT64 : bascule vers L3DEX2 fifo 2.06 (texte 0x%06X, data 0x%06X) prise en charge\n",
                text, data);
        }
        state->flush();
        RT64::GBI* gbi = get_l3dex2_gbi(interp);
        interp->hleGBI = gbi;
        state->rsp->setGBI(gbi);
        interp->UCode.textAddress = text;
        interp->UCode.dataAddress = data;
        if (gbi->resetFromLoad != nullptr) {
            gbi->resetFromLoad(state);
        }
        return;
    }

    RT64::GBI* prev_gbi = interp->hleGBI;
    const auto prev_ucode = interp->UCode;
    interp->loadUCodeGBI(text_raw, data_raw, false);
    if (interp->hleGBI == nullptr) {
        // Garde-fou : microcode inconnu, on conserve le GBI courant plutot que de crasher.
        if (!g_unknown_ucode_logged.exchange(true)) {
            std::fprintf(stderr, "[tgo] RT64 : microcode inconnu (texte 0x%06X, data 0x%06X), GBI courant conserve\n",
                text, data);
        }
        interp->hleGBI = prev_gbi;
        interp->UCode = prev_ucode;
        if (prev_gbi != nullptr) {
            state->rsp->setGBI(prev_gbi);
        }
        return;
    }
    install_load_ucode_hook(interp->hleGBI);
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

void apply_config(RT64::UserConfiguration& uc, const ultramodern::renderer::GraphicsConfig& cfg) {
    uc.graphicsAPI = to_rt64_api(cfg.api_option);
    uc.developerMode = cfg.developer_mode;
    uc.antialiasing = to_rt64_msaa(cfg.msaa_option);
    switch (cfg.res_option) {
        case ultramodern::renderer::Resolution::Original:
            uc.resolution = RT64::UserConfiguration::Resolution::Manual;
            uc.resolutionMultiplier = 1.0;
            break;
        case ultramodern::renderer::Resolution::Original2x:
            uc.resolution = RT64::UserConfiguration::Resolution::Manual;
            uc.resolutionMultiplier = 2.0;
            break;
        default:
            uc.resolution = RT64::UserConfiguration::Resolution::WindowIntegerScale;
            break;
    }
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

        app_ = std::make_unique<RT64::Application>(core, app_config);
        apply_config(app_->userConfig, ultramodern::renderer::get_graphics_config());
        app_->userConfig.developerMode = developer_mode;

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
        }
    }

    ~Rt64RendererContext() override = default;

    bool valid() override { return valid_; }

    bool update_config(const ultramodern::renderer::GraphicsConfig& old_config,
                       const ultramodern::renderer::GraphicsConfig& new_config) override {
        if (old_config == new_config) {
            return false;
        }
        // Le changement d'API graphique exige de recreer le contexte : non gere ici.
        apply_config(app_->userConfig, new_config);
        app_->updateUserConfig(true);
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
        // Bascules de microcode en cours de liste (L3DEX2 fifo 2.06) : voir load_ucode_hook.
        install_load_ucode_hook(gbi);
        app_->processDisplayLists(app_->core.RDRAM, dl, 0, true);
    }

    void send_dummy_workload(uint32_t) override {
        // Pas de workload factice : RT64 n'en a pas besoin pour ce jeu a ce stade.
    }

    void update_screen() override {
        tgo::platform::log_vi_regs_if_changed();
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
    FakeHardware hw_{};
    std::unique_ptr<RT64::Application> app_;
    bool valid_ = false;
};

} // namespace

std::unique_ptr<ultramodern::renderer::RendererContext> create_rt64_context(
    uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode) {
    return std::make_unique<Rt64RendererContext>(rdram, window_handle, developer_mode);
}

} // namespace tgo::renderer
