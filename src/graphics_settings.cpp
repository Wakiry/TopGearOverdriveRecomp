#include "graphics_settings.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

// Chemin en UTF-8 pour les messages (path::string() leve une exception hors de la page de code ANSI).
static std::string path_text(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace tgo {

using ultramodern::renderer::Antialiasing;
using ultramodern::renderer::AspectRatio;
using ultramodern::renderer::Resolution;

bool parse_resolution(const char* text, int& out) {
    if (std::strcmp(text, "auto") == 0) {
        out = 0;
        return true;
    }
    if (std::strcmp(text, "original") == 0) {
        out = 1;
        return true;
    }
    // 3x, x3 ou 3
    std::string digits;
    for (const char* p = text; *p != '\0'; p++) {
        if (*p >= '0' && *p <= '9') digits += *p;
        else if (*p != 'x' && *p != 'X') return false;
    }
    if (digits.empty()) return false;
    const int n = std::atoi(digits.c_str());
    if (n != 1 && n != 2 && n != 3 && n != 4 && n != 6 && n != 8) return false;
    out = n;
    return true;
}

bool parse_supersampling(const char* text, int& out) {
    if (std::strcmp(text, "1") == 0)      out = 1;
    else if (std::strcmp(text, "2") == 0) out = 2;
    else if (std::strcmp(text, "4") == 0) out = 4;
    else return false;
    return true;
}

bool parse_msaa(const char* text, Antialiasing& out) {
    if (std::strcmp(text, "off") == 0)    out = Antialiasing::None;
    else if (std::strcmp(text, "2") == 0) out = Antialiasing::MSAA2X;
    else if (std::strcmp(text, "4") == 0) out = Antialiasing::MSAA4X;
    else if (std::strcmp(text, "8") == 0) out = Antialiasing::MSAA8X;
    else return false;
    return true;
}

bool parse_texture_detail(const char* text, TextureDetail& out) {
    if (std::strcmp(text, "original") == 0)  out = TextureDetail::Original;
    else if (std::strcmp(text, "full") == 0) out = TextureDetail::Full;
    else return false;
    return true;
}

bool parse_aspect(const char* text, AspectRatio& out) {
    if (std::strcmp(text, "original") == 0)    out = AspectRatio::Original;
    else if (std::strcmp(text, "expand") == 0) out = AspectRatio::Expand;
    else return false;
    return true;
}

bool parse_framerate(const char* text, int& out) {
    if (std::strcmp(text, "original") == 0)     { out = 0; return true; }
    if (std::strcmp(text, "display") == 0)      { out = -1; return true; }
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    if (end == text || *end != '\0' || value < 30 || value > 360) return false;
    out = static_cast<int>(value);
    return true;
}

bool parse_latency(const char* text, Latency& out) {
    if (std::strcmp(text, "normal") == 0)       out = Latency::Normal;
    else if (std::strcmp(text, "reduced") == 0) out = Latency::Reduced;
    else if (std::strcmp(text, "minimal") == 0) out = Latency::Minimal;
    else return false;
    return true;
}

const char* to_text(Latency value) {
    return value == Latency::Normal ? "normal" : value == Latency::Minimal ? "minimal" : "reduced";
}

const char* to_text(AspectRatio value) {
    return value == AspectRatio::Expand ? "expand" : "original";
}

const char* to_text(TextureDetail value) {
    return value == TextureDetail::Full ? "full" : "original";
}

std::string resolution_text(int resolution) {
    if (resolution <= 0) return "auto";
    if (resolution == 1) return "original";
    return std::to_string(resolution) + "x";
}

int msaa_samples(Antialiasing value) {
    switch (value) {
        case Antialiasing::MSAA2X: return 2;
        case Antialiasing::MSAA4X: return 4;
        case Antialiasing::MSAA8X: return 8;
        default:                   return 1;
    }
}

std::string framerate_text(int framerate) {
    return framerate == 0 ? "original" : framerate < 0 ? "display" : std::to_string(framerate);
}

bool save_graphics_settings(const std::filesystem::path& path, const GraphicsSettings& s) {
    nlohmann::ordered_json j;
    j["resolution"] = resolution_text(s.resolution);
    j["supersampling"] = std::to_string(s.supersampling);
    j["msaa"] = msaa_samples(s.msaa) == 1 ? std::string("off") : std::to_string(msaa_samples(s.msaa));
    j["texture_detail"] = to_text(s.texture_detail);
    j["aspect"] = to_text(s.aspect);
    j["framerate"] = framerate_text(s.framerate);
    j["latency"] = to_text(s.latency);
    j["texture_pack"] = s.texture_pack;
    j["fullscreen"] = s.fullscreen;
    j["keyboard_player"] = s.keyboard_player;
    j["launcher"] = s.launcher;
    j["rom"] = s.rom;
    j["language"] = s.language;
    j["volume"] = s.volume;
    // Commandes : { "keyboard": { "a": ["key:X"], ... }, "controller": { ... } }, entrees vides omises.
    auto bindings_json = [](const std::array<input::Slots, input::kActionCount>& table) {
        nlohmann::ordered_json out = nlohmann::ordered_json::object();
        for (int a = 0; a < input::kActionCount; a++) {
            nlohmann::ordered_json list = nlohmann::ordered_json::array();
            for (const input::Binding& b : table[a]) {
                if (b.kind != input::Binding::None) list.push_back(input::binding_id(b));
            }
            out[input::action_id(static_cast<input::Action>(a))] = list;
        }
        return out;
    };
    j["controls"] = { { "keyboard", bindings_json(s.controls.keyboard) }, { "controller", bindings_json(s.controls.pad) } };
    std::ofstream out{ path };
    out << j.dump(4) << '\n';
    if (!out) {
        std::fprintf(stderr, "[tgo] Ecriture impossible : %s\n", path_text(path).c_str());
        return false;
    }
    return true;
}

namespace {

void write_defaults(const std::filesystem::path& path) {
    save_graphics_settings(path, GraphicsSettings{});
}

// Accepte un texte ou un nombre ("4" ou 4).
template <typename T>
void read_value(const nlohmann::json& j, const char* key, bool (*parse)(const char*, T&), T& out) {
    const auto it = j.find(key);
    if (it == j.end()) {
        return;
    }
    const std::string text = it->is_string() ? it->get<std::string>() : it->dump();
    if (!parse(text.c_str(), out)) {
        std::fprintf(stderr, "[tgo] graphics.json : valeur invalide pour \"%s\" (%s), valeur par defaut utilisee\n",
            key, text.c_str());
    }
}

} // namespace

GraphicsSettings load_graphics_settings(const std::filesystem::path& path) {
    GraphicsSettings settings{};
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        write_defaults(path);
        return settings;
    }
    std::ifstream in{ path };
    const auto j = nlohmann::json::parse(in, nullptr, false);
    if (!j.is_object()) {
        std::fprintf(stderr, "[tgo] graphics.json illisible, reglages par defaut utilises\n");
        return settings;
    }
    read_value(j, "resolution", parse_resolution, settings.resolution);
    read_value(j, "supersampling", parse_supersampling, settings.supersampling);
    read_value(j, "msaa", parse_msaa, settings.msaa);
    read_value(j, "texture_detail", parse_texture_detail, settings.texture_detail);
    read_value(j, "aspect", parse_aspect, settings.aspect);
    read_value(j, "framerate", parse_framerate, settings.framerate);
    read_value(j, "latency", parse_latency, settings.latency);
    if (const auto it = j.find("texture_pack"); it != j.end() && it->is_string() && !it->get<std::string>().empty()) {
        settings.texture_pack = it->get<std::string>();
    }
    if (const auto it = j.find("fullscreen"); it != j.end() && it->is_boolean()) {
        settings.fullscreen = it->get<bool>();
    }
    if (const auto it = j.find("keyboard_player"); it != j.end() && it->is_number_integer()) {
        const int player = it->get<int>();
        settings.keyboard_player = (player >= 1 && player <= 4) ? player : 1;
    }
    if (const auto it = j.find("launcher"); it != j.end() && it->is_boolean()) {
        settings.launcher = it->get<bool>();
    }
    if (const auto it = j.find("language"); it != j.end() && it->is_string()) {
        settings.language = it->get<std::string>();
    }
    if (const auto it = j.find("rom"); it != j.end() && it->is_string()) {
        settings.rom = it->get<std::string>();
    }
    if (const auto it = j.find("volume"); it != j.end() && it->is_number_integer()) {
        settings.volume = std::clamp(it->get<int>(), 0, 100);
    }
    if (const auto it = j.find("controls"); it != j.end() && it->is_object()) {
        // Commande absente : valeur par defaut ; liste presente (meme vide) : remplace la valeur par defaut.
        auto read_table = [](const nlohmann::json& obj, std::array<input::Slots, input::kActionCount>& table) {
            if (!obj.is_object()) return;
            for (int a = 0; a < input::kActionCount; a++) {
                const auto entry = obj.find(input::action_id(static_cast<input::Action>(a)));
                if (entry == obj.end() || !entry->is_array()) continue;
                input::Slots slots{};
                int n = 0;
                for (const auto& v : *entry) {
                    input::Binding b;
                    if (n < input::kSlots && v.is_string() && input::parse_binding(v.get<std::string>(), b)) {
                        slots[n++] = b;
                    }
                    else {
                        std::fprintf(stderr, "[tgo] graphics.json : commande ignoree pour \"%s\" : %s\n",
                            input::action_id(static_cast<input::Action>(a)), v.dump().c_str());
                    }
                }
                table[a] = slots;
            }
        };
        if (const auto k = it->find("keyboard"); k != it->end()) read_table(*k, settings.controls.keyboard);
        if (const auto c = it->find("controller"); c != it->end()) read_table(*c, settings.controls.pad);
    }
    return settings;
}

} // namespace tgo
