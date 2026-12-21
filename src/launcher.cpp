// Launcher : fenetre SDL + SDL_Renderer, interface ImGui (fournie par RT64 : coeur ImGui et plateforme SDL2
// imgui_impl_sdl2_custom, rendu imgui_impl_sdlrenderer2), selecteurs de fichiers natifs (nativefiledialog-extended).
// La fenetre est fermee avant le demarrage du jeu : SDL est reinitialise ensuite par src/platform_sdl.cpp.
#include "launcher.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include <SDL.h>

#include "imgui.h"
#include "imgui/imgui_impl_sdl2_custom.h"
#include "backends/imgui_impl_sdlrenderer2.h"
#include "nfd.h"

#include "texture_pack/build_pack.hpp"

// Chemin en UTF-8 pour les messages (path::string() leve une exception hors de la page de code ANSI).
static std::string path_text(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace tgo::launcher {

namespace fs = std::filesystem;
using ultramodern::renderer::Antialiasing;
using ultramodern::renderer::AspectRatio;
using ultramodern::renderer::Resolution;

namespace {

struct Choice {
    const char* label;
    int value;
};

// Liste deroulante sur des valeurs entieres. Renvoie true si la valeur a change.
bool combo(const char* label, int& value, const std::vector<Choice>& choices, const char* help) {
    int current = -1;
    for (size_t i = 0; i < choices.size(); i++) {
        if (choices[i].value == value) {
            current = static_cast<int>(i);
        }
    }
    bool changed = false;
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetFontSize() * 13.0f);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
    const std::string id = std::string("##") + label;
    if (ImGui::BeginCombo(id.c_str(), current >= 0 ? choices[current].label : "?")) {
        for (size_t i = 0; i < choices.size(); i++) {
            const bool selected = static_cast<int>(i) == current;
            if (ImGui::Selectable(choices[i].label, selected)) {
                value = choices[i].value;
                changed = true;
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    if (help != nullptr) {
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::BeginItemTooltip()) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 28.0f);
            ImGui::TextUnformatted(help);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    return changed;
}

std::optional<fs::path> open_file(const nfdu8filteritem_t* filters, nfdfiltersize_t count) {
    nfdu8char_t* out = nullptr;
    if (NFD_OpenDialogU8(&out, filters, count, nullptr) != NFD_OKAY) {
        return std::nullopt;
    }
    fs::path path = path_from_utf8(out);
    NFD_FreePathU8(out);
    return path;
}

std::optional<fs::path> pick_folder() {
    nfdu8char_t* out = nullptr;
    if (NFD_PickFolderU8(&out, nullptr) != NFD_OKAY) {
        return std::nullopt;
    }
    fs::path path = path_from_utf8(out);
    NFD_FreePathU8(out);
    return path;
}

bool default_pack_present(const fs::path& userdata) {
    std::error_code ec;
    return fs::is_regular_file(userdata / "textures" / "rt64.json", ec) || fs::is_regular_file(userdata / "textures.rtz", ec);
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

// Fabrication du pack HD dans un thread : extraction des textures (le jeu relance en fenetres reduites), puis
// agrandissement par IA (Real-ESRGAN, livre dans realesrgan/ a cote de l'exe) et assemblage du pack RT64.
class PackJob {
public:
    ~PackJob() { stop(); }

    static fs::path upscaler(const fs::path& exe) { return exe.parent_path() / "realesrgan" / "realesrgan-ncnn-vulkan.exe"; }

    void start(const fs::path& exe, const fs::path& rom, const fs::path& userdata) {
        stop();
        cancel_ = false;
        running_ = true;
        {
            std::lock_guard lock{ mutex_ };
            step_ = "Préparation";
            fraction_ = 0.0f;
            message_.clear();
            succeeded_ = false;
        }
        start_time_ = std::chrono::steady_clock::now();
        thread_ = std::thread([this, exe, rom, userdata] { run(exe, rom, userdata); });
    }
    void stop() {
        cancel_ = true;
        if (thread_.joinable()) thread_.join();
        running_ = false;
    }
    void cancel() { cancel_ = true; }
    bool running() const { return running_; }
    bool cancelling() const { return cancel_ && running_; }
    void status(std::string& step, float& fraction, std::string& message, bool& succeeded) {
        std::lock_guard lock{ mutex_ };
        step = step_;
        fraction = fraction_;
        message = message_;
        succeeded = succeeded_;
    }
    double elapsed() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time_).count();
    }

private:
    void set(const std::string& step, float fraction) {
        std::lock_guard lock{ mutex_ };
        step_ = step;
        fraction_ = fraction;
    }
    void finish(bool ok, const std::string& message) {
        std::lock_guard lock{ mutex_ };
        succeeded_ = ok;
        message_ = message;
        running_ = false;
    }

    void run(const fs::path& exe, const fs::path& rom, const fs::path& userdata) {
        const texture_pack::BuildPackResult r = texture_pack::build_pack(exe, rom, userdata,
            [this](const std::string& step, float fraction) { set(step, fraction); }, &cancel_);
        finish(r.ok, r.message);
    }

    std::thread thread_;
    std::atomic<bool> cancel_{ false };
    std::atomic<bool> running_{ false };
    std::mutex mutex_;
    std::string step_, message_;
    float fraction_ = 0.0f;
    bool succeeded_ = false;
    std::chrono::steady_clock::time_point start_time_{};
};

const ImVec4 kGood(0.45f, 0.85f, 0.45f, 1.0f);
const ImVec4 kBad(0.95f, 0.40f, 0.35f, 1.0f);

} // namespace

Result run(GraphicsSettings& settings, const Context& context) {
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "[tgo] Launcher : SDL_Init : %s\n", SDL_GetError());
        return Result::Play; // pas de launcher : le jeu demarre avec les reglages du fichier
    }
    const std::string title = context.game_name + " - Launcher";
    // Tailles en points (mise a l'echelle de Windows comprise), limitees a la zone utile de l'ecran.
    int width = 780, height = 930;
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(0, &usable) == 0) {
        width = std::min(width, usable.w - 40);
        height = std::min(height, usable.h - 60);
    }
    SDL_Window* window = SDL_CreateWindow(title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
        SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE);
    SDL_Renderer* renderer = window != nullptr
        ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (renderer == nullptr) {
        std::fprintf(stderr, "[tgo] Launcher : fenetre impossible : %s\n", SDL_GetError());
        if (window != nullptr) SDL_DestroyWindow(window);
        SDL_Quit();
        return Result::Play;
    }
    SDL_SetWindowMinimumSize(window, 600, 560);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // pas de imgui.ini
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    apply_style();
    load_font();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);
    NFD_Init();

    // ROM
    std::optional<fs::path> rom;
    if (!settings.rom.empty()) {
        const fs::path chosen = path_from_utf8(settings.rom);
        if (context.rom_ok(chosen)) {
            rom = chosen;
        }
    }
    if (!rom) {
        rom = context.detected_rom;
    }
    std::string rom_error;

    // Pack de textures : 0 pack par defaut (userdata), 1 textures d'origine, 2 autre pack.
    int pack_mode = settings.texture_pack == "auto" ? 0 : settings.texture_pack == "off" ? 1 : 2;
    std::string pack_path = pack_mode == 2 ? settings.texture_pack : std::string{};

    Result result = Result::Quit;
    bool running = true;
    PackJob pack_job;
    bool pack_was_running = false;
    bool pack_succeeded = false;
    std::string pack_message;
    bool play_requested = false;
    bool ui_busy = false; // liste deroulante ouverte ou element actif a l'image precedente
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL2_ProcessEvent(&ev);
            // Entree / Start : jouer ; Echap : quitter (sauf liste ouverte ou champ actif : ImGui s'en sert).
            const bool key_down = ev.type == SDL_KEYDOWN && ev.key.repeat == 0;
            if (!ui_busy && key_down && (ev.key.keysym.scancode == SDL_SCANCODE_RETURN || ev.key.keysym.scancode == SDL_SCANCODE_KP_ENTER)) {
                play_requested = true;
            }
            if (!ui_busy && ev.type == SDL_CONTROLLERBUTTONDOWN && ev.cbutton.button == SDL_CONTROLLER_BUTTON_START) {
                play_requested = true;
            }
            if (!ui_busy && key_down && ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                running = false;
            }
            if (ev.type == SDL_QUIT ||
                (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_CLOSE)) {
                running = false;
            }
        }
        if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
            SDL_Delay(20);
            continue;
        }
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

        ImGui::PushFont(nullptr, ImGui::GetFontSize() * 1.6f);
        ImGui::TextUnformatted("Top Gear Overdrive");
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", context.game_name.c_str());

        // --- ROM ---
        ImGui::SeparatorText("ROM");
        if (rom) {
            ImGui::TextColored(kGood, "Reconnue :");
            ImGui::SameLine();
            ImGui::TextUnformatted(path_to_utf8(rom->filename()).c_str());
        }
        else {
            ImGui::TextColored(kBad, "Introuvable : choisis le fichier de ta ROM (.z64, .n64 ou .v64).");
        }
        if (ImGui::Button("Choisir la ROM...")) {
            static const nfdu8filteritem_t filters[] = { { "ROM Nintendo 64", "z64,n64,v64" } };
            if (auto chosen = open_file(filters, 1)) {
                if (context.rom_ok(*chosen)) {
                    rom = *chosen;
                    settings.rom = path_to_utf8(*chosen);
                    rom_error.clear();
                }
                else {
                    rom_error = "Ce fichier n'est pas la ROM attendue (" + context.game_name + ").";
                }
            }
        }
        if (!rom_error.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kBad, "%s", rom_error.c_str());
        }

        // --- Affichage ---
        ImGui::SeparatorText("Affichage");
        int fullscreen = settings.fullscreen ? 1 : 0;
        if (combo("Mode", fullscreen, { { "Fenêtre", 0 }, { "Plein écran", 1 } }, "F11 bascule en cours de partie.")) {
            settings.fullscreen = fullscreen != 0;
        }
        int aspect = settings.aspect == AspectRatio::Expand ? 1 : 0;
        if (combo("Format", aspect, { { "4:3 d'origine", 0 }, { "Écran large", 1 } },
                "Écran large : la course s'élargit au format de la fenêtre (1 et 2 joueurs). Les menus et les courses à 3-4 joueurs restent en 4:3.")) {
            settings.aspect = aspect != 0 ? AspectRatio::Expand : AspectRatio::Original;
        }
        std::vector<Choice> rates = { { "Originale (25 en course)", 0 }, { "30", 30 }, { "60", 60 }, { "120", 120 },
            { "144", 144 }, { "165", 165 }, { "240", 240 }, { "Celle de l'écran", -1 } };
        bool known_rate = false;
        for (const Choice& c : rates) known_rate |= c.value == settings.framerate;
        static std::string custom_rate;
        if (!known_rate) {
            custom_rate = std::to_string(settings.framerate);
            rates.push_back({ custom_rate.c_str(), settings.framerate });
        }
        combo("Images par seconde", settings.framerate, rates,
            "Images intermédiaires calculées entre celles du jeu : plus fluide, vitesse du jeu inchangée. Limité à la fréquence de l'écran.");

        // --- Qualite ---
        ImGui::SeparatorText("Qualité de l'image");
        combo("Résolution", settings.resolution, { { "Auto (suit la fenêtre)", 0 }, { "Originale (320x240)", 1 },
                { "x2 (640x480)", 2 }, { "x3 (960x720)", 3 }, { "x4 (1280x960)", 4 }, { "x6 (1920x1440)", 6 },
                { "x8 (2560x1920)", 8 } },
            "Auto : le plus grand multiple de 320x240 qui tient dans la fenêtre (x9 en 4K). Une valeur fixe ne change pas "
            "avec la taille de la fenêtre et soulage la carte graphique en plein écran.");
        combo("Suréchantillonnage", settings.supersampling,
            { { "Non (conseillé)", 1 }, { "x2 (4 fois plus de pixels)", 2 }, { "x4 (16 fois plus, très lourd)", 4 } },
            "Calcule l'image plus grande puis la réduit : bords un peu plus lisses, mais beaucoup plus de travail pour la "
            "carte graphique (saccades si elle ne suit pas). Le MSAA suffit en général. Limité automatiquement à 3840x2880.");
        int msaa = static_cast<int>(settings.msaa);
        if (combo("Anticrénelage (MSAA)", msaa, { { "Non", static_cast<int>(Antialiasing::None) },
                { "x2", static_cast<int>(Antialiasing::MSAA2X) }, { "x4", static_cast<int>(Antialiasing::MSAA4X) },
                { "x8", static_cast<int>(Antialiasing::MSAA8X) } }, "Lisse les bords des objets.")) {
            settings.msaa = static_cast<Antialiasing>(msaa);
        }
        int detail = settings.texture_detail == TextureDetail::Full ? 1 : 0;
        if (combo("Netteté des textures", detail, { { "D'origine", 0 }, { "Maximale", 1 } },
                "Maximale : textures lointaines plus nettes, adaptées à la haute résolution.")) {
            settings.texture_detail = detail != 0 ? TextureDetail::Full : TextureDetail::Original;
        }

        // --- Textures ---
        ImGui::SeparatorText("Textures");
        const bool pack_present = default_pack_present(context.userdata);
        combo("Textures", pack_mode, { { "Pack HD (userdata/textures)", 0 }, { "D'origine", 1 }, { "Autre pack...", 2 } },
            "Pack HD : textures refaites, chargées depuis userdata/textures/ (ou userdata/textures.rtz).");
        if (pack_mode == 0 && !pack_job.running()) {
            if (pack_present) {
                ImGui::TextColored(kGood, "Pack trouvé.");
            }
            else {
                ImGui::TextColored(kBad, "Aucun pack dans userdata/textures/ : textures d'origine.");
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!rom);
            if (ImGui::Button(pack_present ? "Refaire le pack HD..." : "Créer le pack HD...")) {
                ImGui::OpenPopup("Créer le pack HD");
            }
            ImGui::EndDisabled();
        }
        if (pack_job.running()) {
            std::string step, message;
            float fraction = 0.0f;
            bool succeeded = false;
            pack_job.status(step, fraction, message, succeeded);
            const int seconds = static_cast<int>(pack_job.elapsed());
            char overlay[64];
            std::snprintf(overlay, sizeof(overlay), "%d %%  (%d min %02d s)", static_cast<int>(fraction * 100.0f),
                seconds / 60, seconds % 60);
            ImGui::ProgressBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 7.0f, 0.0f), overlay);
            ImGui::SameLine();
            ImGui::BeginDisabled(pack_job.cancelling());
            if (ImGui::Button("Arrêter")) {
                pack_job.cancel();
            }
            ImGui::EndDisabled();
            ImGui::TextDisabled("%s", pack_job.cancelling() ? "Arrêt en cours..." : step.c_str());
            pack_was_running = true;
        }
        else if (pack_was_running) {
            pack_was_running = false;
            std::string step;
            float fraction = 0.0f;
            pack_job.status(step, fraction, pack_message, pack_succeeded);
            pack_job.stop();
            if (pack_succeeded) {
                pack_mode = 0;
            }
        }
        if (!pack_message.empty() && !pack_job.running()) {
            ImGui::TextColored(pack_succeeded ? kGood : kBad, "%s", pack_message.c_str());
        }
        if (ImGui::BeginPopupModal("Créer le pack HD", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted("Le pack HD est fabriqué sur ce PC, à partir de ta ROM :");
            ImGui::BulletText("le jeu se lance tout seul plusieurs fois, en fenêtres réduites, pour visiter toutes les "
                "pistes, voitures et menus (environ 15 à 30 min) ;");
            ImGui::BulletText("puis l'IA agrandit chaque texture (quelques minutes, carte graphique compatible Vulkan).");
            std::error_code ec;
            if (!fs::is_regular_file(PackJob::upscaler(context.executable), ec)) {
                ImGui::TextColored(kBad, "Outil d'IA introuvable (dossier realesrgan à côté du jeu) : les textures seront "
                    "seulement agrandies, sans IA.");
            }
            if (pack_present) {
                ImGui::TextColored(kBad, "Le pack actuel (userdata/textures) sera remplacé.");
            }
            ImGui::TextUnformatted("Le PC reste utilisable, mais il travaille beaucoup pendant ce temps. "
                "Les images obtenues viennent de la ROM : ne les partage pas.");
            ImGui::PopTextWrapPos();
            ImGui::Separator();
            if (ImGui::Button("Commencer", ImVec2(ImGui::GetFontSize() * 8.0f, 0.0f))) {
                pack_message.clear();
                pack_job.start(context.executable, *rom, context.userdata);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Annuler", ImVec2(ImGui::GetFontSize() * 8.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        else if (pack_mode == 2) {
            if (ImGui::Button("Dossier...")) {
                if (auto folder = pick_folder()) pack_path = path_to_utf8(*folder);
            }
            ImGui::SameLine();
            if (ImGui::Button("Fichier .rtz...")) {
                static const nfdu8filteritem_t filters[] = { { "Pack RT64", "rtz" } };
                if (auto file = open_file(filters, 1)) pack_path = path_to_utf8(*file);
            }
            ImGui::SameLine();
            ImGui::TextWrapped("%s", pack_path.empty() ? "(aucun pack choisi)" : pack_path.c_str());
        }

        // --- Controles ---
        ImGui::SeparatorText("Contrôles");
        combo("Clavier", settings.keyboard_player, { { "Joueur 1", 1 }, { "Joueur 2", 2 }, { "Joueur 3", 3 }, { "Joueur 4", 4 } },
            "En cours de partie, F5 à F8 donnent le clavier au joueur 1 à 4.");
        int pads = 0;
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (SDL_IsGameController(i)) {
                const char* name = SDL_GameControllerNameForIndex(i);
                ImGui::BulletText("Manette %d : %s", ++pads, name != nullptr ? name : "?");
            }
        }
        if (pads == 0) {
            ImGui::TextDisabled("Aucune manette branchée (elles peuvent être branchées plus tard).");
        }
        ImGui::TextDisabled("Les manettes deviennent les joueurs 1 à 4 dans l'ordre de branchement.");
        if (ImGui::TreeNodeEx("Touches du clavier", ImGuiTreeNodeFlags_DefaultOpen)) {
            // Touches lues par position (src/platform_sdl.cpp) : nom affiche selon la disposition du clavier.
            const auto key = [](SDL_Scancode sc) { return std::string(SDL_GetKeyName(SDL_GetKeyFromScancode(sc))); };
            const std::string line1 = "Flèches : diriger    " + key(SDL_SCANCODE_X) + " : A    " + key(SDL_SCANCODE_C) + " : B    " +
                key(SDL_SCANCODE_Z) + " : Z    Entrée : Start";
            const std::string line2 = key(SDL_SCANCODE_A) + " / " + key(SDL_SCANCODE_S) + " : L / R    " +
                key(SDL_SCANCODE_I) + " " + key(SDL_SCANCODE_J) + " " + key(SDL_SCANCODE_K) + " " + key(SDL_SCANCODE_L) +
                " : boutons C    " + key(SDL_SCANCODE_T) + " " + key(SDL_SCANCODE_F) + " " + key(SDL_SCANCODE_G) + " " +
                key(SDL_SCANCODE_H) + " : croix";
            ImGui::TextUnformatted(line1.c_str());
            ImGui::TextUnformatted(line2.c_str());
            ImGui::TextDisabled("F5 à F8 : clavier au joueur 1 à 4    F11 : plein écran");
            ImGui::TreePop();
        }

        // --- Bas de page ---
        ImGui::Separator();
        ImGui::Checkbox("Afficher ce launcher au démarrage", &settings.launcher);
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::BeginItemTooltip()) {
            ImGui::TextUnformatted("Sinon, maintenir Maj au lancement pour le rouvrir.");
            ImGui::EndTooltip();
        }
        const float button_w = ImGui::GetFontSize() * 9.0f;
        const float button_h = ImGui::GetFrameHeight() * 1.4f;
        if (ImGui::Button("Réglages par défaut")) {
            const GraphicsSettings defaults{};
            const std::string keep_rom = settings.rom;
            const bool keep_launcher = settings.launcher;
            settings = defaults;
            settings.rom = keep_rom;
            settings.launcher = keep_launcher;
            pack_mode = 0;
            pack_path.clear();
        }
        ImGui::SameLine(ImGui::GetContentRegionMax().x - button_w * 2.0f - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::Button("Quitter", ImVec2(button_w, button_h))) {
            running = false;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!rom || pack_job.running());
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.40f, 0.08f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.92f, 0.50f, 0.15f, 1.0f));
        if (ImGui::Button("Jouer", ImVec2(button_w, button_h)) || (play_requested && rom && !pack_job.running())) {
            result = Result::Play;
            running = false;
        }
        ImGui::PopStyleColor(2);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::TextDisabled("Entrée ou Start : jouer");
        play_requested = false;
        ui_busy = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);

        ImGui::End();
        ImGui::Render();
        // Ecran mis a l'echelle (125 %, 150 %...) : ImGui travaille en points, SDL agrandit au rendu (polices
        // deja rasterisees a cette densite par ImGui).
        SDL_RenderSetScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColor(renderer, 26, 26, 31, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
    }

    if (result == Result::Play) {
        settings.texture_pack = pack_mode == 0 ? "auto" : pack_mode == 1 ? "off" : (pack_path.empty() ? "auto" : pack_path);
        settings.rom = rom ? path_to_utf8(*rom) : std::string{};
        if (context.detected_rom && rom && *rom == *context.detected_rom) {
            settings.rom.clear(); // ROM trouvee dans baserom/ : rien a retenir
        }
        if (save_graphics_settings(context.settings_file, settings)) {
            std::printf("[tgo] Launcher : reglages enregistres dans %s\n", path_text(context.settings_file).c_str());
        }
    }

    NFD_Quit();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}

} // namespace tgo::launcher
