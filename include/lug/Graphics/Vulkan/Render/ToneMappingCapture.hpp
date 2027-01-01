#pragma once

#include <lug/Graphics/Vulkan/Render/ImageReadback.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

/// A single capture per Forward view. Use from the render thread.
class LUG_GRAPHICS_API ToneMappingCapture {
    friend class BloomPass;

public:
    enum class State { Idle, Requested, Submitted, Ready, Failed };
    enum class Mode { Pair, WithBackground };

    struct Frame {
        uint64_t frameNumber{0};
        bool bloomEnabled{false};
        ImageReadback::Pixels before; // Resolved scene or bloom composite sampled by hdr.frag.
        ImageReadback::Pixels after;  // Tone-mapped output before ImGui.
        ImageReadback::Pixels background; // Diagnostic UNORM sky/clear, black under geometry. Empty in Pair mode.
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
    bool recordBefore(const API::CommandBuffer& commands, const API::Image& image, const API::Image& target);
    void recordAfter(const API::CommandBuffer& commands, const API::Image& image);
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
