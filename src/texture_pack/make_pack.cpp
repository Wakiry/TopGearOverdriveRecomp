// Fabrication du pack de textures : voir make_pack.hpp. Memes etapes et memes constantes que
// tools/textures/make_pack.py ; les commentaires renvoient aux fonctions Python du meme nom.
//
// Exactitude par rapport au script :
//  - redimensionnements : algorithme de Pillow (Resample.c) reproduit, coefficients et arrondis compris
//    (entiers sur 22 bits pour les images 8 bits, doubles pour les images flottantes) ;
//  - seuils (mipmaps, raccords, repetition) : calculs en float comme numpy (float32), sommes entieres exactes ;
//  - PNG : memes pixels, compression zlib (miniz) niveau 6 comme Pillow, mais octets differents.
#include "make_pack.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <numbers>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <json/json.hpp>
#include <miniz.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// stb : copies privees a ce fichier (RT64 compile deja ses propres implementations).
// Compression zlib de miniz (celle de stb n'utilise que les codes de Huffman fixes : fichiers plus gros).
namespace {
thread_local int tl_png_level = -1;  // -1 : niveau de stb (stbi_write_png_compression_level)
}
static unsigned char* tgo_zlib_compress(unsigned char* data, int data_len, int* out_len, int quality) {
    const int level = tl_png_level >= 0 ? tl_png_level : quality;
    mz_ulong size = mz_compressBound(static_cast<mz_ulong>(data_len));
    auto* out = static_cast<unsigned char*>(std::malloc(size));
    if (out == nullptr) {
        return nullptr;
    }
    if (mz_compress2(out, &size, data, static_cast<mz_ulong>(data_len), level) != MZ_OK) {
        std::free(out);
        return nullptr;
    }
    *out_len = static_cast<int>(size);
    return out;
}
#define STBIW_ZLIB_COMPRESS tgo_zlib_compress
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h>

// Chemin en UTF-8 pour les messages (path::string() leve une exception hors de la page de code ANSI).
static std::string path_text(const std::filesystem::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

namespace tgo::texture_pack {

namespace fs = std::filesystem;

namespace {

constexpr int SCALE = 4;
constexpr int FAITHFUL_PASSES = 2;
constexpr int PAD = 8;                  // bord ajoute avant agrandissement, retire ensuite (raccords)
constexpr int MIN_AI_AREA = 1024;       // en dessous (32x32), l'IA deforme l'image : Lanczos
constexpr float MAX_MIP_ERROR = 8.0f;   // ecart moyen entre un niveau de mipmap et la moyenne 2x2 du niveau superieur
constexpr float MAX_EDGE_ERROR = 8.0f;  // ecart moyen entre les bords de deux tuiles voisines
constexpr float EDGE_AMBIGUITY = 0.7f;  // le meilleur voisin doit etre nettement meilleur que le deuxieme
constexpr float MAX_WRAP_STEP = 1.8f;   // ecart entre bords opposes / plus grand ecart entre rangees voisines
constexpr int PNG_LEVEL = 6;            // Pillow : compress_level 6 par defaut

struct Cancelled {};

// ---------------------------------------------------------------------------------------------------------------
// Images
// ---------------------------------------------------------------------------------------------------------------

struct Image8 {
    int w = 0, h = 0, c = 0;
    std::vector<uint8_t> px;
    Image8() = default;
    Image8(int w_, int h_, int c_) : w(w_), h(h_), c(c_), px(size_t(w_) * h_ * c_) {}
    uint8_t& at(int x, int y, int ch) { return px[(size_t(y) * w + x) * c + ch]; }
    uint8_t at(int x, int y, int ch) const { return px[(size_t(y) * w + x) * c + ch]; }
};

struct ImageF {  // une seule composante (mode "F" de Pillow)
    int w = 0, h = 0;
    std::vector<float> px;
    ImageF() = default;
    ImageF(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * h_) {}
};

std::vector<uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("lecture impossible : " + path_text(path));
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
}

Image8 load_png(const fs::path& path, int comp) {
    const auto bytes = read_file(path);
    int w = 0, h = 0, n = 0;
    stbi_uc* data = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, comp);
    if (data == nullptr) {
        throw std::runtime_error("PNG illisible : " + path_text(path) + " (" + stbi_failure_reason() + ")");
    }
    Image8 image(w, h, comp);
    std::memcpy(image.px.data(), data, image.px.size());
    stbi_image_free(data);
    return image;
}

void save_png(const fs::path& path, const Image8& image, int level) {
    std::vector<uint8_t> bytes;
    tl_png_level = level;
    const int ok = stbi_write_png_to_func(
        [](void* context, void* data, int size) {
            auto* out = static_cast<std::vector<uint8_t>*>(context);
            out->insert(out->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        },
        &bytes, image.w, image.h, image.c, image.px.data(), image.w * image.c);
    tl_png_level = -1;
    if (!ok) {
        throw std::runtime_error("encodage PNG impossible : " + path_text(path));
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        throw std::runtime_error("ecriture impossible : " + path_text(path));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Redimensionnement de Pillow (libImaging/Resample.c), agrandissements seulement ici
// ---------------------------------------------------------------------------------------------------------------

struct Filter {
    double (*f)(double);
    double support;
};

double sinc_filter(double x) {
    if (x == 0.0) {
        return 1.0;
    }
    x = x * std::numbers::pi;
    return std::sin(x) / x;
}

double lanczos_filter(double x) {
    if (-3.0 <= x && x < 3.0) {
        return sinc_filter(x) * sinc_filter(x / 3);
    }
    return 0.0;
}

double bilinear_filter(double x) {
    if (x < 0.0) {
        x = -x;
    }
    return x < 1.0 ? 1.0 - x : 0.0;
}

double bicubic_filter(double x) {
    constexpr double a = -0.5;
    if (x < 0.0) {
        x = -x;
    }
    if (x < 1.0) {
        return ((a + 2.0) * x - (a + 3.0)) * x * x + 1;
    }
    if (x < 2.0) {
        return (((x - 5) * x + 8) * x - 4) * a;
    }
    return 0.0;
}

constexpr Filter LANCZOS{lanczos_filter, 3.0}, BILINEAR{bilinear_filter, 1.0}, BICUBIC{bicubic_filter, 2.0};
constexpr int PRECISION_BITS = 32 - 8 - 2;

struct Coeffs {
    int ksize = 0;
    std::vector<int> bounds;   // xmin, nombre
    std::vector<double> k;
    std::vector<int32_t> k8;   // normalize_coeffs_8bpc
};

Coeffs precompute_coeffs(int in_size, int out_size, const Filter& filter) {
    const double in0 = 0.0, in1 = in_size;
    const double scale = (in1 - in0) / out_size;
    const double filterscale = scale < 1.0 ? 1.0 : scale;
    const double support = filter.support * filterscale;
    Coeffs c;
    c.ksize = static_cast<int>(std::ceil(support)) * 2 + 1;
    c.bounds.resize(size_t(out_size) * 2);
    c.k.assign(size_t(out_size) * c.ksize, 0.0);
    for (int xx = 0; xx < out_size; xx++) {
        const double center = in0 + (xx + 0.5) * scale;
        double ww = 0.0;
        const double ss = 1.0 / filterscale;
        int xmin = static_cast<int>(center - support + 0.5);
        if (xmin < 0) {
            xmin = 0;
        }
        int xmax = static_cast<int>(center + support + 0.5);
        if (xmax > in_size) {
            xmax = in_size;
        }
        xmax -= xmin;
        double* k = &c.k[size_t(xx) * c.ksize];
        for (int x = 0; x < xmax; x++) {
            const double w = filter.f((x + xmin - center + 0.5) * ss);
            k[x] = w;
            ww += w;
        }
        for (int x = 0; x < xmax; x++) {
            if (ww != 0.0) {
                k[x] /= ww;
            }
        }
        c.bounds[size_t(xx) * 2] = xmin;
        c.bounds[size_t(xx) * 2 + 1] = xmax;
    }
    c.k8.resize(c.k.size());
    for (size_t i = 0; i < c.k.size(); i++) {
        const double v = c.k[i] * (1 << PRECISION_BITS);
        c.k8[i] = static_cast<int32_t>(c.k[i] < 0 ? -0.5 + v : 0.5 + v);
    }
    return c;
}

inline uint8_t clip8(int32_t v) {
    v >>= PRECISION_BITS;
    return static_cast<uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v);
}

// Image.resize(size, filter) d'une image 8 bits (L, RGB) : passe horizontale puis verticale.
Image8 resize8(const Image8& in, int ow, int oh, const Filter& filter) {
    const Coeffs ch = precompute_coeffs(in.w, ow, filter), cv = precompute_coeffs(in.h, oh, filter);
    const int yfirst = cv.bounds[0];
    const int ylast = cv.bounds[size_t(oh) * 2 - 2] + cv.bounds[size_t(oh) * 2 - 1];
    const int nc = in.c;
    Image8 tmp(ow, ylast - yfirst, nc);
    for (int yy = 0; yy < tmp.h; yy++) {
        const uint8_t* src = &in.px[size_t(yy + yfirst) * in.w * nc];
        uint8_t* dst = &tmp.px[size_t(yy) * ow * nc];
        for (int xx = 0; xx < ow; xx++) {
            const int xmin = ch.bounds[size_t(xx) * 2], xmax = ch.bounds[size_t(xx) * 2 + 1];
            const int32_t* k = &ch.k8[size_t(xx) * ch.ksize];
            for (int c = 0; c < nc; c++) {
                int32_t ss = 1 << (PRECISION_BITS - 1);
                for (int x = 0; x < xmax; x++) {
                    ss += src[size_t(x + xmin) * nc + c] * k[x];
                }
                dst[size_t(xx) * nc + c] = clip8(ss);
            }
        }
    }
    Image8 out(ow, oh, nc);
    const size_t line = size_t(ow) * nc;
    for (int yy = 0; yy < oh; yy++) {
        const int ymin = cv.bounds[size_t(yy) * 2] - yfirst, ymax = cv.bounds[size_t(yy) * 2 + 1];
        const int32_t* k = &cv.k8[size_t(yy) * cv.ksize];
        uint8_t* dst = &out.px[size_t(yy) * line];
        for (size_t i = 0; i < line; i++) {
            int32_t ss = 1 << (PRECISION_BITS - 1);
            for (int y = 0; y < ymax; y++) {
                ss += tmp.px[size_t(y + ymin) * line + i] * k[y];
            }
            dst[i] = clip8(ss);
        }
    }
    return out;
}

// Meme chose pour une image flottante (coefficients et sommes en double, resultat en float).
ImageF resizeF(const ImageF& in, int ow, int oh, const Filter& filter) {
    const Coeffs ch = precompute_coeffs(in.w, ow, filter), cv = precompute_coeffs(in.h, oh, filter);
    const int yfirst = cv.bounds[0];
    const int ylast = cv.bounds[size_t(oh) * 2 - 2] + cv.bounds[size_t(oh) * 2 - 1];
    ImageF tmp(ow, ylast - yfirst);
    for (int yy = 0; yy < tmp.h; yy++) {
        const float* src = &in.px[size_t(yy + yfirst) * in.w];
        for (int xx = 0; xx < ow; xx++) {
            const int xmin = ch.bounds[size_t(xx) * 2], xmax = ch.bounds[size_t(xx) * 2 + 1];
            const double* k = &ch.k[size_t(xx) * ch.ksize];
            double ss = 0.0;
            for (int x = 0; x < xmax; x++) {
                ss += src[x + xmin] * k[x];
            }
            tmp.px[size_t(yy) * ow + xx] = static_cast<float>(ss);
        }
    }
    ImageF out(ow, oh);
    for (int yy = 0; yy < oh; yy++) {
        const int ymin = cv.bounds[size_t(yy) * 2] - yfirst, ymax = cv.bounds[size_t(yy) * 2 + 1];
        const double* k = &cv.k[size_t(yy) * cv.ksize];
        for (int xx = 0; xx < ow; xx++) {
            double ss = 0.0;
            for (int y = 0; y < ymax; y++) {
                ss += tmp.px[size_t(y + ymin) * ow + xx] * k[y];
            }
            out.px[size_t(yy) * ow + xx] = static_cast<float>(ss);
        }
    }
    return out;
}

// ImageFilter.MinFilter(3) / MaxFilter(3) : par composante, bords prolonges (ImagingExpand).
Image8 rank_filter3(const Image8& in, bool maximum) {
    Image8 out(in.w, in.h, in.c);
    for (int y = 0; y < in.h; y++) {
        for (int x = 0; x < in.w; x++) {
            for (int c = 0; c < in.c; c++) {
                int v = maximum ? 0 : 255;
                for (int dy = -1; dy <= 1; dy++) {
                    const int sy = std::clamp(y + dy, 0, in.h - 1);
                    for (int dx = -1; dx <= 1; dx++) {
                        const int s = in.at(std::clamp(x + dx, 0, in.w - 1), sy, c);
                        v = maximum ? std::max(v, s) : std::min(v, s);
                    }
                }
                out.at(x, y, c) = static_cast<uint8_t>(v);
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Etapes du script
// ---------------------------------------------------------------------------------------------------------------

enum class Wrap { Wrap, Mirror, Clamp };

// G_TX_MIRROR = 1, G_TX_CLAMP = 2
Wrap wrap_mode(int flags) {
    return (flags & 2) ? Wrap::Clamp : (flags & 1) ? Wrap::Mirror : Wrap::Wrap;
}

int source_index(int i, int size, Wrap mode) {
    if (mode == Wrap::Wrap) {
        return ((i % size) + size) % size;
    }
    if (mode == Wrap::Mirror) {
        i = ((i % (2 * size)) + 2 * size) % (2 * size);
        return i < size ? i : 2 * size - 1 - i;
    }
    return std::clamp(i, 0, size - 1);
}

// Bandes de l'animation d'intro Snowblind (320x12 et 320x6), uniques a chaque image.
bool is_generated_every_frame(int width, int height) {
    return width == 320 && height <= 12;
}

struct Texture {
    std::string name;   // empreinte, 16 chiffres hexadecimaux
    fs::path png;
    Image8 rgba;
    Wrap ms = Wrap::Wrap, mt = Wrap::Wrap;
    int version = 0;
    bool skipped = false;
};

// alpha_modes : repetition ecartee si un seul des bords opposes est vide, ou s'ils different nettement plus que les
// rangees voisines de l'image. get(i, j) : rangee i (le long de l'axe teste), element j.
template <typename Get>
Wrap alpha_mode(Wrap current, int rows, int len, Get get) {
    if (current != Wrap::Wrap || rows < 2) {
        return current;
    }
    bool first_empty = true, last_empty = true;
    int64_t diff = 0;
    for (int j = 0; j < len; j++) {
        first_empty &= get(0, j) == 0;
        last_empty &= get(rows - 1, j) == 0;
        diff += std::abs(get(0, j) - get(rows - 1, j));
    }
    if (first_empty != last_empty) {
        return Wrap::Clamp;
    }
    float max_step = 0.0f;
    for (int i = 0; i + 1 < rows; i++) {
        int64_t step = 0;
        for (int j = 0; j < len; j++) {
            step += std::abs(get(i + 1, j) - get(i, j));
        }
        max_step = std::max(max_step, static_cast<float>(step) / static_cast<float>(len));
    }
    const float mean = static_cast<float>(diff) / static_cast<float>(len);
    return mean > MAX_WRAP_STEP * max_step ? Wrap::Clamp : current;
}

std::pair<Wrap, Wrap> alpha_modes(const Image8& rgba, Wrap ms, Wrap mt) {
    const Wrap s = alpha_mode(ms, rgba.w, rgba.h, [&](int i, int j) { return int(rgba.at(i, j, 3)); });
    const Wrap t = alpha_mode(mt, rgba.h, rgba.w, [&](int i, int j) { return int(rgba.at(j, i, 3)); });
    return {s, t};
}

struct Around {
    const Image8* left = nullptr;
    const Image8* right = nullptr;
    const Image8* top = nullptr;
    const Image8* bottom = nullptr;
};

// pad : composantes [c0, c0 + nc) de l'image RGBA, prolongees comme la console le ferait, ou avec les tuiles voisines.
Image8 pad(const Image8& src, int c0, int nc, Wrap ms, Wrap mt, const Around& around) {
    const int w = src.w, h = src.h;
    Image8 out(w + 2 * PAD, h + 2 * PAD, nc);
    std::vector<int> xs(out.w), ys(out.h);
    for (int x = 0; x < out.w; x++) {
        xs[x] = source_index(x - PAD, w, ms);
    }
    for (int y = 0; y < out.h; y++) {
        ys[y] = source_index(y - PAD, h, mt);
    }
    for (int y = 0; y < out.h; y++) {
        for (int x = 0; x < out.w; x++) {
            for (int c = 0; c < nc; c++) {
                out.at(x, y, c) = src.at(xs[x], ys[y], c0 + c);
            }
        }
    }
    for (int c = 0; c < nc; c++) {
        if (around.left != nullptr) {
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < PAD; x++) {
                    out.at(x, PAD + y, c) = around.left->at(around.left->w - PAD + x, y, c0 + c);
                }
            }
        }
        if (around.right != nullptr) {
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < PAD; x++) {
                    out.at(PAD + w + x, PAD + y, c) = around.right->at(x, y, c0 + c);
                }
            }
        }
        if (around.top != nullptr) {
            for (int y = 0; y < PAD; y++) {
                for (int x = 0; x < w; x++) {
                    out.at(PAD + x, y, c) = around.top->at(x, around.top->h - PAD + y, c0 + c);
                }
            }
        }
        if (around.bottom != nullptr) {
            for (int y = 0; y < PAD; y++) {
                for (int x = 0; x < w; x++) {
                    out.at(PAD + x, PAD + h + y, c) = around.bottom->at(x, y, c0 + c);
                }
            }
        }
    }
    return out;
}

// keep_solid : zone entierement transparente (ou opaque) dans l'original, voisins compris -> idem dans le pack.
// apad : alpha d'origine avec son bord de PAD.
void keep_solid(Image8& result, const Image8& apad) {
    const int w = apad.w - 2 * PAD, h = apad.h - 2 * PAD;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int lo = 255, hi = 0;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    const int v = apad.at(PAD + x + dx, PAD + y + dy, 0);
                    lo = std::min(lo, v);
                    hi = std::max(hi, v);
                }
            }
            if (hi != 0 && lo != 255) {
                continue;
            }
            const uint8_t value = hi == 0 ? 0 : 255;
            for (int by = 0; by < SCALE; by++) {
                for (int bx = 0; bx < SCALE; bx++) {
                    result.at(x * SCALE + bx, y * SCALE + by, 3) = value;
                }
            }
        }
    }
}

// make_faithful : corrige l'image agrandie pour que, reduite, elle redonne l'originale ; chaque pixel reste entre le
// minimum et le maximum de son voisinage 3x3 d'origine.
Image8 make_faithful(const Image8& big, const Image8& original, float amount) {
    const int w = original.w, h = original.h, W = w * SCALE, H = h * SCALE;
    const Image8 low8 = resize8(rank_filter3(original, false), W, H, BILINEAR);
    const Image8 high8 = resize8(rank_filter3(original, true), W, H, BILINEAR);
    std::vector<float> result(big.px.begin(), big.px.end());
    ImageF error(w, h);
    for (int pass = 0; pass < FAITHFUL_PASSES; pass++) {
        for (int c = 0; c < 3; c++) {
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    // numpy (reshape(h, 4, w, 4, 3).mean((1, 3))) : somme float32 dans l'ordre de la memoire.
                    float sum = 0.0f;
                    for (int by = 0; by < SCALE; by++) {
                        for (int bx = 0; bx < SCALE; bx++) {
                            sum += result[(size_t(y * SCALE + by) * W + x * SCALE + bx) * 3 + c];
                        }
                    }
                    const float mean = sum / float(SCALE * SCALE);
                    const float target = original.at(x, y, c);
                    error.px[size_t(y) * w + x] = amount * (target - mean);
                }
            }
            const ImageF up = resizeF(error, W, H, BICUBIC);
            for (size_t i = 0; i < up.px.size(); i++) {
                float& r = result[i * 3 + c];
                const float v = r + up.px[i];
                r = std::min(std::max(v, float(low8.px[i * 3 + c])), float(high8.px[i * 3 + c]));
            }
        }
    }
    Image8 out(W, H, 3);
    for (size_t i = 0; i < result.size(); i++) {
        out.px[i] = static_cast<uint8_t>(result[i] + 0.5f);
    }
    return out;
}

// Image.blend(a, b, alpha) de Pillow (Blend.c) : calcul en float, troncature.
void blend(Image8& a, const Image8& b, float alpha) {
    for (size_t i = 0; i < a.px.size(); i++) {
        const int x = a.px[i], y = b.px[i];
        a.px[i] = static_cast<uint8_t>(x + alpha * (y - x));
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Analyse : mipmaps et tuiles voisines
// ---------------------------------------------------------------------------------------------------------------

// Sommes 2x2 (moyenne * 4) d'une image RGBA.
std::vector<uint16_t> half_sums(const Image8& a) {
    const int w = a.w / 2, h = a.h / 2;
    std::vector<uint16_t> out(size_t(w) * h * 4);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            for (int c = 0; c < 4; c++) {
                out[(size_t(y) * w + x) * 4 + c] = static_cast<uint16_t>(a.at(2 * x, 2 * y, c) +
                    a.at(2 * x, 2 * y + 1, c) + a.at(2 * x + 1, 2 * y, c) + a.at(2 * x + 1, 2 * y + 1, c));
            }
        }
    }
    return out;
}

// Parallelisme simple : fn(i) pour i < n, sur tous les coeurs ; tick(fait) appele depuis le thread appelant.
template <typename Fn>
void parallel_for(size_t n, Fn&& fn, const std::function<void(size_t)>& tick, const std::atomic<bool>* cancel) {
    std::atomic<size_t> next{0}, done{0};
    std::atomic<bool> stop{false};
    std::mutex error_mutex;
    std::string error;
    const unsigned count = std::max(1u, std::min<unsigned>(std::thread::hardware_concurrency(),
        static_cast<unsigned>(std::max<size_t>(n, 1))));
    std::vector<std::thread> threads;
    std::atomic<unsigned> running{count};
    for (unsigned t = 0; t < count; t++) {
        threads.emplace_back([&] {
            for (;;) {
                const size_t i = next.fetch_add(1);
                if (i >= n || stop.load()) {
                    break;
                }
                try {
                    fn(i);
                } catch (const std::exception& e) {
                    std::lock_guard lock(error_mutex);
                    if (error.empty()) {
                        error = e.what();
                    }
                    stop = true;
                }
                done.fetch_add(1);
            }
            running.fetch_sub(1);
        });
    }
    while (running.load() != 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (cancel != nullptr && cancel->load()) {
            stop = true;
        }
        if (tick) {
            tick(done.load());
        }
    }
    for (auto& t : threads) {
        t.join();
    }
    if (!error.empty()) {
        throw std::runtime_error(error);
    }
    if (cancel != nullptr && cancel->load()) {
        throw Cancelled{};
    }
}

// find_mip_parents : chaque niveau de mipmap a sa propre empreinte ; retrouve par le contenu le niveau 2x plus grand.
std::vector<int> find_mip_parents(const std::vector<Texture*>& textures, const std::function<void(size_t)>& tick,
    const std::atomic<bool>* cancel) {
    std::map<std::pair<int, int>, std::vector<int>> by_size;
    for (int i = 0; i < int(textures.size()); i++) {
        by_size[{textures[i]->rgba.h, textures[i]->rgba.w}].push_back(i);
    }
    std::vector<int> parents(textures.size(), -1);
    std::vector<std::pair<int, const std::vector<int>*>> jobs;  // enfant, candidats
    std::map<int, std::vector<uint16_t>> halves;
    for (const auto& [size, names] : by_size) {
        const auto larger = by_size.find({size.first * 2, size.second * 2});
        if (larger == by_size.end()) {
            continue;
        }
        for (int n : larger->second) {
            halves.emplace(n, std::vector<uint16_t>{});
        }
        for (int n : names) {
            jobs.emplace_back(n, &larger->second);
        }
    }
    std::vector<int> half_names;
    for (auto& [n, _] : halves) {
        half_names.push_back(n);
    }
    parallel_for(half_names.size(), [&](size_t i) { halves.at(half_names[i]) = half_sums(textures[half_names[i]]->rgba); },
        nullptr, cancel);
    parallel_for(jobs.size(), [&](size_t j) {
        const auto [child, candidates] = jobs[j];
        const Image8& a = textures[child]->rgba;
        const size_t count = a.px.size();
        // Somme des |4 * enfant - somme 2x2| : moyenne = total / 4 / count. Au-dela de 9 de moyenne, inutile de finir.
        int64_t best_total = int64_t(36) * int64_t(count);
        int best = -1;
        for (int candidate : *candidates) {
            const auto& sums = halves.at(candidate);
            int64_t total = 0;
            bool aborted = false;
            for (size_t i = 0; i < count; i++) {
                total += std::abs(int(sums[i]) - 4 * int(a.px[i]));
                if ((i & 255) == 255 && total >= best_total) {
                    aborted = true;
                    break;
                }
            }
            if (!aborted && total < best_total) {
                best_total = total;
                best = candidate;
            }
        }
        if (best >= 0) {
            const float error = static_cast<float>(double(best_total) / 4.0) / static_cast<float>(count);
            if (error < MAX_MIP_ERROR) {
                parents[child] = best;
            }
        }
    }, tick, cancel);
    return parents;
}

// find_neighbours : tuiles d'une meme grande image (menus, ciels), a droite (axis 1) ou dessous (axis 0).
// Seules les paires reciproques et sans ambiguite sont gardees. Renvoie {tuile: suivante} (-1 : aucune).
std::vector<int> find_neighbours(const std::vector<Texture*>& textures, const std::vector<int>& clamped, int axis,
    const std::atomic<bool>* cancel) {
    std::vector<int> names;
    for (int n : clamped) {
        if ((axis == 1 ? textures[n]->rgba.w : textures[n]->rgba.h) >= 2 * PAD) {
            names.push_back(n);
        }
    }
    auto edge = [&](int n, bool last) {
        const Image8& a = textures[n]->rgba;
        const int len = axis == 1 ? a.h : a.w;
        std::vector<int16_t> e(size_t(len) * 4);
        for (int i = 0; i < len; i++) {
            for (int c = 0; c < 4; c++) {
                e[size_t(i) * 4 + c] = axis == 1 ? a.at(last ? a.w - 1 : 0, i, c) : a.at(i, last ? a.h - 1 : 0, c);
            }
        }
        return e;
    };
    std::vector<std::vector<int16_t>> first(names.size()), last(names.size());
    std::map<size_t, std::vector<int>> by_length;  // indices dans names, dans l'ordre
    for (size_t i = 0; i < names.size(); i++) {
        first[i] = edge(names[i], false);
        last[i] = edge(names[i], true);
        by_length[first[i].size() / 4].push_back(int(i));
    }
    // Ecart-type par composante d'un bord (numpy, float32, sommes dans l'ordre des pixels).
    auto plain = [](const std::vector<int16_t>& e) {
        const size_t len = e.size() / 4;
        float worst = 0.0f;
        for (int c = 0; c < 4; c++) {
            float sum = 0.0f;
            for (size_t i = 0; i < len; i++) {
                sum += float(e[i * 4 + c]);
            }
            const float mean = sum / float(len);
            float sq = 0.0f;
            for (size_t i = 0; i < len; i++) {
                const float d = float(e[i * 4 + c]) - mean;
                sq += d * d;
            }
            worst = std::max(worst, std::sqrt(sq / float(len)));
        }
        return worst < 4.0f;
    };
    auto closest = [&](const std::vector<std::vector<int16_t>>& edges, const std::vector<std::vector<int16_t>>& others) {
        std::vector<int> found(names.size(), -1);
        std::vector<std::pair<const std::vector<int>*, size_t>> jobs;
        for (const auto& [len, group] : by_length) {
            for (size_t i = 0; i < group.size(); i++) {
                jobs.emplace_back(&group, i);
            }
        }
        parallel_for(jobs.size(), [&](size_t j) {
            const auto& group = *jobs[j].first;
            const size_t i = jobs[j].second;
            const int n = group[i];
            if (group.size() < 2 || plain(edges[n])) {
                return;  // bord uni : rien a reconnaitre
            }
            const auto& e = edges[n];
            int64_t t0 = INT64_MAX, t1 = INT64_MAX;
            int i0 = -1;
            for (size_t k = 0; k < group.size(); k++) {
                if (k == i) {
                    continue;
                }
                const auto& o = others[group[k]];
                int64_t total = 0;
                for (size_t p = 0; p < e.size(); p++) {
                    total += std::abs(o[p] - e[p]);
                }
                if (total < t0) {
                    t1 = t0;
                    t0 = total;
                    i0 = int(k);
                } else if (total < t1) {
                    t1 = total;
                }
            }
            const float count = float(e.size());
            const float e0 = float(t0) / count;
            const float e1 = t1 == INT64_MAX ? INFINITY : float(t1) / count;
            if (e0 <= MAX_EDGE_ERROR && e0 <= EDGE_AMBIGUITY * e1) {
                found[n] = group[i0];
            }
        }, nullptr, cancel);
        return found;
    };
    const auto following = closest(last, first), previous = closest(first, last);
    std::vector<int> result(textures.size(), -1);
    for (size_t n = 0; n < names.size(); n++) {
        const int m = following[n];
        if (m >= 0 && previous[m] == int(n)) {
            result[names[n]] = names[m];
        }
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------------
// References de recoloration
// ---------------------------------------------------------------------------------------------------------------

// Empreinte des pixels sans la palette (FNV-1a), identique a TextureRecolor::hashIndices du fork RT64.
std::string hash_indices(const std::vector<uint8_t>& tmem, int siz, int tmem_addr, int line, int width, int height) {
    const int row = std::max((width << siz) >> 1, 1);
    uint64_t value = 0xCBF29CE484222325ull;
    auto feed = [&](uint8_t byte) { value = (value ^ byte) * 0x100000001B3ull; };
    feed(uint8_t(width & 0xFF));
    feed(uint8_t((width >> 8) & 0xFF));
    feed(uint8_t(height & 0xFF));
    feed(uint8_t((height >> 8) & 0xFF));
    feed(uint8_t(siz));
    for (int y = 0; y < height; y++) {
        const int start = tmem_addr * 8 + y * line * 8;
        for (int x = 0; x < row; x++) {
            const size_t index = size_t(((start + x) ^ ((y & 1) ? 4 : 0)) & 0x7FF);
            feed(index < tmem.size() ? tmem[index] : 0);
        }
    }
    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(value));
    return text;
}

// Somme float32 de numpy (pairwise_sum, 8 accumulateurs par bloc de 128).
float numpy_pairwise_sum(const float* a, size_t n) {
    if (n < 8) {
        float res = 0.0f;
        for (size_t i = 0; i < n; i++) {
            res += a[i];
        }
        return res;
    }
    if (n <= 128) {
        float r[8];
        for (int j = 0; j < 8; j++) {
            r[j] = a[j];
        }
        size_t i = 8;
        for (; i < n - (n % 8); i += 8) {
            for (int j = 0; j < 8; j++) {
                r[j] += a[i + j];
            }
        }
        float res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; i++) {
            res += a[i];
        }
        return res;
    }
    size_t n2 = n / 2;
    n2 -= n2 % 8;
    return numpy_pairwise_sum(a, n2) + numpy_pairwise_sum(a + n2, n - n2);
}

// color_contrast : plus les couleurs d'une texture sont distinctes, mieux ses contours guident une recoloration.
float color_contrast(const Image8& rgba) {
    std::vector<uint32_t> colors;
    colors.reserve(size_t(rgba.w) * rgba.h);
    for (size_t i = 0; i < size_t(rgba.w) * rgba.h; i++) {
        colors.push_back((uint32_t(rgba.px[i * 4]) << 16) | (uint32_t(rgba.px[i * 4 + 1]) << 8) | rgba.px[i * 4 + 2]);
    }
    std::sort(colors.begin(), colors.end());
    colors.erase(std::unique(colors.begin(), colors.end()), colors.end());
    if (colors.size() < 2) {
        return 0.0f;
    }
    std::vector<float> nearest(colors.size());
    for (size_t i = 0; i < colors.size(); i++) {
        float best = INFINITY;
        for (size_t j = 0; j < colors.size(); j++) {
            if (i == j) {
                continue;
            }
            const int dr = int(colors[i] >> 16) - int(colors[j] >> 16);
            const int dg = int((colors[i] >> 8) & 0xFF) - int((colors[j] >> 8) & 0xFF);
            const int db = int(colors[i] & 0xFF) - int(colors[j] & 0xFF);
            best = std::min(best, std::sqrt(float(dr * dr + dg * dg + db * db)));
        }
        nearest[i] = best;
    }
    return 0.0f + numpy_pairwise_sum(nearest.data(), nearest.size());
}

// Fichier ecrit sous un nom provisoire puis renomme : l'ancien reste entier en cas d'arret brutal.
// Python : json.dumps(indent=1), ecrit en mode texte sous Windows (fins de ligne CRLF).
void write_text(const fs::path& path, const std::string& text) {
    std::string out;
    out.reserve(text.size() + text.size() / 16);
    for (char c : text) {
        if (c == '\n') {
            out += '\r';
        }
        out += c;
    }
    fs::path partial = path;
    partial += ".partiel";
    std::ofstream file(partial, std::ios::binary | std::ios::trunc);
    file.write(out.data(), static_cast<std::streamsize>(out.size()));
    file.close();
    std::error_code ec;
    if (file) {
        fs::rename(partial, path, ec);
    }
    if (!file || ec) {
        throw std::runtime_error("ecriture impossible : " + path_text(path));
    }
}

// Pack a completer. files : empreinte RT64 -> image presente sur le disque ; une entree sans fichier est a refabriquer.
struct ExistingPack {
    nlohmann::ordered_json db;
    std::map<std::string, fs::path> files;
    std::map<std::string, std::string> references;  // rt64-recolor.json
    int hash_version = -1;
};

ExistingPack read_existing_pack(const fs::path& pack) {
    ExistingPack out;
    std::error_code ec;
    if (fs::is_regular_file(pack / "rt64.json", ec)) {
        const auto bytes = read_file(pack / "rt64.json");
        out.db = nlohmann::ordered_json::parse(bytes.begin(), bytes.end(), nullptr, false);
        if (!out.db.is_object() || !out.db.contains("textures") || !out.db["textures"].is_array()) {
            throw std::runtime_error("pack existant illisible, a deplacer ou supprimer : " + path_text(pack / "rt64.json"));
        }
        if (const auto config = out.db.find("configuration"); config != out.db.end() && config->is_object()) {
            out.hash_version = config->value("hashVersion", -1);
        }
        for (const auto& entry : out.db["textures"]) {
            if (!entry.is_object() || !entry.contains("hashes") || !entry["hashes"].is_object()) {
                continue;
            }
            const std::string hash = entry["hashes"].value("rt64", std::string());
            const std::string file = entry.value("path", std::string());
            if (hash.empty() || file.empty()) {
                continue;
            }
            for (const char* extension : {"", ".dds", ".png"}) {
                const fs::path path = pack / fs::path(std::u8string(file.begin(), file.end()) +
                    std::u8string(extension, extension + std::strlen(extension)));
                if (fs::is_regular_file(path, ec)) {
                    out.files.emplace(hash, path);
                    break;
                }
            }
        }
    }
    if (fs::is_regular_file(pack / "rt64-recolor.json", ec)) {
        const auto bytes = read_file(pack / "rt64-recolor.json");
        const auto recolor = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
        if (recolor.is_object() && recolor.contains("references") && recolor["references"].is_object()) {
            for (const auto& [key, value] : recolor["references"].items()) {
                if (value.is_string()) {
                    out.references[key] = value.get<std::string>();
                }
            }
        }
    }
    return out;
}

// write_recolor_references : textures a palette, une reference par dessin (peinture des voitures).
// Une reference deja dans le pack est gardee si sa texture y est toujours (existing, vide pour un pack neuf).
size_t write_recolor_references(const fs::path& dump, const fs::path& pack, const std::vector<Texture*>& textures,
    const ExistingPack& existing, const std::atomic<bool>* cancel) {
    std::vector<std::string> tile_files;
    for (const auto& entry : fs::directory_iterator(dump)) {
        const std::string file = entry.path().filename().string();
        if (file.size() > 10 && file.ends_with(".tile.json")) {
            tile_files.push_back(file);
        }
    }
    std::sort(tile_files.begin(), tile_files.end());
    std::map<std::string, std::string> tiles;
    for (const auto& file : tile_files) {
        tiles[file.substr(0, 16)] = file;
    }
    struct Entry {
        bool used = false;
        std::string key;
        float contrast = 0.0f;
    };
    std::vector<Entry> entries(textures.size());
    parallel_for(textures.size(), [&](size_t i) {
        const Texture& t = *textures[i];
        const auto it = tiles.find(t.name);
        if (it == tiles.end()) {
            throw std::runtime_error("description de tuile absente : " + t.name);
        }
        const fs::path info = dump / it->second;
        std::string tmem_name = it->second;
        tmem_name.replace(tmem_name.size() - 10, 10, ".tmem");
        const fs::path tmem = dump / tmem_name;
        const auto bytes = read_file(info);
        const auto data = nlohmann::json::parse(bytes.begin(), bytes.end());
        const auto tlut = data.find("tlut");
        if (tlut == data.end() || tlut->is_null() || (tlut->is_string() && tlut->get<std::string>() == "None")) {
            return;
        }
        const auto& tile = data.at("tile");
        if (tile.at("siz").get<int>() > 1 || !fs::is_regular_file(tmem)) {
            return;
        }
        entries[i].key = hash_indices(read_file(tmem), tile.at("siz").get<int>(), tile.at("tmem").get<int>(),
            tile.at("line").get<int>(), t.rgba.w, t.rgba.h);
        entries[i].contrast = color_contrast(t.rgba);
        entries[i].used = true;
    }, nullptr, cancel);
    std::map<std::string, std::pair<float, std::string>> best;
    for (size_t i = 0; i < textures.size(); i++) {
        if (!entries[i].used) {
            continue;
        }
        const std::pair<float, std::string> candidate{entries[i].contrast, textures[i]->name};
        auto [it, inserted] = best.try_emplace(entries[i].key, candidate);
        if (!inserted && it->second < candidate) {
            it->second = candidate;
        }
    }
    std::map<std::string, std::string> references = existing.references;
    for (const auto& [key, value] : best) {
        auto [it, inserted] = references.try_emplace(key, value.second);
        if (!inserted && !existing.files.contains(it->second)) {
            it->second = value.second;
        }
    }
    std::error_code ec;
    if (references == existing.references && fs::is_regular_file(pack / "rt64-recolor.json", ec)) {
        return references.size();
    }
    std::string text = "{\n \"version\": 1,\n \"references\": {";
    if (references.empty()) {
        text += "}\n}";
    } else {
        bool first = true;
        for (const auto& [key, value] : references) {
            text += first ? "\n" : ",\n";
            text += "  \"" + key + "\": \"" + value + "\"";
            first = false;
        }
        text += "\n }\n}";
    }
    write_text(pack / "rt64-recolor.json", text);
    return references.size();
}

// ---------------------------------------------------------------------------------------------------------------
// Real-ESRGAN
// ---------------------------------------------------------------------------------------------------------------

size_t count_png(const fs::path& dir) {
    size_t n = 0;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == ".png") {
            n++;
        }
    }
    return n;
}

void run_upscaler(const MakePackOptions& options, const fs::path& in, const fs::path& out, const fs::path& log,
    size_t expected, const std::function<void(size_t)>& tick, const std::atomic<bool>* cancel) {
#if defined(_WIN32)
    const fs::path exe = fs::absolute(*options.upscaler);
    std::wstring cmd = L"\"" + exe.wstring() + L"\" -i \"" + in.wstring() + L"\" -o \"" + out.wstring() + L"\" -n " +
        fs::path(options.model).wstring() + L" -s " + std::to_wstring(SCALE) + L" -f png";
    if (!options.fast) {
        cmd += L" -x";
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE log_handle = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE null_handle = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = null_handle;
    si.hStdOutput = log_handle;
    si.hStdError = log_handle;
    PROCESS_INFORMATION pi{};
    const std::wstring cwd = exe.parent_path().wstring();
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
        cwd.c_str(), &si, &pi);
    if (log_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(log_handle);
    }
    if (null_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(null_handle);
    }
    if (!ok) {
        throw std::runtime_error("lancement impossible de " + path_text(exe) + " (erreur " +
            std::to_string(GetLastError()) + ")");
    }
    CloseHandle(pi.hThread);
    bool cancelled = false;
    while (WaitForSingleObject(pi.hProcess, 250) == WAIT_TIMEOUT) {
        if (cancel != nullptr && cancel->load()) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            cancelled = true;
            break;
        }
        if (tick) {
            tick(std::min(count_png(out), expected));
        }
    }
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (cancelled) {
        throw Cancelled{};
    }
    if (code != 0) {
        std::string tail;
        try {
            const auto bytes = read_file(log);
            tail.assign(bytes.end() - std::min<size_t>(bytes.size(), 600), bytes.end());
        } catch (...) {
        }
        throw std::runtime_error("l'outil d'agrandissement a echoue (code " + std::to_string(code) + ") : " + tail);
    }
#else
    (void)options; (void)in; (void)out; (void)log; (void)expected; (void)tick; (void)cancel;
    throw std::runtime_error("Real-ESRGAN : lancement non gere sur ce systeme");
#endif
}

// Dossier temporaire propre a cette fabrication, supprime a la fin. Range a cote du pack (pas dans %TEMP%) :
// RecompLauncher demande que le jeu n'ecrive que dans son dossier et celui de ses donnees.
struct TempDir {
    fs::path path;
    explicit TempDir(const fs::path& base) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
#if defined(_WIN32)
        const unsigned long pid = GetCurrentProcessId();
#else
        const unsigned long pid = 0;
#endif
        path = base / ("tgo_make_pack_" + std::to_string(pid) + "_" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

} // namespace

std::optional<fs::path> find_upscaler() {
#if defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        if (n == 0) {
            return std::nullopt;
        }
        if (n < buffer.size()) {
            buffer.resize(n);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    const fs::path exe = fs::path(buffer).parent_path() / "realesrgan" / "realesrgan-ncnn-vulkan.exe";
    std::error_code ec;
    if (fs::is_regular_file(exe, ec)) {
        return exe;
    }
#endif
    return std::nullopt;
}

bool make_pack(const MakePackOptions& options, const std::function<void(const Progress&)>& progress,
    const std::atomic<bool>* cancel, std::string& error, MakePackStats* stats) {
    // Part de chaque etape dans la barre de progression (l'IA est de loin la plus longue).
    const bool ai_possible = options.upscaler.has_value();
    const float weights[] = {0.04f, 0.04f, 0.03f, ai_possible ? 0.70f : 0.0f, 0.15f, 0.02f, 0.02f};
    float total_weight = 0.0f;
    for (float w : weights) {
        total_weight += w;
    }
    float base = 0.0f;
    int stage = 0;
    std::string step;
    size_t stage_count = 0;
    auto begin = [&](int s, std::string name) {
        base = 0.0f;
        for (int i = 0; i < s; i++) {
            base += weights[i];
        }
        stage = s;
        step = std::move(name);
        if (progress) {
            progress({step, base / total_weight, stage, stage_count});
        }
    };
    auto tick_of = [&](size_t total) {
        return std::function<void(size_t)>([&, total](size_t done) {
            if (progress) {
                const float part = total == 0 ? 1.0f : float(done) / float(total);
                progress({step, (base + weights[stage] * std::min(part, 1.0f)) / total_weight, stage, stage_count});
            }
        });
    };

    try {
        // --- Lecture de l'extraction ---
        begin(0, "Lecture des textures");
        if (!fs::is_directory(options.dump)) {
            throw std::runtime_error("dossier d'extraction introuvable : " + path_text(options.dump));
        }
        const std::regex dump_name(R"(^([0-9a-f]{16})\.v(\d+)\.png$)");
        std::vector<std::string> files;
        for (const auto& entry : fs::directory_iterator(options.dump)) {
            files.push_back(entry.path().filename().string());
        }
        std::sort(files.begin(), files.end());
        const std::set<std::string> only(options.only.begin(), options.only.end());
        std::vector<Texture> all;
        for (const auto& file : files) {
            std::smatch match;
            if (std::regex_match(file, match, dump_name) &&
                (only.empty() || only.contains(file.substr(0, file.size() - 4)))) {
                Texture t;
                t.name = match[1];
                t.version = std::stoi(match[2]);
                t.png = options.dump / file;
                all.push_back(std::move(t));
            }
        }
        parallel_for(all.size(), [&](size_t i) {
            Texture& t = all[i];
            t.rgba = load_png(t.png, 4);
            if (is_generated_every_frame(t.rgba.w, t.rgba.h)) {
                t.skipped = true;
                t.rgba = Image8();
                return;
            }
            std::string tile_name = t.png.filename().string();
            tile_name.replace(tile_name.size() - 4, 4, ".tile.json");
            const auto bytes = read_file(options.dump / tile_name);
            const auto tile = nlohmann::json::parse(bytes.begin(), bytes.end()).at("tile");
            t.ms = wrap_mode(tile.at("cms").get<int>());
            t.mt = wrap_mode(tile.at("cmt").get<int>());
        }, tick_of(all.size()), cancel);
        std::vector<Texture*> textures;
        std::set<int> versions;
        size_t skipped = 0;
        for (auto& t : all) {
            if (t.skipped) {
                skipped++;
            } else {
                textures.push_back(&t);
                versions.insert(t.version);
            }
        }
        if (textures.empty()) {
            throw std::runtime_error("aucune texture trouvee dans " + path_text(options.dump));
        }
        if (versions.size() != 1) {
            std::string list;
            for (int v : versions) {
                list += (list.empty() ? "" : ", ") + std::to_string(v);
            }
            throw std::runtime_error("extraction melangeant plusieurs versions d'empreintes : " + list);
        }
        const size_t n = textures.size();

        // --- Pack a completer : textures absentes seulement ---
        ExistingPack existing;
        if (options.merge) {
            existing = read_existing_pack(options.pack);
            if (existing.hash_version >= 0 && existing.hash_version != *versions.begin()) {
                throw std::runtime_error("le pack existant utilise une autre version d'empreintes (" +
                    std::to_string(existing.hash_version) + "), a deplacer ou supprimer : " + path_text(options.pack));
            }
        }
        std::vector<char> is_new(n, 0);
        size_t added = 0;
        for (size_t i = 0; i < n; i++) {
            is_new[i] = !existing.files.contains(textures[i]->name);
            added += is_new[i];
        }

        // --- Analyse ---
        begin(1, "Analyse (mipmaps, raccords)");
        const std::vector<int> parents = find_mip_parents(textures, tick_of(n), cancel);
        std::vector<int> clamped;
        for (int i = 0; i < int(n); i++) {
            if (textures[i]->ms == Wrap::Clamp && textures[i]->mt == Wrap::Clamp && parents[i] < 0) {
                clamped.push_back(i);
            }
        }
        const std::vector<int> right = find_neighbours(textures, clamped, 1, cancel);
        const std::vector<int> below = find_neighbours(textures, clamped, 0, cancel);
        std::vector<int> left(n, -1), above(n, -1);
        size_t joins = 0;
        for (size_t i = 0; i < n; i++) {
            if (right[i] >= 0) {
                left[right[i]] = int(i);
                joins++;
            }
            if (below[i] >= 0) {
                above[below[i]] = int(i);
                joins++;
            }
        }
        auto around_of = [&](size_t i) {
            Around a;
            a.left = left[i] >= 0 ? &textures[left[i]]->rgba : nullptr;
            a.right = right[i] >= 0 ? &textures[right[i]]->rgba : nullptr;
            a.top = above[i] >= 0 ? &textures[above[i]]->rgba : nullptr;
            a.bottom = below[i] >= 0 ? &textures[below[i]]->rgba : nullptr;
            return a;
        };
        // Couleur gardee telle quelle sous alpha 0 : le jeu l'affiche parfois (cadre du panneau START).
        auto padded_color = [&](size_t i) {
            return pad(textures[i]->rgba, 0, 3, textures[i]->ms, textures[i]->mt, around_of(i));
        };
        auto padded_alpha = [&](size_t i) {
            const auto [ms, mt] = alpha_modes(textures[i]->rgba, textures[i]->ms, textures[i]->mt);
            return pad(textures[i]->rgba, 3, 1, ms, mt, around_of(i));
        };

        fs::create_directories(options.pack);
        TempDir tmp(fs::absolute(options.pack).parent_path());
        // Images fabriquees : a cote du pack a completer, puis deplacees d'un coup a la fin.
        const fs::path out_dir = options.merge ? tmp.path / "pack" : options.pack;
        fs::create_directories(out_dir);
        // A calculer : les textures nouvelles et, pour leurs niveaux reduits, les niveaux superieurs deja dans le pack.
        std::vector<char> needed = is_new;
        for (size_t i = 0; i < n; i++) {
            if (is_new[i]) {
                for (int p = parents[i]; p >= 0; p = parents[p]) {
                    needed[p] = 1;
                }
            }
        }
        // Niveau superieur deja dans le pack : ses couleurs viennent du pack, sans relancer l'IA (l'alpha se recalcule).
        auto existing_colors = [&](size_t i, Image8& result) {
            const fs::path& file = existing.files.at(textures[i]->name);
            if (file.extension() != ".png") {
                return;
            }
            const Image8 image = load_png(file, 4);
            if (image.w != result.w || image.h != result.h) {
                return;
            }
            for (size_t p = 0; p < image.px.size(); p += 4) {
                std::copy_n(&image.px[p], 3, &result.px[p]);
            }
        };

        // --- Entrees de l'IA ---
        begin(2, "Preparation");
        std::vector<char> use_ai(n, 0);
        std::vector<size_t> ai_list;
        for (size_t i = 0; i < n; i++) {
            if (is_new[i] && options.upscaler && parents[i] < 0 && textures[i]->rgba.w * textures[i]->rgba.h >= MIN_AI_AREA) {
                use_ai[i] = 1;
                ai_list.push_back(i);
            }
        }
        const fs::path ai_in = tmp.path / "in";
        const fs::path ai_out = options.ai_outputs ? *options.ai_outputs : tmp.path / "out";
        fs::create_directories(ai_in);
        fs::create_directories(ai_out);
        auto missing_ai = [&] {
            size_t missing = 0;
            for (size_t i : ai_list) {
                if (!fs::is_regular_file(ai_out / (textures[i]->name + ".png"))) {
                    missing++;
                }
            }
            return missing;
        };
        const bool reuse_ai = options.ai_outputs.has_value() && !ai_list.empty() && missing_ai() == 0;
        if (!ai_list.empty() && !reuse_ai) {
            parallel_for(ai_list.size(), [&](size_t k) {
                const size_t i = ai_list[k];
                save_png(ai_in / (textures[i]->name + ".png"), padded_color(i), 1);
            }, tick_of(ai_list.size()), cancel);
        }

        // --- IA ---
        if (!ai_list.empty() && !reuse_ai) {
            stage_count = ai_list.size();
            begin(3, "Agrandissement par IA (" + std::to_string(ai_list.size()) + " images)");
            run_upscaler(options, ai_in, ai_out, tmp.path / "realesrgan.log", ai_list.size(), tick_of(ai_list.size()),
                cancel);
            if (const size_t missing = missing_ai(); missing != 0) {
                throw std::runtime_error("l'outil d'agrandissement n'a pas produit " + std::to_string(missing) +
                    " image(s)");
            }
        }

        // --- Assemblage ---
        begin(4, "Assemblage des textures");
        std::vector<char> is_parent(n, 0);
        for (size_t i = 0; i < n; i++) {
            if (needed[i] && parents[i] >= 0) {
                is_parent[parents[i]] = 1;
            }
        }
        std::vector<Image8> stored(n);  // resultats avant keep_solid, pour les niveaux reduits
        auto finish = [&](size_t i, Image8& result) {
            if (!is_new[i]) {
                existing_colors(i, result);
            }
            if (is_parent[i]) {
                stored[i] = result;
            }
            if (!is_new[i]) {
                return;
            }
            keep_solid(result, padded_alpha(i));
            save_png(out_dir / (textures[i]->name + ".png"), result, PNG_LEVEL);
        };
        std::vector<size_t> top_level;
        for (size_t i = 0; i < n; i++) {
            if (needed[i] && parents[i] < 0) {
                top_level.push_back(i);
            }
        }
        parallel_for(top_level.size(), [&](size_t k) {
            const size_t i = top_level[k];
            const Image8 color = padded_color(i);
            Image8 big = resize8(color, color.w * SCALE, color.h * SCALE, LANCZOS);
            if (use_ai[i]) {
                const Image8 ai = load_png(ai_out / (textures[i]->name + ".png"), 3);
                if (ai.w != big.w || ai.h != big.h) {
                    throw std::runtime_error("image de l'IA de taille inattendue : " + textures[i]->name);
                }
                blend(big, make_faithful(ai, color, options.fidelity), options.strength);
            }
            const Image8 alpha = resize8(padded_alpha(i), big.w, big.h, LANCZOS);
            const int p = PAD * SCALE;
            Image8 result(big.w - 2 * p, big.h - 2 * p, 4);
            for (int y = 0; y < result.h; y++) {
                for (int x = 0; x < result.w; x++) {
                    for (int c = 0; c < 3; c++) {
                        result.at(x, y, c) = big.at(x + p, y + p, c);
                    }
                    result.at(x, y, 3) = alpha.at(x + p, y + p, 0);
                }
            }
            finish(i, result);
        }, tick_of(top_level.size()), cancel);

        // --- Niveaux de mipmaps : reduits depuis le niveau superieur (meme motif de pres et de loin) ---
        begin(5, "Niveaux reduits");
        std::map<int, std::vector<size_t>, std::greater<int>> by_area;
        size_t mip_count = 0;
        for (size_t i = 0; i < n; i++) {
            if (needed[i] && parents[i] >= 0) {
                by_area[textures[i]->rgba.w * textures[i]->rgba.h].push_back(i);
                mip_count++;
            }
        }
        size_t mips_done = 0;
        for (const auto& [area, group] : by_area) {
            parallel_for(group.size(), [&](size_t k) {
                const size_t i = group[k];
                const Image8& big = stored[parents[i]];
                Image8 result(big.w / 2, big.h / 2, 4);
                for (int y = 0; y < result.h; y++) {
                    for (int x = 0; x < result.w; x++) {
                        for (int c = 0; c < 4; c++) {
                            const int s = big.at(2 * x, 2 * y, c) + big.at(2 * x + 1, 2 * y, c) +
                                big.at(2 * x, 2 * y + 1, c) + big.at(2 * x + 1, 2 * y + 1, c);
                            result.at(x, y, c) = static_cast<uint8_t>((s + 2) >> 2);
                        }
                    }
                }
                finish(i, result);
            }, nullptr, cancel);
            mips_done += group.size();
            tick_of(mip_count)(mips_done);
        }
        stored.clear();

        // --- rt64.json et recoloration ---
        begin(6, "Index du pack");
        if (cancel != nullptr && cancel->load()) {
            throw Cancelled{};
        }
        // A partir d'ici, pas d'annulation (moins d'une seconde). Images d'abord, index ensuite : apres un arret brutal, les
        // images sans entree dans rt64.json sont ignorees par le jeu et refaites a la fabrication suivante.
        const size_t before = existing.db.is_object() ? existing.db["textures"].size() : 0;
        size_t after = n;
        if (options.merge) {
            for (size_t i = 0; i < n; i++) {
                if (is_new[i]) {
                    const std::string file = textures[i]->name + ".png";
                    fs::rename(out_dir / file, options.pack / file);
                }
            }
        }
        if (existing.db.is_object()) {
            auto& entries = existing.db["textures"];
            std::map<std::string, size_t> index;  // entrees dont le fichier manquait
            bool sortable = true;
            for (size_t i = 0; i < entries.size(); i++) {
                const auto& e = entries[i];
                const std::string hash = e.is_object() && e.contains("hashes") && e["hashes"].is_object()
                    ? e["hashes"].value("rt64", std::string()) : std::string();
                sortable &= !hash.empty();
                index.emplace(hash, i);
            }
            for (size_t i = 0; i < n; i++) {
                if (!is_new[i]) {
                    continue;
                }
                const std::string& name = textures[i]->name;
                if (const auto it = index.find(name); it != index.end()) {
                    entries[it->second]["path"] = name + ".png";
                } else {
                    entries.push_back({{"hashes", {{"rt64", name}}}, {"path", name + ".png"}});
                }
            }
            if (sortable) {
                std::vector<nlohmann::ordered_json> sorted(entries.begin(), entries.end());
                std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
                    return a["hashes"]["rt64"].template get_ref<const std::string&>() <
                        b["hashes"]["rt64"].template get_ref<const std::string&>();
                });
                entries = sorted;
            }
            after = entries.size();
            if (added != 0) {
                write_text(options.pack / "rt64.json", existing.db.dump(1));
            }
        } else {
            std::string db = "{\n \"configuration\": {\n  \"autoPath\": \"rt64\",\n  \"configurationVersion\": 3,\n"
                "  \"hashVersion\": " + std::to_string(*versions.begin()) + ",\n  \"defaultOperation\": \"preload\",\n"
                "  \"defaultShift\": \"half\"\n },\n \"textures\": [";
            for (size_t i = 0; i < n; i++) {
                db += i == 0 ? "\n" : ",\n";
                db += "  {\n   \"hashes\": {\n    \"rt64\": \"" + textures[i]->name + "\"\n   },\n   \"path\": \"" +
                    textures[i]->name + ".png\"\n  }";
            }
            db += "\n ]\n}";
            write_text(options.pack / "rt64.json", db);
        }
        const size_t references = write_recolor_references(options.dump, options.pack, textures, existing,
            options.merge ? nullptr : cancel);
        if (stats != nullptr) {
            *stats = {n, n - added, added, ai_list.size(), before, after};
        }

        std::ostringstream summary;
        summary << n << " textures (" << n - added << " deja presentes, " << added << " nouvelles, " << ai_list.size() << " par IA, " << mip_count << " niveaux reduits, " << joins
                << " raccords), " << skipped << " images d'intro ignorees, " << references
                << " dessins recolorables, " << before << " -> " << after << " entrees -> " << path_text(options.pack);
        if (progress) {
            progress({summary.str(), 1.0f, 7, 0});
        }
        return true;
    } catch (const Cancelled&) {
        error = "fabrication annulee";
    } catch (const std::exception& e) {
        error = e.what();
    }
    return false;
}

} // namespace tgo::texture_pack
