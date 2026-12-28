#include "MaterialsStress.hpp"

#include "Application.hpp"
#include <imgui.h>
#include <lug/Graphics/ResourceManager.hpp>
#include <lug/Graphics/Scene/Node.hpp>
#include <lug/Graphics/Vulkan/API/DeviceMemory.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

#if defined(LUG_SYSTEM_WINDOWS)
#include <dxgi1_4.h>
#include <psapi.h>
#include <wrl/client.h>
#endif

namespace materials {
namespace {
namespace vk = lug::Graphics::Vulkan;
using lug::Graphics::FrameStatus;
using Memory = vk::API::DeviceMemory;
using Clock = std::chrono::steady_clock;
using Sky = lug::Graphics::Render::SkyBox;

constexpr unsigned blockSize = 250;
constexpr unsigned transitions = 4 * blockSize;

struct Step {
    unsigned variant; // 0..4: grid and calibration subjects, 5..12: iron masks
    unsigned rig;
    unsigned mask;
    bool bloom;

    Subject subject() const { return variant < 5 ? subjects[variant] : Subject::Iron; }
    unsigned iron() const { return variant < 5 ? 0 : variant - 5; }
};

// 13 variants x (8 IBL combinations + Classic) x 2 bloom states, plus
// 16 extra grid frames. 137 is coprime to 250, so every slot is visited once.
// Rotate the HDR presets across blocks without relying on a platform RNG.
Step makeStep(unsigned index) {
    const auto slot = (index * 137 + 7) % blockSize;
    const bool grid = slot >= 234;
    const auto variant = grid ? 0 : slot % 13;
    const auto state = grid ? slot - 234 : slot / 13;
    const auto rig = state >= 16 ? 0 : 1 + (variant + state + index / blockSize + grid) % 3;
    return {variant, rig, rig ? state / 2 : 0, (state & 1) != 0};
}

void require(bool ok, unsigned step, const char* what) {
    if (!ok) throw std::runtime_error("lighting stress step " + std::to_string(step) + ": " + what);
}

// OS accounting includes validation layers and driver caches. Keep these
// separate from the exact live VkDeviceMemory counters, especially on UMA.
class ProcessMemory {
public:
#if defined(LUG_SYSTEM_WINDOWS)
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
#else
    explicit ProcessMemory(const VkPhysicalDeviceProperties&) {}
    void write(std::ostream& out) const { out << ",,,"; }
#endif
};

struct Pair {
    const Sky* diffuse{nullptr};
    const Sky* specular{nullptr};

    static void check(const Sky*& first, const Sky* current, bool enabled, unsigned index) {
        require((current != nullptr) == enabled, index, "unexpected IBL binding");
        if (!current) return;
        if (!first) first = current;
        require(first == current && current->getEnvironnementTexture(), index, "IBL map replaced or empty");
    }
};

void checkBindings(const lug::Graphics::Scene::Node& root, const Step& step, Pair& pair, unsigned index) {
    using Node = lug::Graphics::Scene::Node;
    size_t count = 0;
    for (const auto* child : root.getChildren()) {
        const auto* instance = static_cast<const Node*>(child)->getMeshInstance();
        if (!instance) continue;
        ++count;
        require(instance->materials.size() == 1 && instance->materials.front(), index, "missing sphere material");
        const auto& material = *instance->materials.front();
        pair.check(pair.diffuse, material.getIrradianceMap().get(), (step.mask & 1) != 0, index);
        pair.check(pair.specular, material.getPrefilteredMap().get(), (step.mask & 2) != 0, index);
        const unsigned textures = (material.getBaseColorTexture().texture ? RustedIron::BaseColor : 0u) |
            (material.getMetallicRoughnessTexture().texture ? RustedIron::MetallicRoughness : 0u) |
            (material.getNormalTexture().texture ? RustedIron::Normal : 0u);
        require(textures == step.iron(), index, "stale iron bindings");
    }
    require(count == (step.subject() == Subject::Grid ? 49u : 1u), index, "wrong instance count");
    const auto* light = root.getLight();
    using Type = lug::Graphics::Render::Light::Type;
    require(step.rig ? light && light->getType() == ((step.mask & 4) ? Type::Directional : Type::Ambient)
                     : !light, index, "wrong direct light");
}

void apply(Application& app, const Step& step, unsigned index) {
    app.setSubject(step.subject());
    if (step.subject() == Subject::Iron) app.setIronMaps(step.iron());
    app.getGraphics().getRenderer()->isBloomEnabled(step.bloom);

    // Move in the previous camera frame. Switching the rig must carry that pose.
    const auto& view = *app.getWindow()->getRenderViews().front();
    const auto camera = view.getCamera();
    Orbit orbit;
    const float phase = 0.025f * index;
    const bool grid = step.subject() == Subject::Grid;
    orbit.distance = grid ? 25.f : 3.4f;
    orbit.azimuth = grid ? 12.f * std::sin(phase) : std::fmod(1.44f * index, 360.f);
    orbit.elevation = (grid ? 6.f : 30.f) * std::cos(phase);
    const auto eye = orbit.position(view.getViewport().getRatio());
    using Space = lug::Graphics::Node::TransformSpace;
    camera->getParent()->setPosition(app.rig().world(eye), Space::Parent);
    camera->lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, Space::World);

    LightingSettings next{rigs[step.rig]};
    next.diffuse = (step.mask & 1) != 0;
    next.specular = (step.mask & 2) != 0;
    next.directional = (step.mask & 4) != 0;
    require(app.setLighting(next), index, "cannot load lighting");
    const lug::Math::Vec3f delta{camera->getParent()->getAbsolutePosition() - next.rig.world(eye)};
    require(delta.length() < 1.e-4f, index, "camera moved across lighting switch");
}

void campaign(bool msaa, std::ofstream& out) {
    Application app;
    using AA = lug::Graphics::Renderer::Antialiasing;
    const auto aa = msaa ? AA::MSAA4X : AA::NoAA;
    app.getGraphicsInfo().rendererInitInfo.antialiasing = aa;
    app.getRenderWindowInfo().windowInitInfo.title = "Materials - lighting stress";
    char name[] = "materials";
    char* args[]{name, nullptr};
    require(app.init(1, args), 0, "initialization");
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
    ImGui::GetIO().IniFilename = nullptr;
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = *app.getWindow();
    const auto& root = window.getRenderViews().front()->getCamera()->getParent()->getScene().getRoot();
    const auto nodes = root.getChildren().size();
    const auto& gpu = renderer.getPhysicalDeviceInfo()->properties;
    ProcessMemory process{gpu};
    std::cout << "Lighting stress on " << gpu.deviceName << " MSAA " << (msaa ? 4 : 1) << "x\n";
    if (out.is_open()) out << "step,block,frame,lighting,subject,ibl_and_sun,iron,bloom,draws,post_draws,change_ms,"
           "resources,materials,textures,skyboxes,pipelines,pools,capacity,sets,hits,misses,"
           "vk_allocations,vk_live,vk_bytes,private_bytes,working_set_bytes,dxgi_local_bytes,dxgi_nonlocal_bytes\n";

    std::array<Pair, 4> pairs{};
    bool seen[13][4][8][2]{};
    size_t unique = 0;
    unsigned previous = 0; // initial Classic grid, no bloom
    lug::Graphics::ResourceManager::Stats warm{};
    Memory::Stats memory{};
    uint32_t pools = 0;
    const lug::System::Time dt{16667};
    // Present the initial grid once. ImGui measures new auto-sized windows
    // before drawing them and the first transition needs a previous frame.
    app.getInput().beginFrame();
    require(renderer.beginFrame(dt) == FrameStatus::Ready, 0, "initial frame");
    app.onFrame(dt);
    require(renderer.endFrame() == FrameStatus::Ready && renderer.getRenderStats().frame.sceneDrawCalls == 49, 0, "initial grid");
    for (unsigned n = 1; n <= transitions; ++n) {
        const auto step = makeStep(n - 1);
        auto& visited = seen[step.variant][step.rig][step.mask][step.bloom];
        if (!visited) ++unique;
        visited = true;
        const auto id = ((step.variant * 4 + step.rig) * 8 + step.mask) * 2 + step.bloom;
        require(id != previous, n, "duplicate transition");
        previous = id;
        app.getInput().beginFrame();
        lug::Window::Event event;
        while (window.pollEvent(event)) require(event.type != lug::Window::Event::Type::Close, n, "window closed");

        require(renderer.beginFrame(dt) == FrameStatus::Ready, n, "begin frame");
        const auto start = Clock::now();
        apply(app, step, n);
        const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        app.onFrame(dt);
        require(renderer.endFrame() == FrameStatus::Ready, n, "render or presentation");
        const auto& frame = renderer.getRenderStats().frame;
        const auto& sets = renderer.getRenderStats().resources;
        const auto counts = renderer.getResourceManager()->getStats();
        const auto vkMem = Memory::getStats();
        const auto block = (n - 1) / blockSize + 1;
        if (out.is_open()) {
            out << n << ',' << block << ',' << frame.frameNumber << ',' << app.rig().key << ',' << key(app.subject())
                << ',' << step.mask << ',' << step.iron() << ',' << step.bloom << ',' << frame.sceneDrawCalls
                << ',' << frame.postProcessDrawCalls << ',' << ms << ',' << counts.total << ',' << counts.materials
                << ',' << counts.textures << ',' << counts.skyBoxes << ',' << counts.pipelines
                << ',' << sets.descriptorPools << ',' << sets.descriptorSetCapacity << ',' << sets.descriptorSets
                << ',' << frame.descriptorCacheHits << ',' << frame.descriptorCacheMisses << ',' << vkMem.allocations
                << ',' << vkMem.live << ',' << vkMem.bytes << ',';
            process.write(out);
            out << '\n';
        }
        require(frame.frameNumber == n + 1 && renderer.getAntialiasing() == aa, n, "frame sequence or MSAA");
        require(frame.sceneDrawCalls == (step.subject() == Subject::Grid ? 49u : 1u) &&
                !frame.skyBoxDrawCalls, n, "scene draw count");
        require(frame.guiDrawCalls > 0, n, "missing overlay");
        require((frame.postProcessDrawCalls > 1) == step.bloom && frame.postProcessDrawCalls, n, "bloom");
        require(app.subject() == step.subject() && app.rig().preset == rigs[step.rig].preset, n, "selection");
        checkBindings(root, step, pairs[step.rig], n);
        require(root.getChildren().size() == nodes && counts.materials == 61 && counts.skyBoxes <= 6,
                n, "scene or environment growth");
        require(sets.descriptorSets <= sets.descriptorSetCapacity, n, "descriptor capacity");

        if (n % blockSize == 0) {
            if (out.is_open()) out.flush();
            std::cout << "Step " << n << " unique=" << unique << " materials=" << counts.materials
                      << " textures=" << counts.textures << " skyboxes=" << counts.skyBoxes
                      << " pipelines=" << counts.pipelines << " pools=" << sets.descriptorPools
                      << " sets=" << sets.descriptorSets << " allocations=" << vkMem.allocations
                      << " live=" << vkMem.live << " bytes=" << vkMem.bytes << std::endl;
        }
        // Let every pipeline and in-flight buffer slot warm up before checking the plateau.
        if (n == 2 * blockSize) {
            warm = counts;
            pools = sets.descriptorPools;
            memory = vkMem;
        }
        if (n > 2 * blockSize) {
            require(counts.total == warm.total && counts.pipelines == warm.pipelines && counts.textures == warm.textures,
                    n, "resource creation after warm-up");
            require(sets.descriptorPools == pools, n, "descriptor pool growth after warm-up");
        }
    }
    // Two sources, each with one panorama and two derived skyboxes. Garage and
    // Garage PEX must point to exactly the same pair even across subject switches.
    require(warm.skyBoxes == 6 && pairs[1].diffuse && pairs[1].specular && pairs[2].diffuse && pairs[2].specular &&
            pairs[1].diffuse != pairs[2].diffuse && pairs[1].specular != pairs[2].specular &&
            pairs[2].diffuse == pairs[3].diffuse && pairs[2].specular == pairs[3].specular,
            transitions, "environment cache");
    require(unique == 13 * (3 * 8 + 1) * 2, transitions, "incomplete transition matrix");
    const auto final = Memory::getStats();
    require(final.live == memory.live && final.bytes == memory.bytes, transitions, "live Vulkan memory growth");
}
} // namespace

void runLightingStress(bool msaa, const std::string& exportDirectory) {
    std::ofstream csv;
    if (!exportDirectory.empty()) {
        csv.open(exportDirectory + (msaa ? "/materials-stress-4x.csv" : "/materials-stress-1x.csv"));
        require(csv.is_open(), 0, "cannot open CSV");
    }
    const auto before = Memory::getStats();
    campaign(msaa, csv);
    const auto after = Memory::getStats();
    if (csv.is_open()) {
        csv.close();
        require(csv.good(), transitions, "cannot finish CSV");
    }
    std::cout << "After teardown live=" << after.live << " bytes=" << after.bytes << '\n';
    require(after.live == before.live && after.bytes == before.bytes, transitions, "unreleased VkDeviceMemory");
    std::cout << "PASS 1000 lighting transitions, 650 configurations, 2 shared IBL pairs\n";
}
} // namespace materials
