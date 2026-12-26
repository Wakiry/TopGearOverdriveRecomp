// Elements ImGui communs au launcher (src/launcher.cpp) et au menu en jeu (src/game_menu.cpp) : listes de reglages
// traduites et tableau des commandes avec saisie d'une nouvelle touche ou d'un nouveau bouton.
#pragma once

#include <cstdint>
#include <vector>

#include <SDL.h>

#include "graphics_settings.hpp"

namespace tgo::settings_ui {

struct Choice {
    const char* label; // cle francaise (traduite a l'affichage) ou texte universel ("x2", "60")
    int value;
};

// Style (sombre, accent orange) et police Segoe UI 19 px, sur le contexte ImGui courant.
void apply_style();
void load_font();

// Liste deroulante : libelle a gauche (colonne commune), aide (?) a droite. Textes francais, traduits a l'affichage.
bool combo(const char* key, int& value, const std::vector<Choice>& choices, const char* help);
// Point d'interrogation avec bulle d'aide (texte francais).
void help_marker(const char* help);

// Images par seconde du jeu en course (25 en EU, 30 en US et JP ; 0 : inconnu), affichees avec la cadence originale.
void set_race_rate(uint32_t rate);

// Sections de reglages ; renvoient true si un reglage a change.
bool draw_display(GraphicsSettings& s);  // mode, format, images par seconde
bool draw_quality(GraphicsSettings& s);  // resolution, surechantillonnage, MSAA, nettete
bool draw_audio(GraphicsSettings& s);    // volume
bool draw_keyboard_player(GraphicsSettings& s);
bool draw_bindings(input::Bindings& b);  // tableau des commandes (clic : nouvelle touche ou nouveau bouton)

// Saisie en cours d'une touche ou d'un bouton : les evenements SDL doivent d'abord passer par feed_capture,
// qui renvoie true s'il les a utilises (ils ne doivent alors pas aller a ImGui ni au jeu).
bool capturing();
bool feed_capture(const SDL_Event& ev);

} // namespace tgo::settings_ui
