inline void Mesh::PrimitiveSet::setMaterial(Resource::SharedPtr<Render::Material> material) {
    _material = material;
}

inline void Mesh::PrimitiveSet::setMode(Render::Mesh::PrimitiveSet::Mode mode) {
    _mode = mode;
}

inline void Mesh::PrimitiveSet::setLocalBounds(const Math::Geometry::BoundingBoxf& bounds) {
    if (bounds.isValid()) {
        _localBounds = bounds;
    }
}

inline const Math::Geometry::BoundingBoxf& Mesh::PrimitiveSet::getLocalBounds() const {
    return _localBounds;
}

inline Render::Mesh::PrimitiveSet::Mode Mesh::PrimitiveSet::getMode() const {
    return _mode;
}

inline Resource::SharedPtr<Render::Material> Mesh::PrimitiveSet::getMaterial() const {
    return _material;
}

inline const std::vector<Render::Mesh::PrimitiveSet::Attribute>& Mesh::PrimitiveSet::getAttributes() const {
    return _attributes;
}

inline Mesh::PrimitiveSet* Mesh::addPrimitiveSet() {
    _primitiveSets.push_back(Mesh::PrimitiveSet());
    return &_primitiveSets.back();
}

inline void Mesh::setName(const std::string& name) {
    _name = name;
}
