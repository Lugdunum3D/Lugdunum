inline View::InitInfo& View::getInfo() {
    return _info;
}

inline const View::InitInfo& View::getInfo() const {
    return _info;
}

inline const View::Viewport& View::getViewport() const {
    return _viewport;
}

inline const View::Scissor& View::getScissor() const {
    return _scissor;
}

inline const Math::Vec3f& View::getClearColor() const {
    return _clearColor;
}

inline void View::setClearColor(const Math::Vec3f& color) {
    _clearColor = color;
}

inline void View::attachCamera(Resource::SharedPtr<Camera::Camera> camera) {
    setFrustumFrozen(false);
    _shadowCascades = {};
    if (_camera) {
        _camera->setRenderView(nullptr);
    }

    _camera = std::move(camera);
    if (_camera) {
        _camera->setRenderView(this);
    }
}

inline Resource::SharedPtr<Camera::Camera> View::getCamera() const {
    return _camera;
}

inline void View::setFrustumCullingEnabled(bool enabled) {
    _frustumCullingEnabled = enabled;
    if (!enabled) {
        setFrustumFrozen(false);
    }
}

inline bool View::isFrustumCullingEnabled() const {
    return _frustumCullingEnabled;
}

inline bool View::isFrustumFrozen() const {
    return _frozenFrustum.isValid();
}

inline const Math::Mat4x4f& View::getFrozenInverseViewProjection() const {
    return _frozenInverseViewProjection;
}

inline float View::Viewport::getRatio() const {
    return extent.width / extent.height;
}
