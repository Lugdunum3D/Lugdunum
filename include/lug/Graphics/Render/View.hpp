#pragma once

#include <cstdint>
#include <memory>
#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/Camera/Camera.hpp>
#include <lug/Graphics/Render/DirtyObject.hpp>
#include <lug/Graphics/Render/ShadowCascade.hpp>
#include <lug/Math/Geometry/Frustum.hpp>

namespace lug {
namespace Graphics {
namespace Render {

namespace Camera {
class Camera;
} // Camera

class RenderScene;
class Target;

class LUG_GRAPHICS_API View: public DirtyObject {
public:
    // x, y, width, height => percentage of the screen
    // TODO: Declare offset and extent outside
    class Viewport {
    public:
        struct {
            float x;
            float y;
        } offset;

        struct {
            float width;
            float height;
        } extent;

        float minDepth;
        float maxDepth;

        inline float getRatio() const;
    };

    struct Scissor {
        struct {
            float x;
            float y;
        } offset;

        struct {
            float width;
            float height;
        } extent;
    };

    struct InitInfo {
        Viewport viewport;
        Scissor scissor;
        Resource::SharedPtr<Camera::Camera> camera;
        // TODO: Clear color
    };

public:
    View(const Target* renderTarget);

    View(const View&) = delete;
    View(View&&) = delete;

    View& operator=(const View&) = delete;
    View& operator=(View&&) = delete;

    virtual ~View() = default;

    /**
     * @brief      Init the render view
     *
     * @param      initInfo  The init information
     */
    void init(InitInfo& initInfo);

    /**
     * @brief      Gets the init information.
     *
     * @return     The init information.
     */
    InitInfo& getInfo();
    /**
     * @brief      Gets the init information.
     *
     * @return     The init information.
     */
    const InitInfo& getInfo() const;

    /**
     * @brief      Gets the viewport.
     *
     * @return     The viewport.
     */
    const Viewport& getViewport() const;
    /**
     * @brief      Gets the scissor.
     *
     * @return     The scissor.
     */
    const Scissor& getScissor() const;

    /**
     * @brief      Gets the clear color.
     *
     * @return     The clear color.
     */
    const Math::Vec3f& getClearColor() const;
    /**
     * @brief      Sets the clear color.
     *
     * @param[in]  color  The color
     */
    void setClearColor(const Math::Vec3f& color);

    /**
     * @brief      Attach a camera to the render view
     *
     * @param[in]  camera  The camera
     */
    void attachCamera(Resource::SharedPtr<Camera::Camera> camera);
    /**
     * @brief      Gets the camera.
     *
     * @return     The camera.
     */
    Resource::SharedPtr<Camera::Camera> getCamera() const;

    /// Toggle primitive and local light culling for this view only.
    void setFrustumCullingEnabled(bool enabled);
    bool isFrustumCullingEnabled() const;
    Math::Geometry::Frustumf getCullingFrustum() const;

    /// Freeze primitive visibility only. Lights and cascades follow the live camera.
    void setFrustumFrozen(bool frozen);
    bool isFrustumFrozen() const;
    /// Maps the frozen clip volume back to world space when isFrustumFrozen().
    const Math::Mat4x4f& getFrozenInverseViewProjection() const;

    /// Call after a camera cut or a discontinuous scene change.
    void resetTemporalHistory() { ++_historyRevision; }
    uint64_t getHistoryRevision() const { return _historyRevision; }

    void setShadowDebugMode(ShadowDebugMode mode) { _shadowDebugMode = mode; }
    ShadowDebugMode getShadowDebugMode() const { return _shadowDebugMode; }

    /// Per-layer projections and caster indices for the last extracted snapshot.
    const DirectionalShadowCascades& getShadowCascades() const { return _shadowCascades; }

    /// Single-map consumers must never sample just the first slice of a multi-cascade layout.
    const ShadowCascade& getShadowCascade() const;

    /**
     * @brief      Update the viewport and scissor
     */
    void update();

    virtual void destroy() = 0;
    virtual bool endFrame() = 0;

protected:
    Math::Geometry::Frustumf getLiveCullingFrustum() const;
    void updateShadowCascade(const RenderScene& scene);

    const Target* _renderTarget;
    InitInfo _info;
    uint64_t _historyRevision{0};

    Viewport _viewport{};
    Scissor _scissor{};
    Math::Vec3f _clearColor{0.0f, 0.0f, 0.0f};
    Resource::SharedPtr<Camera::Camera> _camera{nullptr};
    DirectionalShadowCascades _shadowCascades;
    ShadowDebugMode _shadowDebugMode{ShadowDebugMode::Normal};
    bool _frustumCullingEnabled{true};
    Math::Geometry::Frustumf _frozenFrustum;
    Math::Mat4x4f _frozenInverseViewProjection{Math::Mat4x4f::identity()};
};

#include <lug/Graphics/Render/View.inl>

} // Render
} // Graphics
} // lug
