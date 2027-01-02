#pragma once

#include <cstdint>
#include <set>
#include <string>

#include <lug/Core/Version.hpp>
#include <lug/Graphics/FrameStatus.hpp>
#include <lug/Graphics/Module.hpp>
#include <lug/Graphics/Render/Window.hpp>
#include <lug/Graphics/Render/Technique/Type.hpp>
#include <lug/Graphics/RenderStats.hpp>
#include <lug/Graphics/ResourceManager.hpp>

namespace lug {
namespace Graphics {

class Graphics;

class LUG_GRAPHICS_API Renderer {
public:
    enum class Type : uint8_t {
        Vulkan
    };

    enum class DisplayMode : uint8_t {
        Full,
        Albedo,
        Normal,
        Metallic,
        Roughness,
        AmbientOcclusion,
        AmbientOcclusionRoughnessMetallic,
        Emissive
    };

    enum class Antialiasing : uint8_t {
        NoAA,
        MSAA2X,
        MSAA4X,
        MSAA8X,
        MSAA16X
    };

    enum class TemporalMode : uint8_t { Off, MotionVectors, Jittered, Quality };

    struct BloomOtions {
        float blurThreshold{0.5f};
    };

    struct InitInfo {
        std::string shadersRoot;
        Render::Technique::Type renderTechnique;
        DisplayMode displayMode{DisplayMode::Full};
        Antialiasing antialiasing{Antialiasing::NoAA};
        bool bloomEnabled{false};
        BloomOtions bloomOptions;
        bool gpuProfiling{false}; // Opt in to delayed Forward pass timings when supported.
        TemporalMode temporal{TemporalMode::Off};
        float temporalMipBias{-0.5849625f}; // log2(2/3) keeps material texel density close to native.
        double renderScale{1.0}; // Spatial baseline. Temporal Quality chooses its own input size.
    };

public:
    Renderer(Graphics& graphics, Type type);

    Renderer(const Renderer&) = delete;
    Renderer(Renderer&&) = delete;

    Renderer& operator=(const Renderer&) = delete;
    Renderer& operator=(Renderer&&) = delete;

    virtual ~Renderer() = default;

    virtual bool beginInit(const std::string& appName, const Core::Version& appVersion, const InitInfo& initInfo) = 0;
    virtual bool finishInit() = 0;

    virtual FrameStatus beginFrame(const lug::System::Time& elapsedTime) = 0;
    virtual FrameStatus endFrame() = 0;

    virtual Render::Window* createWindow(Render::Window::InitInfo& initInfo) = 0;
    virtual Render::Window* getWindow() = 0;

    const InitInfo& getInfo() const;
    Type getType() const;

    /// Remains unchanged while the next frame is being recorded.
    const RenderStats& getRenderStats() const;

    const DisplayMode& getDisplayMode() const;
    void setDisplayMode(DisplayMode displayMode);

    const Antialiasing& getAntialiasing() const;
    void setAntialiasing(Antialiasing antialiasing);

    /// Smooth alpha-tested edges when multisampling is active.
    bool isAlphaToCoverageEnabled() const;
    void setAlphaToCoverageEnabled(bool enabled);

    bool hasMotionVectors() const { return _initInfo.temporal != TemporalMode::Off; }
    bool hasTemporalJitter() const { return _initInfo.temporal == TemporalMode::Jittered || usesTemporalUpscaling(); }
    bool usesTemporalUpscaling() const { return _initInfo.temporal == TemporalMode::Quality; }
    bool isBloomEnabled() const;
    void isBloomEnabled(bool enabled);

    bool isBloomDirty() const;
    void isBloomDirty(bool dirty);

    float getBlurThreshold() const;
    void setBlurThreshold(float blurThreshold);

    ResourceManager* getResourceManager() const;

protected:
    Graphics& _graphics;
    Type _type;
    DisplayMode _displayMode;
    Antialiasing _antialiasing;
    InitInfo _initInfo;
    std::unique_ptr<ResourceManager> _resourceManager{nullptr};

    bool _alphaToCoverageEnabled{false};
    bool _bloomEnabled;
    bool _bloomDirty{true}; // Bloom options has been updated
    BloomOtions _bloomOptions;

    RenderStats _renderStats{};
};

#include <lug/Graphics/Renderer.inl>

} // Graphics
} // lug
