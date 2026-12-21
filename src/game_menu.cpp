#include "game_menu.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>

#include "imgui.h"
#include "imgui/imgui_impl_sdl2_custom.h"

// Volk doit etre inclus avant le backend Vulkan d'ImGui.
#include "plume_vulkan.h"
#include "imgui/backends/imgui_impl_vulkan.h"
#if defined(_WIN32)
#   include "plume_d3d12.h"
#   include "imgui/backends/imgui_impl_dx12.h"
#endif

#include "launcher_i18n.hpp"
#include "platform_sdl.hpp"
#include "settings_ui.hpp"

namespace tgo::game_menu {

namespace i18n = launcher::i18n;

using i18n::tr;

namespace {

enum Api { ApiD3D12 = 0, ApiVulkan = 1 };

// Etat partage entre le thread principal (evenements) et le thread de presentation (dessin) : sous g_mutex.
std::mutex g_mutex;
std::atomic_bool g_open = false;
Options g_options;
GraphicsSettings g_settings; // copie de travail modifiee par le menu
bool g_just_opened = false;
bool g_confirm_quit = false;

// Backend ImGui (initialise a la premiere ouverture, sur le thread de presentation).
plume::RenderDevice* g_device = nullptr;
const plume::RenderSwapChain* g_swap_chain = nullptr;
int g_api = -1;
SDL_Window* g_window = nullptr;
ImGuiContext* g_context = nullptr;
bool g_backend_ready = false;
float g_scale = 0.0f;
std::unique_ptr<plume::RenderDescriptorSet> g_descriptor_set; // D3D12 : police d'ImGui
VkDevice g_vk_device = VK_NULL_HANDLE;
VkRenderPass g_vk_render_pass = VK_NULL_HANDLE;

void check_vk(VkResult res) {
    if (res != 0) std::fprintf(stderr, "[tgo] Menu : erreur Vulkan 0x%X\n", static_cast<unsigned>(res));
}

bool init_backend() {
    g_context = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_context);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad |
        ImGuiConfigFlags_NoMouseCursorChange;
    settings_ui::apply_style();
    settings_ui::load_font();
    ImGui_ImplSDL2_InitForOther(g_window);

    switch (g_api) {
#if defined(_WIN32)
        case ApiD3D12: {
            auto* device = static_cast<plume::D3D12Device*>(g_device);
            plume::RenderDescriptorRange range(plume::RenderDescriptorRangeType::TEXTURE, 0, 1);
            g_descriptor_set = device->createDescriptorSet(plume::RenderDescriptorSetDesc(&range, 1));
            auto* set = static_cast<plume::D3D12DescriptorSet*>(g_descriptor_set.get());
            const auto* swap_chain = static_cast<const plume::D3D12SwapChain*>(g_swap_chain);
            ImGui_ImplDX12_InitInfo info;
            info.Device = device->d3d;
            info.CommandQueue = swap_chain->commandQueue->d3d;
            info.NumFramesInFlight = 2;
            info.RTVFormat = swap_chain->nativeFormat;
            info.SrvDescriptorHeap = device->viewHeapAllocator->heap;
            info.LegacySingleSrvCpuDescriptor = device->viewHeapAllocator->getCPUHandleAt(set->viewAllocation.offset);
            info.LegacySingleSrvGpuDescriptor = device->viewHeapAllocator->getGPUHandleAt(set->viewAllocation.offset);
            ImGui_ImplDX12_Init(&info);
            return true;
        }
#endif
        case ApiVulkan: {
            auto* device = static_cast<plume::VulkanDevice*>(g_device);
            const auto* swap_chain = static_cast<const plume::VulkanSwapChain*>(g_swap_chain);
            ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_2, [](const char* name, void* instance) {
                return vkGetInstanceProcAddr(*reinterpret_cast<VkInstance*>(instance), name);
            }, &device->renderInterface->instance);
            g_vk_device = device->vk;
            g_vk_render_pass = plume::VulkanGraphicsPipeline::createRenderPass(device, &swap_chain->pickedSurfaceFormat.format, 1,
                VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT);
            ImGui_ImplVulkan_InitInfo info = {};
            info.Instance = device->renderInterface->instance;
            info.PhysicalDevice = device->physicalDevice;
            info.Device = device->vk;
            info.QueueFamily = swap_chain->commandQueue->familyIndex;
            info.Queue = swap_chain->commandQueue->queue->vk;
            info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
            info.MinImageCount = 2;
            info.ImageCount = 2;
            info.CheckVkResultFn = &check_vk;
            info.PipelineInfoMain.RenderPass = g_vk_render_pass;
            ImGui_ImplVulkan_Init(&info);
            return true;
        }
        default:
            std::fprintf(stderr, "[tgo] Menu en jeu : API graphique non geree\n");
            ImGui_ImplSDL2_Shutdown();
            ImGui::DestroyContext(g_context);
            g_context = nullptr;
            return false;
    }
}

void shutdown_backend() {
    if (!g_backend_ready) return;
    ImGui::SetCurrentContext(g_context);
#if defined(_WIN32)
    if (g_api == ApiD3D12) ImGui_ImplDX12_Shutdown();
#endif
    if (g_api == ApiVulkan) {
        ImGui_ImplVulkan_Shutdown();
        if (g_vk_render_pass != VK_NULL_HANDLE) vkDestroyRenderPass(g_vk_device, g_vk_render_pass, nullptr);
        g_vk_render_pass = VK_NULL_HANDLE;
    }
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext(g_context);
    g_context = nullptr;
    g_descriptor_set.reset();
    g_backend_ready = false;
}

// Enregistre les reglages du menu dans graphics.json sans toucher aux autres (ROM, pack, launcher).
void save_settings() {
    if (g_options.settings_file.empty()) return;
    GraphicsSettings file = load_graphics_settings(g_options.settings_file);
    file.resolution = g_settings.resolution;
    file.supersampling = g_settings.supersampling;
    file.msaa = g_settings.msaa;
    file.texture_detail = g_settings.texture_detail;
    file.aspect = g_settings.aspect;
    file.framerate = g_settings.framerate;
    file.latency = g_settings.latency;
    file.fullscreen = g_settings.fullscreen;
    file.keyboard_player = g_settings.keyboard_player;
    file.volume = g_settings.volume;
    file.controls = g_settings.controls;
    file.language = g_settings.language;
    if (save_graphics_settings(g_options.settings_file, file)) {
        std::printf("[tgo] Menu : reglages enregistres\n");
    }
}

void close_locked() {
    if (!g_open) return;
    g_open = false;
    g_confirm_quit = false;
    save_settings();
}

void build_ui() {
    ImGuiIO& io = ImGui::GetIO();
    const ImVec2 display = io.DisplaySize;
    // Assombrit le jeu en pause.
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), display, IM_COL32(0, 0, 0, 140));

    const float font = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(display.x * 0.94f, font * 46.0f), std::min(display.y * 0.92f, font * 36.0f)));
    if (g_just_opened) {
        ImGui::SetNextWindowFocus();
    }
    ImGui::Begin("###game_menu", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);

    ImGui::PushFont(nullptr, font * 1.5f);
    ImGui::TextUnformatted(tr("Pause"));
    ImGui::PopFont();
    {
        const float w = font * 10.0f;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - w);
        ImGui::SetNextItemWidth(w);
        const i18n::Lang current = i18n::language();
        if (ImGui::BeginCombo("##language", i18n::native_name(current))) {
            for (int i = 0; i < static_cast<int>(i18n::Lang::Count); i++) {
                const auto l = static_cast<i18n::Lang>(i);
                if (ImGui::Selectable(i18n::native_name(l), l == current)) {
                    i18n::set_language(l);
                    g_settings.language = i18n::code(l);
                }
                if (l == current) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("%s", tr("Langue"));
    }

    const float footer = ImGui::GetFrameHeightWithSpacing() * 1.4f + ImGui::GetStyle().ItemSpacing.y * 2.0f;
    if (ImGui::BeginTabBar("##tabs")) {
        const std::string graphics_tab = std::string(tr("Graphismes")) + "###graphics";
        if (ImGui::BeginTabItem(graphics_tab.c_str())) {
            ImGui::BeginChild("##graphics", ImVec2(0, -footer));
            ImGui::SeparatorText(tr("Affichage"));
            const bool was_fullscreen = g_settings.fullscreen;
            bool changed = settings_ui::draw_display(g_settings);
            if (g_settings.fullscreen != was_fullscreen) {
                platform::request_fullscreen(g_settings.fullscreen);
            }
            ImGui::SeparatorText(tr("Qualité de l'image"));
            changed |= settings_ui::draw_quality(g_settings);
            if (changed && g_options.apply_graphics) {
                g_options.apply_graphics(g_settings);
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        const std::string audio_tab = std::string(tr("Son")) + "###audio";
        if (ImGui::BeginTabItem(audio_tab.c_str())) {
            ImGui::BeginChild("##audio", ImVec2(0, -footer));
            if (settings_ui::draw_audio(g_settings)) {
                platform::set_volume(g_settings.volume);
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        const std::string controls_tab = std::string(tr("Contrôles")) + "###controls";
        if (ImGui::BeginTabItem(controls_tab.c_str())) {
            ImGui::BeginChild("##controls", ImVec2(0, -footer));
            if (settings_ui::draw_keyboard_player(g_settings)) {
                platform::set_keyboard_player(g_settings.keyboard_player);
            }
            ImGui::TextDisabled("%s", tr("F5 à F8 : clavier au joueur 1 à 4    F11 : plein écran"));
            if (settings_ui::draw_bindings(g_settings.controls)) {
                platform::set_bindings(g_settings.controls);
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::Separator();
    const float button_w = font * 9.0f;
    const float button_h = ImGui::GetFrameHeight() * 1.4f;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.40f, 0.08f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.92f, 0.50f, 0.15f, 1.0f));
    if (g_just_opened) {
        ImGui::SetKeyboardFocusHere();
    }
    const bool resume = ImGui::Button(tr("Reprendre"), ImVec2(button_w, button_h));
    ImGui::PopStyleColor(2);
    ImGui::SameLine();
    if (ImGui::Button(tr("Quitter le jeu"), ImVec2(button_w, button_h))) {
        g_confirm_quit = true;
        ImGui::OpenPopup("###confirm_quit");
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", tr("Échap ou Back : reprendre"));

    const std::string confirm_title = std::string(tr("Quitter le jeu")) + "###confirm_quit";
    if (ImGui::BeginPopupModal(confirm_title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (!g_confirm_quit) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::TextUnformatted(tr("Quitter le jeu ? La course en cours sera perdue."));
        if (ImGui::Button(tr("Quitter"), ImVec2(button_w, 0))) {
            close_locked();
            platform::request_quit();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Annuler"), ImVec2(button_w, 0))) {
            g_confirm_quit = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::End();
    g_just_opened = false;

    if (resume) {
        close_locked();
    }
}

} // namespace

void configure(Options options) {
    std::lock_guard lock{ g_mutex };
    g_options = std::move(options);
    g_settings = g_options.settings;
    i18n::set_language(i18n::from_code(g_settings.language));
}

bool is_open() { return g_open.load(); }

void open() {
    std::lock_guard lock{ g_mutex };
    if (g_open) return;
    g_settings.fullscreen = platform::is_fullscreen(); // F11 a pu changer le mode
    g_settings.keyboard_player = platform::keyboard_player();
    g_just_opened = true;
    g_confirm_quit = false;
    g_open = true;
}

bool handle_event(const SDL_Event& ev) {
    std::lock_guard lock{ g_mutex };
    if (!g_open) return false;
    if (settings_ui::feed_capture(ev)) return false;
    // Echap ou Back : ferme la confirmation de sortie, sinon le menu.
    if (input::is_menu_event(ev)) {
        if (g_confirm_quit) {
            g_confirm_quit = false; // la fenetre de confirmation se ferme a la prochaine image
            return false;
        }
        else {
            close_locked();
            return true;
        }
    }
    if (g_backend_ready) {
        ImGui::SetCurrentContext(g_context);
        ImGui_ImplSDL2_ProcessEvent(&ev);
    }
    return false;
}

void attach(plume::RenderDevice* device, const plume::RenderSwapChain* swap_chain, int api, SDL_Window* window) {
    std::lock_guard lock{ g_mutex };
    g_device = device;
    g_swap_chain = swap_chain;
    g_api = api;
    g_window = window;
}

void draw(plume::RenderCommandList* list) {
    if (!g_open.load()) return;
    std::lock_guard lock{ g_mutex };
    if (!g_open || g_device == nullptr || g_swap_chain == nullptr || g_window == nullptr) return;
    if (!g_backend_ready) {
        g_backend_ready = init_backend();
        if (!g_backend_ready) {
            g_open = false;
            return;
        }
    }
    ImGui::SetCurrentContext(g_context);

    ImGui_ImplSDL2_NewFrame();
#if defined(_WIN32)
    if (g_api == ApiD3D12) ImGui_ImplDX12_NewFrame();
#endif
    if (g_api == ApiVulkan) ImGui_ImplVulkan_NewFrame();

    // Taille du texte selon la hauteur de l'image (19 px pour 900 lignes, jusqu'a x3 en 4K).
    const float scale = std::clamp(ImGui::GetIO().DisplaySize.y / 900.0f, 1.0f, 3.0f);
    if (scale != g_scale) {
        g_scale = scale;
        settings_ui::apply_style();
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui::GetStyle().FontScaleMain = scale;
    }

    ImGui::NewFrame();
    build_ui();
    ImGui::Render();

    ImDrawData* data = ImGui::GetDrawData();
    if (data == nullptr) return;
#if defined(_WIN32)
    if (g_api == ApiD3D12) {
        auto* d3d_list = static_cast<plume::D3D12CommandList*>(list);
        d3d_list->checkDescriptorHeaps();
        ImGui_ImplDX12_RenderDrawData(data, d3d_list->d3d);
    }
#endif
    if (g_api == ApiVulkan) {
        ImGui_ImplVulkan_RenderDrawData(data, static_cast<plume::VulkanCommandList*>(list)->vk);
    }
}

void detach() {
    std::lock_guard lock{ g_mutex };
    shutdown_backend();
    g_device = nullptr;
    g_swap_chain = nullptr;
}

} // namespace tgo::game_menu
