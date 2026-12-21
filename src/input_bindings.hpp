// Commandes configurables : pour chaque commande N64, jusqu'a deux touches du clavier et deux entrees de manette.
// Touches lues par position (scancode SDL) : la disposition du clavier (AZERTY...) ne change que leur nom affiche.
// Enregistrees dans graphics.json ("controls"), modifiables dans le launcher et dans le menu en jeu.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include <SDL.h>

namespace tgo::input {

enum class Action : int {
    StickUp, StickDown, StickLeft, StickRight,
    A, B, Z, Start, L, R,
    CUp, CDown, CLeft, CRight,
    DUp, DDown, DLeft, DRight,
    Count
};
constexpr int kActionCount = static_cast<int>(Action::Count);
constexpr int kSlots = 2;

struct Binding {
    enum Kind : uint8_t { None, Key, Button, AxisPlus, AxisMinus };
    Kind kind = None;
    int code = 0; // SDL_Scancode, SDL_GameControllerButton ou SDL_GameControllerAxis
    bool operator==(const Binding&) const = default;
};

using Slots = std::array<Binding, kSlots>;

struct Bindings {
    std::array<Slots, kActionCount> keyboard{};
    std::array<Slots, kActionCount> pad{};
    bool operator==(const Bindings&) const = default;
};

Bindings default_bindings();

// Nom de la commande dans graphics.json ("stick_up", "a", "c_left"...).
const char* action_id(Action a);
// Libelle affiche (cle francaise pour i18n::tr, ou texte universel comme "A").
std::string action_label(Action a);

// Texte stable pour graphics.json ("key:Return", "button:leftshoulder", "axis:+lefttrigger") et relecture.
std::string binding_id(const Binding& b);
bool parse_binding(const std::string& text, Binding& out);
// Nom affiche : touche selon la disposition du clavier, boutons facon Xbox (A, B, LB, RT, LS →...).
std::string binding_name(const Binding& b);

// Etat lu pour un joueur, ajoute a pad (boutons N64 en masque OSContPad, stick de -1 a 1).
struct PadInput {
    uint16_t buttons = 0;
    float x = 0.0f;
    float y = 0.0f;
};
void read_keyboard(const Bindings& b, const Uint8* keys, PadInput& pad);
void read_controller(const Bindings& b, SDL_GameController* c, PadInput& pad);

// Saisie d'une nouvelle entree : renvoie l'entree correspondant a l'evenement (touche, bouton de manette ou axe
// pousse a fond), sinon rien. Echap, F5 a F8, F11 et le bouton Back/Guide (menu) sont reserves.
std::optional<Binding> binding_from_event(const SDL_Event& ev, bool keyboard);

// Touche ou bouton reserve a l'ouverture du menu en jeu.
bool is_menu_event(const SDL_Event& ev);

} // namespace tgo::input
