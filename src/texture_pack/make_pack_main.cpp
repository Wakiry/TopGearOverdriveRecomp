// tgo_make_pack : fabrication du pack de textures en ligne de commande (meme travail que le launcher).
//   tgo_make_pack <dump> <pack> [--upscaler <realesrgan-ncnn-vulkan.exe>] [--model <nom>] [--fast]
//                 [--strength x] [--fidelity x] [--ai-outputs <dossier>]
// Sans --upscaler : Real-ESRGAN a cote de l'exe (realesrgan/) s'il existe, sinon Lanczos seul ("--upscaler off").
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <atomic>
#include <thread>

#include "make_pack.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

static std::atomic<bool> g_cancel{false};  // Ctrl+C : fabrication annulee proprement (IA arretee, temporaires effaces)

namespace fs = std::filesystem;
using namespace tgo::texture_pack;

static int usage() {
    std::fprintf(stderr,
        "usage : tgo_make_pack <dump> <pack> [--upscaler <exe>|off] [--model <nom>] [--fast]\n"
        "                      [--strength 0..1] [--fidelity 0..1] [--ai-outputs <dossier>] [--cancel-after <s>]\n"
        "                      [--merge] [--region tgo.eu|tgo.us|tgo.jp]\n"
        "  --merge : complete le pack existant ; --region : textures de cette region seulement\n");
    return 2;
}

int main(int argc, char** argv) {
    MakePackOptions options;
    std::vector<std::string> positional;
    bool upscaler_set = false;
    std::string region;
    double cancel_after = -1.0;  // essais : annulation automatique apres N secondes
    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];
        auto value = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (arg == "--fast") {
            options.fast = true;
        } else if (arg == "--merge") {
            options.merge = true;
        } else if (arg == "--region") {
            const char* v = value();
            if (v == nullptr) {
                return usage();
            }
            region = v;
        } else if (arg == "--upscaler" || arg == "--model" || arg == "--strength" || arg == "--fidelity" ||
                   arg == "--ai-outputs" || arg == "--cancel-after") {
            const char* v = value();
            if (v == nullptr) {
                return usage();
            }
            if (arg == "--upscaler") {
                upscaler_set = true;
                if (std::strcmp(v, "off") != 0) {
                    options.upscaler = fs::path(v);
                }
            } else if (arg == "--model") {
                options.model = v;
            } else if (arg == "--strength") {
                options.strength = std::strtof(v, nullptr);
            } else if (arg == "--fidelity") {
                options.fidelity = std::strtof(v, nullptr);
            } else if (arg == "--cancel-after") {
                cancel_after = std::strtod(v, nullptr);
            } else {
                options.ai_outputs = fs::path(v);
            }
        } else if (arg.starts_with("--")) {
            return usage();
        } else {
            positional.push_back(arg);
        }
    }
    if (positional.size() != 2) {
        return usage();
    }
    options.dump = fs::path(positional[0]);
    options.pack = fs::path(positional[1]);
    if (!region.empty()) {
        std::ifstream in(options.dump / ("region-" + region + ".txt"));
        for (std::string line; std::getline(in, line);) {
            if (!line.empty()) {
                options.only.push_back(line);
            }
        }
        if (options.only.empty()) {
            std::fprintf(stderr, "Region non extraite : %s\n", region.c_str());
            return 1;
        }
    }
    if (!upscaler_set) {
        options.upscaler = find_upscaler();
    }
    std::printf("Real-ESRGAN : %s\n", options.upscaler ? options.upscaler->string().c_str() : "non (Lanczos seul)");

    const auto start = std::chrono::steady_clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
#if defined(_WIN32)
    SetConsoleCtrlHandler([](DWORD type) -> BOOL {
        if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
            g_cancel = true;
            return TRUE;
        }
        return FALSE;
    }, TRUE);
#endif
    std::atomic<bool> watchdog_stop{false};
    std::thread watchdog;
    if (cancel_after >= 0.0) {
        watchdog = std::thread([&] {
            while (!watchdog_stop && elapsed() < cancel_after) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            if (!watchdog_stop) {
                g_cancel = true;
            }
        });
    }

    std::string last_step;
    int last_percent = -1;
    double step_start = 0.0;
    std::string error;
    const bool ok = make_pack(options, [&](const Progress& p) {
        const int percent = static_cast<int>(p.fraction * 100.0f);
        if (p.step != last_step) {
            if (!last_step.empty()) {
                std::printf("  (%.1f s)\n", elapsed() - step_start);
            }
            step_start = elapsed();
            last_step = p.step;
            last_percent = -1;
        }
        if (percent != last_percent) {
            last_percent = percent;
            std::printf("\r[%3d %%] %s", percent, p.step.c_str());
            std::fflush(stdout);
        }
    }, &g_cancel, error);
    if (watchdog.joinable()) {
        watchdog_stop = true;
        watchdog.join();
    }
    std::printf("\n");
    if (!ok) {
        std::fprintf(stderr, "Echec : %s\n", error.c_str());
        return 1;
    }
    std::printf("Termine en %.1f s\n", elapsed());
    return 0;
}
