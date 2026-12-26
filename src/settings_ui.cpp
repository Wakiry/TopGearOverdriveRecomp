#include "settings_ui.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "imgui.h"

#include "launcher_i18n.hpp"

namespace tgo::settings_ui {

namespace i18n = launcher::i18n;

using i18n::tr;
using i18n::trf;
using ultramodern::renderer::Antialiasing;
using ultramodern::renderer::AspectRatio;
namespace fs = std::filesystem;

namespace {

// Libelles des listes deroulantes (cles francaises) : la colonne des libelles prend la largeur du plus long dans
// la langue choisie.
const char* const kComboLabels[] = { "Mode", "Format", "Images par seconde", "Résolution", "Suréchantillonnage",
    "Anticrénelage (MSAA)", "Netteté des textures", "Textures", "Clavier", "Volume" };

float label_column() {
    float w = 0.0f;
    for (const char* key : kComboLabels) w = std::max(w, ImGui::CalcTextSize(tr(key)).x);
    // SameLine compte depuis le bord de la fenetre : marge interieure comprise.
    return ImGui::GetStyle().WindowPadding.x + w + ImGui::GetFontSize() * 1.2f;
}

// Saisie d'une entree : commande, appareil (clavier ou manette) et emplacement vises.
struct Capture {
    bool active = false;
    input::Bindings* target = nullptr;
    int action = 0;
    bool keyboard = true;
    int slot = 0;
    bool changed = false; // une saisie a modifie target depuis le dernier draw_bindings
    std::chrono::steady_clock::time_point ended{};
};
Capture g_capture;

uint32_t g_race_rate = 0;

void end_capture() {
    g_capture.active = false;
    g_capture.ended = std::chrono::steady_clock::now();
}

void assign(const input::Binding& b) {
    auto& table = g_capture.keyboard ? g_capture.target->keyboard : g_capture.target->pad;
    // Une entree ne commande qu'une seule chose : retiree des autres commandes du meme appareil.
    for (int a = 0; a < input::kActionCount; a++) {
        for (int s = 0; s < input::kSlots; s++) {
            if (table[a][s] == b && !(a == g_capture.action && s == g_capture.slot)) {
                table[a][s] = {};
            }
        }
    }
    table[g_capture.action][g_capture.slot] = b;
    g_capture.changed = true;
}

} // namespace

void help_marker(const char* help) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::BeginItemTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
        ImGui::TextUnformatted(tr(help));
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

bool combo(const char* key, int& value, const std::vector<Choice>& choices, const char* help) {
    int current = -1;
    for (size_t i = 0; i < choices.size(); i++) {
        if (choices[i].value == value) {
            current = static_cast<int>(i);
        }
    }
    bool changed = false;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr(key));
    ImGui::SameLine(label_column());
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
    const std::string id = std::string("##") + key;
    if (ImGui::BeginCombo(id.c_str(), current >= 0 ? i18n::tr_or_same(choices[current].label) : "?")) {
        for (size_t i = 0; i < choices.size(); i++) {
            const bool selected = static_cast<int>(i) == current;
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(i18n::tr_or_same(choices[i].label), selected)) {
                changed = value != choices[i].value;
                value = choices[i].value;
            }
            ImGui::PopID();
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (help != nullptr) {
        help_marker(help);
    }
    return changed;
}

void set_race_rate(uint32_t rate) { g_race_rate = rate; }

bool draw_display(GraphicsSettings& s) {
    bool changed = false;
    int fullscreen = s.fullscreen ? 1 : 0;
    if (combo("Mode", fullscreen, { { "Fenêtre", 0 }, { "Plein écran", 1 } }, "F11 bascule en cours de partie.")) {
        s.fullscreen = fullscreen != 0;
        changed = true;
    }
    int aspect = s.aspect == AspectRatio::Expand ? 1 : 0;
    if (combo("Format", aspect, { { "4:3 d'origine", 0 }, { "Écran large", 1 } },
            "Écran large : la course s'élargit au format de la fenêtre (1 et 2 joueurs). Les menus et les courses à 3-4 joueurs restent en 4:3.")) {
        s.aspect = aspect != 0 ? AspectRatio::Expand : AspectRatio::Original;
        changed = true;
    }
    const std::string original_rate = g_race_rate != 0 ? trf("Originale ({0} en course)", { std::to_string(g_race_rate) }) : tr("Originale");
    std::vector<Choice> rates = { { original_rate.c_str(), 0 }, { "30", 30 }, { "60", 60 }, { "120", 120 },
        { "144", 144 }, { "165", 165 }, { "240", 240 }, { "Celle de l'écran", -1 } };
    bool known_rate = false;
    for (const Choice& c : rates) known_rate |= c.value == s.framerate;
    static std::string custom_rate;
    if (!known_rate) {
        custom_rate = std::to_string(s.framerate);
        rates.push_back({ custom_rate.c_str(), s.framerate });
    }
    changed |= combo("Images par seconde", s.framerate, rates,
        "Images intermédiaires calculées entre celles du jeu : plus fluide, vitesse du jeu inchangée. Limité à la fréquence de l'écran.");
    int latency = static_cast<int>(s.latency);
    if (combo("Latence", latency, { { "Normale", 0 }, { "Réduite (conseillé)", 1 }, { "Minimale", 2 } },
            "Délai entre un appui et l'image. Réduite : l'image s'affiche dès qu'elle est prête (environ 15 ms de moins). "
            "Minimale : encore 10 à 15 ms de moins avec des images par seconde au-delà de l'originale, mouvement un peu moins régulier.")) {
        s.latency = static_cast<Latency>(latency);
        changed = true;
    }
    return changed;
}

bool draw_quality(GraphicsSettings& s) {
    bool changed = false;
    changed |= combo("Résolution", s.resolution, { { "Auto (suit la fenêtre)", 0 }, { "Originale (320x240)", 1 },
            { "x2 (640x480)", 2 }, { "x3 (960x720)", 3 }, { "x4 (1280x960)", 4 }, { "x6 (1920x1440)", 6 },
            { "x8 (2560x1920)", 8 } },
        "Auto : le plus grand multiple de 320x240 qui tient dans la fenêtre (x9 en 4K). Une valeur fixe ne change pas "
        "avec la taille de la fenêtre et soulage la carte graphique en plein écran.");
    changed |= combo("Suréchantillonnage", s.supersampling,
        { { "Non (conseillé)", 1 }, { "x2 (4 fois plus de pixels)", 2 }, { "x4 (16 fois plus, très lourd)", 4 } },
        "Calcule l'image plus grande puis la réduit : bords un peu plus lisses, mais beaucoup plus de travail pour la "
        "carte graphique (saccades si elle ne suit pas). Le MSAA suffit en général. Limité automatiquement à 3840x2880.");
    int msaa = static_cast<int>(s.msaa);
    if (combo("Anticrénelage (MSAA)", msaa, { { "Non", static_cast<int>(Antialiasing::None) },
            { "x2", static_cast<int>(Antialiasing::MSAA2X) }, { "x4", static_cast<int>(Antialiasing::MSAA4X) },
            { "x8", static_cast<int>(Antialiasing::MSAA8X) } }, "Lisse les bords des objets.")) {
        s.msaa = static_cast<Antialiasing>(msaa);
        changed = true;
    }
    int detail = s.texture_detail == TextureDetail::Full ? 1 : 0;
    if (combo("Netteté des textures", detail, { { "D'origine", 0 }, { "Maximale", 1 } },
            "Maximale : textures lointaines plus nettes, adaptées à la haute résolution.")) {
        s.texture_detail = detail != 0 ? TextureDetail::Full : TextureDetail::Original;
        changed = true;
    }
    return changed;
}

bool draw_audio(GraphicsSettings& s) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Volume"));
    ImGui::SameLine(label_column());
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
    return ImGui::SliderInt("##volume", &s.volume, 0, 100, "%d %%", ImGuiSliderFlags_AlwaysClamp);
}

bool draw_keyboard_player(GraphicsSettings& s) {
    std::string players[4];
    for (int i = 0; i < 4; i++) players[i] = trf("Joueur {0}", { std::to_string(i + 1) });
    return combo("Clavier", s.keyboard_player, { { players[0].c_str(), 1 }, { players[1].c_str(), 2 },
            { players[2].c_str(), 3 }, { players[3].c_str(), 4 } },
        "En cours de partie, F5 à F8 donnent le clavier au joueur 1 à 4.");
}

bool draw_bindings(input::Bindings& b) {
    bool changed = false;
    if (g_capture.changed && g_capture.target == &b) {
        g_capture.changed = false;
        changed = true;
    }
    // Juste apres une saisie au bouton A de la manette, la navigation verrait le meme appui : clics ignores un instant.
    const bool cooling = std::chrono::steady_clock::now() - g_capture.ended < std::chrono::milliseconds(300);

    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchSame;
    if (ImGui::BeginTable("##bindings", 5, flags)) {
        ImGui::TableSetupColumn(tr("Commande"), ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 7.0f);
        ImGui::TableSetupColumn(tr("Clavier"));
        ImGui::TableSetupColumn("##k2");
        ImGui::TableSetupColumn(tr("Manette"));
        ImGui::TableSetupColumn("##p2");
        ImGui::TableHeadersRow();
        for (int a = 0; a < input::kActionCount; a++) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(input::action_label(static_cast<input::Action>(a)).c_str());
            for (int col = 0; col < 4; col++) {
                ImGui::TableNextColumn();
                const bool keyboard = col < 2;
                const int slot = col % 2;
                const input::Binding& binding = (keyboard ? b.keyboard : b.pad)[a][slot];
                const bool waiting = g_capture.active && g_capture.target == &b && g_capture.action == a &&
                    g_capture.keyboard == keyboard && g_capture.slot == slot;
                std::string text = waiting ? "..." : binding.kind == input::Binding::None ? "-" : input::binding_name(binding);
                text += "##" + std::to_string(a * 4 + col);
                if (ImGui::Button(text.c_str(), ImVec2(-FLT_MIN, 0.0f)) && !cooling && !g_capture.active) {
                    g_capture = Capture{ true, &b, a, keyboard, slot, false, {} };
                    ImGui::OpenPopup("###capture");
                }
            }
        }
        ImGui::EndTable();
    }
    if (ImGui::Button(tr("Par défaut"))) {
        if (!(b == input::default_bindings())) {
            b = input::default_bindings();
            changed = true;
        }
    }

    const std::string title = std::string(tr("Commandes")) + "###capture";
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        if (!g_capture.active) {
            ImGui::CloseCurrentPopup();
        }
        else {
            ImGui::TextUnformatted(input::action_label(static_cast<input::Action>(g_capture.action)).c_str());
            ImGui::Separator();
            ImGui::TextUnformatted(tr(g_capture.keyboard ? "Appuie sur une touche du clavier."
                                                         : "Appuie sur un bouton de la manette ou pousse un stick."));
            ImGui::TextDisabled("%s", tr(g_capture.keyboard ? "Échap : annuler    Suppr : effacer"
                                                            : "Back : annuler    Suppr : effacer"));
        }
        ImGui::EndPopup();
    }
    return changed;
}

void load_font() {
    ImGuiIO& io = ImGui::GetIO();
#if defined(_WIN32)
    // Police de Windows (accents) ; sinon police par defaut d'ImGui, sans accents.
    char* windir = nullptr;
    size_t windir_size = 0;
    const fs::path base = (_dupenv_s(&windir, &windir_size, "WINDIR") == 0 && windir != nullptr) ? fs::path(windir) : fs::path("C:\\Windows");
    std::free(windir);
    const fs::path font = base / "Fonts" / "segoeui.ttf";
    std::error_code ec;
    if (fs::is_regular_file(font, ec) && io.Fonts->AddFontFromFileTTF(font.string().c_str(), 19.0f) != nullptr) {
        return;
    }
#endif
    io.Fonts->AddFontDefault();
}

void apply_style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(20.0f, 16.0f);
    style.FramePadding = ImVec2(8.0f, 4.0f);
    style.ItemSpacing = ImVec2(10.0f, 7.0f);
    style.FrameRounding = 4.0f;
    style.GrabRounding = 4.0f;
    style.PopupRounding = 4.0f;
    ImVec4* c = style.Colors;
    const ImVec4 accent(0.85f, 0.45f, 0.10f, 1.00f); // orange
    c[ImGuiCol_WindowBg] = ImVec4(0.10f, 0.10f, 0.12f, 1.00f);
    c[ImGuiCol_FrameBg] = ImVec4(0.18f, 0.18f, 0.21f, 1.00f);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.26f, 0.26f, 0.30f, 1.00f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.30f, 0.30f, 0.35f, 1.00f);
    c[ImGuiCol_Button] = ImVec4(0.22f, 0.22f, 0.26f, 1.00f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.32f, 0.32f, 0.38f, 1.00f);
    c[ImGuiCol_ButtonActive] = accent;
    c[ImGuiCol_Header] = ImVec4(0.85f, 0.45f, 0.10f, 0.45f);
    c[ImGuiCol_HeaderHovered] = ImVec4(0.85f, 0.45f, 0.10f, 0.70f);
    c[ImGuiCol_HeaderActive] = accent;
    c[ImGuiCol_CheckMark] = accent;
    c[ImGuiCol_SeparatorHovered] = accent;
    c[ImGuiCol_NavCursor] = accent;
    c[ImGuiCol_Text] = ImVec4(0.93f, 0.93f, 0.93f, 1.00f);
}

bool capturing() { return g_capture.active; }

bool feed_capture(const SDL_Event& ev) {
    if (!g_capture.active) {
        return false;
    }
    const bool key_event = ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP || ev.type == SDL_TEXTINPUT;
    const bool pad_event = ev.type == SDL_CONTROLLERBUTTONDOWN || ev.type == SDL_CONTROLLERBUTTONUP ||
        ev.type == SDL_CONTROLLERAXISMOTION;
    if (ev.type == SDL_KEYDOWN && ev.key.repeat == 0) {
        const SDL_Scancode sc = ev.key.keysym.scancode;
        if (sc == SDL_SCANCODE_ESCAPE) {
            end_capture();
            return true;
        }
        if (sc == SDL_SCANCODE_DELETE || sc == SDL_SCANCODE_BACKSPACE) {
            assign({});
            end_capture();
            return true;
        }
    }
    if (ev.type == SDL_CONTROLLERBUTTONDOWN &&
        (ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK || ev.cbutton.button == SDL_CONTROLLER_BUTTON_GUIDE)) {
        end_capture();
        return true;
    }
    if (const auto binding = input::binding_from_event(ev, g_capture.keyboard)) {
        assign(*binding);
        end_capture();
        return true;
    }
    return key_event || pad_event;
}

} // namespace tgo::settings_ui
