#include "graphics_settings.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace tgo {

using ultramodern::renderer::Antialiasing;
using ultramodern::renderer::AspectRatio;
using ultramodern::renderer::Resolution;

bool parse_resolution(const char* text, Resolution& out) {
    if (std::strcmp(text, "auto") == 0)          out = Resolution::Auto;
    else if (std::strcmp(text, "original") == 0) out = Resolution::Original;
    else if (std::strcmp(text, "2x") == 0)       out = Resolution::Original2x;
    else return false;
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

const char* to_text(AspectRatio value) {
    return value == AspectRatio::Expand ? "expand" : "original";
}

const char* to_text(TextureDetail value) {
    return value == TextureDetail::Full ? "full" : "original";
}

const char* to_text(Resolution value) {
    switch (value) {
        case Resolution::Original:   return "original";
        case Resolution::Original2x: return "2x";
        default:                     return "auto";
    }
}

int msaa_samples(Antialiasing value) {
    switch (value) {
        case Antialiasing::MSAA2X: return 2;
        case Antialiasing::MSAA4X: return 4;
        case Antialiasing::MSAA8X: return 8;
        default:                   return 1;
    }
}

namespace {

void write_defaults(const std::filesystem::path& path) {
    const GraphicsSettings defaults{};
    nlohmann::ordered_json j;
    j["resolution"] = to_text(defaults.resolution);
    j["supersampling"] = std::to_string(defaults.supersampling);
    j["msaa"] = std::to_string(msaa_samples(defaults.msaa));
    j["texture_detail"] = to_text(defaults.texture_detail);
    j["aspect"] = to_text(defaults.aspect);
    j["framerate"] = std::to_string(defaults.framerate);
    std::ofstream out{ path };
    out << j.dump(4) << '\n';
    if (!out) {
        std::fprintf(stderr, "[tgo] Ecriture impossible : %s\n", path.string().c_str());
    }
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
    return settings;
}

} // namespace tgo
