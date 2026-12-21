// Contextes de rendu fournis a ultramodern (renderer::callbacks_t).
#pragma once

#include <filesystem>
#include <memory>
#include <ultramodern/renderer_context.hpp>

namespace tgo::renderer {

// Renderer vide : accepte les display lists sans rien dessiner (J3, tests sans GPU).
std::unique_ptr<ultramodern::renderer::RendererContext> create_null_context(
    uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode);

#if TGO_HAS_RT64
// Renderer RT64 (HLE F3DEX2/L3DEX2), D3D12 ou Vulkan.
std::unique_ptr<ultramodern::renderer::RendererContext> create_rt64_context(
    uint8_t* rdram, ultramodern::renderer::WindowHandle window_handle, bool developer_mode);

// Resolution fixe : multiple de l'image N64 (0 = suit la fenetre). A appeler avant create_rt64_context.
void set_resolution_scale(int scale);

// Mipmaps choisis selon la resolution de rendu au lieu de 320x240. A appeler avant create_rt64_context.
void set_full_texture_detail(bool enabled);

// Latence d'affichage (tgo::Latency : 0 normale, 1 reduite, 2 minimale). Modifiable en cours de partie.
void set_latency(int mode);

// Pack de textures RT64 (dossier contenant rt64.json, ou fichier .rtz). A appeler avant create_rt64_context.
void set_texture_pack(const std::filesystem::path& path);

// Enregistre chaque texture rencontree dans ce dossier (PNG + donnees RT64). A appeler avant create_rt64_context.
void set_texture_dump_directory(const std::filesystem::path& path);
#endif

} // namespace tgo::renderer
