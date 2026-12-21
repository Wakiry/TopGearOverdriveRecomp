// Fenetre, entrees et audio via SDL2 (fourni par external/RT64/src/contrib/mupen64plus-win32-deps).
#pragma once

#include <ultramodern/ultramodern.hpp>
#include <ultramodern/input.hpp>

#include "input_bindings.hpp"

namespace tgo::platform {

struct WindowOptions {
    const char* title = "Top Gear Overdrive";
    int width = 1280;
    int height = 720;
    bool fullscreen = false; // plein ecran (bureau) ; F11 bascule en cours de partie
    bool hidden = false;     // extraction des textures : fenetre invisible (ni ecran ni barre des taches)
};

void set_window_options(const WindowOptions& options);

// Joueur (1 a 4) commande par le clavier ; 1 par defaut, F5 a F8 en cours de partie. Les manettes prennent les joueurs
// 1 a 4 dans l'ordre de branchement ; clavier et manette d'un meme joueur s'additionnent.
void set_keyboard_player(int player);
int keyboard_player(); // 1 a 4

// Commandes clavier et manette (graphics.json "controls"), modifiables a tout moment (menu en jeu).
void set_bindings(const input::Bindings& bindings);
// Volume general, 0 a 100 %.
void set_volume(int percent);
// Plein ecran : etat actuel de la fenetre et demande depuis n'importe quel thread (appliquee par le thread principal).
bool is_fullscreen();
void request_fullscreen(bool fullscreen);
// Fenetre du jeu (nullptr avant sa creation) : menu en jeu.
SDL_Window* sdl_window();

// Callbacks gfx (create_gfx / create_window / update_gfx) appeles par recomp::start
// sur le thread principal. update_gfx pompe les evenements SDL.
ultramodern::gfx_callbacks_t gfx_callbacks();
ultramodern::input::callbacks_t input_callbacks();
ultramodern::audio_callbacks_t audio_callbacks();

// Fonction appelee une fois depuis le thread principal (boucle de recomp::start)
// quand au moins min_vis interruptions VI ont eu lieu. Sert a lancer le jeu :
// ultramodern ne pose son mode VI factice (necessaire pour que update_vi()
// prenne en compte osViSetEvent) que tant que le jeu n'est pas demarre.
void set_start_hook(void (*hook)(), uint32_t min_vis);

// A brancher sur ultramodern::events::callbacks_t::vi_callback (thread VI).
void on_vi();

// Sonde de cadence (option --timing-log) : une ligne [timing] par seconde reelle.
// set_probe_rdram est appele a l'init du jeu ; count_display_list par les renderers.
void enable_timing_probe(bool enabled);
void set_probe_rdram(uint8_t* rdram);
void count_display_list();
void count_presented_frame(); // images affichees, intermediaires comprises
// Lignes G_LINE3D (L3DEX2) : appele par le renderer RT64 pour chaque ligne recue,
// drawn = la ligne a produit des triangles (non rejetee par le clipping).
void count_l3d_line(bool drawn);
// Sous --timing-log : journalise les registres VI transmis au renderer quand ils changent
// (appele par le renderer avant chaque presentation).
void log_vi_regs_if_changed();
// Mesure de latence (TGO_LATENCY_LOG, src/latency_probe.hpp) : display list recue par le renderer (journal dl et
// detection du curseur de menu qui bouge), changement de selection d'un menu.
void latency_display_list(uint64_t seq);
void latency_cursor_changed(uint8_t* rdram, uint32_t obj);

// Arret automatique apres N millisecondes (0 = desactive). Pour les tests courts.
void set_auto_quit_ms(uint32_t ms);

// Pilotage automatique (extraction des textures, src/texture_pack/extract.cpp), depuis n'importe quel thread :
// entrees ajoutees a celles du joueur 1, demande d'arret, RDRAM du jeu (nullptr avant le demarrage).
void set_scripted_input(uint16_t buttons, float x, float y);
void request_quit();
uint8_t* game_rdram();

void shutdown();

} // namespace tgo::platform
