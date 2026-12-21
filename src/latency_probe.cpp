#include "latency_probe.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#   define WIN32_LEAN_AND_MEAN
#   include <Windows.h>
#endif

namespace tgo::latency {

bool g_enabled = false;

namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
int64_t g_origin = 0;
int64_t g_frequency = 1;
// Periodes de la boucle principale, en microsecondes.
std::vector<int32_t> g_loop_periods;
int64_t g_last_loop = 0;

int64_t raw_now() {
#if defined(_WIN32)
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
#else
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

int64_t raw_to_us(int64_t counter) {
    const int64_t d = counter - g_origin;
    return (d / g_frequency) * 1'000'000 + ((d % g_frequency) * 1'000'000) / g_frequency;
}

} // namespace

void init() {
#if defined(_WIN32)
    char* value = nullptr;
    size_t length = 0;
    if (_dupenv_s(&value, &length, "TGO_LATENCY_LOG") != 0 || value == nullptr) {
        return;
    }
    const std::string path_string = value;
    std::free(value);
#else
    const char* value = std::getenv("TGO_LATENCY_LOG");
    if (value == nullptr) {
        return;
    }
    const std::string path_string = value;
#endif
    if (path_string.empty()) {
        return;
    }
    const char* path = path_string.c_str();
#if defined(_WIN32)
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_frequency = f.QuadPart;
#else
    g_frequency = 1'000'000'000;
#endif
    g_origin = raw_now();
#if defined(_WIN32)
    if (fopen_s(&g_file, path, "w") != 0) {
        g_file = nullptr;
    }
#else
    g_file = std::fopen(path, "w");
#endif
    if (g_file == nullptr) {
        std::fprintf(stderr, "[latence] impossible d'ecrire %s\n", path);
        return;
    }
    std::setvbuf(g_file, nullptr, _IOFBF, 1 << 20);
    g_loop_periods.reserve(1 << 20);
    g_enabled = true;
    std::printf("[latence] journal : %s\n", path);
}

int64_t now_us() {
    return raw_to_us(raw_now());
}

int64_t qpc_to_us(int64_t counter) {
    return raw_to_us(counter);
}

void event_at(const char* kind, int64_t t_us, int64_t a, int64_t b, int64_t c, int64_t d) {
    std::lock_guard lock{ g_mutex };
    if (g_file != nullptr) {
        std::fprintf(g_file, "%s,%lld,%lld,%lld,%lld,%lld\n", kind, static_cast<long long>(t_us), static_cast<long long>(a),
            static_cast<long long>(b), static_cast<long long>(c), static_cast<long long>(d));
    }
}

void event(const char* kind, int64_t a, int64_t b, int64_t c, int64_t d) {
    event_at(kind, now_us(), a, b, c, d);
}

void main_loop_tick() {
    const int64_t t = now_us();
    if (g_last_loop != 0 && g_loop_periods.size() < g_loop_periods.capacity()) {
        g_loop_periods.push_back(static_cast<int32_t>(t - g_last_loop));
    }
    g_last_loop = t;
}

void finish() {
    if (!g_enabled) {
        return;
    }
    std::vector<int32_t> p = g_loop_periods;
    if (!p.empty()) {
        std::sort(p.begin(), p.end());
        double sum = 0.0;
        for (int32_t v : p) sum += v;
        const auto pct = [&](double q) { return p[std::min(p.size() - 1, static_cast<size_t>(q * p.size()))]; };
        std::printf("[latence] boucle principale : %zu iterations, moyenne %.3f ms, mediane %.3f ms, p99 %.3f ms, max %.3f ms\n",
            p.size(), sum / p.size() / 1000.0, pct(0.5) / 1000.0, pct(0.99) / 1000.0, p.back() / 1000.0);
        event("loop", static_cast<int64_t>(sum / p.size()), pct(0.5), pct(0.99), p.back());
    }
    std::lock_guard lock{ g_mutex };
    if (g_file != nullptr) {
        std::fflush(g_file);
    }
}

} // namespace tgo::latency
