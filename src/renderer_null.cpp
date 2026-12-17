#include "renderer.hpp"
#include "platform_sdl.hpp"

#include <atomic>
#include <cstdio>

namespace tgo::renderer {

namespace {

class NullRendererContext final : public ultramodern::renderer::RendererContext {
public:
    NullRendererContext() {
        setup_result = ultramodern::renderer::SetupResult::Success;
        chosen_api = ultramodern::renderer::GraphicsApi::Auto;
    }
    bool valid() override { return true; }
    bool update_config(const ultramodern::renderer::GraphicsConfig&, const ultramodern::renderer::GraphicsConfig&) override { return true; }
    void enable_instant_present() override {}
    void send_dl(const OSTask*) override { dl_count_++; tgo::platform::count_display_list(); }
    void send_dummy_workload(uint32_t) override {}
    void update_screen() override { screen_count_++; }
    void shutdown() override {
        std::printf("[tgo] Renderer nul : %llu display lists, %llu mises a jour ecran\n",
            static_cast<unsigned long long>(dl_count_.load()), static_cast<unsigned long long>(screen_count_.load()));
    }
    uint32_t get_display_framerate() const override { return 60; }
    float get_resolution_scale() const override { return 1.0f; }

private:
    std::atomic<uint64_t> dl_count_{0};
    std::atomic<uint64_t> screen_count_{0};
};

} // namespace

std::unique_ptr<ultramodern::renderer::RendererContext> create_null_context(
    uint8_t*, ultramodern::renderer::WindowHandle, bool) {
    return std::make_unique<NullRendererContext>();
}

} // namespace tgo::renderer
