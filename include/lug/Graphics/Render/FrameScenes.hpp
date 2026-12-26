#pragma once

#include <cstddef>
#include <deque>
#include <lug/Graphics/Render/RenderScene.hpp>

namespace lug {
namespace Graphics {
namespace Render {

/// Reuse extraction storage across frames and share a snapshot across views.
/// References remain valid until the next beginFrame().
class FrameScenes {
public:
    void beginFrame() {
        _used = 0;
    }

    const RenderScene& getOrExtract(const Scene::Scene& scene) {
        for (std::size_t i = 0; i < _used; ++i) {
            if (_entries[i].source == &scene) {
                return _entries[i].snapshot;
            }
        }

        if (_used == _entries.size()) {
            _entries.emplace_back();
        }
        auto& entry = _entries[_used];
        entry.snapshot.extract(scene);
        entry.source = &scene;
        ++_used;
        return entry.snapshot;
    }

private:
    struct Entry {
        const Scene::Scene* source{nullptr};
        RenderScene snapshot;
    };

    // Adding another scene must not invalidate references held by an earlier view.
    std::deque<Entry> _entries;
    std::size_t _used{0};
};

} // Render
} // Graphics
} // lug
