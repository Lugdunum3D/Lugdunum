#pragma once

namespace lug {
namespace Graphics {

/// Result of beginFrame / endFrame. Only a Ready begin requires an end.
enum class FrameStatus {
    Ready,    ///< Image acquired / presentation accepted.
    Deferred, ///< Return to the event loop. Do not replay an already submitted frame.
    Error     ///< Rendering cannot continue.
};

} // Graphics
} // lug
