// Contextes de rendu fournis a ultramodern (renderer::callbacks_t).
#pragma once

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
#endif

} // namespace tgo::renderer
