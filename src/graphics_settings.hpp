// Reglages graphiques de l'hote : userdata/graphics.json, surcharges par la ligne de commande.
#pragma once

#include <filesystem>

#include <ultramodern/config.hpp>

namespace tgo {

enum class TextureDetail { Original, Full };

struct GraphicsSettings {
    // Auto : suit la hauteur de la fenetre ; Original / Original2x : 1x / 2x la resolution N64.
    ultramodern::renderer::Resolution resolution = ultramodern::renderer::Resolution::Auto;
    // Surechantillonnage : rendu N fois plus fin que la resolution choisie, puis reduit (1, 2 ou 4).
    int supersampling = 1;
    ultramodern::renderer::Antialiasing msaa = ultramodern::renderer::Antialiasing::MSAA4X;
    // Choix des mipmaps. Original : comme en 320x240 ; Full : selon la resolution de rendu (plus net).
    TextureDetail texture_detail = TextureDetail::Full;
    // Original : 4:3 ; Expand : la vue 3D s'elargit au format de la fenetre (course a 1 joueur).
    ultramodern::renderer::AspectRatio aspect = ultramodern::renderer::AspectRatio::Expand;
    // Images affichees par seconde (images intermediaires calculees par RT64, vitesse du jeu inchangee).
    // 0 : cadence du jeu ; -1 : celle de l'ecran ; sinon valeur voulue, limitee a celle de l'ecran.
    int framerate = 60;
};

// Conversions depuis le texte (JSON et ligne de commande). Renvoient false si la valeur est invalide,
// sans modifier out.
bool parse_resolution(const char* text, ultramodern::renderer::Resolution& out); // original | 2x | auto
bool parse_supersampling(const char* text, int& out);                            // 1 | 2 | 4
bool parse_msaa(const char* text, ultramodern::renderer::Antialiasing& out);     // off | 2 | 4 | 8
bool parse_texture_detail(const char* text, TextureDetail& out);                 // original | full
bool parse_aspect(const char* text, ultramodern::renderer::AspectRatio& out);             // original | expand
bool parse_framerate(const char* text, int& out);                                // original | display | 30 a 360

const char* to_text(ultramodern::renderer::AspectRatio value);
const char* to_text(ultramodern::renderer::Resolution value);
const char* to_text(TextureDetail value);
int msaa_samples(ultramodern::renderer::Antialiasing value); // 1 = desactive

// Lit le fichier. S'il n'existe pas, il est cree avec les valeurs par defaut. Une valeur invalide est
// signalee et remplacee par sa valeur par defaut ; un fichier existant n'est jamais reecrit.
GraphicsSettings load_graphics_settings(const std::filesystem::path& path);

} // namespace tgo
