#pragma once

#include <initializer_list>
#include <lug/Graphics/Builder/Scene.hpp>
#include <lug/Graphics/Graphics.hpp>

namespace lug {
namespace Graphics {

// Exercise the real scene builder and resource manager without opening a window.
class TestRenderer final : public Renderer {
public:
    explicit TestRenderer(Graphics& graphics) : Renderer(graphics, Type::Vulkan) {
        _resourceManager = std::make_unique<ResourceManager>(*this);
    }

    bool beginInit(const std::string&, const Core::Version&, const InitInfo&) override { return false; }
    bool finishInit() override { return false; }
    FrameStatus beginFrame(const System::Time&) override { return FrameStatus::Error; }
    FrameStatus endFrame() override { return FrameStatus::Error; }
    Render::Window* createWindow(Render::Window::InitInfo&) override { return nullptr; }
    Render::Window* getWindow() override { return nullptr; }
};

class TestMesh final : public Render::Mesh {
    using Box = Math::Geometry::BoundingBoxf;

public:
    TestMesh(std::initializer_list<Box> boxes) : Render::Mesh("boxes") {
        for (const auto& box : boxes) {
            _primitiveSets.emplace_back();
            _primitiveSets.back().localBounds = box;
        }
    }

    void setMaterial(size_t index, Render::Material& material) {
        _primitiveSets[index].material = &material;
    }

    void setVertexCount(size_t index, uint32_t count) {
        auto& part = _primitiveSets[index];
        part.attributes.resize(1);
        part.position = &part.attributes.front();
        part.position->buffer.elementsCount = count;
    }

    void replaceFirstBox(const Box& box) {
        _primitiveSets.front().localBounds = box;
    }
};

} // Graphics
} // lug
