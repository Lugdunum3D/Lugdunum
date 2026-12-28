#include <lug/Graphics/Vulkan/Render/ToneMappingCapture.hpp>

#include <utility>
#include <lug/Graphics/Vulkan/API/Image.hpp>

namespace lug {
namespace Graphics {
namespace Vulkan {
namespace Render {

ToneMappingCapture::ToneMappingCapture(const API::Device& device) : _before{device}, _background{device}, _after{device} {}

void ToneMappingCapture::configure(const API::Image& input, const API::Image& output) {
    // Recreation runs with the device idle. Keep an unread frame at its original size.
    collect();
    _supported = ImageReadback::supports(input) && ImageReadback::supports(output) &&
                 input.getExtent().width == output.getExtent().width &&
                 input.getExtent().height == output.getExtent().height;
    if (!_supported && _state == State::Requested) {
        _state = State::Failed;
    }
}

bool ToneMappingCapture::request(Mode mode) {
    if (!_supported || (_state != State::Idle && _state != State::Failed)) {
        return false;
    }
    _mode = mode;
    _state = State::Requested;
    return true;
}

bool ToneMappingCapture::recordBefore(const API::CommandBuffer& commands, const API::Image& image,
                                      const API::Image& target) {
    if (_state != State::Requested) {
        return false;
    }
    // Both paths have already transitioned the input for sampling.
    const ImageReadback::Access sample{VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT};
    if (!_before.record(commands, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, sample, sample)) {
        _state = State::Failed;
        return false;
    }

    _complete = true;
    if (_mode == Mode::WithBackground) {
        // The destination was written by Forward or its MSAA resolve. Restore
        // it for the HDR pass's attachment load and additive blend.
        const ImageReadback::Access producer{
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT
        };
        const ImageReadback::Access blend{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                          VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
        _complete = _background.record(commands, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, producer, blend);
    }
    return true;
}

void ToneMappingCapture::recordAfter(const API::CommandBuffer& commands, const API::Image& image) {
    const ImageReadback::Access write{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    const ImageReadback::Access next{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                     VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
    if (_complete) {
        _complete = _after.record(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, write, next);
    }
}

void ToneMappingCapture::submitted(const API::Fence& fence, uint64_t frameNumber, bool bloomEnabled) {
    // A later allocation may have failed. Retire every recorded copy on
    // the same fence. ImageReadback ignores submissions with no pending copy.
    _before.submitted(fence);
    _background.submitted(fence);
    _after.submitted(fence);
    _frame.frameNumber = frameNumber;
    _frame.bloomEnabled = bloomEnabled;
    _state = State::Submitted;
}

void ToneMappingCapture::collect() {
    if (_state != State::Submitted) {
        return;
    }
    const auto status = _before.tryRead(_frame.before);
    if (status == VK_NOT_READY) {
        return;
    }
    if (status != VK_SUCCESS || !_complete ||
        (_mode == Mode::WithBackground && _background.tryRead(_frame.background) != VK_SUCCESS) ||
        _after.tryRead(_frame.after) != VK_SUCCESS) {
        discard();
        _state = State::Failed;
        return;
    }
    _state = State::Ready;
}

bool ToneMappingCapture::tryTake(Frame& frame) {
    collect();
    if (_state != State::Ready) {
        return false;
    }
    frame = std::move(_frame);
    _frame = {};
    _state = State::Idle;
    return true;
}

void ToneMappingCapture::discard() {
    _before.discard();
    _background.discard();
    _after.discard();
    _frame = {};
    _state = State::Idle;
}

} // Render
} // Vulkan
} // Graphics
} // lug
