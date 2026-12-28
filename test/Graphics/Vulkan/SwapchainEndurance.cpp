#include "Application.hpp"
#include "GpuProfilerProbe.hpp"
#include "SwapchainFrameTest.hpp"

#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>
#include <imgui.h>
#include <lug/Graphics/ResourceManager.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>

namespace {
namespace vk = lug::Graphics::Vulkan;
using Memory = vk::API::DeviceMemory;
using Capture = vk::Render::ToneMappingCapture;
using FrameStatus = lug::Graphics::FrameStatus;
using AA = lug::Graphics::Renderer::Antialiasing;
using Filter = lug::Graphics::Render::ShadowFilter;
using Clock = std::chrono::steady_clock;

void require(bool ok, unsigned step, const char* message) {
    if (!ok) throw std::runtime_error("swapchain step " + std::to_string(step) + ": " + message);
}

// OS accounting includes validation layers and driver caches. Keep these
// separate from the exact live VkDeviceMemory counters, especially on UMA.
class ProcessMemory {
public:
    explicit ProcessMemory(const VkPhysicalDeviceProperties& gpu) {
        using Microsoft::WRL::ComPtr;
        ComPtr<IDXGIFactory1> factory;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
        for (UINT i = 0; ; ++i) {
            ComPtr<IDXGIAdapter1> adapter;
            if (FAILED(factory->EnumAdapters1(i, &adapter))) break;
            DXGI_ADAPTER_DESC1 desc{};
            if (FAILED(adapter->GetDesc1(&desc)) || desc.VendorId != gpu.vendorID || desc.DeviceId != gpu.deviceID) continue;
            // Vulkan 1.0 does not supply a LUID. Never pick between identical GPUs.
            if (_adapter) {
                _adapter.Reset();
                break;
            }
            if (FAILED(adapter.As(&_adapter))) break;
        }
    }

    void write(std::ostream& out) const {
        PROCESS_MEMORY_COUNTERS_EX info{};
        const bool valid = GetProcessMemoryInfo(GetCurrentProcess(),
            reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info), sizeof(info)) != 0;
        if (valid) out << info.PrivateUsage;
        out << ',';
        if (valid) out << info.WorkingSetSize;
        for (auto group : {DXGI_MEMORY_SEGMENT_GROUP_LOCAL, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL}) {
            out << ',';
            DXGI_QUERY_VIDEO_MEMORY_INFO segment{};
            if (_adapter && SUCCEEDED(_adapter->QueryVideoMemoryInfo(0, group, &segment))) out << segment.CurrentUsage;
        }
    }

private:
    Microsoft::WRL::ComPtr<IDXGIAdapter3> _adapter;
};

// Hold the rendering parameters fixed for 20 swaps, including a round
// trip through a smaller target. Repeat the same 200 steps five times.
constexpr std::array<uint32_t, 20> minimums{{2,3,4,2,4, 3,3,2,4,3, 4,2,3,4,3, 2,2,4,2,3}};

SwapchainStep transition(unsigned slot, unsigned round) {
    SwapchainStep step{minimums[slot]};
    if (slot == 5) step = {step.minimum, 960, 540};
    if (slot == 15) step = {step.minimum, 1280, 720};
    step.restore = slot == 11 && round % 5 == 0;
    return step;
}

struct Preset {
    uint8_t layers;
    uint32_t resolution;
    Filter filter;
};

constexpr Preset presets[] = {
    {3, 1024, Filter::PCF2x2}, {4, 1024, Filter::PCF2x2}, {1, 1024, Filter::Hard},
    {2, 2048, Filter::PCF3x3}, {3, 2048, Filter::PCF3x3}
};

// Keep the equality test strict, but collect the rest of the sequence if
// a pixel differs. A mismatch fails the campaign after teardown.
size_t compare(const vk::Render::ImageReadback::Pixels& a, const vk::Render::ImageReadback::Pixels& b,
               unsigned step, const char* plane) {
    require(a.width == b.width && a.height == b.height && a.format == b.format &&
            !a.bytes.empty() && a.bytes.size() == b.bytes.size(), step, "capture shape");
    if (a.bytes == b.bytes) return 0;
    const auto count = size_t(a.width) * a.height;
    require(count && a.bytes.size() % count == 0, step, "capture stride");
    const auto stride = a.bytes.size() / count;
    size_t differences = 0;
    for (size_t i = 0; i < a.bytes.size(); i += stride) {
        if (std::equal(a.bytes.data() + i, a.bytes.data() + i + stride, b.bytes.data() + i)) continue;
        if (++differences > 3) continue;
        std::cerr << "Mismatch step=" << step << " plane=" << plane << " pixel=" << (i / stride) % a.width
                  << "," << (i / stride) / a.width;
        for (size_t j = i; j < i + stride; ++j) std::cerr << " " << unsigned(a.bytes[j]) << "->" << unsigned(b.bytes[j]);
        std::cerr << '\n';
    }
    return differences;
}

int campaign(char* argv[], bool sponza, std::ostream& out) {
    const unsigned steps = std::string(argv[1]) == "--endurance-quick" ? 40 : 1000;
    const char* title = sponza ? "Sponza swapchain endurance" : "Materials swapchain endurance";
    Application app;
    app.getRenderWindowInfo().windowInitInfo.title = title;
    app.getRenderWindowInfo().allowReadback = true;
    app.getGraphicsInfo().rendererInitInfo.gpuProfiling = true;
    require(app.init(1, argv), 0, "sample initialization");
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = *renderer.getRenderWindow();
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    const auto& chain = window.getSwapchain();
    auto* capture = view.getRenderTechnique()->getToneMappingCapture();
    if (!capture || !capture->isSupported() || !GpuProfilerProbe::supported(renderer)) {
        std::cout << "SKIP presentation readback or timestamps unavailable\n";
        return 77;
    }
    const auto camera = view.getCamera()->getViewMatrix();
    auto* node = sponza ? view.getCamera()->getParent()->getScene().getRoot().getNode("sun") : nullptr;
    auto* sun = node ? node->getLight() : nullptr;
    require(!sponza || sun, 0, "missing sun");
    const auto& gpu = renderer.getPhysicalDeviceInfo()->properties;
    ProcessMemory process(gpu);
    GpuProfilerProbe timings(renderer, window);
    std::cout << title << " on " << gpu.deviceName << " steps=" << steps << std::endl;
    out << "step,round,trigger,minimum,old_count,count,width,height,msaa,bloom,layers,resolution,filter,frame,draws,"
           "shadow_bytes,pools,capacity,sets,resources,pipelines,textures,vk_allocations,vk_frees,vk_live,vk_bytes,"
           "handles,private_bytes,working_set_bytes,dxgi_local_bytes,dxgi_nonlocal_bytes,gpu_samples,reference_step,"
           "before_diff,background_diff,after_diff,elapsed_ms\n";

    const auto start = Clock::now();
    unsigned changes = 0, mismatches = 0, comparisons = 0, samples = 0;
    const auto& stats = renderer.getRenderStats();
    const auto draw = [&](unsigned n, const SwapchainStep& step, unsigned layers) {
        app.getInput().beginFrame();
        lug::Window::Event event;
        while (window.pollEvent(event)) require(event.type != lug::Window::Event::Type::Close, n, "window closed");
        const lug::System::Time elapsed{16667};
        if (step.minimum) {
            beginSwapchainFrame(app, title, step);
            timings.recreated();
            require(capture->request(Capture::Mode::WithBackground), n, "capture request");
        } else {
            require(renderer.beginFrame(elapsed) == FrameStatus::Ready, n, "acquisition");
        }
        app.onFrame(elapsed);
        // Keep real GUI depth reads in flight when the next swapchain replaces these views.
        for (unsigned i = 0; i < layers; ++i) {
            vk::Gui::DepthDisplay display;
            display.layer = i;
            display.mode = vk::Gui::DepthDisplay::Mode::Raw;
            const float x = 96.f * i;
            ImGui::GetForegroundDrawList()->AddImage(window.getShadowMapTextureId(view, display), {x,0.f}, {x+96.f,96.f});
        }
        require(renderer.endFrame() == FrameStatus::Ready, n, "presentation");
        timings.presented(step.minimum != 0);
        const auto& frame = stats.frame;
        require(view.getCamera()->getViewMatrix() == camera, n, "camera pose changed");
        require((sponza ? frame.sceneDrawCalls > 0 : frame.sceneDrawCalls == 49) && (!n || frame.guiDrawCalls), n, "draws");
        if (n) require(frame.shadowLayers == layers && bool(frame.shadowDrawCalls) == sponza, n, "shadows");
        if (frame.gpu.frameNumber) ++samples;
    };

    draw(0, {}, 0);
    std::array<Capture::Frame, 2> reference;
    unsigned origins[2]{};
    uint32_t pools = 0;
    bool poolGrowth = false;
    for (unsigned n = 1; n <= steps; ++n) {
        const unsigned round = (n - 1) / 20;
        const unsigned slot = (n - 1) % 20;
        const auto step = transition(slot, round);
        const auto oldCount = chain.getImages().size();
        const auto& preset = presets[round % 5];
        const bool msaa = round % 2 != 0;
        const bool bloom = (round * 7) % 10 >= 5;
        if (!slot) {
            renderer.setAntialiasing(msaa ? AA::MSAA4X : AA::NoAA);
            renderer.isBloomEnabled(bloom);
            if (sun) {
                auto settings = sun->getDirectionalShadowSettings();
                settings.cascadeCount = preset.layers;
                settings.resolution = preset.resolution;
                settings.filter = renderer.usesShadowComparison() ? preset.filter : Filter::Hard;
                sun->setDirectionalShadowSettings(settings);
            }
        }
        const unsigned layers = sun ? preset.layers : 0;
        const auto previousSamples = samples;
        draw(n, step, layers);
        const auto id = stats.frame.frameNumber;
        const auto count = chain.getImages().size();
        changes += oldCount != count;
        require(!stats.frame.gpu.frameNumber, n, "stale GPU measurement");
        // Even if acquisition order varies, every new generation must yield a valid sample.
        for (size_t i = 0; i < count + 1; ++i) draw(n, {}, layers);
        require(samples > previousSamples, n, "missing new sample");
        Capture::Frame pixels;
        require(capture->tryTake(pixels) && pixels.frameNumber == id && pixels.bloomEnabled == bloom, n, "readback");
        require(pixels.after.width == chain.getExtent().width && pixels.after.height == chain.getExtent().height,
                n, "wrong capture size");
        const unsigned sizeIndex = (slot >= 5 && slot < 15) ? 1u : 0u;
        auto& ref = reference[sizeIndex];
        size_t before = 0, background = 0, after = 0;
        if (!slot || slot == 5) {
            origins[sizeIndex] = n;
            ref = std::move(pixels);
        } else {
            before = compare(ref.before, pixels.before, n, "before");
            background = compare(ref.background, pixels.background, n, "background");
            after = compare(ref.after, pixels.after, n, "after");
            ++comparisons;
            if (before || background || after) ++mismatches;
        }
        const auto memory = Memory::getStats();
        const auto resources = renderer.getResourceManager()->getStats();
        const auto& sets = stats.resources;
        require(sets.descriptorSets <= sets.descriptorSetCapacity, n, "descriptor capacity");
        if (n == 200) pools = sets.descriptorPools;
        if (n > 200 && sets.descriptorPools > pools) poolGrowth = true;
        DWORD handles = 0;
        require(GetProcessHandleCount(GetCurrentProcess(), &handles) != 0, n, "process handles");
        out << n << ',' << round + 1 << ',' << (step.width ? "resize" : step.restore ? "restore" : "out-of-date")
            << ',' << step.minimum << ',' << oldCount << ',' << count << ',' << chain.getExtent().width << ','
            << chain.getExtent().height << ',' << (msaa ? 4 : 1) << ',' << bloom << ',' << layers << ','
            << (sun ? preset.resolution : 0) << ',' << stats.frame.shadowFilterMask << ',' << stats.frame.frameNumber
            << ',' << stats.frame.sceneDrawCalls << ',' << stats.frame.shadowMaps.allocatedBytes << ','
            << sets.descriptorPools << ',' << sets.descriptorSetCapacity << ',' << sets.descriptorSets << ','
            << resources.total << ',' << resources.pipelines << ',' << resources.textures << ',' << memory.allocations
            << ',' << memory.allocations - memory.live << ',' << memory.live << ',' << memory.bytes << ',' << handles << ',';
        process.write(out);
        out << ',' << samples - previousSamples << ',' << origins[sizeIndex] << ',' << before << ',' << background << ','
            << after << ',' << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count() << '\n';
        if (n % 20 == 0) {
            out.flush();
            require(out.good(), n, "CSV write");
            std::cout << "Checkpoint " << n << " changes=" << changes << " live=" << memory.live
                      << " bytes=" << memory.bytes << " pools=" << sets.descriptorPools << " mismatches=" << mismatches
                      << " gpuSamples=" << samples << std::endl;
        }
    }
    timings.report();
    std::cout << "Endurance steps=" << steps << " changes=" << changes << " comparisons=" << comparisons
              << " mismatches=" << mismatches << " poolGrowth=" << poolGrowth << std::endl;
    return mismatches || poolGrowth ? 1 : changes ? 0 : 77;
}
} // namespace

int testSwapchainEndurance(char* argv[], bool sponza) {
    std::ofstream out(argv[2]);
    require(out.is_open(), 0, "open CSV");
    const auto initial = Memory::getStats();
    const auto result = campaign(argv, sponza, out);
    out.close();
    require(out.good(), 0, "finish CSV");
    const auto final = Memory::getStats();
    std::cout << "After teardown allocations=" << final.allocations << " frees=" << final.allocations - final.live
              << " live=" << final.live << " bytes=" << final.bytes << std::endl;
    require(initial.live == final.live && initial.bytes == final.bytes, 0, "unreleased VkDeviceMemory");
    return result;
}
