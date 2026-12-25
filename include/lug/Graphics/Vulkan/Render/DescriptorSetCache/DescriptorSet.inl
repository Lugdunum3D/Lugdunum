inline DescriptorSet::DescriptorSet(DescriptorSetAllocator::Allocation&& allocation) :
    _allocation(std::move(allocation)) {}

inline const API::DescriptorSet& DescriptorSet::getDescriptorSet() const {
    return _allocation.getDescriptorSet();
}
