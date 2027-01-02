#pragma once

#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

/// A single capture per Forward view. Use from the render thread.
class LUG_GRAPHICS_API ToneMappingCapture {
    friend class HdrPass;

public:
    enum class State { Idle, Requested, Submitted, Ready, Failed };
    enum class Mode { Pair, WithBackground };

    struct Frame {
        uint64_t frameNumber{0};
        bool bloomEnabled{false};
        VkRect2D displayArea{}; // This view's rectangle in after, in swapchain pixels.
        ImageReadback::Pixels before; // Linear input to tone mapping. Display-sized after temporal reconstruction.
        ImageReadback::Pixels after; // Entire swapchain image after this view's tone mapping, before ImGui.
        ImageReadback::Pixels background; // Optional UNORM sky/clear at render resolution, black under geometry.
    };

    bool isSupported() const { return _supported; }
    State getState() const { return _state; }

    // Request the next rendered frame. An unread frame cannot be overwritten.
    bool request(Mode mode = Mode::Pair);

    // Poll without waiting. Leaves the destination unchanged until every requested image is ready.
    bool tryTake(Frame& frame);

private:
    explicit ToneMappingCapture(const API::Device& device);
    void configure(const API::Image& input, const API::Image& output);
    bool recordBefore(const API::CommandBuffer& commands, const API::Image& image, const API::Image& background);
    void recordAfter(const API::CommandBuffer& commands, const API::Image& image, VkRect2D displayArea);
    void submitted(const API::Fence& fence, uint64_t frameNumber, bool bloomEnabled);
    void collect();
    void discard();

    ImageReadback _before;
    ImageReadback _background;
    ImageReadback _after;
    Frame _frame;
    State _state{State::Idle};
    bool _supported{false};
    Mode _mode{Mode::Pair};
    bool _complete{false};
};

} // Render
} // Vulkan
} // Graphics
} // lug
