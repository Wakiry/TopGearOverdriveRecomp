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

namespace {

struct Choice {
    const char* label;
    int value;
};

// Libelles des listes deroulantes (cles francaises) : la colonne des libelles prend la largeur du plus long dans
// la langue choisie.
const char* const kComboLabels[] = { "Mode", "Format", "Images par seconde", "Résolution", "Suréchantillonnage",
    "Anticrénelage (MSAA)", "Netteté des textures", "Textures", "Clavier" };

float label_column() {
    float w = 0.0f;
    for (const char* key : kComboLabels) w = std::max(w, ImGui::CalcTextSize(tr(key)).x);
    // SameLine compte depuis le bord de la fenetre : marge interieure comprise.
    return ImGui::GetStyle().WindowPadding.x + w + ImGui::GetFontSize() * 1.2f;
}

// Liste deroulante sur des valeurs entieres. key, choix et aide : textes francais, traduits a l'affichage.
// Renvoie true si la valeur a change.
bool combo(const char* key, int& value, const std::vector<Choice>& choices, const char* help) {
    int current = -1;
    for (size_t i = 0; i < choices.size(); i++) {
        if (choices[i].value == value) {
            current = static_cast<int>(i);
        }
    }
    bool changed = false;
    ImGui::TextUnformatted(tr(key));
    ImGui::SameLine(label_column());
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 16.0f);
    const std::string id = std::string("##") + key;
    if (ImGui::BeginCombo(id.c_str(), current >= 0 ? i18n::tr_or_same(choices[current].label) : "?")) {
        for (size_t i = 0; i < choices.size(); i++) {
            const bool selected = static_cast<int>(i) == current;
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::Selectable(i18n::tr_or_same(choices[i].label), selected)) {
                value = choices[i].value;
                changed = true;
            }
            ImGui::PopID();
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
            ImGui::TextUnformatted(tr(help));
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
        case O::Cancelled: return tr("Fabrication arrêtée.");
        case O::ExtractFailed: return trf("Extraction impossible : {0}", { r.detail });
        case O::ReplaceFailed: return trf("Pack fabriqué dans {0}, mais userdata/textures n'a pas pu être remplacé.", { r.detail });
        default: return trf("Fabrication impossible : {0}", { r.detail });
    }
}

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

    i18n::set_language(i18n::from_code(settings.language));
    const std::string initial_language = settings.language;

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
    bool pack_has_result = false;
    texture_pack::BuildPackResult pack_result;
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
            ImGui::TextUnformatted(path_to_utf8(rom->filename()).c_str());
        }
        else {
            ImGui::TextColored(kBad, "%s", tr("Introuvable : choisis le fichier de ta ROM (.z64, .n64 ou .v64)."));
        }
        if (ImGui::Button(tr("Choisir la ROM..."))) {
            const nfdu8filteritem_t filters[] = { { tr("ROM Nintendo 64"), "z64,n64,v64" } };
            if (auto chosen = open_file(filters, 1)) {
                if (context.rom_ok(*chosen)) {
                    rom = *chosen;
                    settings.rom = path_to_utf8(*chosen);
                    rom_error.clear();
                }
                else {
                    rom_error = context.game_name; // message traduit a l'affichage
                }
            }
        }
        if (!rom_error.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(kBad, "%s", trf("Ce fichier n'est pas la ROM attendue ({0}).", { rom_error }).c_str());
        }

        // --- Affichage ---
        ImGui::SeparatorText(tr("Affichage"));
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
        ImGui::SeparatorText(tr("Qualité de l'image"));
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
            if (ImGui::Button(tr(pack_present ? "Refaire le pack HD..." : "Créer le pack HD..."))) {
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
            ImGui::BulletText("%s", tr("le jeu se lance tout seul plusieurs fois, en arrière-plan, pour visiter toutes les "
                "pistes, voitures et menus (environ 15 à 30 min) ;"));
            ImGui::BulletText("%s", tr("puis l'IA agrandit chaque texture (quelques minutes, carte graphique compatible Vulkan)."));
            std::error_code ec;
            if (!fs::is_regular_file(PackJob::upscaler(context.executable), ec)) {
                ImGui::TextColored(kBad, "%s", tr("Outil d'IA introuvable (dossier realesrgan à côté du jeu) : les textures seront "
                    "seulement agrandies, sans IA."));
            }
            if (pack_present) {
                ImGui::TextColored(kBad, "%s", tr("Le pack actuel (userdata/textures) sera remplacé."));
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
        std::string players[4];
        for (int i = 0; i < 4; i++) players[i] = trf("Joueur {0}", { std::to_string(i + 1) });
        combo("Clavier", settings.keyboard_player, { { players[0].c_str(), 1 }, { players[1].c_str(), 2 },
                { players[2].c_str(), 3 }, { players[3].c_str(), 4 } },
            "En cours de partie, F5 à F8 donnent le clavier au joueur 1 à 4.");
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
        const std::string keys_title = std::string(tr("Touches du clavier")) + "###keys";
        if (ImGui::TreeNodeEx(keys_title.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
            // Touches lues par position (src/platform_sdl.cpp) : nom affiche selon la disposition du clavier.
            const auto key = [](SDL_Scancode sc) { return std::string(SDL_GetKeyName(SDL_GetKeyFromScancode(sc))); };
            const std::string line1 = std::string(tr("Flèches : diriger")) + "    " + key(SDL_SCANCODE_X) + " : A    " +
                key(SDL_SCANCODE_C) + " : B    " + key(SDL_SCANCODE_Z) + " : Z    " + tr("Entrée") + " : Start";
            const std::string line2 = key(SDL_SCANCODE_A) + " / " + key(SDL_SCANCODE_S) + " : L / R    " +
                key(SDL_SCANCODE_I) + " " + key(SDL_SCANCODE_J) + " " + key(SDL_SCANCODE_K) + " " + key(SDL_SCANCODE_L) +
                " : " + tr("boutons C") + "    " + key(SDL_SCANCODE_T) + " " + key(SDL_SCANCODE_F) + " " +
                key(SDL_SCANCODE_G) + " " + key(SDL_SCANCODE_H) + " : " + tr("croix");
            ImGui::TextUnformatted(line1.c_str());
            ImGui::TextUnformatted(line2.c_str());
            ImGui::TextDisabled("%s", tr("F5 à F8 : clavier au joueur 1 à 4    F11 : plein écran"));
            ImGui::TreePop();
        }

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
    else if (settings.language != initial_language) {
        // Quitter abandonne les reglages, sauf la langue choisie.
        GraphicsSettings saved = load_graphics_settings(context.settings_file);
        saved.language = settings.language;
        save_graphics_settings(context.settings_file, saved);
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
