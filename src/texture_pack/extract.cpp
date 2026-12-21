// Extraction des textures de tout le jeu : voir extract.hpp. Memes etapes que tools/textures/extract_all.py.
#include "extract.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <stdexcept>
#include <thread>

#include <json/json.hpp>

#include "../platform_sdl.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// Chemin en UTF-8 pour les messages (path::string() leve une exception hors de la page de code ANSI).
static std::string path_text(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace tgo::texture_pack {

namespace fs = std::filesystem;

namespace {

// Adresses EU (decomp/versions/eu).
constexpr uint32_t kCodeVram = 0x80000450, kCodeRom = 0x1050;
constexpr uint32_t kSeasons = 0x80055194;         // {courses*, nombre} x 6
constexpr uint32_t kRaceSize = 28, kRacesPerSeason = 8;
constexpr uint32_t kFirstRace = 0x80054DF4;       // saison 1, course 1 : celle que propose une nouvelle partie
constexpr uint32_t kLastSeasonRace = 0x800550B0;  // saison 6, course 1 : detournee pour la demo
constexpr uint32_t kDemoTable = 0x80054D84;       // 3 x {saison, course, voiture, -, duree (float)}
constexpr uint32_t kLogoPhase = 0x80053980, kLogoCounter = 0x80053984;
constexpr uint32_t kMenuIdle = 0x800E9EAC;        // float, demo a 300
constexpr uint32_t kScene = 0x80118524, kSceneStarting = 0x800EA7B4, kGameMode = 0x800FC950;
constexpr uint32_t kLap = 0x800F5934, kLapCount = 0x80118E20;
constexpr uint32_t kSeason = 0x80100894, kSeasonResults = 0x80102A69;
constexpr uint32_t kVideoWidth = 0x80118494, kVideoHeight = 0x8011DCD8;
constexpr uint32_t kSceneLogos = 0, kSceneMenu = 1, kSceneRace = 2, kModeDemo = 3;
constexpr int kCars = 15;
constexpr double kMaxDemoSeconds = 330;

constexpr uint16_t kButtonA = 0x8000, kButtonB = 0x4000, kButtonZ = 0x2000, kButtonStart = 0x1000;

using Race = std::vector<uint8_t>;

std::vector<uint8_t> read_file(const fs::path& path) {
    std::ifstream in{ path, std::ios::binary };
    return std::vector<uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

// Combinaisons distinctes (piste, musique, moment, meteo, miroir) des six saisons, triees comme en Python.
std::vector<Race> read_races(const std::vector<uint8_t>& rom) {
    auto at = [&rom](uint32_t address, uint32_t size) -> Race {
        const size_t offset = address - kCodeVram + kCodeRom;
        if (offset + size > rom.size()) throw std::runtime_error("ROM trop courte");
        return Race(rom.begin() + offset, rom.begin() + offset + size);
    };
    std::map<Race, Race> races; // cle : octets 8 a 12
    for (uint32_t season = 0; season < 6; season++) {
        const Race p = at(kSeasons + 8 * season, 4);
        const uint32_t table = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
        for (uint32_t i = 0; i < kRacesPerSeason; i++) {
            Race race = at(table + kRaceSize * i, kRaceSize);
            races.emplace(Race(race.begin() + 8, race.begin() + 13), race);
        }
    }
    std::vector<Race> out;
    for (auto& [key, race] : races) out.push_back(race);
    return out;
}

struct TaskDef {
    std::string name;
    std::function<void()> run;
};

// ----------------------------------------------------------------------------------------------------------------
// Cote enfant : pilotage de la partie depuis un thread du jeu.

struct Stopped {};

std::atomic<bool> g_stop{ false };
std::atomic<int> g_exit_code{ 3 };
std::thread g_thread;

uint8_t* rdram() {
    uint8_t* r = platform::game_rdram();
    if (r == nullptr) throw std::runtime_error("RDRAM indisponible");
    return r;
}
uint32_t word(uint32_t a) {
    uint32_t v;
    std::memcpy(&v, rdram() + (a - 0x80000000u), 4); // mots de 32 bits dans l'ordre de l'hote
    return v;
}
uint8_t byte(uint32_t a) { return rdram()[(a - 0x80000000u) ^ 3]; }
void write(uint32_t a, const uint8_t* data, size_t size) {
    uint8_t* r = rdram();
    for (size_t i = 0; i < size; i++) r[(a + i - 0x80000000u) ^ 3] = data[i];
}
void write(uint32_t a, const Race& data) { write(a, data.data(), data.size()); }
void write_word(uint32_t a, uint32_t v) { std::memcpy(rdram() + (a - 0x80000000u), &v, 4); }
void write_float(uint32_t a, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    write_word(a, v);
}

void sleep(double seconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < end) {
        if (g_stop.load()) throw Stopped{};
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void wait(const std::function<bool()>& condition, double seconds, const char* what) {
    const double end = now() + seconds;
    while (!condition()) {
        if (now() > end) throw std::runtime_error(std::string("delai depasse : ") + what);
        sleep(0.1);
    }
}

// Entrees simulees du joueur 1 (touches du script Python : start, a, b, z, bas, droite).
uint16_t g_buttons = 0;
float g_x = 0.0f, g_y = 0.0f;

void key(const std::string& name, bool pressed) {
    auto set = [pressed](uint16_t b) { g_buttons = pressed ? (g_buttons | b) : (g_buttons & ~b); };
    if (name == "start") set(kButtonStart);
    else if (name == "a") set(kButtonA);
    else if (name == "b") set(kButtonB);
    else if (name == "z") set(kButtonZ);
    else if (name == "down") g_y = pressed ? -1.0f : 0.0f;
    else if (name == "right") g_x = pressed ? 1.0f : 0.0f;
    else throw std::runtime_error("touche inconnue : " + name);
    platform::set_scripted_input(g_buttons, g_x, g_y);
}

void press(const std::string& names, double delay = 1.3) {
    size_t pos = 0;
    while (pos < names.size()) {
        const size_t end = std::min(names.find(' ', pos), names.size());
        const std::string name = names.substr(pos, end - pos);
        pos = end + 1;
        if (name.empty()) continue;
        key(name, true);
        sleep(0.08);
        key(name, false);
        sleep(delay);
    }
}

// Derniere phase des logos, presque finie. Le jeu ecrit les memes variables : on recommence tant que l'etat n'est pas
// le bon (la phase se termine quand le compteur vaut exactement 0x258).
bool skip_logos() {
    if (word(kScene) != kSceneLogos) return true;
    if (byte(kLogoPhase) != 2 || word(kLogoCounter) < 0x240 || word(kLogoCounter) > 0x258) {
        write_word(kLogoCounter, 0x240);
        const uint8_t phase = 2;
        write(kLogoPhase, &phase, 1);
    }
    return false;
}

void go_to_car_select() {
    sleep(2);
    for (int i = 0; i < 40; i++) {
        if (word(kVideoWidth) == 640 && word(kVideoHeight) == 480) {
            sleep(2);
            return;
        }
        press("a", 1);
    }
    throw std::runtime_error("Car Select non atteint");
}

// La demo roule seule : un tour lance puis un tour complet, avec 5 autres modeles de voitures.
void demo(Race race, int car) {
    static const uint8_t first_byte[3] = { 15, 10, 5 };
    race[0] = first_byte[car % 3];
    write(kLastSeasonRace, race);
    for (uint32_t i = 0; i < 3; i++) {
        const uint8_t entry[3] = { 5, 0, static_cast<uint8_t>(car) };
        write(kDemoTable + 8 * i, entry, 3);
        write_float(kDemoTable + 8 * i + 4, 1e6f);
    }
    wait([] { return word(kScene) == kSceneMenu; }, 30, "menu");
    sleep(1);
    write_float(kMenuIdle, 290.0f);
    auto running = [] {
        return word(kScene) == kSceneRace && byte(kGameMode) == kModeDemo && word(kSceneStarting) == 0;
    };
    wait(running, 30, "demo");
    const double start = now();
    while (running() && now() - start < kMaxDemoSeconds) {
        if (now() - start > 30 && byte(kLap) >= 2 && byte(kLap) < 200) return;
        sleep(0.1);
    }
}

void track_previews(const std::vector<Race>& races) {
    go_to_car_select();
    for (const Race& race : races) {
        write(kFirstRace, race);
        press("a", 4);
        press("b", 2.5);
    }
}

// Affichage du joueur, pause, arrivee, puis boutique ou fin de saison (season >= 0).
void player_race(const Race& race, int season) {
    go_to_car_select();
    write(kFirstRace, race);
    press("a", 3);
    press("a", 1);
    wait([] { return word(kScene) == kSceneRace && word(kSceneStarting) == 0; }, 40, "course");
    key("a", true);
    sleep(24);
    key("a", false);
    press("start a", 1.5);
    if (season >= 0) {
        const uint8_t s = static_cast<uint8_t>(season);
        write(kSeason, &s, 1);
        const Race ones(12, 1);
        write(kSeasonResults, ones);
    }
    const uint8_t lap = byte(kLapCount);
    write(kLap, &lap, 1);
    sleep(18);
    press("a a a a a a a a", season >= 0 ? 4 : 2);
}

std::vector<TaskDef> make_tasks(const std::vector<Race>& races) {
    std::vector<TaskDef> tasks;
    tasks.push_back({ "menus", [] { sleep(2); press("down down a down a down right right right b a down down a down a b"); } });
    tasks.push_back({ "manette", [] {
        sleep(2);
        std::string keys = "down down a a";
        for (int i = 0; i < 6; i++) keys += " down a a";
        press(keys);
    } });
    tasks.push_back({ "generique", [] { sleep(2); press("down down down a"); sleep(90); } });
    tasks.push_back({ "couleurs", [] {
        go_to_car_select();
        key("z", true);
        sleep(2);
        key("z", false);
        press("right", 4);
    } });
    tasks.push_back({ "apercus", [races] { track_previews(races); } });
    for (size_t i = 0; i < races.size(); i++) {
        const Race race = races[i];
        const int car = static_cast<int>(i % kCars);
        tasks.push_back({ "demo" + std::to_string(i), [race, car] { demo(race, car); } });
    }
    std::set<uint8_t> tracks;
    for (const Race& r : races) tracks.insert(r[8]);
    for (uint8_t track : tracks) {
        const Race race = *std::find_if(races.begin(), races.end(), [track](const Race& r) { return r[8] == track; });
        tasks.push_back({ "course" + std::to_string(track), [race] { player_race(race, -1); } });
    }
    const Race first = races.front();
    tasks.push_back({ "victoire", [first] { player_race(first, 0); } });
    tasks.push_back({ "fin", [first] { player_race(first, 5); } });
    return tasks;
}

} // namespace

std::vector<std::string> extract_task_names(const fs::path& rom) {
    std::vector<std::string> names;
    for (const TaskDef& t : make_tasks(read_races(read_file(rom)))) names.push_back(t.name);
    return names;
}

bool start_extract_task(const std::string& name, const fs::path& rom) {
    std::vector<TaskDef> tasks;
    try {
        tasks = make_tasks(read_races(read_file(rom)));
    }
    catch (const std::exception& e) {
        std::fprintf(stderr, "[extract] %s\n", e.what());
        return false;
    }
    auto it = std::find_if(tasks.begin(), tasks.end(), [&name](const TaskDef& t) { return t.name == name; });
    if (it == tasks.end()) {
        std::fprintf(stderr, "[extract] tache inconnue : %s\n", name.c_str());
        return false;
    }
    g_thread = std::thread([task = *it] {
        try {
            const double t0 = now();
            wait([] {
                uint8_t* r = platform::game_rdram();
                return r != nullptr && word(kSeasons) == kFirstRace; // tables du jeu copiees en memoire
            }, 60, "demarrage du jeu");
            wait(skip_logos, 60, "logos");
            task.run();
            std::printf("[extract] %s termine en %.0f s\n", task.name.c_str(), now() - t0);
            g_exit_code = 0;
        }
        catch (const Stopped&) {
            std::fprintf(stderr, "[extract] %s interrompu\n", task.name.c_str());
        }
        catch (const std::exception& e) {
            std::fprintf(stderr, "[extract] %s : %s\n", task.name.c_str(), e.what());
        }
        platform::set_scripted_input(0, 0.0f, 0.0f);
        platform::request_quit();
    });
    return true;
}

int finish_extract_task() {
    g_stop = true;
    if (g_thread.joinable()) g_thread.join();
    return g_exit_code.load();
}

// ----------------------------------------------------------------------------------------------------------------
// Cote launcher : plusieurs instances en parallele.

#if defined(_WIN32)
namespace {

std::wstring quote(const std::wstring& s) { return L"\"" + s + L"\""; }

struct Child {
    std::string name;
    PROCESS_INFORMATION pi{};
    fs::path folder, userdata;
    double start = 0;
    int attempt = 0;
};

// Environnement du launcher + SDL_AUDIODRIVER=dummy (pas de son pour les instances d'extraction).
std::vector<wchar_t> child_environment() {
    std::vector<wchar_t> env;
    if (wchar_t* block = GetEnvironmentStringsW()) {
        for (const wchar_t* p = block; *p != L'\0'; p += wcslen(p) + 1) {
            if (_wcsnicmp(p, L"SDL_AUDIODRIVER=", 16) == 0) continue;
            env.insert(env.end(), p, p + wcslen(p) + 1);
        }
        FreeEnvironmentStringsW(block);
    }
    const std::wstring extra = L"SDL_AUDIODRIVER=dummy";
    env.insert(env.end(), extra.begin(), extra.end());
    env.push_back(L'\0');
    env.push_back(L'\0');
    return env;
}

bool spawn(const ExtractOptions& o, Child& c, std::vector<wchar_t>& env, std::string& error) {
    std::error_code ec;
    fs::remove_all(c.folder, ec);
    fs::create_directories(c.folder, ec);
    c.userdata = o.dump / "tmp" / c.name; // dans le dossier de l'extraction, pas dans %TEMP% (regle RecompLauncher)
    fs::remove_all(c.userdata, ec);
    fs::create_directories(c.userdata, ec);
    const std::wstring cmd = quote(o.exe.wstring()) + L" " + quote(o.rom.wstring()) +
        L" --no-dialogs --no-launcher --hidden --userdata " + quote(c.userdata.wstring()) +
        L" --resolution original --supersampling 1 --msaa off --framerate original --texture-pack off" +
        L" --dump-textures " + quote(c.folder.wstring()) +
        L" --extract-task " + std::wstring(c.name.begin(), c.name.end());
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE log = CreateFileW((c.folder / "log.txt").wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nullptr;
    si.hStdOutput = log;
    si.hStdError = log;
    std::wstring mutable_cmd = cmd;
    const BOOL ok = CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | BELOW_NORMAL_PRIORITY_CLASS, env.data(),
        o.exe.parent_path().wstring().c_str(), &si, &c.pi);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) {
        error = "impossible de lancer le jeu (" + std::to_string(GetLastError()) + ")";
        return false;
    }
    c.start = now();
    return true;
}

// Emplacement de l'eclat du soleil (64x64, intensite 8 bits, clamp, x8) : le jeu le charge parfois depuis une memoire
// deja reutilisee, d'ou des centaines d'images de bruit differentes a chaque partie (5 % du pack, inutiles). Seule
// l'empreinte de l'eclat lui-meme est gardee.
bool transient_texture(const fs::path& tile_json, const std::string& hash) {
    std::ifstream in{ tile_json };
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (j.is_discarded() || !j.contains("tile")) return false;
    const auto& t = j["tile"];
    const bool flare_slot = j.value("width", 0) == 64 && j.value("height", 0) == 64 && t.value("fmt", -1) == 4 &&
        t.value("siz", -1) == 1 && t.value("cms", -1) == 2 && t.value("cmt", -1) == 2 && t.value("shifts", -1) == 13 &&
        t.value("shiftt", -1) == 13 && t.value("uls", -1) == 0 && t.value("ult", -1) == 0;
    return flare_slot && hash != "ca2ccb31f1a6b045";
}

// Ajoute au dossier commun les textures nouvelles d'une instance (liens physiques, sinon copies).
void merge(const fs::path& folder, const fs::path& dump) {
    static const std::regex name_re(R"(^([0-9a-f]{16}\.v\d+)\.png$)");
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        const std::string file = entry.path().filename().string();
        std::smatch m;
        if (!std::regex_match(file, m, name_re) || fs::exists(dump / file, ec)) continue;
        if (transient_texture(folder / (m[1].str() + ".tile.json"), m[1].str().substr(0, 16))) continue;
        bool ok = true;
        for (const char* extra : { ".tile.json", ".tmem" }) {
            const fs::path from = folder / (m[1].str() + extra), to = dump / (m[1].str() + extra);
            fs::remove(to, ec);
            if (!CreateHardLinkW(to.wstring().c_str(), from.wstring().c_str(), nullptr)) {
                ok = fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec) && ok;
            }
        }
        if (ok && !CreateHardLinkW((dump / file).wstring().c_str(), entry.path().wstring().c_str(), nullptr)) {
            fs::copy_file(entry.path(), dump / file, fs::copy_options::overwrite_existing, ec);
        }
    }
}

} // namespace
#endif

int default_jobs() {
    const int cores = static_cast<int>(std::thread::hardware_concurrency());
    return std::clamp(cores / 3, 2, 6);
}

bool extract_all(const ExtractOptions& o, const std::function<void(const ExtractProgress&)>& progress,
    const std::atomic<bool>* cancel, std::string& error) {
#if defined(_WIN32)
    std::vector<std::string> names;
    try {
        names = extract_task_names(o.rom);
    }
    catch (const std::exception& e) {
        error = e.what();
        return false;
    }
    std::error_code ec;
    fs::create_directories(o.dump, ec);
    const fs::path parts = o.dump / "parts"; // un dossier par instance : pas d'ecriture simultanee d'un meme fichier
    std::vector<wchar_t> env = child_environment();
    constexpr double kTimeout = 8 * 60;      // une tache dure au plus ~6 min (demo)
    constexpr int kAttempts = 2;

    std::vector<Child> pending, running;
    for (const std::string& n : names) pending.push_back(Child{ n, {}, parts / n });
    std::reverse(pending.begin(), pending.end());
    std::vector<std::string> failed;
    ExtractProgress state{ 0, static_cast<int>(names.size()), {} };
    progress(state);

    auto stop_all = [&running] {
        for (Child& c : running) {
            TerminateProcess(c.pi.hProcess, 1);
            WaitForSingleObject(c.pi.hProcess, 5000);
            CloseHandle(c.pi.hProcess);
            CloseHandle(c.pi.hThread);
            std::error_code e;
            fs::remove_all(c.userdata, e);
        }
        running.clear();
    };

    while (!pending.empty() || !running.empty()) {
        if (cancel != nullptr && cancel->load()) {
            stop_all();
            error = "annule";
            return false;
        }
        while (!pending.empty() && static_cast<int>(running.size()) < std::max(1, o.jobs)) {
            Child c = pending.back();
            pending.pop_back();
            if (!spawn(o, c, env, error)) {
                stop_all();
                return false;
            }
            running.push_back(c);
        }
        for (size_t i = 0; i < running.size();) {
            Child& c = running[i];
            DWORD code = STILL_ACTIVE;
            const bool exited = WaitForSingleObject(c.pi.hProcess, 0) == WAIT_OBJECT_0;
            const bool timed_out = !exited && now() - c.start > kTimeout;
            if (!exited && !timed_out) {
                i++;
                continue;
            }
            if (timed_out) {
                TerminateProcess(c.pi.hProcess, 1);
                WaitForSingleObject(c.pi.hProcess, 5000);
                code = 1;
            }
            else {
                GetExitCodeProcess(c.pi.hProcess, &code);
            }
            CloseHandle(c.pi.hProcess);
            CloseHandle(c.pi.hThread);
            fs::remove_all(c.userdata, ec); // dossier temporaire (contient une copie de la ROM)
            Child finished = c;
            running.erase(running.begin() + i);
            if (code == 0) {
                merge(finished.folder, o.dump);
                state.done++;
                state.last = finished.name;
                progress(state);
            }
            else if (finished.attempt + 1 < kAttempts) {
                finished.attempt++;
                pending.push_back(finished);
            }
            else {
                failed.push_back(finished.name);
                state.done++;
                progress(state);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    if (!failed.empty()) {
        error = "taches en echec :";
        for (const std::string& f : failed) error += " " + f;
        error += " (journaux dans " + path_text(parts) + ")";
        return false;
    }
    fs::remove_all(o.dump / "tmp", ec);
    std::ofstream{ o.dump / "complete.txt" } << names.size() << " taches\n";
    return true;
#else
    (void)o; (void)progress; (void)cancel;
    error = "extraction disponible sous Windows seulement";
    return false;
#endif
}

} // namespace tgo::texture_pack
