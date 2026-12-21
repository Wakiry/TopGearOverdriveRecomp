// Menu en jeu (Echap ou bouton Back/Guide) : met le jeu en pause et permet de changer les graphismes, le son et les
// commandes sans repasser par le launcher. Dessine avec ImGui par-dessus l'image de RT64 (render hooks), sur le
// thread de presentation de RT64 ; les evenements SDL viennent du thread principal (src/platform_sdl.cpp).
#pragma once

#include <filesystem>
#include <functional>

#include <SDL.h>

#include "graphics_settings.hpp"

namespace plume {
struct RenderDevice;
struct RenderSwapChain;
struct RenderCommandList;
} // namespace plume

namespace tgo::game_menu {

struct Options {
    GraphicsSettings settings;           // reglages en cours (ligne de commande comprise)
    std::filesystem::path settings_file; // graphics.json : reglages du menu enregistres a sa fermeture ; vide : non
    // Applique les reglages graphiques (appele depuis le thread de presentation, a chaque changement).
    std::function<void(const GraphicsSettings&)> apply_graphics;
};
void configure(Options options);

// Thread principal.
bool is_open();
void open();
// Evenement SDL pendant que le menu est ouvert ; renvoie true si le menu doit se fermer (Echap/Back hors saisie).
bool handle_event(const SDL_Event& ev);

// Renderer RT64 (src/renderer_rt64.cpp). api : 0 D3D12, 1 Vulkan.
void attach(plume::RenderDevice* device, const plume::RenderSwapChain* swap_chain, int api, SDL_Window* window);
void draw(plume::RenderCommandList* list); // render hook, apres l'image du jeu
void detach();                            // avant la destruction du device

} // namespace tgo::game_menu
