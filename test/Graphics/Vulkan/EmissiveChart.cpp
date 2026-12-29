#include "../PbrColorReference.hpp"
#include "CaptureWindow.hpp"
#include "CaptureExport.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <lug/Core/Application.hpp>
#include <lug/Graphics/Builder/Camera.hpp>
#include <lug/Graphics/Builder/Light.hpp>
#include <lug/Graphics/Builder/Material.hpp>
#include <lug/Graphics/Builder/Mesh.hpp>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/Graphics/Scene/Scene.hpp>
#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>
#include <lug/Graphics/Vulkan/Render/View.hpp>
#include <lug/Graphics/Vulkan/Render/Window.hpp>
#include <lug/Graphics/Vulkan/Renderer.hpp>
#include <lug/System/Logger/Logger.hpp>
#include <lug/System/Logger/OstreamHandler.hpp>

namespace {

namespace gfx = lug::Graphics;
namespace vk = gfx::Vulkan;
using Capture = vk::Render::ToneMappingCapture;
using Vec3 = lug::Math::Vec3f;
constexpr char windowTitle[] = "Lugdunum / Emissive chart test";
constexpr VkExtent2D initialSize{1280, 720};
constexpr uint32_t radius = 8;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

class ChartApp final : public lug::Core::Application {
public:
    explicit ChartApp(bool msaa) : Application{{"Emissive chart", {0, 1, 0}}} {
        auto& window = getRenderWindowInfo();
        window.windowInitInfo.title = windowTitle;
        window.windowInitInfo.width = static_cast<uint16_t>(initialSize.width);
        window.windowInitInfo.height = static_cast<uint16_t>(initialSize.height);
        window.allowReadback = true;
        auto& renderer = getGraphicsInfo().rendererInitInfo;
        using AA = gfx::Renderer::Antialiasing;
        renderer.antialiasing = msaa ? AA::MSAA4X : AA::NoAA;
        renderer.bloomEnabled = false;
    }

    void onEvent(const lug::Window::Event&) override {}
    void onFrame(const lug::System::Time&) override {}
};

gfx::Resource::SharedPtr<gfx::Scene::Scene> createChart(gfx::Renderer& renderer, vk::Render::View& view) {
    auto scene = gfx::Builder::Scene{renderer}.build();
    CHECK(scene);
    const std::array<Vec3, 4> positions{{
        {-0.5f, -0.5f, 0.f}, {0.5f, -0.5f, 0.f}, {0.5f, 0.5f, 0.f}, {-0.5f, 0.5f, 0.f}
    }};
    std::array<Vec3, 4> normals;
    normals.fill({0.f, 0.f, 1.f});
    const std::array<uint16_t, 6> indices{{0, 1, 2, 0, 2, 3}};
    gfx::Builder::Mesh mesh{renderer};
    auto* quad = mesh.addPrimitiveSet();
    using Primitive = gfx::Render::Mesh::PrimitiveSet;
    using Attribute = Primitive::Attribute::Type;
    quad->setMode(Primitive::Mode::Triangles);
    const auto addBuffer = [quad](Attribute type, const auto& values) {
        quad->addAttributeBuffer(values.data(), sizeof(values[0]), static_cast<uint32_t>(values.size()), type);
    };
    addBuffer(Attribute::Indice, indices);
    addBuffer(Attribute::Position, positions);
    addBuffer(Attribute::Normal, normals);
    auto patch = mesh.build();
    CHECK(patch);

    gfx::Builder::Material material{renderer};
    material.setBaseColorFactor({0.f, 0.f, 0.f, 1.f});
    material.setMetallicFactor(0.f);
    material.setRoughnessFactor(1.f);
    constexpr float center = (pbr::chartSide - 1) * 0.5f;
    for (size_t i = 0; i < pbr::chart.size(); ++i) {
        const auto& rgb = pbr::chart[i];
        material.setEmissiveFactor({static_cast<float>(rgb[0]), static_cast<float>(rgb[1]), static_cast<float>(rgb[2])});
        auto surface = material.build();
        CHECK(surface);
        auto* node = scene->createSceneNode("patch" + std::to_string(i));
        scene->getRoot().attachChild(*node);
        node->setPosition({static_cast<float>(i % pbr::chartSide) - center,
                           center - static_cast<float>(i / pbr::chartSide), 0.f});
        node->attachMeshInstance(patch, surface);
    }

    // Forward draws once per light batch. A black ambient light keeps the
    // normal material path active without evaluating a direct lighting BRDF.
    gfx::Builder::Light ambient{renderer};
    ambient.setType(gfx::Render::Light::Type::Ambient);
    ambient.setColor({0.f, 0.f, 0.f, 1.f});
    auto light = ambient.build();
    CHECK(light);
    scene->getRoot().attachLight(light);

    gfx::Builder::Camera builder{renderer};
    builder.setType(gfx::Builder::Camera::Type::Orthographic);
    builder.setXMag(pbr::chartSide);
    builder.setYMag(pbr::chartSide);
    builder.setZNear(0.1f);
    builder.setZFar(10.f);
    auto camera = builder.build();
    CHECK(camera);
    auto* eye = scene->createSceneNode("camera");
    scene->getRoot().attachChild(*eye);
    eye->attachCamera(camera);
    eye->setPosition({0.f, 0.f, 2.f});
    camera->lookAt({0.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, gfx::Node::TransformSpace::World);
    view.attachCamera(camera);
    view.setClearColor({0.f, 0.f, 0.f});
    return scene;
}

struct MaxErrors {
    double storage{0.};
    int mapping{0};
    int pipeline{0};
};

void checkPixel(const Capture::Frame& frame, const pbr::Rgb& rgb, uint32_t x, uint32_t y, MaxErrors& errors) {
    std::array<float, 4> input{}, background{}, output{};
    CHECK(frame.before.rgba(x, y, input) && frame.background.rgba(x, y, background) && frame.after.rgba(x, y, output));
    // Forward clears alpha to one and writes zero to the skybox attachment
    // under geometry. Even a black patch must be covered.
    if (background[3] != 0.f) {
        std::cerr << "Uncovered pixel at (" << x << "," << y << ")\n";
        throw std::runtime_error("missing geometry");
    }
    for (size_t c = 0; c < 3; ++c) {
        const double stored = input[c];
        const int finalCode = pbr::quantizeUnorm8(output[c]);
        const auto expected = pbr::evaluateHdrPipeline(rgb[c]);
        const double storageError = std::abs(stored - rgb[c]);
        // Evaluate the pass from the measured input independently of the material.
        const int mapped = pbr::compositeUnorm8(pbr::evaluateOutput(input[c], 0.), background[c]);
        const int mappingError = std::abs(finalCode - mapped);
        const int pipelineError = std::abs(finalCode - expected.sdr);
        errors.storage = std::max(errors.storage, storageError);
        errors.mapping = std::max(errors.mapping, mappingError);
        errors.pipeline = std::max(errors.pipeline, pipelineError);
        if (background[c] != 0.f || !pbr::matchesFp16Storage(rgb[c], stored) ||
            mappingError > 1 || pipelineError > 1) {
            std::cerr << "Mismatch at (" << x << "," << y << ") channel " << "RGB"[c]
                      << " source=" << rgb[c] << " stored=" << stored
                      << " background=" << background[c] << " output=" << finalCode << " mapped=" << mapped
                      << " end-to-end=" << int(expected.sdr) << '\n';
            throw std::runtime_error("emissive chart mismatch");
        }
    }
}

uint32_t centerPixel(uint32_t cell, uint32_t extent) {
    // Divide last so fractional patch widths do not shift the later columns.
    return (2 * cell + 1) * extent / (2 * pbr::chartSide);
}

void printSample(const Capture::Frame& frame, uint32_t x, uint32_t y) {
    std::array<float, 4> input{}, output{};
    CHECK(frame.before.rgba(x, y, input) && frame.after.rgba(x, y, output));
    std::cout << std::setprecision(9) << " -> " << input[0] << "," << input[1] << "," << input[2]
              << " -> " << int(pbr::quantizeUnorm8(output[0])) << "," << int(pbr::quantizeUnorm8(output[1]))
              << "," << int(pbr::quantizeUnorm8(output[2])) << '\n';
}

void checkChart(const Capture::Frame& frame, VkExtent2D expected, bool verbose) {
    const auto width = frame.before.width;
    const auto height = frame.before.height;
    if (width != expected.width || height != expected.height) {
        std::cerr << "Frame " << frame.frameNumber << " expected " << expected.width << "x" << expected.height
                  << ", got " << width << "x" << height << '\n';
        throw std::runtime_error("wrong capture extent");
    }
    CHECK(std::min(width, height) > 2 * radius * pbr::chartSide);
    CHECK(frame.before.format == VK_FORMAT_R16G16B16A16_SFLOAT && frame.before.bytes.size() == width * height * 8);
    CHECK(frame.background.format == frame.after.format);
    for (const auto* plane : {&frame.background, &frame.after}) {
        CHECK(plane->width == width && plane->height == height && plane->bytes.size() == width * height * 4);
        CHECK(plane->format == VK_FORMAT_B8G8R8A8_UNORM || plane->format == VK_FORMAT_R8G8B8A8_UNORM);
    }

    MaxErrors errors;
    if (frame.bloomEnabled) {
        // The middle of the 8.0 patch receives the scene and both blur levels.
        // A clipped glow or composite cannot preserve that energy.
        const auto x = centerPixel(2, width), y = centerPixel(2, height);
        std::array<float, 4> input{};
        CHECK(frame.before.rgba(x, y, input));
        for (size_t c = 0; c < 3; ++c) {
            CHECK(std::isfinite(input[c]) && input[c] > 16.f);
        }
        std::cout << "Bloom composite at 8,8,8";
        printSample(frame, x, y);
        return;
    }
    size_t pixels = 0;
    if (verbose) {
        std::cout << "VkFormat=" << frame.before.format << " -> " << frame.after.format << " at 0 EV\n"
                  << "Patch  linear RGB -> stored RGB16F -> output RGB8\n";
    }
    for (uint32_t patch = 0; patch < pbr::chart.size(); ++patch) {
        const auto& rgb = pbr::chart[patch];
        const auto cx = centerPixel(patch % pbr::chartSide, width);
        const auto cy = centerPixel(patch / pbr::chartSide, height);
        for (uint32_t y = cy - radius; y < cy + radius; ++y) {
            for (uint32_t x = cx - radius; x < cx + radius; ++x) {
                checkPixel(frame, rgb, x, y, errors);
                ++pixels;
            }
        }
        if (verbose) {
            std::cout << patch << "  " << rgb[0] << "," << rgb[1] << "," << rgb[2];
            printSample(frame, cx, cy);
        }
    }
    std::cout << "Frame " << frame.frameNumber << " " << width << "x" << height << " patches=" << pbr::chart.size()
              << " pixels=" << pixels << " max errors: storage=" << errors.storage << " mapping=" << errors.mapping
              << " end-to-end=" << errors.pipeline << '\n';
}

void checkIdentical(const Capture::Frame& reference, const Capture::Frame& frame) {
    using Pixels = vk::Render::ImageReadback::Pixels;
    const auto compare = [&](const char* name, const Pixels& a, const Pixels& b) {
        CHECK(a.width == b.width && a.height == b.height && a.format == b.format && a.bytes.size() == b.bytes.size());
        const auto mismatch = std::mismatch(a.bytes.begin(), a.bytes.end(), b.bytes.begin());
        if (mismatch.first != a.bytes.end()) {
            const auto offset = static_cast<size_t>(mismatch.first - a.bytes.begin());
            const size_t stride = a.format == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4;
            std::cerr << name << " differs between frames " << reference.frameNumber << " and " << frame.frameNumber
                      << " at (" << (offset / stride) % a.width << "," << (offset / stride) / a.width << ") byte " << offset % stride
                      << ": " << int(*mismatch.first) << " vs " << int(*mismatch.second) << '\n';
            throw std::runtime_error("unstable capture");
        }
    };
    compare("scene", reference.before, frame.before);
    compare("background", reference.background, frame.background);
    compare("output", reference.after, frame.after);
}

#if defined(LUG_SYSTEM_WINDOWS)
void checkEdge(const Capture::Frame& frame, bool msaa, bool standardLocations) {
    // At width 962 the green/blue boundary crosses x=240.5. Standard 4x
    // locations put two samples on each side. Test the engine's equal-weight
    // FP16 resolve expectation separately from the uniform patch centers.
    static_assert(pbr::chartSide == 4, "The last row starts with green and blue");
    CHECK(frame.before.width == 962);
    const auto x = frame.before.width / pbr::chartSide;
    const auto cy = centerPixel(3, frame.before.height);
    const auto& green = pbr::chart[12];
    const auto& blue = pbr::chart[13];
    const pbr::Rgb half{{0., 0.5, 0.5}};
    MaxErrors errors;
    for (uint32_t y = cy - radius; y < cy + radius; ++y) {
        checkPixel(frame, green, x - 1, y, errors);
        checkPixel(frame, blue, x + 1, y, errors);
        std::array<float, 4> sample{};
        CHECK(frame.before.rgba(x, y, sample));
        if (!msaa) {
            // A single sample exactly on an edge belongs to one triangle.
            checkPixel(frame, sample[1] > sample[2] ? green : blue, x, y, errors);
        } else if (standardLocations) {
            checkPixel(frame, half, x, y, errors);
        } else {
            // Coverage is unknown. Any mix of the two primaries has no red
            // and G + B = 1. Quarter steps are exact in FP16.
            CHECK(sample[1] + sample[2] == 1.f);
            checkPixel(frame, {{0., sample[1], sample[2]}}, x, y, errors);
        }
    }
    std::cout << "Edge x=" << x << " rows=" << 2 * radius << " standardLocations=" << standardLocations
              << " max errors: storage=" << errors.storage << " mapping=" << errors.mapping
              << " end-to-end=" << errors.pipeline;
    printSample(frame, x, cy);
    if (msaa && standardLocations) {
        // The 8.0 gray and red patches at x=721.5 must resolve before tone mapping.
        const auto row = centerPixel(2, frame.before.height);
        for (uint32_t y = row - radius; y < row + radius; ++y) {
            checkPixel(frame, {{4.5, 4., 4.}}, 721, y, errors);
        }
        std::cout << "HDR edge x=721";
        printSample(frame, 721, row);
    }
}

// Detect damaged or stale raw planes, including changes outside the probes.
uint32_t crc32(const std::vector<uint8_t>& bytes) {
    uint32_t crc = 0xffffffffu;
    for (uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        }
    }
    return ~crc;
}

void exportChart(const std::string& directory, const Capture::Frame& frame, bool msaa,
                 const VkPhysicalDeviceProperties& gpu) {
    const auto name = std::string{msaa ? "chart-4x-" : "chart-1x-"} + std::to_string(frame.before.width)
                    + "x" + std::to_string(frame.before.height);
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::boolalpha << std::setprecision(10)
         << "{\n  \"version\": 1, \"scene\": \"emissive-chart\", \"frame\": " << frame.frameNumber
         << ",\n  \"width\": " << frame.before.width << ", \"height\": " << frame.before.height
         << ", \"origin\": \"top-left\", \"packed\": true,\n"
         << "  \"samples\": " << (msaa ? 4 : 1) << ", \"bloom\": " << frame.bloomEnabled
         << ", \"standardSampleLocations\": " << (gpu.limits.standardSampleLocations == VK_TRUE) << ",\n";
    captureTest::writeDeviceAndCurve(json, gpu);
    json << "  \"inputs\": [";
    for (size_t i = 0; i < pbr::chart.size(); ++i) {
        const auto& rgb = pbr::chart[i];
        json << (i ? ", " : "") << "[" << rgb[0] << ", " << rgb[1] << ", " << rgb[2] << "]";
    }
    json << "],\n  \"planes\": {";
    const auto write = [&](const char* label, const vk::Render::ImageReadback::Pixels& plane) {
        const auto file = name + "." + label + ".raw";
        captureTest::writeBytes(directory + "/" + file, plane.bytes);
        json << "\n    \"" << label << "\": {\"file\": \"" << file << "\", \"vkFormat\": "
             << static_cast<int>(plane.format) << ", \"bytes\": " << plane.bytes.size()
             << ", \"crc32\": " << crc32(plane.bytes) << "}";
    };
    write("before", frame.before);
    json << ",";
    write("background", frame.background);
    json << ",";
    write("after", frame.after);
    json << "\n  }\n}\n";

    const auto path = directory + "/" + name + ".json";
    std::ofstream manifest(path);
    manifest << json.str();
    manifest.close();
    if (!manifest) {
        throw std::runtime_error("Cannot export " + path);
    }
    std::cout << "Exported " << path << " from frame " << frame.frameNumber << '\n';
}
#endif

int run(int argc, char* argv[]) {
    bool msaa = false;
    std::string directory;
    for (int i = 1; i < argc; ++i) {
        const std::string option{argv[i]};
        if (option == "--msaa" && !msaa) {
            msaa = true;
        } else if (option == "--export" && directory.empty() && i + 1 < argc) {
            directory = argv[++i];
            CHECK(!directory.empty() && directory.find("--") != 0);
        } else {
            throw std::runtime_error("Usage: lug-emissive-chart-tests [--msaa] [--export directory]");
        }
    }
#if !defined(LUG_SYSTEM_WINDOWS)
    if (!directory.empty()) {
        throw std::runtime_error("Chart export requires the Windows resize test");
    }
#endif
    ChartApp app{msaa};
    CHECK(app.init(argc, argv));
    auto& renderer = static_cast<vk::Renderer&>(*app.getGraphics().getRenderer());
    auto& window = static_cast<vk::Render::Window&>(*app.getWindow());
    CHECK(window.getRenderViews().size() == 1);
    auto& view = static_cast<vk::Render::View&>(*window.getRenderViews().front());
    const auto& device = *renderer.getPhysicalDeviceInfo();
    std::cout << "Emissive chart MSAA=" << (msaa ? 4 : 1) << " on " << device.properties.deviceName << '\n';
    if (!(device.swapchain.capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        std::cout << "SKIP surface cannot transfer presentation images\n";
        return 77;
    }

    const auto scene = createChart(renderer, view);
    const auto draw = [&]() {
        lug::Window::Event event;
        while (window.pollEvent(event)) {
            CHECK(event.type != lug::Window::Event::Type::Close);
        }
        CHECK(renderer.beginFrame(lug::System::Time{16667}) == gfx::FrameStatus::Ready);
        CHECK(renderer.endFrame() == gfx::FrameStatus::Ready);
        const auto& stats = renderer.getRenderStats().frame;
        CHECK(stats.sceneDrawCalls == pbr::chart.size() && stats.triangles == 2 * pbr::chart.size());
        CHECK(!stats.guiDrawCalls && !stats.shadowDrawCalls && !stats.skyBoxDrawCalls);
        CHECK(renderer.isBloomEnabled() ? stats.postProcessDrawCalls > 1 : stats.postProcessDrawCalls == 1);
        return stats.frameNumber;
    };

    draw();
    auto* capture = view.getRenderTechnique()->getToneMappingCapture();
    CHECK(capture && capture->isSupported());
    uint64_t last = 0;
    const auto request = [&]() {
        CHECK(capture->request(Capture::Mode::WithBackground));
        const auto number = draw();
        CHECK(number > last && capture->getState() == Capture::State::Submitted);
        last = number;
        return number;
    };
    const auto take = [&](uint64_t number, VkExtent2D expected, bool verbose = false) {
        Capture::Frame frame;
        for (int i = 0; !capture->tryTake(frame); ++i) {
            CHECK(i < 10 && capture->getState() == Capture::State::Submitted);
            draw();
        }
        CHECK(frame.frameNumber == number && capture->getState() == Capture::State::Idle);
        CHECK(frame.bloomEnabled == renderer.isBloomEnabled());
        checkChart(frame, expected, verbose);
        return frame;
    };

    const auto reference = take(request(), initialSize, true);
    for (int i = 1; i < 10; ++i) {
        checkIdentical(reference, take(request(), initialSize));
    }
    std::cout << "PASS 10 identical captures across all three planes\n";
    renderer.isBloomEnabled(true);
    take(request(), initialSize);
    renderer.isBloomEnabled(false);
    checkIdentical(reference, take(request(), initialSize));

#if defined(LUG_SYSTEM_WINDOWS)
    const auto resize = [&](VkExtent2D size) {
        captureTest::resizeWindow(windowTitle, size.width, size.height);
        draw();
        const auto extent = window.getSwapchain().getExtent();
        CHECK(extent.width == size.width && extent.height == size.height);
        CHECK(view.getRenderTechnique()->getToneMappingCapture() == capture);
    };

    // Leave a frame unread while the old attachments and fences are replaced.
    const auto pending = request();
    constexpr VkExtent2D smaller{960, 540};
    resize(smaller);
    CHECK(capture->getState() == Capture::State::Ready && !capture->request());
    checkIdentical(reference, take(pending, initialSize));
    std::cout << "PASS unread 1280x720 capture preserved at 960x540\n";
    take(request(), smaller);

    constexpr VkExtent2D fourThirds{800, 600};
    resize(fourThirds);
    take(request(), fourThirds);
    constexpr VkExtent2D fractional{962, 540};
    resize(fractional);
    const auto edge = take(request(), fractional);
    checkEdge(edge, msaa, device.properties.limits.standardSampleLocations == VK_TRUE);

    resize(initialSize);
    checkIdentical(reference, take(request(), initialSize));
    std::cout << "PASS identical capture after four swapchain recreations\n";
    if (!directory.empty()) {
        exportChart(directory, reference, msaa, device.properties);
        exportChart(directory, edge, msaa, device.properties);
    }
#endif
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    LUG_LOG.addHandler(lug::System::Logger::makeHandler<lug::System::Logger::StdoutHandler>("stdout"));
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "Emissive chart failed at " << error.what() << '\n';
        return 1;
    }
}
