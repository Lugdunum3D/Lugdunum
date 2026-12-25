inline DescriptorSet::DescriptorSet(size_t hash, DescriptorSetAllocator::Allocation&& allocation) :
    _allocation(std::move(allocation)), _hash(hash) {}

inline const API::DescriptorSet& DescriptorSet::getDescriptorSet() const {
    return _allocation.getDescriptorSet();
}

inline size_t DescriptorSet::getHash() const {
    return _hash;
}
