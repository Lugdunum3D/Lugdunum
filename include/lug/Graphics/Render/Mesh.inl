inline uint32_t Mesh::PrimitiveSet::getTriangleCount() const {
    const auto* source = indices ? indices : position;
    const uint32_t count = source ? source->buffer.elementsCount : 0;
    switch (mode) {
        case Mode::Triangles:
            return count / 3;
        case Mode::TriangleStrip:
        case Mode::TriangleFan:
            return count >= 3 ? count - 2 : 0;
        default:
            return 0;
    }
}

inline const std::vector<Mesh::PrimitiveSet>& Mesh::getPrimitiveSets() const {
    return _primitiveSets;
}
