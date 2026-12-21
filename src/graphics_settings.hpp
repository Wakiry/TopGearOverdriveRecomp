// Reglages de l'hote : userdata/graphics.json (graphismes, pack de textures, plein ecran, clavier, launcher, ROM,
// langue, volume, commandes),
// surcharges par la ligne de commande. Le launcher (src/launcher.cpp) les modifie et les enregistre.
#pragma once

#include <filesystem>
#include <string>

#include <ultramodern/config.hpp>

#include "input_bindings.hpp"

namespace tgo {

enum class TextureDetail { Original, Full };
// Latence d'affichage (notes/input-latency.md). Normal : RT64 d'origine (image montree au VI suivant, reserve d'une
// demi-image du jeu en images intermediaires). Reduced : image montree des qu'elle est calculee, reserve d'une image
// intermediaire. Minimal : sans reserve (un peu moins regulier).
enum class Latency { Normal, Reduced, Minimal };

struct GraphicsSettings {
    // 0 : suit la hauteur de la fenetre (auto) ; sinon multiple fixe de l'image N64 (1 = 320x240, 2, 3, 4, 6, 8).
    int resolution = 0;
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
    Latency latency = Latency::Reduced;
    // Pack de textures : "auto" (userdata/textures/ ou userdata/textures.rtz s'il existe), "off", ou un chemin.
    std::string texture_pack = "auto";
    bool fullscreen = false;   // fenetre plein ecran (F11 en cours de partie)
    int keyboard_player = 1;   // joueur commande par le clavier (1 a 4)
    bool launcher = true;      // launcher affiche au lancement sans option
    std::string rom;           // ROM choisie dans le launcher ; vide : recherche dans baserom/
    std::string language;      // langue du launcher (fr, en, de, es, it, pt-BR, nl, pl, ru) ; vide : celle de Windows
    int volume = 100;          // volume general, 0 a 100 %
    input::Bindings controls = input::default_bindings(); // commandes clavier et manette ("controls")
};

// Conversions depuis le texte (JSON et ligne de commande). Renvoient false si la valeur est invalide,
// sans modifier out.
bool parse_resolution(const char* text, int& out); // auto | original | 2x 3x 4x 6x 8x (ou x2, 2...)
bool parse_supersampling(const char* text, int& out);                            // 1 | 2 | 4
bool parse_msaa(const char* text, ultramodern::renderer::Antialiasing& out);     // off | 2 | 4 | 8
bool parse_texture_detail(const char* text, TextureDetail& out);                 // original | full
bool parse_aspect(const char* text, ultramodern::renderer::AspectRatio& out);             // original | expand
bool parse_framerate(const char* text, int& out);                                // original | display | 30 a 360
bool parse_latency(const char* text, Latency& out);                              // normal | reduced | minimal

const char* to_text(ultramodern::renderer::AspectRatio value);
std::string resolution_text(int resolution); // auto | original | <n>x
const char* to_text(TextureDetail value);
const char* to_text(Latency value);
int msaa_samples(ultramodern::renderer::Antialiasing value); // 1 = desactive
std::string framerate_text(int framerate);                   // original | display | nombre

// Lit le fichier. S'il n'existe pas, il est cree avec les valeurs par defaut. Une valeur invalide est
// signalee et remplacee par sa valeur par defaut ; un fichier existant n'est jamais reecrit.
GraphicsSettings load_graphics_settings(const std::filesystem::path& path);

// Ecrit tous les reglages (launcher). Renvoie false si l'ecriture echoue.
bool save_graphics_settings(const std::filesystem::path& path, const GraphicsSettings& settings);

} // namespace tgo
