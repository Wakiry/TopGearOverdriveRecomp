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

#include "launcher_i18n.hpp"
#include "settings_ui.hpp"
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

using i18n::tr;
using i18n::trf;

using settings_ui::combo;

namespace {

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
            step_ = texture_pack::BuildStep{};
            fraction_ = 0.0f;
            result_ = texture_pack::BuildPackResult{};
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
    void status(texture_pack::BuildStep& step, float& fraction, texture_pack::BuildPackResult& result) {
        std::lock_guard lock{ mutex_ };
        step = step_;
        fraction = fraction_;
        result = result_;
    }
    double elapsed() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time_).count();
    }

private:
    void set(const texture_pack::BuildStep& step, float fraction) {
        std::lock_guard lock{ mutex_ };
        step_ = step;
        fraction_ = fraction;
    }
    void finish(const texture_pack::BuildPackResult& result) {
        std::lock_guard lock{ mutex_ };
        result_ = result;
        running_ = false;
    }

    void run(const fs::path& exe, const fs::path& rom, const fs::path& userdata) {
        const texture_pack::BuildPackResult r = texture_pack::build_pack(exe, rom, userdata,
            [this](const texture_pack::BuildStep& step, float fraction) { set(step, fraction); }, &cancel_);
        finish(r);
    }

    std::thread thread_;
    std::atomic<bool> cancel_{ false };
    std::atomic<bool> running_{ false };
    std::mutex mutex_;
    texture_pack::BuildStep step_;
    texture_pack::BuildPackResult result_;
    float fraction_ = 0.0f;
    std::chrono::steady_clock::time_point start_time_{};
};

// Etape du pack HD dans la langue choisie.
std::string step_text(const texture_pack::BuildStep& s) {
    using K = texture_pack::BuildStep;
    switch (s.kind) {
        case K::Extracting: return trf("Extraction des textures : {0} / {1} parties jouées", { std::to_string(s.done), std::to_string(s.total) });
        case K::Reading: return tr("Lecture des textures");
        case K::Analysing: return tr("Analyse (mipmaps, raccords)");
        case K::PreparingAi: return tr("Préparation de l'IA");
        case K::Upscaling: return trf("Agrandissement par IA ({0} images)", { std::to_string(s.total) });
        case K::Assembling: return tr("Assemblage des textures");
        case K::Mipmaps: return tr("Niveaux réduits (mipmaps)");
        case K::Indexing: return tr("Index du pack");
        case K::Done: return tr("Terminé");
        default: return tr("Préparation");
    }
}

// Resultat du pack HD dans la langue choisie.
std::string result_text(const texture_pack::BuildPackResult& r) {
    using O = texture_pack::BuildPackResult;
    switch (r.outcome) {
        case O::Created:
            return trf(r.used_ai ? "Pack HD créé en {0} min." : "Pack HD créé en {0} min (sans IA : outil realesrgan absent, agrandissement simple).",
                { std::to_string(r.minutes) });
        case O::Completed:
            return trf(r.used_ai ? "Pack HD complété en {0} min : {1} textures ajoutées, {2} déjà présentes."
                : "Pack HD complété en {0} min : {1} textures ajoutées, {2} déjà présentes (sans IA : outil realesrgan absent).",
                { std::to_string(r.minutes), std::to_string(r.added), std::to_string(r.present) });
        case O::UpToDate: return tr("Le pack HD contient déjà toutes les textures de cette ROM.");
        case O::Cancelled: return tr("Fabrication arrêtée.");
        case O::ExtractFailed: return trf("Extraction impossible : {0}", { r.detail });
        default: return trf("Fabrication impossible : {0}", { r.detail });
    }
}

const ImVec4 kGood(0.45f, 0.85f, 0.45f, 1.0f);
const ImVec4 kBad(0.95f, 0.40f, 0.35f, 1.0f);

} // namespace

Result run(GraphicsSettings& settings, const Context& context, std::optional<fs::path>& rom) {
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "[tgo] Launcher : SDL_Init : %s\n", SDL_GetError());
        return Result::Play; // pas de launcher : le jeu demarre avec les reglages du fichier
    }
    const std::string title = "Top Gear Overdrive - Launcher";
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
    settings_ui::apply_style();
    settings_ui::load_font();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);
    NFD_Init();

    i18n::set_language(i18n::from_code(settings.language));
    const std::string initial_language = settings.language;

    // ROM : la region affichee et la cadence d'origine (25 ou 30 images par seconde) suivent le fichier choisi.
    std::optional<RomInfo> rom_info;
    auto select_rom = [&](const std::optional<fs::path>& path, std::optional<RomInfo> info) {
        rom = path;
        rom_info = std::move(info);
        settings_ui::set_race_rate(rom_info ? rom_info->race_rate : 0);
    };
    select_rom(rom, rom ? context.identify(*rom) : std::nullopt);
    // ROM proposees dans la liste : celles de baserom/ et celle de depart.
    struct KnownRom {
        fs::path path;
        RomInfo info;
    };
    std::vector<KnownRom> known_roms;
    auto add_known_rom = [&known_roms](const fs::path& path, const std::optional<RomInfo>& info) {
        std::error_code ec;
        const bool known = std::any_of(known_roms.begin(), known_roms.end(),
            [&](const KnownRom& k) { return k.path == path || fs::equivalent(k.path, path, ec); });
        if (info && !known) known_roms.push_back({ path, *info });
    };
    for (const fs::path& found : context.found_roms) add_known_rom(found, context.identify(found));
    if (rom) add_known_rom(*rom, rom_info);
    bool rom_error = false;

    // Pack de textures : 0 pack par defaut (userdata), 1 textures d'origine, 2 autre pack.
    int pack_mode = settings.texture_pack == "auto" ? 0 : settings.texture_pack == "off" ? 1 : 2;
    std::string pack_path = pack_mode == 2 ? settings.texture_pack : std::string{};

    // Manettes ouvertes : leurs evenements servent a la saisie des commandes.
    std::vector<SDL_GameController*> controllers;
    auto open_controllers = [&controllers] {
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (!SDL_IsGameController(i)) continue;
            const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
            bool open = false;
            for (SDL_GameController* c : controllers) open |= SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c)) == id;
            if (!open) {
                if (SDL_GameController* c = SDL_GameControllerOpen(i)) controllers.push_back(c);
            }
        }
    };
    open_controllers();

    Result result = Result::Quit;
    bool running = true;
    PackJob pack_job;
    bool pack_was_running = false;
    bool pack_succeeded = false;
    bool pack_has_result = false;
    texture_pack::BuildPackResult pack_result;
    bool play_requested = false;
    bool ui_busy = false; // liste deroulante ouverte ou element actif a l'image precedente
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_CONTROLLERDEVICEADDED) {
                open_controllers();
            }
            if (ev.type == SDL_CONTROLLERDEVICEREMOVED) {
                for (auto it = controllers.begin(); it != controllers.end(); ++it) {
                    if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(*it)) == ev.cdevice.which) {
                        SDL_GameControllerClose(*it);
                        controllers.erase(it);
                        break;
                    }
                }
            }
            // Saisie d'une commande : l'evenement ne va ni a ImGui ni aux raccourcis du launcher.
            if (settings_ui::feed_capture(ev)) {
                continue;
            }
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
        ImGui::TextDisabled("%s", rom_info ? tr(rom_info->region.c_str()) : "");
        {
            // Langue : changement immediat, enregistre avec les autres reglages.
            const float w = ImGui::GetFontSize() * 10.0f;
            ImGui::SameLine(ImGui::GetContentRegionMax().x - w);
            ImGui::SetNextItemWidth(w);
            const i18n::Lang current = i18n::language();
            if (ImGui::BeginCombo("##language", i18n::native_name(current))) {
                for (int i = 0; i < static_cast<int>(i18n::Lang::Count); i++) {
                    const auto l = static_cast<i18n::Lang>(i);
                    if (ImGui::Selectable(i18n::native_name(l), l == current)) {
                        i18n::set_language(l);
                        settings.language = i18n::code(l);
                    }
                    if (l == current) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", tr("Langue"));
        }

        // --- ROM ---
        ImGui::SeparatorText("ROM");
        if (rom) {
            ImGui::TextColored(kGood, "%s", tr("Reconnue :"));
            ImGui::SameLine();
            ImGui::TextUnformatted((path_to_utf8(rom->filename()) + "  -  " + tr(rom_info->region.c_str())).c_str());
        }
        else {
            ImGui::TextColored(kBad, "%s", tr("Introuvable : choisis le fichier de ta ROM (.z64, .n64 ou .v64)."));
        }
        // Region changeable d'un clic quand plusieurs ROM sont disponibles (pas pendant la fabrication du pack).
        ImGui::BeginDisabled(pack_job.running());
        if (known_roms.size() > 1) {
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
            if (ImGui::BeginCombo("##region", rom_info ? tr(rom_info->region.c_str()) : "?")) {
                for (size_t i = 0; i < known_roms.size(); i++) {
                    const KnownRom& k = known_roms[i];
                    ImGui::PushID(static_cast<int>(i));
                    if (ImGui::Selectable(tr(k.info.region.c_str()), rom && *rom == k.path)) {
                        select_rom(k.path, k.info);
                        rom_error = false;
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", tr("Version du jeu"));
            ImGui::SameLine();
        }
        if (ImGui::Button(tr("Choisir la ROM..."))) {
            const nfdu8filteritem_t filters[] = { { tr("ROM Nintendo 64"), "z64,n64,v64" } };
            if (auto chosen = open_file(filters, 1)) {
                if (const auto info = context.identify(*chosen)) {
                    select_rom(*chosen, info);
                    add_known_rom(*chosen, info);
                    rom_error = false;
                }
                else {
                    rom_error = true;
                }
            }
        }
        ImGui::EndDisabled();
        if (rom_error) {
            ImGui::TextColored(kBad, "%s", tr("Ce fichier n'est pas une ROM reconnue de Top Gear Overdrive (Europe, États-Unis ou Japon)."));
        }

        // --- Affichage ---
        ImGui::SeparatorText(tr("Affichage"));
        settings_ui::draw_display(settings);

        // --- Qualite ---
        ImGui::SeparatorText(tr("Qualité de l'image"));
        settings_ui::draw_quality(settings);

        // --- Textures ---
        ImGui::SeparatorText(tr("Textures"));
        const bool pack_present = default_pack_present(context.userdata);
        combo("Textures", pack_mode, { { "Pack HD (userdata/textures)", 0 }, { "D'origine", 1 }, { "Autre pack...", 2 } },
            "Pack HD : textures refaites, chargées depuis userdata/textures/ (ou userdata/textures.rtz).");
        if (pack_mode == 0 && !pack_job.running()) {
            if (pack_present) {
                ImGui::TextColored(kGood, "%s", tr("Pack trouvé."));
            }
            else {
                ImGui::TextColored(kBad, "%s", tr("Aucun pack dans userdata/textures/ : textures d'origine."));
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!rom);
            if (ImGui::Button(tr(pack_present ? "Compléter le pack HD..." : "Créer le pack HD..."))) {
                ImGui::OpenPopup("###pack_popup");
            }
            ImGui::EndDisabled();
        }
        if (pack_job.running()) {
            texture_pack::BuildStep step;
            texture_pack::BuildPackResult unused;
            float fraction = 0.0f;
            pack_job.status(step, fraction, unused);
            const int seconds = static_cast<int>(pack_job.elapsed());
            char sec[8];
            std::snprintf(sec, sizeof(sec), "%02d", seconds % 60);
            const std::string overlay = trf("{0} %  ({1} min {2} s)",
                { std::to_string(static_cast<int>(fraction * 100.0f)), std::to_string(seconds / 60), sec });
            ImGui::ProgressBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 7.0f, 0.0f), overlay.c_str());
            ImGui::SameLine();
            ImGui::BeginDisabled(pack_job.cancelling());
            if (ImGui::Button(tr("Arrêter"))) {
                pack_job.cancel();
            }
            ImGui::EndDisabled();
            ImGui::TextDisabled("%s", pack_job.cancelling() ? tr("Arrêt en cours...") : step_text(step).c_str());
            pack_was_running = true;
        }
        else if (pack_was_running) {
            pack_was_running = false;
            texture_pack::BuildStep step;
            float fraction = 0.0f;
            pack_job.status(step, fraction, pack_result);
            pack_job.stop();
            pack_succeeded = pack_result.ok;
            pack_has_result = true;
            if (pack_succeeded) {
                pack_mode = 0;
            }
        }
        if (pack_has_result && !pack_job.running()) {
            ImGui::TextColored(pack_succeeded ? kGood : kBad, "%s", result_text(pack_result).c_str());
        }
        const std::string popup_title = std::string(tr("Créer le pack HD")) + "###pack_popup";
        if (ImGui::BeginPopupModal(popup_title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted(tr("Le pack HD est fabriqué sur ce PC, à partir de ta ROM :"));
            ImGui::Bullet(); // BulletText ne va pas a la ligne
            ImGui::TextUnformatted(tr("le jeu se lance tout seul plusieurs fois, en arrière-plan, pour visiter toutes les "
                "pistes, voitures et menus (environ 15 à 30 min) ;"));
            ImGui::Bullet();
            ImGui::TextUnformatted(tr("puis l'IA agrandit chaque texture (quelques minutes, carte graphique compatible Vulkan)."));
            std::error_code ec;
            if (!fs::is_regular_file(PackJob::upscaler(context.executable), ec)) {
                ImGui::TextColored(kBad, "%s", tr("Outil d'IA introuvable (dossier realesrgan à côté du jeu) : les textures seront "
                    "seulement agrandies, sans IA."));
            }
            if (pack_present) {
                ImGui::TextUnformatted(tr("Le pack actuel (userdata/textures) est conservé : seules les textures qui lui manquent sont "
                    "ajoutées. Un même pack sert aux versions Europe, États-Unis et Japon."));
            }
            ImGui::TextUnformatted(tr("Le PC reste utilisable, mais il travaille beaucoup pendant ce temps. "
                "Les images obtenues viennent de la ROM : ne les partage pas."));
            ImGui::PopTextWrapPos();
            ImGui::Separator();
            if (ImGui::Button(tr("Commencer"), ImVec2(ImGui::GetFontSize() * 8.0f, 0.0f))) {
                pack_has_result = false;
                pack_job.start(context.executable, *rom, context.userdata);
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Annuler"), ImVec2(ImGui::GetFontSize() * 8.0f, 0.0f)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        else if (pack_mode == 2) {
            if (ImGui::Button(tr("Dossier..."))) {
                if (auto folder = pick_folder()) pack_path = path_to_utf8(*folder);
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Fichier .rtz..."))) {
                const nfdu8filteritem_t filters[] = { { tr("Pack RT64"), "rtz" } };
                if (auto file = open_file(filters, 1)) pack_path = path_to_utf8(*file);
            }
            ImGui::SameLine();
            ImGui::TextWrapped("%s", pack_path.empty() ? tr("(aucun pack choisi)") : pack_path.c_str());
        }

        // --- Controles ---
        ImGui::SeparatorText(tr("Contrôles"));
        settings_ui::draw_keyboard_player(settings);
        int pads = 0;
        for (int i = 0; i < SDL_NumJoysticks(); i++) {
            if (SDL_IsGameController(i)) {
                const char* name = SDL_GameControllerNameForIndex(i);
                ImGui::BulletText("%s", trf("Manette {0} : {1}", { std::to_string(++pads), name != nullptr ? name : "?" }).c_str());
            }
        }
        if (pads == 0) {
            ImGui::TextDisabled("%s", tr("Aucune manette branchée (elles peuvent être branchées plus tard)."));
        }
        ImGui::TextDisabled("%s", tr("Les manettes deviennent les joueurs 1 à 4 dans l'ordre de branchement."));
        const std::string keys_title = std::string(tr("Commandes")) + "###keys";
        if (ImGui::TreeNodeEx(keys_title.c_str())) {
            settings_ui::draw_bindings(settings.controls);
            ImGui::TreePop();
        }
        ImGui::TextDisabled("%s", tr("F5 à F8 : clavier au joueur 1 à 4    F11 : plein écran"));
        ImGui::TextDisabled("%s", tr("En jeu, Échap ou Back : pause et réglages"));

        // --- Son ---
        ImGui::SeparatorText(tr("Son"));
        settings_ui::draw_audio(settings);

        // --- Bas de page ---
        ImGui::Separator();
        const std::string show_label = std::string(tr("Afficher ce launcher au démarrage")) + "###show_launcher";
        ImGui::Checkbox(show_label.c_str(), &settings.launcher);
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::BeginItemTooltip()) {
            ImGui::TextUnformatted(tr("Sinon, maintenir Maj au lancement pour le rouvrir."));
            ImGui::EndTooltip();
        }
        const float button_w = ImGui::GetFontSize() * 9.0f;
        const float button_h = ImGui::GetFrameHeight() * 1.4f;
        if (ImGui::Button(tr("Réglages par défaut"))) {
            const GraphicsSettings defaults{};
            const std::string keep_rom = settings.rom;
            const std::string keep_language = settings.language;
            const bool keep_launcher = settings.launcher;
            settings = defaults;
            settings.rom = keep_rom;
            settings.language = keep_language;
            settings.launcher = keep_launcher;
            pack_mode = 0;
            pack_path.clear();
        }
        ImGui::SameLine(ImGui::GetContentRegionMax().x - button_w * 2.0f - ImGui::GetStyle().ItemSpacing.x);
        if (ImGui::Button(tr("Quitter"), ImVec2(button_w, button_h))) {
            running = false;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!rom || pack_job.running());
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.40f, 0.08f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.92f, 0.50f, 0.15f, 1.0f));
        if (ImGui::Button(tr("Jouer"), ImVec2(button_w, button_h)) || (play_requested && rom && !pack_job.running())) {
            result = Result::Play;
            running = false;
        }
        ImGui::PopStyleColor(2);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Dummy(ImVec2(0, 0));
        ImGui::TextDisabled("%s", tr("Entrée ou Start : jouer"));
        play_requested = false;
        ui_busy = ImGui::IsAnyItemActive() || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) || settings_ui::capturing();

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
        if (rom && !(context.command_line_rom && *rom == *context.command_line_rom)) { // --game : ne change pas le choix enregistre
            const bool preferred = !context.found_roms.empty() && *rom == context.found_roms.front();
            settings.rom = preferred ? std::string{} : path_to_utf8(*rom); // choix par defaut dans baserom/ : rien a retenir
        }
        if (save_graphics_settings(context.settings_file, settings)) {
            std::printf("[tgo] Launcher : reglages enregistres dans %s\n", path_text(context.settings_file).c_str());
        }
    }
    else if (settings.language != initial_language) {
        // Quitter abandonne les reglages, sauf la langue choisie.
        GraphicsSettings saved = load_graphics_settings(context.settings_file);
        saved.language = settings.language;
        save_graphics_settings(context.settings_file, saved);
    }

    for (SDL_GameController* c : controllers) SDL_GameControllerClose(c);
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
